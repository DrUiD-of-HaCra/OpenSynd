// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <stdexcept>
#include <iomanip>
#include <functional>
#include "fs-utils/misc/simulationrandom.h"

namespace fs_utl
{
// Commands and timing, never a sequence of entity positions. The bounded text
// format deliberately cannot execute console scripts or arbitrary file paths.
struct SessionEvent
{
    std::string name;
    std::vector<int64_t> values;
};
class SessionTape
{
public:

    // Finish writing any open recording.
    ~SessionTape( )
    {
        finish( );
    }
    struct CommandScope
    {
        bool previous;

        // Record the outer command and mark its nested operations.
        CommandScope( std::string name, std::vector<int64_t> values )
        {
            auto& tape = SessionTape::instance( );
            previous = tape.applying;
            tape.append( std::move( name ), std::move( values ) );
            tape.applying = true;
        }

        // Restore the previous command context.
        ~CommandScope( )
        {
            SessionTape::instance( ).applying = previous;
        }

        // Keep ownership of this scope with its original instance.
        CommandScope( const CommandScope& ) = delete;
    };

    // Return the shared session tape instance.
    static SessionTape& instance( )
    {
        static SessionTape tape;
        return tape;
    }
    static constexpr size_t kMaxEvents = 2000000;
    bool active = false;
    bool playing = false;
    bool applying = false;
    bool inTick = false;
    bool ended = false;
    uint64_t seed = 0;
    std::filesystem::path directory;
    std::vector<SessionEvent> events;
    size_t cursor = 0;
    std::string error;
    std::function<std::vector<int64_t>( )> configuration;
    std::vector<int64_t> lastConfiguration;

    // Create a new session directory and seed its simulation.
    void begin( const std::filesystem::path& root )
    {
        finish( );
        events.clear( );
        cursor = 0;
        error.clear( );
        ended = false;
        std::filesystem::create_directories( root );
        for ( uint64_t i = 1;; ++i )
        {
            auto path = root / ("session-" + std::to_string( i ));
            if ( std::filesystem::create_directory( path ) )
            {
                directory = path;
                break;
            }
        }
        seed = (uint64_t( std::random_device{ }( ) ) << 32) ^ std::random_device{ }( );
        SimulationRandom::instance( ).seed( seed );
        active = true;
        playing = false;
        applying = false;
        inTick = false;
        lastConfiguration.clear( );
    }

    // Add a semantic command to the in-memory tape.
    void append( std::string name, std::vector<int64_t> values = { } )
    {
        if ( !active || playing || applying || inTick || !error.empty( ) )
        {
            return;
        }
        if ( configuration && name != "config" )
        {
            auto current = configuration( );
            if ( current != lastConfiguration )
            {
                lastConfiguration = current;
                append( "config", std::move( current ) );
            }
        }
        if ( events.size( ) >= kMaxEvents )
        {
            error = "Session buffer limit reached; recording incomplete";
            finish( );
            return;
        }
        events.push_back( { std::move( name ), std::move( values ) } );
        if ( output_.is_open( ) )
        {
            writeEvent( output_, events.back( ) );
            output_.flush( );
            if ( !output_ )
            {
                error = "Session write failed";
            }
        }
    }

    // Start writing the buffered session to disk.
    std::string record( )
    {
        if ( !active || playing )
        {
            throw std::runtime_error( "Enter a campaign mission first" );
        }
        if ( !error.empty( ) )
        {
            throw std::runtime_error( error );
        }
        if ( output_.is_open( ) )
        {
            return directory.string( );
        }
        if ( std::filesystem::exists( directory / "commands.txt" ) )
        {
            throw std::runtime_error( "Session already saved; enter a new mission to record again" );
        }
        output_.open( directory / "commands.txt", std::ios::binary );
        output_ << "FREESYND_SESSION 1 " << seed << '\n';
        for ( const auto& event : events )
        {
            writeEvent( output_, event );
        }
        output_.flush( );
        if ( !output_ )
        {
            throw std::runtime_error( "Cannot write session commands" );
        }
        status( "RECORDING" );
        return directory.string( );
    }

    // Close the active recording.
    void finish( )
    {
        if ( output_.is_open( ) )
        {
            if ( error.empty( ) )
            {
                output_ << "END\n";
            }
            output_.flush( );
            bool ok = bool( output_ ) && error.empty( );
            output_.close( );
            status( ok ? "COMPLETE" : "ERROR" );
        }
    }

    // Read the recorded session and prepare it for playback.
    void load( const std::filesystem::path& folder )
    {
        const auto path = folder / "commands.txt";
        if ( std::filesystem::file_size( path ) > 128 * 1024 * 1024 )
        {
            throw std::runtime_error( "Session exceeds 128 MiB" );
        }
        std::ifstream input( path, std::ios::binary );
        std::string line;
        std::string magic;
        std::string extra;
        unsigned version;
        uint64_t newSeed;
        if ( !std::getline( input, line ) )
        {
            throw std::runtime_error( "Missing session header" );
        }
        std::istringstream header( line );
        if ( !(header >> magic >> version >> newSeed) || magic != "FREESYND_SESSION" || version != 1 ||
             header >> extra )
        {
            throw std::runtime_error( "Unsupported session format" );
        }
        std::vector<SessionEvent> loaded;
        bool complete = false;
        while ( std::getline( input, line ) )
        {
            if ( !line.empty( ) && line.back( ) == '\r' )
            {
                line.pop_back( );
            }
            if ( line == "END" )
            {
                complete = true;
                break;
            }
            if ( line.size( ) > 4096 || loaded.size( ) >= kMaxEvents )
            {
                throw std::runtime_error( "Session limits exceeded" );
            }
            std::istringstream row( line );
            SessionEvent event;
            int64_t value;
            if ( !(row >> event.name) )
            {
                throw std::runtime_error( "Empty event" );
            }
            while ( row >> value )
            {
                if ( event.values.size( ) >= 64 )
                {
                    throw std::runtime_error( "Too many event arguments" );
                }
                event.values.push_back( value );
            }
            if ( !row.eof( ) )
            {
                throw std::runtime_error( "Invalid event argument" );
            }
            loaded.push_back( std::move( event ) );
        }
        if ( !complete || (std::getline( input, line ) && !line.empty( )) )
        {
            throw std::runtime_error( "Incomplete session" );
        }
        finish( );
        events = std::move( loaded );
        directory = folder;
        seed = newSeed;
        cursor = 0;
        error.clear( );
        ended = false;
        active = true;
        playing = true;
        applying = false;
        inTick = false;
    }

    // Record the session error and stop playback or recording.
    void fail( const std::string& message )
    {
        error = message;
        ended = true;
    }

    // Check whether a session is being written to disk.
    bool recording( ) const
    {
        return output_.is_open( );
    }

private:
    std::ofstream output_;

    // Serialize a recorded session event to the tape.
    static void writeEvent( std::ostream& out, const SessionEvent& event )
    {
        out << event.name;
        for ( auto value : event.values )
        {
            out << ' ' << value;
        }
        out << '\n';
    }

    // Describe the current recording or replay position.
    void status( const char* text )
    {
        std::ofstream( directory / "status.txt" ) << text << '\n';
    }
};
}
