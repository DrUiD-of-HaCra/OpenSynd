/*
 *  FreeSynd - a remake of the classic Bullfrog game "Syndicate".
 *
 *   Copyright (C) 2010, 2024-2025  Benoit Blancard <benblan@users.sourceforge.net>
 *
 *   This program is free software: you can redistribute it and/or
 *  modify it under the terms of the GNU General Public License as 
 *  published by the Free Software Foundation, either version 3 of the
 *  License, or (at your option) any later version.
 *
 *   This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of 
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 *  See the GNU General Public License for more details.
 *
 *   You should have received a copy of the GNU General Public License
 *  along with this program. If not, see <https://www.gnu.org/licenses/>. 
 * 
 */

#include "fs-utils/log/log.h"

#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <ctime>
#include <deque>
#include <filesystem>
#include <mutex>
#include <limits>
#include <sstream>
#include <thread>
#include <utility>

#ifdef _WIN32
#include <io.h>
#include <fcntl.h>
#include <process.h>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#define FS_DUP _dup
#define FS_DUP2 _dup2
#define FS_CLOSE _close
#define FS_READ _read
#define FS_WRITE _write
#define FS_FILENO _fileno
#else
#include <unistd.h>
#include <fcntl.h>
#define FS_DUP dup
#define FS_DUP2 dup2
#define FS_CLOSE ::close
#define FS_READ ::read
#define FS_WRITE ::write
#define FS_FILENO fileno
#endif

const uint64_t Log::k_FLG_ALL = 0xffffffff;
const uint64_t Log::k_FLG_NONE = 0;
const uint64_t Log::k_FLG_INFO = 1;
const uint64_t Log::k_FLG_UI = 2;
const uint64_t Log::k_FLG_GFX = 4;
const uint64_t Log::k_FLG_MEM = 8;
const uint64_t Log::k_FLG_IO = 16;
const uint64_t Log::k_FLG_GAME = 32;
const uint64_t Log::k_FLG_SND = 64;
uint64_t Log::logMask_ = Log::k_FLG_ALL;

namespace
{
struct Capture
{
    int saved = -1;
    int read = -1;
    std::thread worker;
};
struct LogState
{
    std::mutex mutex;
    FILE* file = nullptr;
    bool initialized = false;
    Capture out;
    Capture err;
    std::deque<Log::Line> lines;
    std::deque<Log::Line> consoleLines;
    uint64_t sequence = 0;
    std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now( );

    // Close the log outputs at shutdown.
    ~LogState( )
    {
        Log::close( );
    }
};

// Return the shared logging state.
LogState& state( )
{
    static LogState value;
    return value;
}
thread_local std::string pendingLevel = "INFO";
thread_local std::string pendingComponent = "Application";

// Copy the existing log to the first free numbered backup.
std::filesystem::path backupExistingLog( const std::filesystem::path& path )
{
    if ( !std::filesystem::exists( path ) )
    {
        return { };
    }
    for ( uint64_t number = 1;; ++number )
    {
        auto backup = path;
        backup += std::format( ".bak.{}", number );
        std::error_code error;
        if ( std::filesystem::copy_file( path, backup, std::filesystem::copy_options::none, error ) )
        {
            return backup;
        }
        if ( error == std::errc::file_exists )
        {
            if ( number != std::numeric_limits<uint64_t>::max( ) )
            {
                continue;
            }
            error = std::make_error_code( std::errc::value_too_large );
        }
        throw std::filesystem::filesystem_error( "Cannot back up previous log", path, backup,
                                                 error ? error
                                                       : std::make_error_code( std::errc::io_error ) );
    }
}

// Write the complete log payload.
void writeAll( int fd, const std::string& text )
{
    if ( fd < 0 )
    {
        return;
    }
    size_t done = 0;
    while ( done < text.size( ) )
    {
        const auto amount = FS_WRITE( fd, text.data( ) + done, static_cast<unsigned>( text.size( ) - done ) );
        if ( amount <= 0 )
        {
            break;
        }
        done += static_cast<size_t>( amount );
    }
}

// Collect output lines for the active capture.
void captureLines( Capture& capture, const char* level, const char* component )
{
    std::string pending;
    char bytes[4096];
    for ( ;; )
    {
        const auto count = FS_READ( capture.read, bytes, sizeof(bytes) );
        if ( count <= 0 )
        {
            break;
        }
        for ( int i = 0; i < count; ++i )
        {
            if ( bytes[i] == '\n' )
            {
                if ( !pending.empty( ) && pending.back( ) == '\r' )
                {
                    pending.pop_back( );
                }
                Log::write( level, component, pending );
                pending.clear( );
            }
            else
            {
                pending += bytes[i];
                if ( pending.size( ) >= 8192 )
                {
                    Log::write( level, component, pending );
                    pending.clear( );
                }
            }
        }
    }
    if ( !pending.empty( ) )
    {
        Log::write( level, component, pending );
    }
}

// Begin collecting output from the requested source.
bool startCapture( Capture& capture, FILE* stream, const char* level, const char* component )
{
    int descriptors[2];
#ifdef _WIN32
    if ( _pipe( descriptors, 65536, _O_BINARY | _O_NOINHERIT ) != 0 )
    {
        return false;
    }
#else
    if ( pipe( descriptors ) != 0 )
    {
        return false;
    }
    fcntl( descriptors[0], F_SETFD, FD_CLOEXEC );
    fcntl( descriptors[1], F_SETFD, FD_CLOEXEC );
#endif
    capture.saved = FS_DUP( FS_FILENO( stream ) );
    if ( capture.saved < 0 || FS_DUP2( descriptors[1], FS_FILENO( stream ) ) < 0 )
    {
        FS_CLOSE( descriptors[0] );
        FS_CLOSE( descriptors[1] );
        if ( capture.saved >= 0 )
        {
            FS_CLOSE( capture.saved );
        }
        capture.saved = -1;
        return false;
    }
    FS_CLOSE( descriptors[1] );
    capture.read = descriptors[0];
    try
    {
        capture.worker = std::thread( captureLines, std::ref( capture ), level, component );
    }
    catch ( ... )
    {
        FS_DUP2( capture.saved, FS_FILENO( stream ) );
        FS_CLOSE( capture.read );
        FS_CLOSE( capture.saved );
        capture.read = capture.saved = -1;
        return false;
    }
#ifdef _WIN32
    SetStdHandle( stream == stdout ? STD_OUTPUT_HANDLE : STD_ERROR_HANDLE,
                  reinterpret_cast<HANDLE>( _get_osfhandle( FS_FILENO( stream ) ) ) );
#endif
    return true;
}

// Restore the original output descriptor after capture.
void restore( Capture& capture, FILE* stream )
{
    if ( capture.saved < 0 )
    {
        return;
    }
    FS_DUP2( capture.saved, FS_FILENO( stream ) );
#ifdef _WIN32
    SetStdHandle( stream == stdout ? STD_OUTPUT_HANDLE : STD_ERROR_HANDLE,
                  reinterpret_cast<HANDLE>( _get_osfhandle( FS_FILENO( stream ) ) ) );
#endif
}

// Join the capture worker and close its pipe.
void finish( Capture& capture )
{
    if ( capture.worker.joinable( ) )
    {
        capture.worker.join( );
    }
    if ( capture.read >= 0 )
    {
        FS_CLOSE( capture.read );
    }
    if ( capture.saved >= 0 )
    {
        FS_CLOSE( capture.saved );
    }
    capture.read = capture.saved = -1;
}
}

// Return the display name for a log category.
const char* Log::typeToStr( uint64_t type )
{
    switch ( type )
    {
        case k_FLG_INFO:
            return "INFO";
        case k_FLG_UI:
            return "UI";
        case k_FLG_GFX:
            return "GFX";
        case k_FLG_MEM:
            return "MEM";
        case k_FLG_IO:
            return "IO";
        case k_FLG_GAME:
            return "GAME";
        case k_FLG_SND:
            return "SOUND";
        default:
            return "Application";
    }
}

// Parse a log category mask from text.
uint64_t Log::maskFromString( std::string mask )
{
    if ( mask.empty( ) )
    {
        return k_FLG_ALL;
    }
    std::stringstream input( mask );
    std::string flag;
    uint64_t result = 0;
    while ( std::getline( input, flag, ':' ) )
    {
        if ( flag == "ALL" )
        {
            return k_FLG_ALL;
        }
        if ( flag == "INFO" )
        {
            result |= k_FLG_INFO;
        }
        if ( flag == "UI" )
        {
            result |= k_FLG_UI;
        }
        if ( flag == "GFX" )
        {
            result |= k_FLG_GFX;
        }
        if ( flag == "MEM" )
        {
            result |= k_FLG_MEM;
        }
        if ( flag == "IO" )
        {
            result |= k_FLG_IO;
        }
        if ( flag == "GAME" )
        {
            result |= k_FLG_GAME;
        }
        if ( flag == "SND" )
        {
            result |= k_FLG_SND;
        }
    }
    return result;
}

// Set the log categories included in output.
void Log::setMask( const std::string& mask )
{
    logMask_ = maskFromString( mask );
}

// Return the log file path for display.
std::string Log::pathText( const std::filesystem::path& path )
{
    const auto utf8 = path.u8string( );
    return { reinterpret_cast<const char*>( utf8.data( ) ), utf8.size( ) };
}

// Check whether the current mask enables the log category.
int Log::canLog( uint64_t type )
{
    return (type & logMask_) != 0;
}

// Initialize the configured logging destinations.
bool Log::initialize( std::string mask, const char* filename )
{
    close( );
    auto& s = state( );
    setMask( mask );
    s.start = std::chrono::steady_clock::now( );
    s.initialized = true;
    bool fileOK = false;
    std::filesystem::path path;
    std::filesystem::path backup;
    std::string fileError;
    try
    {
        if ( filename )
        {
            path = filename;
        }
        else
        {
            const auto stamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::system_clock::now( ).time_since_epoch( ) )
                                   .count( );
#ifdef _WIN32
            const int pid = _getpid( );
#else
            const auto pid = getpid( );
#endif
            path =
                std::filesystem::path( FS_DEBUG_LOG_DIR ) / std::format( "opensynd-{}-{}.log", stamp, pid );
        }
        if ( path.has_parent_path( ) )
        {
            std::filesystem::create_directories( path.parent_path( ) );
        }
        // Do not truncate until the old bytes have been copied successfully.
        backup = backupExistingLog( path );
#ifdef _WIN32
        s.file = _wfopen( path.c_str( ), L"wb" );
#else
        s.file = fopen( path.c_str( ), "wb" );
#endif
        fileOK = s.file != nullptr;
    }
    catch ( const std::filesystem::filesystem_error& error )
    {
        fileError = error.what( );
    }
    fflush( stdout );
    fflush( stderr );
    // Full lines and final partial lines are collected by independent readers.
    setvbuf( stdout, nullptr, _IONBF, 0 );
    setvbuf( stderr, nullptr, _IONBF, 0 );
    const bool outOK = startCapture( s.out, stdout, "INFO", "stdout" );
    const bool errOK = startCapture( s.err, stderr, "WARNING", "stderr" );
    if ( !fileOK )
    {
        write( "ERROR", "Log",
               "Could not preserve/open log file; console logging remains available" +
                   (fileError.empty( ) ? std::string{ } : ": " + fileError) );
    }
    if ( !outOK || !errOK )
    {
        write( "WARNING", "Log", "Could not capture all standard streams" );
    }
    if ( !backup.empty( ) )
    {
        write( "INFO", "Log", "Previous log backed up: " + pathText( backup ) );
    }
    write( "INFO", "Log", "Session started: " + pathText( path ) );
    return fileOK && outOK && errOK;
}

// Initialize logging on its first use.
void Log::initializeOnce( )
{
    if ( !state( ).initialized )
    {
        initialize( "ALL", nullptr );
    }
}

// Write a message to the enabled log destinations.
void Log::write( std::string_view level, std::string_view component, std::string_view text )
{
    auto& s = state( );
    std::lock_guard lock( s.mutex );
    const auto now = std::chrono::system_clock::now( );
    const auto seconds = std::chrono::system_clock::to_time_t( now );
    std::tm local{ };
#ifdef _WIN32
    localtime_s( &local, &seconds );
#else
    localtime_r( &seconds, &local );
#endif
    char date[32];
    char zone[16];
    std::strftime( date, sizeof(date), "%Y-%m-%dT%H:%M:%S", &local );
    std::strftime( zone, sizeof(zone), "%z", &local );
    const auto millis =
        std::chrono::duration_cast<std::chrono::milliseconds>( now.time_since_epoch( ) ).count( ) % 1000;
    const auto elapsed =
        std::chrono::duration<double>( std::chrono::steady_clock::now( ) - s.start ).count( );
    const auto prefix =
        std::format( "{}.{:03}{} [+{:.3f}s] [{}] [{}] ", date, millis, zone, elapsed, level, component );
    // Split embedded newlines so every physical log line carries its metadata.
    size_t start = 0;
    do
    {
        auto end = text.find( '\n', start );
        if ( end == std::string_view::npos )
        {
            end = text.size( );
        }
        const auto chunkEnd = std::min( end, start + 8192 );
        auto part = text.substr( start, chunkEnd - start );
        if ( !part.empty( ) && part.back( ) == '\r' )
        {
            part.remove_suffix( 1 );
        }
        const std::string line = prefix + std::string( part );
        s.lines.push_back( { ++s.sequence, line } );
        if ( s.lines.size( ) > 256 )
        {
            s.lines.pop_front( );
        }
        if ( component == "Console" )
        {
            const auto severity =
                (level == "ERROR" || level == "WARNING") && !part.starts_with( std::string( level ) + ":" )
                    ? std::string( level ) + ": "
                    : std::string{ };
            s.consoleLines.push_back( { s.sequence, severity + std::string( part ) } );
            if ( s.consoleLines.size( ) > 256 )
            {
                s.consoleLines.pop_front( );
            }
        }
        if ( s.file )
        {
            fwrite( line.data( ), 1, line.size( ), s.file );
            fputc( '\n', s.file );
            fflush( s.file );
        }
        const bool error = level == "ERROR" || component == "stderr";
        const int saved = error ? s.err.saved : s.out.saved;
        writeAll( saved >= 0 ? saved : FS_FILENO( error ? stderr : stdout ), line + "\n" );
        if ( chunkEnd < end )
        {
            start = chunkEnd;
            continue;
        }
        if ( end == text.size( ) )
        {
            break;
        }
        start = end + 1;
    } while (start < text.size( ));
}

// Write the identifying header for a new log.
void Log::logHeader( uint64_t type, const char* comp, const char* method, const char* level )
{
    pendingLevel = level;
    while ( !pendingLevel.empty( ) && pendingLevel.back( ) == ' ' )
    {
        pendingLevel.pop_back( );
    }
    if ( pendingLevel == "DEBUG" )
    {
        pendingLevel = "INFO";
    }
    pendingComponent = std::string( typeToStr( type ) ) + "/" + comp + "::" + method;
}

// Format and deliver a message to the enabled log outputs.
void Log::logMessage( const char* format, ... )
{
    va_list args;
    va_start( args, format );
    va_list copy;
    va_copy( copy, args );
    const int size = vsnprintf( nullptr, 0, format, copy );
    va_end( copy );
    if ( size >= 0 )
    {
        std::vector<char> buffer( static_cast<size_t>( size ) + 1 );
        vsnprintf( buffer.data( ), buffer.size( ), format, args );
        write( pendingLevel, pendingComponent, buffer.data( ) );
    }
    va_end( args );
}

// Return recent entries from the in-memory log.
std::vector<Log::Line> Log::recent( )
{
    auto& s = state( );
    std::lock_guard lock( s.mutex );
    return { s.lines.begin( ), s.lines.end( ) };
}

// Return recent log entries for the debug console.
std::vector<Log::Line> Log::consoleRecent( )
{
    auto& s = state( );
    std::lock_guard lock( s.mutex );
    return { s.consoleLines.begin( ), s.consoleLines.end( ) };
}

// Return the sequence number of the latest log entry.
uint64_t Log::latestSequence( )
{
    auto& s = state( );
    std::lock_guard lock( s.mutex );
    return s.sequence;
}
void Log::close() {
    auto& s = state( );
    if ( !s.initialized )
    {
        return;
    }
    fflush( stdout );
    fflush( stderr );
    restore( s.out, stdout );
    restore( s.err, stderr );
    // Drain while saved output descriptors remain valid for both readers.
    if ( s.out.worker.joinable( ) )
    {
        s.out.worker.join( );
    }
    if ( s.err.worker.joinable( ) )
    {
        s.err.worker.join( );
    }
    write( "INFO", "Log", "Session ended" );
    finish( s.out );
    finish( s.err );
    {
        std::lock_guard lock( s.mutex );
        if ( s.file )
        {
            fclose( s.file );
        }
        s.file = nullptr;
    }
    s.initialized = false;
}
namespace fs_utl
{
std::string Error::errorMsg_;
}
