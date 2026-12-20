#include "fs-utils/debug/debug.h"
#include "fs-utils/log/log.h"
#include "sdl/debug_overlay.h"
#include "../game/menus/agentdebuggeometry.h"
#include "fs-engine/gfx/flatlight.h"
#include "fs-engine/gfx/tileshadows.h"
#include <SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <thread>
#include <sstream>
#include "fs-utils/parallel_rows.h"
#ifdef _WIN32
#include <share.h>
#endif
#undef main

namespace
{

// Report the regression failure when the condition is false.
void check( bool value, const char* message )
{
    if ( !value )
    {
        Log::close( );
        std::fprintf( stderr, "FAIL: %s\n", message );
        std::exit( 1 );
    }
}

// Count appearances of the requested text in the output.
size_t occurrences( const std::string& text, const std::string& value )
{
    size_t count = 0;
    size_t offset = 0;
    while ( (offset = text.find( value, offset )) != std::string::npos )
    {
        ++count;
        offset += value.size( );
    }
    return count;
}

// Check the geometry used to visualize agent perception and firing.
void agentGeometry( )
{
    const agent_debug::Point origin{ 1024, 2048 };
    const auto north = agent_debug::ray( origin, 128, 128 );
    const auto east = agent_debug::ray( origin, 64, 256 );
    check( std::abs( north.x - 1024 ) < 1e-8 && std::abs( north.y - 1920 ) < 1e-8,
           "agent direction 128 is negative world Y" );
    check( std::abs( east.x - 1280 ) < 1e-8 && std::abs( east.y - 2048 ) < 1e-8,
           "one-second velocity has world-unit length" );
    auto ring = agent_debug::circle( origin, 1792 );
    check( ring.size( ) == 97, "range circle is closed with bounded geometry cost" );
    for ( auto point : ring )
    {
        check( std::abs( std::hypot( point.x - origin.x, point.y - origin.y ) - 1792 ) < 1e-7,
               "range is circular in world plane before isometric projection" );
    }
    check( agent_debug::circle( origin, 0 ).empty( ), "zero range produces no bogus circle" );
    const auto fan = agent_debug::cone( origin, 64, 1024, 30 );
    check( fan.front( ).x == origin.x && fan.back( ).y == origin.y,
           "dispersion envelope closes at the shooter" );
    check( std::abs( fan[1].y + fan[fan.size( ) - 2].y - 2 * origin.y ) < 1e-7,
           "cone is symmetric about facing direction" );
    check( std::abs( fan[13].x - origin.x - 1024 ) < 1e-7, "cone radius uses weapon world range" );
    for ( size_t edge : { size_t( 1 ), fan.size( ) - 1 } )
    {
        size_t strokes = 0;
        agent_debug::dashedLine( fan[edge - 1], fan[edge],
                                 [&]( auto a, auto b )
                                 {
                                     ++strokes;
                                     check( std::hypot( b.x - a.x, b.y - a.y ) <= 6.000001,
                                            "dash length is bounded on both cone sides" );
                                 } );
        check( strokes > 1, "both radial cone edges contain visible dashes" );
    }
    size_t zeroStrokes = 0;
    agent_debug::dashedLine( origin, origin,
                             [&]( auto, auto )
                             {
                                 ++zeroStrokes;
                             } );
    check( zeroStrokes == 0, "zero-length dash has no invalid coordinates" );
}

// Verify numbered log backups across repeated opens.
void logBackups( )
{
    const auto directory =
        std::filesystem::path( FS_TEST_ARTIFACTS ) /
        ("log-backups-" + std::to_string( fs_utl::DebugClock::now( ).time_since_epoch( ).count( ) ));
    std::filesystem::create_directories( directory );
    const auto path = directory / "session.log";
    const auto filename = path.string( );
    auto write = []( const std::filesystem::path& file, const std::string& bytes )
    {
        std::ofstream out( file, std::ios::binary );
        out.write( bytes.data( ), static_cast<std::streamsize>( bytes.size( ) ) );
        out.close( );
        check( !out.fail( ), "write backup fixture" );
    };
    auto read = []( const std::filesystem::path& file )
    {
        std::ifstream in( file, std::ios::binary );
        return std::string( std::istreambuf_iterator<char>( in ), { } );
    };
    check( Log::initialize( "ALL", filename.c_str( ) ), "new log opens without a backup" );
    Log::close( );
    check( !std::filesystem::exists( directory / "session.log.bak.1" ),
           "no backup when no previous file exists" );
    const std::string original( "old\0bytes\xff\r\n", 12 );
    write( path, original );
    check( Log::initialize( "ALL", filename.c_str( ) ), "existing log copied before truncation" );
    Log::write( "INFO", "Test", "new-session-marker" );
    Log::close( );
    check( read( directory / "session.log.bak.1" ) == original,
           "backup is byte-for-byte, including NUL and non-UTF8" );
    const auto first = read( path );
    check( first.find( "new-session-marker" ) != std::string::npos, "new session uses original filename" );
    write( directory / "session.log.bak.2", "older backup" );
    write( directory / "session.log.bak.4", "reserved later backup" );
    check( Log::initialize( "ALL", filename.c_str( ) ), "next free backup number skips occupied names" );
    Log::close( );
    check( read( directory / "session.log.bak.3" ) == first &&
               read( directory / "session.log.bak.1" ) == original &&
               read( directory / "session.log.bak.2" ) == "older backup" &&
               read( directory / "session.log.bak.4" ) == "reserved later backup",
           "all older backups survive unchanged" );
    const auto second = read( path );
    check( Log::initialize( "ALL", filename.c_str( ) ), "further restart keeps another numbered backup" );
    Log::close( );
    check( read( directory / "session.log.bak.5" ) == second, "numbering continues past existing backup" );
#ifdef _WIN32
    const auto beforeFailure = read( path );
    auto* locked = _wfsopen( path.c_str( ), L"rb", _SH_DENYRD );
    check( locked != nullptr, "deny reads to force backup failure while allowing write attempts" );
    check( !Log::initialize( "ALL", filename.c_str( ) ),
           "backup failure prevents opening log for truncation" );
    Log::write( "INFO", "Test", "console-only-after-backup-failure" );
    Log::close( );
    std::fclose( locked );
    check( read( path ) == beforeFailure, "backup failure preserves previous log bytes" );
#endif
}

// Verify the logging destinations and captured entries.
void logs( )
{
    const auto directory = std::filesystem::path( FS_TEST_ARTIFACTS );
    std::filesystem::create_directories( directory );
    const auto path = directory / "debug-regression.log";
    check( Log::initialize( "ALL", path.string( ).c_str( ) ), "initialize log capture" );
    std::printf( "raw-stdout-marker\n" );
    std::cerr << "raw-stderr-marker\n";
    std::cout << "cpp-stdout-marker\n";
    FSINFO( Log::k_FLG_INFO, "Test", "logs", ("typed-info-marker") )
    FSWARN( Log::k_FLG_INFO, "Test", "logs", ("typed-warning-marker") )
    FSERR( Log::k_FLG_INFO, "Test", "logs", ("typed-error-marker") )
    FSASSET( Log::k_FLG_IO, "Test", "logs", ("typed-asset-marker") )
    fs_utl::Error::setError( Log::k_FLG_IO, "Test", "logs", "percent-data {}", "100% %s %n" );
    const auto unicodePath =
        std::filesystem::path( std::u8string( u8"za\u017c\u00f3\u0142\u0107/100%.ini" ) );
    const auto pathText = Log::pathText( unicodePath );
    Log::write( "INFO", "Path", pathText );
    const auto consoleSequence = Log::latestSequence( );
    Log::write( "INFO", "Console", "console-feedback-marker" );
    Log::write( "ERROR", "Console", "ERROR: command-failed" );
    for ( int i = 0; i < 260; ++i )
    {
        Log::write( "INFO", "Game", "background-log" );
    }
    const auto feedback = Log::consoleRecent( );
    check( std::any_of( feedback.begin( ), feedback.end( ),
                        [&]( const auto& line )
                        {
                            return line.sequence > consoleSequence && line.text == "console-feedback-marker";
                        } ),
           "console feedback has no timestamp and survives game log overflow" );
    check( std::any_of( feedback.begin( ), feedback.end( ),
                        []( const auto& line )
                        {
                            return line.text == "ERROR: command-failed";
                        } ),
           "console error severity is not duplicated" );
    check( std::none_of( feedback.begin( ), feedback.end( ),
                         []( const auto& line )
                         {
                             return line.text.find( "background-log" ) != std::string::npos ||
                                    line.text.find( "raw-stdout-marker" ) != std::string::npos;
                         } ),
           "game logs and stdout never enter console feedback" );
    const std::string large( 20000, 'x' );
    std::fwrite( large.data( ), 1, large.size( ), stdout );
    std::printf( "partial-final-marker" );
    Log::close( );
    Log::close( );
    std::ifstream file( path, std::ios::binary );
    const std::string text( (std::istreambuf_iterator<char>( file )), { } );
    for ( const char* marker : { "raw-stdout-marker", "raw-stderr-marker", "cpp-stdout-marker",
                                 "typed-info-marker", "typed-warning-marker", "typed-error-marker",
                                 "typed-asset-marker", "percent-data 100% %s %n", "partial-final-marker" } )
    {
        check( occurrences( text, marker ) == 1,
               "each source captured exactly once, including percent and final partial line" );
    }
    check( static_cast<size_t>( std::count( text.begin( ), text.end( ), 'x' ) ) >= large.size( ),
           "large stdout survives bounded chunking" );
    check( occurrences( text, pathText ) == 1 && pathText == "za\xc5\xbc\xc3\xb3\xc5\x82\xc4\x87/100%.ini",
           "filesystem paths logged as UTF-8 data" );
    check( text.find( "[WARNING]" ) != std::string::npos && text.find( "[ERROR]" ) != std::string::npos &&
               text.find( "[ASSET]" ) != std::string::npos && text.find( "[+" ) != std::string::npos,
           "types and timestamps" );
    check( Log::recent( ).size( ) <= 256, "bounded log scrollback" );
    check( !Log::initialize( "ALL", directory.string( ).c_str( ) ), "file failure keeps logger usable" );
    Log::write( "INFO", "Test", "fallback logging" );
    Log::close( );
}

// Exercise command registration and console execution.
void console( )
{
    auto& c = fs_utl::DebugConsole::instance( );
    c.setStorageDirectory( std::filesystem::path( FS_TEST_ARTIFACTS ) / "basic-console" );
    c.unit = c.game = c.audio = false;
    c.output = false;
    check( c.execute( "debug.output" ) == "debug.output on" && c.output && !c.open && !c.unit && !c.game,
           "debug.output independently enables log panel without opening console" );
    check( c.execute( "DEBUG.OUTPUT" ) == "debug.output off" && !c.output, "second invocation hides output" );
    c.execute( "debug.output ON" );
    c.execute( "debug.output on" );
    check( c.output, "explicit on is idempotent for startup scripts" );
    check( c.execute( "debug.output invalid" ).starts_with( "ERROR:" ) && c.output,
           "invalid output argument leaves state unchanged" );
    c.execute( "debug.output off" );
    check( c.execute( "stat Unit" ) == "stat unit on" && c.unit && !c.game, "case insensitive unit toggle" );
    c.execute( "STAT GAME" );
    check( c.unit && c.game, "independent panels" );
    check( c.execute( "STAT Audio" ) == "stat audio on" && c.unit && c.game && c.audio,
           "independent case insensitive audio panel" );
    c.execute( "stat unit" );
    c.execute( "stat game" );
    check( !c.unit && !c.game && c.audio, "audio stays visible without other panels" );
    c.execute( "stat audio" );
    check( !c.audio, "second audio invocation disables panel" );
    check( c.execute( "stat invalid" ).starts_with( "ERROR:" ), "invalid stat rejected" );
    int value = 3;
    c.registerVariable(
        "test.number", "integer",
        [&]
        {
            return std::to_string( value );
        },
        [&]( const std::string& input )
        {
            value = fs_utl::DebugInteger( input, 0, 8 );
        } );
    check( c.execute( "set TEST.number 8" ) == "test.number = 8" && value == 8, "runtime setter invoked" );
    for ( const char* input : { "-1", "9", "4junk", "999999999999999999999999" } )
    {
        check( c.execute( std::string( "set test.number " ) + input ).starts_with( "ERROR:" ) && value == 8,
               "invalid setting is atomic" );
    }
    c.unregisterVariable( "test.number" );
    c.registerCommand( "test.echo", "echo",
                       []( const auto& args )
                       {
                           return args.at( 0 );
                       } );
    check( c.execute( "test.echo \"two words\"" ) == "two words", "custom callback and quoted arguments" );
    check( c.execute( "test.echo \"unclosed" ).starts_with( "ERROR:" ), "invalid quote" );
    c.clearInput( );
    c.append( "stat u" );
    c.complete( );
    check( c.input( ) == "stat unit", "command argument completion" );
    c.submit( );
    c.append( "draft" );
    c.history( -1 );
    check( c.input( ) == "stat unit", "history up" );
    c.history( 1 );
    check( c.input( ) == "draft", "history restores draft" );
    c.clearInput( );
    c.unit = c.game = c.audio = false;
}

// Verify the world inspection and drawing commands.
void worldCommands( )
{
    auto& c = fs_utl::DebugConsole::instance( );
    check( c.execute( "STAT WORLD" ) == "stat world on" && c.world && !c.unit && !c.game && !c.audio,
           "independent world panel" );
    check( c.execute( "stat world" ) == "stat world off" && !c.world, "second world invocation disables" );
    check( c.execute( "debug.id" ) == "debug.id on" && c.ids, "ID toggle" );
    check( c.execute( "debug.id OFF" ) == "debug.id off" && !c.ids, "explicit ID off" );
    check( c.execute( "debug.id bad" ).starts_with( "ERROR:" ) && !c.ids,
           "invalid ID command preserves state" );
    check( c.execute( "debug.tile" ) == "debug.tile on" && c.tileTypes, "tile inspector toggle" );
    check( c.execute( "debug.tile bad" ).starts_with( "ERROR:" ) && c.tileTypes,
           "invalid tile toggle preserves state" );
    check( c.execute( "debug.tile OFF" ) == "debug.tile off" && !c.tileTypes, "explicit tile inspector off" );
    for ( const auto* name : { "debug.lights", "debug.lighting", "debug.gouraud" } )
    {
        check( c.execute( name ) == std::string( name ) + " on", "light diagnostics toggle on" );
        check( c.execute( std::string( name ) + " bad" ).starts_with( "ERROR:" ),
               "invalid light diagnostics argument rejected" );
        check( c.execute( name ) == std::string( name ) + " off",
               "invalid argument preserves state and second command toggles off" );
        check( c.execute( std::string( name ) + " ON" ) == std::string( name ) + " on",
               "explicit case insensitive light diagnostic toggle" );
        check( c.execute( std::string( name ) + " off" ) == std::string( name ) + " off",
               "explicit light diagnostic off" );
        c.clearInput( );
        c.append( std::string( name ) + " o" );
        c.navigateSuggestions( -1 );
        check( c.suggestions( ).size( ) == 2, "light diagnostic on/off suggestions" );
    }
    c.clearInput( );
    c.append( "debug.tile o" );
    c.navigateSuggestions( -1 );
    check( c.suggestions( ).size( ) == 2 && c.suggestions( )[0].text == "debug.tile on",
           "tile toggle argument suggestions" );
    c.clearInput( );
    check( c.execute( "debug.pathfinding" ) == "debug.pathfinding all" &&
               c.pathfinding.matches( false, 12 ) && c.pathfinding.matches( true, 12 ),
           "default tracks all object types" );
    check( c.execute( "debug.pathfinding 12" ) == "debug.pathfinding ped:12" &&
               c.pathfinding.matches( false, 12 ) && !c.pathfinding.matches( true, 12 ) &&
               !c.pathfinding.matches( false, 13 ),
           "bare ID selects exactly one ped domain" );
    check( c.execute( "debug.pathfinding VEHICLE:12" ) == "debug.pathfinding vehicle:12" &&
               c.pathfinding.matches( true, 12 ) && !c.pathfinding.matches( false, 12 ),
           "typed vehicle disambiguates same numeric ID" );
    for ( const char* value : { "-1", "65536", "ped:", "vehicle:-1", "thing:1", "12junk", "1 2" } )
    {
        check( c.execute( std::string( "debug.pathfinding " ) + value ).starts_with( "ERROR:" ) &&
                   c.pathfinding.matches( true, 12 ),
               "invalid filter is atomic" );
    }
    c.execute( "debug.pathfinding" );
    check( !c.pathfinding.enabled, "second invocation disables selected tracking" );
    c.execute( "debug.pathfinding all" );
    check( c.pathfinding.matches( false, 42 ) && c.pathfinding.matches( true, 42 ),
           "all removes old filter" );
    c.execute( "debug.pathfinding off" );
    check( c.execute( "stat agent" ) == "stat agent slot:1" && c.agentStats.enabled && c.agentStats.slot,
           "agent panel defaults to squad slot one" );
    check( c.execute( "stat agent 12" ) == "stat agent ped:12" && !c.agentStats.slot && c.agentStats.id == 12,
           "bare agent ID follows pathfinding convention" );
    check( c.execute( "debug.agent SLOT:4" ) == "debug.agent slot:4" && c.agentDrawing.slot &&
               c.agentDrawing.id == 4 && c.agentStats.id == 12,
           "world labels and panel have independent selectors" );
    for ( const auto* value : { "slot:0", "slot:5", "-1", "65536", "ped:", "vehicle:12", "12 extra" } )
    {
        check( c.execute( std::string( "debug.agent " ) + value ).starts_with( "ERROR:" ) &&
                   c.agentDrawing.enabled && c.agentDrawing.slot && c.agentDrawing.id == 4,
               "invalid agent selector preserves previous state" );
    }
    check( c.execute( "debug.agent P:0" ) == "debug.agent ped:0" && !c.agentDrawing.slot &&
               c.agentDrawing.id == 0,
           "typed zero ped ID is valid" );
    check( c.execute( "debug.agent" ) == "debug.agent off" && !c.agentDrawing.enabled,
           "agent world toggle off preserves selector" );
    check( c.execute( "debug.agent on" ) == "debug.agent ped:0", "agent world on restores selector" );
    c.execute( "debug.agent off" );
    c.execute( "stat agent off" );
    check( c.execute( "debug.visibility" ) == "debug.visibility slot:1" && c.visibility.enabled,
           "visibility starts at squad slot one" );
    check( c.execute( "debug.visibility 12" ) == "debug.visibility ped:12" && !c.visibility.slot &&
               c.visibility.id == 12,
           "visibility accepts entity ID independently" );
    for ( const auto* value : { "slot:0", "slot:5", "-1", "65536", "vehicle:12", "12 extra" } )
    {
        check( c.execute( std::string( "debug.visibility " ) + value ).starts_with( "ERROR:" ) &&
                   c.visibility.enabled && c.visibility.id == 12 && !c.visibility.slot,
               "invalid visibility selector is atomic" );
    }
    check( c.execute( "debug.visibility" ) == "debug.visibility off" && !c.visibility.enabled,
           "visibility toggles off" );
    check( c.execute( "debug.visibility on" ) == "debug.visibility ped:12",
           "visibility remembers entity selection" );
    c.execute( "debug.visibility off" );
    c.clearInput( );
    c.append( "debug.visibility sl" );
    c.complete( );
    check( c.input( ) == "debug.visibility slot:", "visibility selector completion" );
    c.clearInput( );
    c.clearInput( );
    c.append( "stat agent sl" );
    c.complete( );
    check( c.input( ) == "stat agent slot:", "agent slot completion" );
    c.clearInput( );
    c.clearInput( );
    c.append( "debug.pathfinding v" );
    c.complete( );
    check( c.input( ) == "debug.pathfinding vehicle:", "pathfinding type suggestion" );
    c.clearInput( );
    auto& t = fs_utl::Telemetry::instance( );
    fs_utl::WorldSnapshot world;
    world.available = true;
    world.name = "Fixture";
    world.mapId = 3;
    t.world( world );
    check( t.world( ).available && t.world( ).name == "Fixture", "world snapshot owns its metadata" );
    t.clearWorld( );
    check( !t.world( ).available, "mission leave clears world data" );
    fs_utl::DebugWorldText( 130, 10, "P:12" );
    fs_utl::DebugWorldLineTo( 0, 0, 640, 400, fs_utl::DebugNamedColor( "cyan" ) );
    const auto drawing = fs_utl::TakeDebugWorldDrawing( );
    check( drawing.labels.size( ) == 1 && drawing.lines.size( ) == 1 &&
               fs_utl::TakeDebugWorldDrawing( ).labels.empty( ),
           "world drawings last a single frame" );
}

// Verify time scaling and accumulation across frames.
void simulationTime( )
{
    auto& clock = fs_utl::SimulationTime::instance( );
    auto& c = fs_utl::DebugConsole::instance( );
    check( c.execute( "slomo" ) == "slomo = 1" && clock.advance( 33 ) == 33,
           "normal dt is unchanged by default" );
    check( c.execute( "SLOMO 0.5" ) == "slomo = 0.5", "float multiplier changes immediately" );
    uint64_t total = 0;
    for ( int i = 0; i < 1000; ++i )
    {
        total += clock.advance( 33 );
    }
    check( total == 16500,
           "fractional milliseconds survive odd frame times without per-frame truncation drift" );
    c.execute( "slomo 0.1" );
    total = 0;
    for ( int i = 0; i < 10000; ++i )
    {
        total += clock.advance( 1 );
    }
    check( total >= 999 && total <= 1000, "small dt accumulates rather than freezing due to truncation" );
    c.execute( "slomo 0.5" );
    clock.advance( 1 ); // Pending half-millisecond.
    check( c.execute( "slomo 0" ) == "slomo = 0" && clock.advance( 9999 ) == 0,
           "zero freezes dt and clears old fraction" );
    c.execute( "set slomo 2.5" );
    check( clock.advance( 40 ) == 100 && clock.advance( 0 ) == 0,
           "speed-up scales the same real elapsed value once" );
    c.execute( "slomo 5e-1" );
    check( c.execute( "get slomo" ) == "slomo = 0.5", "scientific float syntax and normalized readback" );
    for ( const char* value :
          { "-1", "10.1", "nan", "inf", "-inf", "1e999", "1e-999", "0,5", "0.5junk", "0.5 extra", "" } )
    {
        const auto command = std::string( value ).empty( ) ? "set slomo" : std::string( "slomo " ) + value;
        check( c.execute( command ).starts_with( "ERROR:" ) && clock.multiplier( ) == 0.5,
               "invalid float or argument count leaves multiplier unchanged" );
    }
    c.clearInput( );
    c.append( "slo" );
    c.complete( );
    check( c.input( ) == "slomo", "slomo participates in console suggestions" );
    c.clearInput( );
    c.execute( "slomo 10" );
    check( clock.advance( std::numeric_limits<uint32_t>::max( ) ) == std::numeric_limits<uint32_t>::max( ),
           "huge elapsed saturates without undefined integer conversion" );
    c.execute( "slomo 0.5" );
    clock.advance( 1 );
    clock.resetFraction( );
    check( clock.advance( 1 ) == 0, "mission boundary can discard old fraction" );
    c.execute( "slomo 1" );
    for ( uint32_t elapsed : { 0u, 1u, 17u, 33u, 1000u } )
    {
        check( clock.advance( elapsed ) == elapsed, "normal speed restores original dt exactly" );
    }
}

// Check the configurable debug display style.
void styleSettings( )
{
    auto& c = fs_utl::DebugConsole::instance( );
    auto& style = fs_utl::DebugStyle::instance( );
    check( c.execute( "get debug.text_color" ) == "debug.text_color = white" &&
               c.execute( "debug.outline_color" ) == "debug.outline_color = black" &&
               c.execute( "debug.panel_opacity" ) == "debug.panel_opacity = 86",
           "default overlay appearance is readable" );
    for ( const auto& color : fs_utl::debugColors )
    {
        check( !c.execute( std::string( "debug.outline_color " ) + color.name ).starts_with( "ERROR:" ),
               "all named outline colors accepted" );
        if ( color.alpha )
        {
            check( !c.execute( std::string( "debug.text_color " ) + color.name ).starts_with( "ERROR:" ),
                   "all named text colors accepted" );
        }
    }
    check( c.execute( "set DEBUG.TEXT_COLOR CyAn" ) == "debug.text_color = cyan" && style.text.red == 0 &&
               style.text.green == 255 && style.text.blue == 255,
           "named colors ignore case and normalize readback" );
    for ( const char* value : { "none", "#ffffff", "123", "unknown" } )
    {
        check( c.execute( std::string( "debug.text_color " ) + value ).starts_with( "ERROR:" ) &&
                   std::string( style.text.name ) == "cyan",
               "invalid text color preserves previous value" );
    }
    check( c.execute( "debug.outline_color none" ) == "debug.outline_color = none" &&
               style.outline.alpha == 0,
           "outline can be disabled" );
    check( c.execute( "debug.outline_color invalid" ).starts_with( "ERROR:" ) && style.outline.alpha == 0,
           "invalid outline leaves previous value" );
    for ( int value : { 0, 50, 100 } )
    {
        check( !c.execute( "debug.panel_opacity " + std::to_string( value ) ).starts_with( "ERROR:" ) &&
                   style.panelOpacity == value,
               "opacity accepts endpoints and midpoint" );
    }
    for ( const char* value : { "-1", "101", "50%", "0.5", "" } )
    {
        check( c.execute( std::string( "set debug.panel_opacity " ) + value ).starts_with( "ERROR:" ) &&
                   style.panelOpacity == 100,
               "invalid opacity is atomic" );
    }
    c.clearInput( );
    c.append( "debug.text_color cy" );
    c.complete( );
    check( c.input( ) == "debug.text_color cyan", "shorthand color completes by name" );
    c.clearInput( );
    c.append( "set debug.outline_color no" );
    c.complete( );
    check( c.input( ) == "set debug.outline_color none", "explicit set completes outline none" );
    c.clearInput( );
    c.append( "set debug.text_color no" );
    c.complete( );
    check( c.suggestions( ).empty( ) && c.input( ) == "set debug.text_color no",
           "text color does not suggest invisible none" );
    c.clearInput( );
    c.execute( "debug.text_color white" );
    c.execute( "debug.outline_color black" );
    c.execute( "debug.panel_opacity 86" );
}

// Verify console scripts and persisted command history.
void scriptsAndHistory( )
{
    const auto directory = std::filesystem::path( FS_TEST_ARTIFACTS ) / "persistent-console";
    const auto scripts = directory / "game";
    std::filesystem::create_directories( scripts / "sub" );
    auto write = []( const std::filesystem::path& path, const std::string& text )
    {
        std::ofstream file( path, std::ios::binary | std::ios::trunc );
        file << text;
        file.close( );
        check( !file.fail( ), "write console fixture" );
    };
    auto read = []( const std::filesystem::path& path )
    {
        std::ifstream file( path, std::ios::binary );
        return std::string( (std::istreambuf_iterator<char>( file )), { } );
    };
    auto& c = fs_utl::DebugConsole::instance( );
    const auto history = directory / "history.txt";
    write( history, "\xef\xbb\xbfstat unit\r\nget debug.refresh_ms\r\n" );
    c.unit = c.game = c.audio = false;
    c.setStorageDirectory( directory );
    c.setScriptDirectory( scripts );
    check( !c.unit, "history loads without executing toggles" );
    c.history( -1 );
    check( c.input( ) == "get debug.refresh_ms", "history loads UTF-8 BOM and CRLF" );
    c.clearInput( );
    c.append( "debug.refresh_ms 300" );
    c.submit( );
    check( read( history ) == "stat unit\nget debug.refresh_ms\ndebug.refresh_ms 300\n",
           "history saved immediately, normalized to LF" );
    c.setStorageDirectory( directory );
    c.history( -1 );
    check( c.input( ) == "debug.refresh_ms 300", "history restored across storage reinitialization" );
    c.clearInput( );
    c.append( "debug.refresh_ms 300" );
    c.submit( );
    check( occurrences( read( history ), "debug.refresh_ms 300" ) == 1,
           "consecutive history duplicates omitted" );

    int value = 0;
    std::vector<int> applied;
    c.registerVariable(
        "test.script_value", "0..9",
        [&]
        {
            return std::to_string( value );
        },
        [&]( const std::string& input )
        {
            value = fs_utl::DebugInteger( input, 0, 9 );
            applied.push_back( value );
        } );
    write(
        scripts / "main.txt",
        "\xef\xbb\xbf# UTF-8 script\r\n\r\n test.script_value 1\r\n@sub/child\r\nset test.script_value 3\r\nstat unit\r\n" );
    write( scripts / "sub/child.txt",
           "// relative include\ntest.script_value 2\ntest.echo \"quoted value\"\n" );
    std::filesystem::create_directories( directory / "scripts" );
    write( directory / "scripts/main.txt", "test.script_value 9\n" );
    const auto workingDirectory = std::filesystem::current_path( );
    std::filesystem::current_path( directory );
    const auto result = c.execute( "@main" );
    std::filesystem::current_path( workingDirectory );
    check( !result.starts_with( "ERROR:" ) && value == 3 && c.unit &&
               applied == std::vector<int>( { 1, 2, 3 } ),
           "game directory overrides history scripts and cwd; nested relative paths, BOM and CRLF" );
    c.clearInput( );
    c.append( "@mai" );
    c.complete( );
    check( c.input( ) == "@main.txt", "script suggestions use game directory" );
    c.clearInput( );
    check( c.execute( "test.script_value" ) == "test.script_value = 3", "setting shorthand getter" );
    const auto spaced = scripts / "with spaces.txt";
    write( spaced, "test.script_value 4\n" );
    check( !c.execute( "@\"" + Log::pathText( spaced ) + "\"" ).starts_with( "ERROR:" ) && value == 4,
           "quoted absolute script filename" );
    const auto unicode =
        scripts / std::filesystem::path( std::u8string( u8"za\u017c\u00f3\u0142\u0107.txt" ) );
    write( unicode, "test.script_value 5\n" );
    check( !c.execute( "@" + Log::pathText( unicode ) ).starts_with( "ERROR:" ) && value == 5,
           "UTF-8 filename from console API" );
    write( scripts / "bad.txt", "test.script_value 6\n# comment\nunknown.command\ntest.script_value 7\n" );
    const auto failure = c.execute( "@bad.txt" );
    check( failure.starts_with( "ERROR:" ) && failure.find( "bad.txt:3:" ) != std::string::npos && value == 6,
           "script error reports file and physical line, stops subsequent commands" );
    write( scripts / "loop.txt", "@loop\n" );
    check( c.execute( "@loop" ).find( "Recursive script" ) != std::string::npos, "self-recursion rejected" );
    write( scripts / "cycle1.txt", "@cycle2\n" );
    write( scripts / "cycle2.txt", "@cycle1\n" );
    check( c.execute( "@cycle1" ).find( "Recursive script" ) != std::string::npos,
           "indirect recursion rejected" );
    for ( int i = 0; i < 9; ++i )
    {
        write( scripts / ("depth" + std::to_string( i ) + ".txt"),
               "@depth" + std::to_string( i + 1 ) + "\n" );
    }
    check( c.execute( "@depth0" ).find( "nesting limit" ) != std::string::npos, "nested execution bounded" );
    check( c.execute( "@missing-script" ).starts_with( "ERROR:" ), "missing script error" );
    check( c.execute( "@" ).starts_with( "ERROR:" ), "empty script name rejected" );
    check( c.execute( "@main extra" ).starts_with( "ERROR:" ), "script takes exactly one filename" );
    check( !c.execute( "@with\" spaces.txt\"" ).starts_with( "ERROR:" ),
           "script stack restored after failures" );
    write( scripts / "long.txt", std::string( 4097, 'x' ) + "\n" );
    check( c.execute( "@long" ).find( "long.txt:1:" ) != std::string::npos,
           "oversized command has source location" );
    write( scripts / "huge.txt", std::string( 1024 * 1024 + 1, 'x' ) );
    check( c.execute( "@huge" ).find( "exceeds 1 MiB" ) != std::string::npos, "file read bounded" );
    check( read( history ).find( "test.script_value" ) == std::string::npos,
           "script lines do not flood manual history" );
    c.clearInput( );
    c.append( "@main" );
    c.submit( );
    c.setStorageDirectory( directory );
    c.history( -1 );
    check( c.input( ) == "@main", "script invocation persists in manual history" );
    c.unit = false;
    c.setStorageDirectory( directory );
    check( !c.unit, "persisted script not replayed at startup" );
#ifdef _WIN32
    const auto before = read( history );
    {
        std::ifstream locked( history, std::ios::binary ); // CRT allows reads but denies replacement.
        c.append( "help stat" );
        c.submit( );
        check( read( history ) == before, "failed atomic replacement preserves previous history" );
    }
#endif
    std::string many;
    for ( int i = 0; i < 70; ++i )
    {
        many += "entry" + std::to_string( i ) + "\n";
    }
    write( history, many );
    c.setStorageDirectory( directory );
    for ( int i = 0; i < 80; ++i )
    {
        c.history( -1 );
    }
    check( c.input( ) == "entry6", "only last 64 history entries restored" );
    c.clearInput( );
    c.append( "help stat" );
    c.submit( );
    const auto bounded = read( history );
    check( std::count( bounded.begin( ), bounded.end( ), '\n' ) == 64, "saved history remains bounded" );
    c.clearInput( );
    c.append( "debug.ref" );
    c.complete( );
    check( c.input( ) == "debug.refresh_ms", "shorthand settings participate in completion" );
    c.clearInput( );
    c.unregisterVariable( "test.script_value" );
    c.unit = c.game = false;
    fs_utl::Telemetry::instance( ).setRefreshMs( 250 );
}

// Check accumulation and presentation of frame measurements.
void telemetry( )
{
    auto& t = fs_utl::Telemetry::instance( );
    t.setRefreshMs( 100 );
    t.start( );
    {
        fs_utl::DebugScope outer( fs_utl::Metric::Pathfinding );
        {
            fs_utl::DebugScope inner( fs_utl::Metric::Pathfinding );
        }
    }
    check( t.pathRequests == 1, "nested pathfinding counted once" );
    t.add( fs_utl::Metric::Logic, 2 );
    t.mission( 5, 2, 1 );
    t.endFrame( );
    t.add( fs_utl::Metric::Logic, 4 );
    t.mission( 6, 3, 2 );
    std::this_thread::sleep_for( std::chrono::milliseconds( 110 ) );
    t.endFrame( );
    auto s = t.snapshot( );
    check( s.pathTotal == 1, "mission query total includes nested search only once" );
    const size_t i = static_cast<size_t>( fs_utl::Metric::Logic );
    check( s.frames == 2 && s.average[i] == 3 && s.maximum[i] == 4,
           "aggregate average and maximum per presented frame" );
    check( s.pathAverage == 0.5 && s.pathMaximum == 1 && s.peds == 6,
           "path counts and last mission population" );
    check( s.frameMaximum >= 100, "monotonic frame includes wait" );
    t.endFrame( );
    check( !t.snapshot( ).mission && t.snapshot( ).peds == 0, "mission population clears outside gameplay" );
    std::this_thread::sleep_for( std::chrono::milliseconds( 110 ) );
    t.endFrame( );
    check( t.snapshot( ).average[i] == 0, "inactive scopes reset without stale timings" );
    t.setRefreshMs( 250 );
    fs_utl::DebugText( 2, 3, "one frame" );
    check( fs_utl::TakeDebugText( ).size( ) == 1 && fs_utl::TakeDebugText( ).empty( ),
           "one-frame debug labels" );
}

// Check the counters collected for audio operations.
void audioTelemetry( )
{
    auto& audio = fs_utl::AudioTelemetry::instance( );
    audio.setAvailable( false );
    audio.take( );
    audio.record( 1000000, 500000 );
    check( audio.take( ).callbacks == 0, "inactive audio ignores samples" );
    audio.setAvailable( true );
    auto& t = fs_utl::Telemetry::instance( );
    t.setRefreshMs( 100 );
    t.start( );
    audio.record( 4000000, 1000000 );
    t.endFrame( );
    audio.record( 2000000, 500000 );
    audio.record( 2000000, 500000 );
    t.mission( 1, 0, 0 ); // Mission transitions must not clear independent audio timings.
    std::this_thread::sleep_for( std::chrono::milliseconds( 110 ) );
    t.endFrame( );
    const auto s = t.snapshot( );
    check( s.audioAvailable && s.audioCallbacks == 3 && s.audioAverage[0] == 4 && s.audioAverage[1] == 1 &&
               s.audioAverage[2] == 3 && s.audioMaximum[0] == 4,
           "audio callbacks aggregate into elapsed ms per presented frame, independently of missions" );
    audio.setAvailable( false );
    t.endFrame( );
    check( !t.snapshot( ).audioAvailable && t.snapshot( ).audioAverage[0] == 0,
           "closed backend clears stale audio readings" );
    audio.setAvailable( true );
    audio.take( );
    for ( int i = 0; i < 300; ++i )
    {
        audio.record( 1000000, 2000000 );
    }
    const auto full = audio.take( );
    check( full.callbacks == 255 && full.dropped == 45 && full.milliseconds[2] == 0,
           "bounded queue counts overflow and clamps invalid residual" );
    check( audio.take( ).callbacks == 0, "audio samples consumed exactly once" );
    std::atomic<bool> done = false;
    std::thread producer(
        [&]
        {
            for ( int i = 0; i < 20000; ++i )
            {
                audio.record( 1000, 250 );
            }
            done.store( true );
        } );
    uint64_t delivered = 0;
    uint64_t dropped = 0;
    double total = 0;
    double music = 0;
    double mixer = 0;
    auto drain = [&]
    {
        const auto part = audio.take( );
        delivered += part.callbacks;
        dropped += part.dropped;
        total += part.milliseconds[0];
        music += part.milliseconds[1];
        mixer += part.milliseconds[2];
    };
    while ( !done.load( ) )
    {
        drain( );
        std::this_thread::yield( );
    }
    producer.join( );
    drain( );
    check( delivered + dropped == 20000 && std::abs( total - music - mixer ) < 0.00001,
           "concurrent SPSC samples retain counts and consistent components" );
    audio.setAvailable( false );
    t.setRefreshMs( 250 );
    t.start( );
}

// Verify automatic execution of the startup command file.
void startupScript( )
{
    auto& c = fs_utl::DebugConsole::instance( );
    // A fresh fixture per run keeps the no-file check independent of old artifacts.
    const auto directory =
        std::filesystem::path( FS_TEST_ARTIFACTS ) /
        ("startup-console-" + std::to_string( fs_utl::DebugClock::now( ).time_since_epoch( ).count( ) ));
    std::filesystem::create_directories( directory / "game" );
    c.setScriptDirectory( directory / "game" );
    c.setStorageDirectory( directory );
    c.unit = c.game = c.audio = false;
    check( c.executeStartupScript( ).empty( ), "missing optional startup script is silent" );
    check( c.execute( "@start" ).starts_with( "ERROR:" ), "manual missing @start still reports an error" );
    auto write = []( const std::filesystem::path& path, const std::string& text )
    {
        std::ofstream file( path, std::ios::binary );
        file << text;
        file.close( );
        check( !file.fail( ), "write startup fixture" );
    };
    int calls = 0;
    c.registerCommand( "test.startup", "startup registration check",
                       [&]( const auto& )
                       {
                           ++calls;
                           return "ready";
                       } );
    write(
        directory / "game/start.txt",
        "debug.refresh_ms 400\ntest.startup\nstat unit\ndebug.text_color yellow\ndebug.outline_color navy\ndebug.panel_opacity 50\nslomo 0.25\nstat world\ndebug.id on\ndebug.pathfinding vehicle:12\n" );
    check( !c.executeStartupScript( ).starts_with( "ERROR:" ) && calls == 1 && c.unit &&
               fs_utl::Telemetry::instance( ).refreshMs( ) == 400,
           "startup executes registered settings and commands" );
    check( std::string( fs_utl::DebugStyle::instance( ).text.name ) == "yellow" &&
               std::string( fs_utl::DebugStyle::instance( ).outline.name ) == "navy" &&
               fs_utl::DebugStyle::instance( ).panelOpacity == 50,
           "startup script applies appearance before rendering" );
    c.execute( "debug.text_color white" );
    c.execute( "debug.outline_color black" );
    c.execute( "debug.panel_opacity 86" );
    check( fs_utl::SimulationTime::instance( ).multiplier( ) == 0.25,
           "startup script applies slomo before a mission" );
    c.execute( "slomo 1" );
    check( c.world && c.ids && c.pathfinding.matches( true, 12 ) && !c.pathfinding.matches( false, 12 ),
           "world and typed path diagnostics apply from startup scripts" );
    c.execute( "stat world" );
    c.execute( "debug.id off" );
    c.execute( "debug.pathfinding off" );
    c.history( -1 );
    check( c.input( ).empty( ) && !std::filesystem::exists( directory / "history.txt" ),
           "automatic startup never enters manual history" );
    write( directory / "game/start", "debug.refresh_ms 450\n" );
    check( !c.executeStartupScript( ).starts_with( "ERROR:" ) && calls == 1 &&
               fs_utl::Telemetry::instance( ).refreshMs( ) == 450,
           "extensionless start takes precedence over start.txt" );
    write( directory / "game/start", "debug.refresh_ms 500\nunknown.command\ndebug.refresh_ms 600\n" );
    const auto result = c.executeStartupScript( );
    check( result.starts_with( "ERROR:" ) && result.find( "start:2:" ) != std::string::npos &&
               fs_utl::Telemetry::instance( ).refreshMs( ) == 500,
           "startup failure keeps source location and stops subsequent commands" );
    c.registerCommand( "test.startup", "fixture complete",
                       []( const auto& )
                       {
                           return "ready";
                       } );
    c.unit = c.game = c.audio = false;
    c.clearInput( );
    fs_utl::Telemetry::instance( ).setRefreshMs( 250 );
}

// Check command completion and suggestion navigation.
void suggestions( )
{
    auto& c = fs_utl::DebugConsole::instance( );
    c.setStorageDirectory(
        std::filesystem::path( FS_TEST_ARTIFACTS ) /
        ("suggestions-" + std::to_string( fs_utl::DebugClock::now( ).time_since_epoch( ).count( ) )) );
    int calls = 0;
    c.registerCommand( "test.suggestion", "test.suggestion: example usage",
                       [&]( const auto& )
                       {
                           ++calls;
                           return "accepted";
                       } );
    c.append( "test.sug" );
    c.navigateSuggestions( -1 );
    check( c.suggestions( ).size( ) == 1 && c.input( ) == "test.sug" &&
               c.suggestions( )[0].help == "test.suggestion: example usage",
           "Up opens matching commands with usage without editing draft" );
    c.submit( );
    check( c.suggestions( ).empty( ) && c.input( ) == "test.suggestion" && calls == 0,
           "Enter selects and fills without execution" );
    c.submit( );
    check( calls == 1, "next Enter executes selected command" );
    c.navigateSuggestions( -1 );
    check( c.suggestions( )[0].text == "test.suggestion", "empty input suggests recent history first" );
    c.cancelSuggestions( );
    c.append( "stat " );
    c.navigateSuggestions( -1 );
    check( c.suggestions( ).size( ) == 8 && c.suggestions( )[0].text == "stat unit" &&
               c.suggestions( )[3].text == "stat world" && c.suggestions( )[5].text == "stat lights" &&
               c.suggestions( )[6].text == "stat shadows" && c.suggestions( )[7].text == "stat weather",
           "stat argument suggestions" );
    c.navigateSuggestions( 1 );
    check( c.selectedSuggestion( ) == 1, "Down moves selection" );
    c.cancelSuggestions( );
    check( c.input( ) == "stat " && c.suggestions( ).empty( ), "cancel keeps draft unchanged" );
    c.navigateSuggestions( -1 );
    c.navigateSuggestions( 1 );
    c.navigateSuggestions( -1 );
    check( c.selectedSuggestion( ) == 0, "Up moves selection in list" );
    c.acceptSuggestion( );
    check( c.input( ) == "stat unit", "selection replaces whole input" );
    c.clearInput( );
    c.append( "set debug.ref" );
    c.navigateSuggestions( -1 );
    c.acceptSuggestion( );
    check( c.input( ) == "set debug.refresh_ms", "setting completion preserves command prefix" );
    c.clearInput( );
    c.append( "debug.output o" );
    c.navigateSuggestions( -1 );
    check( c.suggestions( ).size( ) == 2 && c.suggestions( )[0].text == "debug.output on" &&
               c.suggestions( )[1].text == "debug.output off",
           "log panel arguments participate in suggestions" );
    c.clearInput( );
    c.append( "stat " );
    c.complete( );
    check( c.suggestions( ).size( ) == 8, "ambiguous Tab opens list instead of printing matches" );
    c.backspace( );
    check( c.suggestions( ).empty( ) && c.input( ) == "stat", "editing closes old suggestions" );
    c.clearInput( );
    c.append( "not-a-command-prefix" );
    c.navigateSuggestions( -1 );
    check( c.suggestions( ).empty( ), "no matches leaves list closed" );
    for ( int i = 0; i < 15; ++i )
    {
        c.registerCommand( "test.list" + std::to_string( i ), "list test",
                           []( const auto& )
                           {
                               return "ok";
                           } );
    }
    c.clearInput( );
    c.append( "test.list" );
    c.navigateSuggestions( -1 );
    for ( int i = 0; i < 30; ++i )
    {
        c.navigateSuggestions( 1 );
    }
    check( c.suggestions( ).size( ) == 15 && c.selectedSuggestion( ) == 14,
           "list supports scrolling and clamps last entry" );
    c.clearInput( );
    c.registerCommand( "test.suggestion", "fixture complete",
                       []( const auto& )
                       {
                           return "accepted";
                       } );
}

// Exercise the debug overlay with synthetic input.
void overlay( int w, int h, bool integer )
{
    auto* window = SDL_CreateWindow( "debug-test", 0, 0, w, h, SDL_WINDOW_HIDDEN );
    check( window != nullptr, "overlay window" );
    auto* renderer = SDL_CreateRenderer( window, -1, SDL_RENDERER_SOFTWARE );
    check( renderer != nullptr, "overlay software renderer" );
    SDL_RenderSetLogicalSize( renderer, 640, 400 );
    SDL_RenderSetIntegerScale( renderer, integer ? SDL_TRUE : SDL_FALSE );
    float sx;
    float sy;
    SDL_RenderGetScale( renderer, &sx, &sy );
    SDL_RenderSetScale( renderer, 1, 1 );
    SDL_Rect before{ };
    SDL_RenderGetViewport( renderer, &before );
    SDL_RenderSetScale( renderer, sx, sy );
    SDL_SetRenderDrawColor( renderer, 80, 80, 80, 255 );
    SDL_RenderClear( renderer );
    SDL_Rect testClip{ 20, 30, 40, 50 };
    SDL_RenderSetClipRect( renderer, &testClip );
    SDL_RenderSetScale( renderer, 1, 1 );
    SDL_Rect clipBefore{ };
    SDL_RenderGetClipRect( renderer, &clipBefore );
    SDL_RenderSetScale( renderer, sx, sy );
    SDL_Texture* font = nullptr;
    fs_utl::DebugText( 0, 0, "H" );
    fs_utl::DebugText( 79, 39, "H" );
    fs_eng::RenderDebugOverlay( renderer, font );
    float afterX;
    float afterY;
    SDL_RenderGetScale( renderer, &afterX, &afterY );
    SDL_RenderSetScale( renderer, 1, 1 );
    SDL_Rect after{ };
    SDL_RenderGetViewport( renderer, &after );
    check( sx == afterX && sy == afterY && before.x == after.x && before.y == after.y &&
               before.w == after.w && before.h == after.h,
           "overlay preserves exact viewport and fractional scale" );
    SDL_Rect clipAfter{ };
    SDL_RenderGetClipRect( renderer, &clipAfter );
    check( SDL_RenderIsClipEnabled( renderer ) && clipBefore.x == clipAfter.x &&
               clipBefore.y == clipAfter.y && clipBefore.w == clipAfter.w && clipBefore.h == clipAfter.h,
           "overlay restores caller clipping" );
    SDL_RenderSetClipRect( renderer, nullptr );
    SDL_RenderSetViewport( renderer, nullptr ); // Read the whole output, including letterbox bars.
    auto* pixels = SDL_CreateRGBSurfaceWithFormat( 0, w, h, 32, SDL_PIXELFORMAT_RGBA32 );
    check( SDL_RenderReadPixels( renderer, nullptr, pixels->format->format, pixels->pixels, pixels->pitch ) ==
               0,
           "read overlay pixels" );
    const int y = before.y + static_cast<int>( 2.5f * sy );
    Uint8 r;
    Uint8 g;
    Uint8 b;
    Uint8 a;
    auto* row = reinterpret_cast<Uint32*>( static_cast<Uint8*>( pixels->pixels ) + y * pixels->pitch );
    // Left stem of H occupies logical x=1, y=1..7; use x=1 for exact sampling.
    const int stemX = before.x + static_cast<int>( 1.5f * sx );
    SDL_GetRGBA( row[stemX], pixels->format, &r, &g, &b, &a );
    SDL_SaveBMP( pixels, (std::filesystem::path( FS_TEST_ARTIFACTS ) /
                           (integer ? "debug-integer.bmp" : "debug-fractional.bmp"))
                             .string( )
                             .c_str( ) );
    if ( r != 255 || g != 255 || b != 255 )
    {
        std::fprintf( stderr, "sample size=%dx%d scale=%f viewport=%d,%d pixel=%u,%u,%u\n", w, h, sx,
                      before.x, before.y, r, g, b );
    }
    check( r == 255 && g == 255 && b == 255, "text respects letterbox at first grid cell" );
    SDL_FreeSurface( pixels );
    SDL_RenderSetLogicalSize( renderer, 0, 0 );
    SDL_RenderSetLogicalSize( renderer, 640, 400 );
    auto& c = fs_utl::DebugConsole::instance( );
    auto& t = fs_utl::Telemetry::instance( );
    const auto beforeFrame = t.renderFrame( );
    fs_eng::RenderDebugOverlay( renderer, font );
    check( t.renderFrame( ) == beforeFrame + 1, "render frame advances even when panels are hidden" );
    fs_utl::WorldSnapshot world;
    world.available = true;
    world.name = "Reference world";
    world.missionId = 1;
    world.mapId = 1;
    world.paletteId = 1;
    world.x = 128;
    world.y = 128;
    world.z = 8;
    world.width = 8192;
    world.height = 4096;
    world.alive = 10;
    world.total = 12;
    world.dead = 2;
    world.types = { 3, 4, 1, 1, 1, 0 };
    t.world( world );
    c.world = true;
    SDL_RenderSetLogicalSize( renderer, 0, 0 );
    SDL_RenderSetLogicalSize( renderer, 640, 400 );
    SDL_SetRenderDrawColor( renderer, 100, 90, 70, 255 );
    SDL_RenderClear( renderer );
    fs_eng::RenderDebugOverlay( renderer, font );
    SDL_RenderSetScale( renderer, 1, 1 );
    SDL_RenderSetViewport( renderer, nullptr );
    auto* worldPixels = SDL_CreateRGBSurfaceWithFormat( 0, w, h, 32, SDL_PIXELFORMAT_RGBA32 );
    check( SDL_RenderReadPixels( renderer, nullptr, worldPixels->format->format, worldPixels->pixels,
                                 worldPixels->pitch ) == 0,
           "read independent world panel" );
    auto* worldRow =
        reinterpret_cast<Uint32*>( static_cast<Uint8*>( worldPixels->pixels ) +
                                   (before.y + static_cast<int>( 168.5f * sy )) * worldPixels->pitch );
    SDL_GetRGBA( worldRow[before.x + static_cast<int>( 318.5f * sx )], worldPixels->format, &r, &g, &b, &a );
    check( r < 100, "world panel draws without Unit/Game/Audio" );
    SDL_SaveBMP( worldPixels, (std::filesystem::path( FS_TEST_ARTIFACTS ) /
                                (integer ? "stat-world-integer.bmp" : "stat-world-fractional.bmp"))
                                  .string( )
                                  .c_str( ) );
    SDL_FreeSurface( worldPixels );
    c.world = false;
    fs_utl::DebugWorldLineTo( 0, 250, 639, 250, fs_utl::DebugNamedColor( "cyan" ) );
    auto projectedOutline = []( const auto& points, const char* color )
    {
        for ( size_t i = 1; i < points.size( ); ++i )
        {
            auto screen = []( agent_debug::Point p )
            {
                return std::pair{ static_cast<int>( 380 + (p.x-p.y) / 2 ),
                                  static_cast<int>( 200 + (p.x+p.y) / 4 ) };
            };
            const auto a = screen( points[i - 1] );
            const auto b = screen( points[i] );
            fs_utl::DebugWorldLineTo( a.first, a.second, b.first, b.second,
                                      fs_utl::DebugNamedColor( color ) );
        }
    };
    projectedOutline( agent_debug::circle( { 0, 0 }, 120 ), "green" );
    projectedOutline( agent_debug::circle( { 0, 0 }, 180 ), "yellow" );
    projectedOutline( agent_debug::cone( { 0, 0 }, 64, 180, 30 ), "magenta" );
    fs_utl::DebugWorldText( 130, 240, "H" );
    SDL_RenderSetLogicalSize( renderer, 0, 0 );
    SDL_RenderSetLogicalSize( renderer, 640, 400 );
    SDL_SetRenderDrawColor( renderer, 100, 90, 70, 255 );
    SDL_RenderClear( renderer );
    fs_eng::RenderDebugOverlay( renderer, font );
    SDL_RenderSetScale( renderer, 1, 1 );
    SDL_RenderSetViewport( renderer, nullptr );
    auto* geometry = SDL_CreateRGBSurfaceWithFormat( 0, w, h, 32, SDL_PIXELFORMAT_RGBA32 );
    SDL_RenderReadPixels( renderer, nullptr, geometry->format->format, geometry->pixels, geometry->pitch );
    auto sampleWorld = [&]( float x, float y )
    {
        auto* line = reinterpret_cast<Uint32*>( static_cast<Uint8*>( geometry->pixels ) +
                                                (before.y + static_cast<int>( y * sy )) * geometry->pitch );
        SDL_GetRGBA( line[before.x + static_cast<int>( x * sx )], geometry->format, &r, &g, &b, &a );
    };
    sampleWorld( 100.5f, 250.5f );
    check( r == 100 && g == 90 && b == 70, "world geometry cannot draw over left gameplay HUD" );
    bool lineFound = false;
    for ( int dy = -1; dy <= 1; ++dy )
    {
        sampleWorld( 150.5f, 250.5f + static_cast<float>( dy ) / sy );
        lineFound |= r == 0 && g == 255 && b == 255;
    }
    check( lineFound, "path geometry draws in projected map area despite fractional raster rounding" );
    sampleWorld( 131.5f, 242.5f );
    check( r == 255 && g == 255 && b == 255, "ID labels use pixel anchors with outlined font" );
    SDL_SaveBMP( geometry, (std::filesystem::path( FS_TEST_ARTIFACTS ) /
                             (integer ? "world-geometry-integer.bmp" : "world-geometry-fractional.bmp"))
                               .string( )
                               .c_str( ) );
    SDL_FreeSurface( geometry );
    check( fs_utl::TakeDebugWorldDrawing( ).lines.empty( ), "render consumed transient world geometry" );
    auto& audio = fs_utl::AudioTelemetry::instance( );
    auto& telemetry = fs_utl::Telemetry::instance( );
    audio.setAvailable( true );
    telemetry.setRefreshMs( 100 );
    telemetry.start( );
    audio.record( 4000000, 1000000 );
    std::this_thread::sleep_for( std::chrono::milliseconds( 110 ) );
    telemetry.endFrame( );
    for ( bool visible : { true, false } )
    {
        c.audio = visible;
        SDL_RenderSetLogicalSize( renderer, 0, 0 );
        SDL_RenderSetLogicalSize( renderer, 640, 400 );
        SDL_SetRenderDrawColor( renderer, 100, 90, 70, 255 );
        SDL_RenderClear( renderer );
        fs_eng::RenderDebugOverlay( renderer, font );
        SDL_RenderSetScale( renderer, 1, 1 );
        SDL_RenderSetViewport( renderer, nullptr );
        auto* audioPixels = SDL_CreateRGBSurfaceWithFormat( 0, w, h, 32, SDL_PIXELFORMAT_RGBA32 );
        check( SDL_RenderReadPixels( renderer, nullptr, audioPixels->format->format, audioPixels->pixels,
                                     audioPixels->pitch ) == 0,
               "read independent audio panel" );
        const int sampleY = before.y + static_cast<int>( 89.5f * sy );
        auto* sampleRow = reinterpret_cast<Uint32*>( static_cast<Uint8*>( audioPixels->pixels ) +
                                                     sampleY * audioPixels->pitch );
        SDL_GetRGBA( sampleRow[before.x + static_cast<int>( 319.5f * sx )], audioPixels->format, &r, &g, &b,
                     &a );
        check( visible ? r < 100 : r == 100, "audio panel draws alone and disappears after toggle" );
        SDL_FreeSurface( audioPixels );
    }
    SDL_RenderSetLogicalSize( renderer, 0, 0 );
    SDL_RenderSetLogicalSize( renderer, 640, 400 );
    t.world( world );
    c.world = true;
    c.unit = c.game = c.audio = true;
    SDL_SetRenderDrawColor( renderer, 100, 90, 70, 255 );
    SDL_RenderClear( renderer );
    fs_eng::RenderDebugOverlay( renderer, font );
    SDL_RenderSetScale( renderer, 1, 1 );
    SDL_RenderSetViewport( renderer, nullptr );
    auto* panelPixels = SDL_CreateRGBSurfaceWithFormat( 0, w, h, 32, SDL_PIXELFORMAT_RGBA32 );
    SDL_RenderReadPixels( renderer, nullptr, panelPixels->format->format, panelPixels->pixels,
                          panelPixels->pitch );
    SDL_SaveBMP( panelPixels, (std::filesystem::path( FS_TEST_ARTIFACTS ) /
                                (integer ? "debug-panels-integer.bmp" : "debug-panels-fractional.bmp"))
                                  .string( )
                                  .c_str( ) );
    SDL_FreeSurface( panelPixels );
    c.unit = c.game = c.audio = false;
    c.world = false;
    t.clearWorld( );
    audio.setAvailable( false );
    telemetry.setRefreshMs( 250 );
    telemetry.start( );
    c.open = true;
    c.clearInput( );
    c.append( "test.list" );
    c.navigateSuggestions( -1 );
    for ( int i = 0; i < 14; ++i )
    {
        c.navigateSuggestions( 1 );
    }
    SDL_RenderSetLogicalSize( renderer, 0, 0 );
    SDL_RenderSetLogicalSize( renderer, 640, 400 );
    SDL_SetRenderDrawColor( renderer, 80, 90, 100, 255 );
    SDL_RenderClear( renderer );
    fs_eng::RenderDebugOverlay( renderer, font );
    SDL_RenderSetScale( renderer, 1, 1 );
    SDL_RenderSetViewport( renderer, nullptr );
    auto* consolePixels = SDL_CreateRGBSurfaceWithFormat( 0, w, h, 32, SDL_PIXELFORMAT_RGBA32 );
    SDL_RenderReadPixels( renderer, nullptr, consolePixels->format->format, consolePixels->pixels,
                          consolePixels->pitch );
    SDL_SaveBMP( consolePixels,
                 (std::filesystem::path( FS_TEST_ARTIFACTS ) /
                   (integer ? "console-suggestions-integer.bmp" : "console-suggestions-fractional.bmp"))
                     .string( )
                     .c_str( ) );
    SDL_FreeSurface( consolePixels );
    c.open = false;
    c.clearInput( );
    Log::write( "INFO", "Game", "debug-output-game-marker" );
    for ( bool visible : { true, false } )
    {
        c.output = visible;
        SDL_RenderSetLogicalSize( renderer, 0, 0 );
        SDL_RenderSetLogicalSize( renderer, 640, 400 );
        SDL_SetRenderDrawColor( renderer, 80, 90, 100, 255 );
        SDL_RenderClear( renderer );
        fs_eng::RenderDebugOverlay( renderer, font );
        SDL_RenderSetScale( renderer, 1, 1 );
        SDL_RenderSetViewport( renderer, nullptr );
        auto* outputPixels = SDL_CreateRGBSurfaceWithFormat( 0, w, h, 32, SDL_PIXELFORMAT_RGBA32 );
        check( outputPixels != nullptr &&
                   SDL_RenderReadPixels( renderer, nullptr, outputPixels->format->format,
                                         outputPixels->pixels, outputPixels->pitch ) == 0,
               "read standalone output panel" );
        const int outputX = before.x + static_cast<int>( 635.5f * sx );
        const int outputY = before.y + static_cast<int>( 398.5f * sy );
        auto* outputRow = reinterpret_cast<Uint32*>( static_cast<Uint8*>( outputPixels->pixels ) +
                                                     outputY * outputPixels->pitch );
        SDL_GetRGBA( outputRow[outputX], outputPixels->format, &r, &g, &b, &a );
        if ( visible )
        {
            SDL_SaveBMP( outputPixels,
                         (std::filesystem::path( FS_TEST_ARTIFACTS ) /
                           (integer ? "debug-output-integer.bmp" : "debug-output-fractional.bmp"))
                             .string( )
                             .c_str( ) );
        }
        if ( !(visible ? r < 80 : r == 80 && g == 90 && b == 100) )
        {
            std::fprintf( stderr, "output panel %dx%d visible=%d sample=%d,%d RGBA=%u,%u,%u,%u\n", w, h,
                          visible, outputX, outputY, r, g, b, a );
        }
        check( visible ? r < 80 : r == 80 && g == 90 && b == 100,
               "bottom log panel draws without console and disappears when disabled" );
        SDL_FreeSurface( outputPixels );
    }
    // Reuse the existing font: appearance changes must apply without recreating the atlas.
    for ( int opacity : { 0, 50, 100 } )
    {
        c.output = true;
        c.execute( "debug.text_color cyan" );
        c.execute( opacity == 0 ? "debug.outline_color none" : "debug.outline_color red" );
        c.execute( "debug.panel_opacity " + std::to_string( opacity ) );
        SDL_RenderSetLogicalSize( renderer, 0, 0 );
        SDL_RenderSetLogicalSize( renderer, 640, 400 );
        SDL_SetRenderDrawColor( renderer, 80, 90, 100, 255 );
        SDL_RenderClear( renderer );
        fs_utl::DebugText( 0, 0, "H" );
        fs_eng::RenderDebugOverlay( renderer, font );
        SDL_RenderSetScale( renderer, 1, 1 );
        SDL_RenderSetViewport( renderer, nullptr );
        auto* styled = SDL_CreateRGBSurfaceWithFormat( 0, w, h, 32, SDL_PIXELFORMAT_RGBA32 );
        check( SDL_RenderReadPixels( renderer, nullptr, styled->format->format, styled->pixels,
                                     styled->pitch ) == 0,
               "read styled overlay" );
        auto sample = [&]( float x, float y )
        {
            auto* pixelsRow =
                reinterpret_cast<Uint32*>( static_cast<Uint8*>( styled->pixels ) +
                                           (before.y + static_cast<int>( y * sy )) * styled->pitch );
            SDL_GetRGBA( pixelsRow[before.x + static_cast<int>( x * sx )], styled->format, &r, &g, &b, &a );
        };
        sample( 1.5f, 2.5f );
        check( r == 0 && g == 255 && b == 255, "live text tint stays opaque regardless of panel opacity" );
        sample( 0.5f, 2.5f );
        check( opacity == 0 ? r == 80 && g == 90 && b == 100 : r == 255 && g == 0 && b == 0,
               "outline tint and none use independent font mask" );
        sample( 635.5f, 398.5f );
        check( opacity == 0     ? r == 80 && g == 90 && b == 100
               : opacity == 100 ? r == 8 && g == 12 && b == 18
                                : r > 8 && r < 80 && g > 12 && g < 90,
               "panel opacity controls only background at zero midpoint and full opacity" );
        if ( opacity == 50 )
        {
            SDL_SaveBMP( styled, (std::filesystem::path( FS_TEST_ARTIFACTS ) /
                                   (integer ? "debug-style-integer.bmp" : "debug-style-fractional.bmp"))
                                     .string( )
                                     .c_str( ) );
        }
        SDL_FreeSurface( styled );
    }
    c.output = false;
    c.execute( "debug.text_color white" );
    c.execute( "debug.outline_color black" );
    c.execute( "debug.panel_opacity 86" );
    auto* target =
        SDL_CreateTexture( renderer, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, 320, 200 );
    check( target && SDL_SetRenderTarget( renderer, target ) == 0, "overlay test render target" );
    fs_utl::DebugText( 0, 0, "target test" );
    fs_eng::RenderDebugOverlay( renderer, font );
    check( SDL_GetRenderTarget( renderer ) == target, "overlay restores caller render target" );
    SDL_SetRenderTarget( renderer, nullptr );
    SDL_DestroyTexture( target );
    SDL_RenderSetLogicalSize( renderer, 0, 0 );
    SDL_RenderSetLogicalSize( renderer, 640, 400 );
    const auto baselineStart = fs_utl::DebugClock::now( );
    for ( int i = 0; i < 100; ++i )
    {
        SDL_RenderClear( renderer );
        fs_eng::RenderDebugOverlay( renderer, font );
        SDL_RenderPresent( renderer );
    }
    const auto overlayStart = fs_utl::DebugClock::now( );
    c.unit = c.game = c.audio = true;
    for ( int i = 0; i < 100; ++i )
    {
        SDL_RenderClear( renderer );
        fs_eng::RenderDebugOverlay( renderer, font );
        SDL_RenderPresent( renderer );
    }
    const auto overlayEnd = fs_utl::DebugClock::now( );
    c.unit = c.game = c.audio = false;
    std::printf( "Software dummy overlay %dx%d: baseline %.3f ms/frame; panels %.3f ms/frame\n", w, h,
                 std::chrono::duration<double, std::milli>( overlayStart - baselineStart ).count( ) / 100,
                 std::chrono::duration<double, std::milli>( overlayEnd - overlayStart ).count( ) / 100 );
    SDL_DestroyTexture( font );
    SDL_DestroyRenderer( renderer );
    SDL_DestroyWindow( window );
}

// Verify console clipboard input and selection.
void clipboardInput( )
{
    auto& c = fs_utl::DebugConsole::instance( );
    bool previous = false;
    const auto oldMods = SDL_GetModState( );
    SDL_SetModState( KMOD_NONE );
    auto clipboard = []
    {
        auto* raw = SDL_GetClipboardText( );
        std::string value = raw ? raw : "";
        SDL_free( raw );
        return value;
    };
    const auto savedClipboard = clipboard( );
    auto key = [&]( SDL_Keycode symbol, Uint16 mod = KMOD_LCTRL )
    {
        SDL_Event event{ };
        event.type = SDL_KEYDOWN;
        event.key.keysym.sym = symbol;
        event.key.keysym.mod = mod;
        return fs_eng::HandleDebugEvent( event, previous );
    };
    c.open = false;
    c.clearInput( );
    check( !key( SDLK_a ) && !key( SDLK_c ) && !key( SDLK_v ),
           "closed console leaves clipboard shortcuts to gameplay" );
    c.open = true;
    c.append( "stat unit" );
    check( SDL_SetClipboardText( "preserve" ) == 0, "prepare clipboard" );
    key( SDLK_c );
    check( clipboard( ) == "preserve", "copy without selection preserves clipboard" );
    key( SDLK_a, KMOD_LCTRL | KMOD_LALT );
    check( !c.inputSelected( ), "AltGr does not select console input" );
    key( SDLK_a );
    check( c.inputSelected( ) && c.input( ) == "stat unit", "Ctrl+A selects entire command" );
    key( SDLK_c, KMOD_RCTRL );
    check( clipboard( ) == "stat unit" && c.inputSelected( ),
           "right Ctrl+C copies selection without editing" );
    c.append( "help" );
    check( c.input( ) == "help" && !c.inputSelected( ), "typing replaces selected command" );
    key( SDLK_v );
    check( c.input( ) == "helpstat unit", "Ctrl+V appends without selection" );
    key( SDLK_a, KMOD_RCTRL );
    key( SDLK_v, KMOD_RCTRL );
    check( c.input( ) == "stat unit" && !c.inputSelected( ), "right Ctrl+A/V replaces selection" );
    key( SDLK_a );
    key( SDLK_BACKSPACE, KMOD_NONE );
    check( c.input( ).empty( ) && !c.inputSelected( ), "Backspace deletes selection" );
    c.append( "delete" );
    key( SDLK_a );
    key( SDLK_DELETE, KMOD_NONE );
    check( c.input( ).empty( ), "Delete deletes selection" );
    c.append( "keep" );
    key( SDLK_a );
    SDL_SetClipboardText( "" );
    key( SDLK_v );
    check( c.input( ) == "keep" && c.inputSelected( ), "empty clipboard preserves selection" );
    c.paste( std::string( 900, 'a' ) );
    check( c.input( ).size( ) == 512 && !c.inputSelected( ), "paste replaces selection within input limit" );
    c.paste( "overflow" );
    check( c.input( ).size( ) == 512, "append paste obeys total input limit" );
    c.clearInput( );
    SDL_SetClipboardText( "stat\r\nunit\t\x01" );
    key( SDLK_v );
    check( c.input( ) == "stat  unit " && !c.inputSelected( ),
           "multiline paste becomes one printable command line" );
    SDL_SetModState( KMOD_LCTRL );
    SDL_Event text{ };
    text.type = SDL_TEXTINPUT;
    text.text.text[0] = 'v';
    fs_eng::HandleDebugEvent( text, previous );
    check( c.input( ) == "stat  unit ", "Ctrl text events do not append shortcut letters" );
    SDL_SetModState( KMOD_NONE );
    int executed = 0;
    c.registerCommand( "clipboard.test", "clipboard test",
                       [&]( const auto& )
                       {
                           ++executed;
                           return "ok";
                       } );
    c.clearInput( );
    SDL_SetClipboardText( "clipboard.test" );
    key( SDLK_v );
    check( executed == 0 && c.input( ) == "clipboard.test", "paste never executes command" );
    key( SDLK_RETURN, KMOD_NONE );
    check( executed == 1 && c.input( ).empty( ), "Enter executes pasted command once" );
    c.unregisterCommand( "clipboard.test" );
    c.clearInput( );
    c.open = false;
    SDL_SetClipboardText( savedClipboard.c_str( ) );
    SDL_SetModState( oldMods );
}

// Verify keyboard input handling in the debug console.
void input( )
{
    auto& c = fs_utl::DebugConsole::instance( );
    c.open = false;
    bool previous = false;
    c.output = true;
    SDL_Event gameplay{ };
    gameplay.type = SDL_KEYDOWN;
    gameplay.key.keysym.sym = SDLK_a;
    check( !fs_eng::HandleDebugEvent( gameplay, previous ),
           "standalone log panel does not capture gameplay keyboard" );
    gameplay.type = SDL_MOUSEBUTTONDOWN;
    check( !fs_eng::HandleDebugEvent( gameplay, previous ),
           "standalone log panel does not capture gameplay mouse" );
    c.output = false;
    SDL_StartTextInput( );
    SDL_Event event{ };
    event.type = SDL_KEYDOWN;
    event.key.keysym.scancode = SDL_SCANCODE_GRAVE;
    check( fs_eng::HandleDebugEvent( event, previous ) && c.open && previous,
           "console opens and remembers text input" );
    event.key.keysym.scancode = SDL_SCANCODE_A;
    event.key.keysym.sym = SDLK_a;
    check( fs_eng::HandleDebugEvent( event, previous ), "console consumes gameplay keys" );
    event.type = SDL_MOUSEBUTTONDOWN;
    check( fs_eng::HandleDebugEvent( event, previous ), "console consumes clicks" );
    event.type = SDL_QUIT;
    check( !fs_eng::HandleDebugEvent( event, previous ), "quit passes through console" );
    c.clearInput( );
    c.append( "stat " );
    event.type = SDL_KEYDOWN;
    event.key.keysym.sym = SDLK_UP;
    fs_eng::HandleDebugEvent( event, previous );
    check( !c.suggestions( ).empty( ), "SDL Up opens list" );
    event.key.keysym.sym = SDLK_ESCAPE;
    fs_eng::HandleDebugEvent( event, previous );
    check( c.open && c.suggestions( ).empty( ) && c.input( ) == "stat ",
           "Esc cancels list and keeps console open" );
    event.key.keysym.sym = SDLK_UP;
    fs_eng::HandleDebugEvent( event, previous );
    const auto selected = c.suggestions( )[c.selectedSuggestion( )].text;
    const bool unit = c.unit;
    const bool game = c.game;
    event.key.keysym.sym = SDLK_RETURN;
    fs_eng::HandleDebugEvent( event, previous );
    check( c.input( ) == selected && c.unit == unit && c.game == game,
           "SDL Enter fills suggestion without executing toggle" );
    event.key.repeat = 1;
    fs_eng::HandleDebugEvent( event, previous );
    check( c.unit == unit && c.game == game, "held Enter does not execute after selecting" );
    event.key.repeat = 0;
    c.clearInput( );
    event.type = SDL_KEYDOWN;
    event.key.keysym.sym = SDLK_ESCAPE;
    check( fs_eng::HandleDebugEvent( event, previous ) && !c.open && SDL_IsTextInputActive( ),
           "close restores active text input" );
    SDL_StopTextInput( );
    event.key.keysym.scancode = SDL_SCANCODE_GRAVE;
    event.key.keysym.sym = SDLK_BACKQUOTE;
    fs_eng::HandleDebugEvent( event, previous );
    fs_eng::HandleDebugEvent( event, previous );
    check( !c.open && !SDL_IsTextInputActive( ), "close restores inactive text input" );
    event.type = SDL_TEXTINPUT;
    event.text.text[0] = '`';
    event.text.text[1] = '\0';
    check( fs_eng::HandleDebugEvent( event, previous ),
           "closing toggle text never reaches game text fields" );
}
}

// Compare the flat lighting output with reference samples.
void flatLighting( )
{
    using namespace fs_eng;
    auto& defaults = fs_utl::DebugConsole::instance( );
    check( defaults.lights.enabled && defaults.lights.shadows && defaults.lights.slot == 0 &&
               defaults.lights.perception && !defaults.lightStats && !defaults.shadowStats,
           "default squad lighting and shadows follow perception without opening statistics" );
    const std::vector<FlatLight> sources{ { 100, 100 } };
    auto level = [&]( double x, double y, int exponent = 1 )
    {
        return flatLightLevel( x, y, sources, 3, 32, 16, 0.2, 1.0, exponent );
    };
    check( level( 100, 100 ) == 1.0, "light center reaches peak" );
    check( std::abs( level( 196, 148 ) - 0.2 ) < 1e-8, "three world tiles reach ambient" );
    check( level( 1000, 1000 ) == 0.2, "outside radius stays dark" );
    std::vector<FlatLight> varied{ { 100, 100, { }, 1 }, { 400, 100, { }, 4 } };
    check( flatLightLevel( 164, 132, varied, 5, 32, 16, 0.2, 1, 1 ) == 0.2 &&
               flatLightLevel( 464, 132, varied, 5, 32, 16, 0.2, 1, 1 ) > 0.2,
           "sources retain different perception radii in the same frame" );
    FlatLightKernel variedKernel;
    std::vector<float> variedField;
    variedKernel.build( variedField, 640, 400, 0, varied, 5, 32, 16, 0.2, 1, 1 );
    check( variedField[132 * 640 + 164] == 0.2f && variedField[132 * 640 + 464] > 0.2f,
           "cached profiles honor per-source radii" );
    check( std::abs( level( 132, 116 ) - level( 68, 116 ) ) < 1e-8,
           "isometric world axes have equal falloff" );
    check( level( 132, 116, 2 ) < level( 132, 116, 1 ), "quadratic falloff is steeper" );
    check( flatLightLevel( 100, 100, { }, 3, 32, 16, 0.2, 1, 1 ) == 0.2,
           "missing agents leave ambient only" );
    check( flatLightLevel( 100, 100, { { 100, 100 }, { 100, 100 } }, 3, 32, 16, 0.2, 1, 1 ) == 1,
           "multiple lights use bounded maximum" );
    // Compare independent scalar reference with the bounded production field,
    // including fractional/offscreen centers, overlap, ambient-only and clipping.
    FlatLightKernel kernel;
    double maxFloatError = 0;
    size_t floatSamples = 0;
    size_t shadeBoundaries = 0;
    for ( const auto& lights :
          std::vector<std::vector<FlatLight>>{ { },
                                               { { -10000, -10000 } },
                                               { { 64, 40 } },
                                               { { 64, 40 }, { 80, 32 }, { 8, 0 }, { 128, 80 } },
                                               { { 65, 40 }, { 81, 32 }, { 9, 0 }, { 129, 80 } },
                                               { { 64.25, 40.75 }, { 80, 32 }, { 8, 0 }, { 128, 80 } } } )
    {
        for ( int radius : { 1, 3, 8, 30 } )
        {
            for ( int exponent = 1; exponent <= 4; ++exponent )
            {
                for ( const auto range :
                      { std::pair{ 0.0, 1.0 }, std::pair{ 0.2, 0.8 }, std::pair{ 0.5, 0.5 } } )
                {
                    std::vector<float> field;
                    kernel.build( field, 128, 80, 9, lights, radius, 8, 4, range.first, range.second,
                                  exponent );
                    for ( int y = 0; y < 80; ++y )
                    {
                        for ( int x = 9; x < 128; ++x )
                        {
                            const double reference = flatLightLevel( x, y, lights, radius, 8, 4, range.first,
                                                                     range.second, exponent );
                            const double actual = field[y * 128 + x];
                            maxFloatError = std::max( maxFloatError, std::abs( actual - reference ) );
                            ++floatSamples;
                            check( std::abs( actual - reference ) < 2e-6,
                                   "bounded field preserves scalar light level" );
                            for ( int dither : { 0, 2, 4, 8 } )
                            {
                                // Keep the old binary64 quantizer independent of production.
                                const double scaled = std::clamp( reference, 0.0, 1.0 ) * 32;
                                const double threshold =
                                    dither ? (lightBayer( x, y, dither ) + 0.5) / (dither*dither) : 0.5;
                                const int base = int( scaled );
                                const int expected = std::min( 32, base + (scaled - base > threshold) );
                                const int shade = lightShade( float( actual ), x, y, dither );
                                if ( shade != expected )
                                {
                                    ++shadeBoundaries;
                                    check(
                                        std::abs( shade - expected ) == 1 &&
                                            std::abs( scaled - base - threshold ) < 32 * 2e-6,
                                        "float may move one palette step only within rounding distance of its threshold" );
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    std::printf( "Float radial precision: %zu samples, max error %.9g, %zu threshold crossings\n",
                 floatSamples, maxFloatError, shadeBoundaries );
    // Reuse a warm profile while the source, viewport, and projection change.
    for ( int step = 0; step < 3; ++step )
    {
        std::vector<float> field;
        const double halfWidth = step == 2 ? 12 : 8;
        const double halfHeight = step == 2 ? 6 : 4;
        const std::vector<FlatLight> moving{ { 64.0f + step, 40.0f - step }, { 90, 48 } };
        kernel.build( field, 128, 80, 9 + step, moving, 8, halfWidth, halfHeight, 0.2, 1.0, 2 );
        for ( int y = 0; y < 80; ++y )
        {
            for ( int x = 9 + step; x < 128; ++x )
            {
                check( std::abs( field[y * 128 + x] - flatLightLevel( x, y, moving, 8, halfWidth, halfHeight,
                                                                      0.2, 1.0, 2 ) ) < 2e-6,
                       "warm kernel follows moving sources and invalidates projection" );
            }
        }
    }
    for ( int size : { 2, 4, 8 } )
    {
        std::vector<int> thresholds;
        int high = 0;
        for ( int y = 0; y < size; ++y )
        {
            for ( int x = 0; x < size; ++x )
            {
                thresholds.push_back( lightBayer( x, y, size ) );
                high += lightShade( 0.5 / 32, x, y, size );
            }
        }
        std::sort( thresholds.begin( ), thresholds.end( ) );
        for ( int i = 0; i < size * size; ++i )
        {
            check( thresholds[i] == i, "Bayer thresholds form a permutation" );
        }
        check( high == size * size / 2, "half-level dither has half coverage" );
    }
    Palette palette{ };
    palette[7] = { 100, 150, 200, 255 };
    check( nearestLightColor( palette, 100, 150, 200 ) == 7, "exact palette color retained" );
    auto& c = fs_utl::DebugConsole::instance( );
    // Per-ID presentation rules ignore COL01 gameplay categories.
    TileShadowRules rules;
    check( rules.kind( 156, true ) == TileShadowKind::Box && rules.kind( 5, true ) == TileShadowKind::Box,
           "all visible nonzero IDs default to box" );
    check( rules.kind( 156, false ) == TileShadowKind::None, "empty graphic never casts a box" );
    std::istringstream overrides( "# selected tile rules\n5 none\n7 box\n" );
    rules.read( overrides );
    check( rules.kind( 5, true ) == TileShadowKind::None && rules.kind( 7, true ) == TileShadowKind::Box,
           "per-ID overrides" );
    for ( const auto* invalid : { "5 box\n7 sphere\n", "256 box\n", "5 none\n5 box\n", "8 box extra\n" } )
    {
        bool rejected = false;
        std::istringstream input( invalid );
        try
        {
            rules.read( input );
        }
        catch ( const std::invalid_argument& )
        {
            rejected = true;
        }
        check( rejected && rules.kind( 5, true ) == TileShadowKind::None,
               "invalid rules preserve complete previous table" );
    }
    auto blocked = []( int x, int y, int z )
    {
        return x == 6 && y == 4 && (z == 1 || z == 3);
    };
    auto outside = []( int, int, int )
    {
        return false;
    };
    auto grid = makeGridShadows( 4.5, 4.5, 1, 4, 5, 1, blocked, outside );
    check( grid.layers == 6 && !grid.indoor, "outdoors includes all map planes and upper surface" );
    check( grid.visible[grid.index( 6, 4, 1 )] == 1 && grid.visible[grid.index( 7, 4, 1 )] == 0,
           "first opaque tile is visible and shadows tiles behind" );
    check( grid.visible[grid.index( 7, 4, 3 )] == 0 && grid.visible[grid.index( 7, 4, 2 )] == 1,
           "upper floor has its own occlusion, independent of empty intermediate layer" );
    const double partial = grid.visible[grid.index( 7, 5, 1 )];
    check( partial > 0 && partial < 1, "partly covered tile retains fraction of visibility" );
    check( gridShadowVisibility( partial, 4 ) > 0 && gridShadowVisibility( partial, 4 ) < 1,
           "partial shadow quantized to intermediate brightness" );
    auto roof = []( int x, int y, int z )
    {
        return x == 4 && y == 4 && z == 4;
    };
    auto indoor = makeGridShadows( 4.5, 4.5, 1, 4, 5, 0, blocked, roof );
    check( indoor.indoor && indoor.z0 == 1 && indoor.layers == 1,
           "overhead cover selects current floor indoors" );
    check( makeGridShadows( 4.5, 4.5, 1, 4, 5, 1, blocked, roof ).layers == 6,
           "force outdoors overrides cover heuristic" );
    check( makeGridShadows( 4.5, 4.5, 1, 4, 5, 2, blocked, outside ).indoor,
           "force indoors works without cover" );
    auto upperIndoor = makeGridShadows( 4.5, 4.5, 3, 4, 5, 0, blocked, roof );
    check( upperIndoor.indoor && upperIndoor.z0 == 3 && upperIndoor.layers == 1 &&
               upperIndoor.visible[upperIndoor.index( 7, 4, 3 )] == 0,
           "indoors on upper floor selects that floor's shadow grid" );
    auto floorOnly = makeGridShadows(
        4.5, 4.5, 1, 4, 5, 1,
        []( int, int, int z )
        {
            return z == 0;
        },
        outside );
    check( floorOnly.visible[floorOnly.index( 7, 4, 1 )] == 1,
           "supporting floor below agent does not block its receiver plane" );
    check( tileReceiverPlane( 32, 16, 0 ) == 1 && tileReceiverPlane( 32, 40, 0 ) == 0,
           "top surface and side face get distinct receiver layers" );
    for ( int y = 1; y < 32; ++y )
    {
        const int edge = 2 * std::abs( y - 16 );
        check( tileReceiverPlane( edge, y, 0 ) == 1 && tileReceiverPlane( 63 - edge, y, 0 ) == 1,
               "both rasterized top diamond edges receive upper-plane light without seams" );
        if ( edge > 0 )
        {
            check( tileReceiverPlane( edge - 1, y, 0 ) == 0 && tileReceiverPlane( 64 - edge, y, 0 ) == 0,
                   "side pixels immediately beyond diamond keep their lower receiver plane" );
        }
    }
    FlatLight source{ 128, 64, grid };
    FlatShadowStats shadowStats;
    FlatShadowKernel shadows;
    FlatLightKernel radial;
    std::vector<float> shadowField;
    std::vector<FlatLightReceiver> receivers( 256 * 160 );
    receivers[64 * 256 + 128] = { 4, 4, 1 };
    receivers[112 * 256 + 224] = { 7, 4, 1 };
    receivers[16 * 256 + 224] = { 7, 4, 3 };
    receivers[96 * 256 + 192] = { 7, 5, 1 };
    auto field = [&]( std::vector<FlatLight> sources, int steps = 4, double ambient = 0.2 )
    {
        shadowStats = { };
        shadows.build( shadowField, 256, 160, 0, sources, 4, 32, 16, ambient, 1, 1, steps, radial,
                       shadowStats, &receivers );
    };
    field( { source } );
    check( shadowField[112 * 256 + 224] == 0.2f && shadowField[16 * 256 + 224] == 0.2f,
           "receiver ownership shadows both source and upper floor" );
    check( shadowField[64 * 256 + 128] == 1, "source cell remains bright" );
    check( shadowField[96 * 256 + 192] > 0.2f && shadowField[96 * 256 + 192] < 1,
           "partial grid shadow preserves intermediate light" );
    check( shadowStats.receivers == 4 && shadowStats.planes == 6 && shadowStats.cells > 0,
           "grid stats report receiver pixels and all planes" );
    field( { source }, 4, 0.6 );
    check( shadowField[112 * 256 + 224] == 0.6f, "full grid shadow follows ambient" );
    source.grid = indoor;
    field( { source } );
    check( shadowField[16 * 256 + 224] == 0.2f && shadowStats.indoor == 1,
           "indoor source leaves other floors at ambient" );
    source.grid = grid;
    FlatLight fill{ 224, 16,
                    makeGridShadows(
                        7.5, 4.5, 3, 4, 5, 1,
                        []( int, int, int )
                        {
                            return false;
                        },
                        outside ) };
    field( { source, fill } );
    check( shadowField[16 * 256 + 224] == 1, "second source lights upper floor shadow" );
    source.grid = makeGridShadows(
        4.5, 4.5, 1, 4, 5, 1,
        []( int, int, int )
        {
            return false;
        },
        outside );
    field( { source } );
    check( shadowField[112 * 256 + 224] > 0.2f, "removing obstacle restores cell visibility" );
    field( { } );
    check( shadowField[64 * 256 + 128] == 0.2f, "no source leaves ambient" );
    // Coupled pseudo-3D: actual openings, opaque plates, stairs and support.
    auto emptyShape = []( int, int, int )
    {
        return TileShadowKind::None;
    };
    auto openVolume = makeLayeredGridShadows( 4.5, 4.5, 3, 4, 6, 0, emptyShape );
    check( openVolume.volume3D && openVolume.visible[openVolume.index( 4, 4, 1 )] == 1 &&
               openVolume.visible[openVolume.index( 4, 4, 5 )] == 1,
           "auto sees down and up through an open column" );
    auto solidFloor = []( int, int, int z )
    {
        return z == 2 ? TileShadowKind::Floor : TileShadowKind::None;
    };
    auto aboveFloor = makeLayeredGridShadows( 4.5, 4.5, 3, 4, 6, 0, solidFloor );
    check( aboveFloor.visible[aboveFloor.index( 4, 4, 1 )] == 0 &&
               aboveFloor.visible[aboveFloor.index( 4, 4, 3 )] == 1,
           "floor blocks the lower level while its upper surface receives light" );
    auto belowRoof = makeLayeredGridShadows( 4.5, 4.5, 1, 4, 6, 0,
                                             []( int, int, int z )
                                             {
                                                 return z == 2 ? TileShadowKind::Roof : TileShadowKind::None;
                                             } );
    check( belowRoof.visible[belowRoof.index( 4, 4, 3 )] == 0 && belowRoof.indoor,
           "roof blocks light from below and auto detects cover" );
    auto lowCeiling = makeLayeredGridShadows( 4.5, 4.5, 1, 4, 6, 0,
                                              []( int, int, int z )
                                              {
                                                  return z == 1 ? TileShadowKind::Roof : TileShadowKind::None;
                                              } );
    check( lowCeiling.indoor && lowCeiling.visible[lowCeiling.index( 4, 4, 3 )] == 0,
           "cover detection includes ceiling plate above eyes inside current voxel" );
    auto hole = makeLayeredGridShadows( 4.5, 4.5, 3, 4, 6, 0,
                                        []( int x, int y, int z )
                                        {
                                            return z == 2 && !(x == 4 && y == 4) ? TileShadowKind::Floor
                                                                                   : TileShadowKind::None;
                                        } );
    check( hole.visible[hole.index( 4, 4, 1 )] == 1, "opening in the floor restores view of lower level" );
    auto rail = makeLayeredGridShadows( 4.5, 4.5, 3, 4, 6, 0,
                                        []( int, int, int z )
                                        {
                                            return z == 2 ? TileShadowKind::Rail : TileShadowKind::None;
                                        } );
    check( rail.visible[rail.index( 4, 4, 1 )] == 0,
           "railing support plate prevents seeing through the platform" );
    auto restricted = makeLayeredGridShadows( 4.5, 4.5, 3, 4, 6, 2, emptyShape );
    check( restricted.receivingPlanes( ) == 1 && restricted.visible[restricted.index( 4, 4, 1 )] == 0,
           "manual current-plane override remains available" );
    auto rampGeometry = []( int x, int y, int z )
    {
        return x == 5 && y == 4 && z == 2 ? TileShadowKind::StairWE : TileShadowKind::None;
    };
    auto rampHigh = makeLayeredGridShadows( 5.25, 4.5, 2.75, 4, 6, 0, rampGeometry );
    auto rampLow = makeLayeredGridShadows( 5.75, 4.5, 2.25, 4, 6, 0, rampGeometry );
    check( rampHigh.sourceEyeZ == 3.25 && rampLow.sourceEyeZ == 2.75,
           "source height follows stair oz rather than snapping to integer floor" );
    check( rampHigh.visible[rampHigh.index( 6, 4, 2 )] > 0 && rampLow.visible[rampLow.index( 6, 4, 2 )] > 0,
           "lower landing remains visible while descending the ramp" );
    check( !gridSegmentShape( TileShadowKind::StairEW, { 0.2, 0.5, 0.9 }, { 0.2, 0.5, 0.8 } ) &&
               gridSegmentShape( TileShadowKind::StairEW, { 0.2, 0.5, 0.1 }, { 0.2, 0.5, 0.05 } ),
           "ramp volume blocks below slope and passes above it" );
    check( shadowStairHeight( TileShadowKind::StairSN, 0.25, 0.75 ) == 0.25 &&
               shadowStairHeight( TileShadowKind::StairNS, 0.25, 0.75 ) == 0.75 &&
               shadowStairHeight( TileShadowKind::StairWE, 0.25, 0.75 ) == 0.75,
           "slope directions match FreeSynd stair offset convention" );
    check( tileReceiverPlane( 32, 16, 2, TileShadowKind::StairWE ) == 2,
           "stair surface uses ramp receiver instead of box upper plane" );
    check( tileReceiverSurface( 12, 36, TileShadowKind::Floor ) == ReceiverSurface::SideY &&
               tileReceiverSurface( 52, 36, TileShadowKind::Roof ) == ReceiverSurface::SideX &&
               tileReceiverSurface( 32, 16, TileShadowKind::Box ) == ReceiverSurface::Plane &&
               tileReceiverSurface( 52, 36, TileShadowKind::StairWE ) == ReceiverSurface::Plane,
           "tile pixels distinguish the two visible side faces, top and ramp" );
    for ( auto kind :
          { TileShadowKind::Floor, TileShadowKind::Roof, TileShadowKind::Rail, TileShadowKind::Box } )
    {
        auto shape = [&]( int x, int y, int z )
        {
            return x == 4 && y == 4 && z == 1 ? kind : TileShadowKind::None;
        };
        auto sideX = makeLayeredGridShadows( 5.05, 4.5, 2, 4, 5, 0, shape );
        auto sideY = makeLayeredGridShadows( 4.5, 5.05, 2, 4, 5, 0, shape );
        const int index = sideX.index( 4, 4, 1 );
        check( sideX.sideVisible[index][0] == 1 && sideX.sideVisible[index][1] == 0,
               "outside +X surface receives light from its side without self occlusion" );
        const int yi = sideY.index( 4, 4, 1 );
        check( sideY.sideVisible[yi][1] == 1 && sideY.sideVisible[yi][0] == 0,
               "outside +Y surface receives light independently of the other face" );
        check( sideX.visible[sideX.index( 4, 4, 2 )] == 1, "lit top remains independent of side receivers" );
        if ( kind != TileShadowKind::Box )
        {
            check( sideX.visible[index] == 0,
                   "support plate can shade the base without shading its exposed side" );
        }
        auto behind = makeLayeredGridShadows( 3.5, 3.5, 1, 4, 5, 0, shape );
        const int bi = behind.index( 4, 4, 1 );
        check( behind.sideVisible[bi][0] == 0 && behind.sideVisible[bi][1] == 0,
               "light behind a surface does not leak through to the visible faces" );
        auto obstructed = makeLayeredGridShadows( 6.5, 4.5, 1, 4, 5, 0,
                                                  [&]( int x, int y, int z )
                                                  {
                                                      return x == 5 && y == 4 && z == 1 ? TileShadowKind::Box
                                                                                        : shape( x, y, z );
                                                  } );
        check( obstructed.sideVisible[obstructed.index( 4, 4, 1 )][0] == 0,
               "another solid cell still blocks side lighting" );
    }
    auto partialSide = makeLayeredGridShadows( 6.5, 4.5, 1.6, 4, 5, 0,
                                               []( int x, int y, int z )
                                               {
                                                   return (x == 4 || x == 5) && y == 4 && z == 1
                                                              ? TileShadowKind::Floor
                                                              : TileShadowKind::None;
                                               } );
    const double sideVisibility = partialSide.sideVisible[partialSide.index( 4, 4, 1 )][0];
    check( sideVisibility > 0 && sideVisibility < 1 && gridShadowVisibility( sideVisibility, 4 ) > 0 &&
               gridShadowVisibility( sideVisibility, 4 ) < 1,
           "partial side occlusion retains intermediate shadow steps" );
    check( TileShadowRules{ }.kind( 5, true, Tile::kGround ) == TileShadowKind::Floor &&
               TileShadowRules{ }.kind( 5, true, Tile::kRoof ) == TileShadowKind::Roof,
           "auto floor and roof geometry are only initial hints" );
    rules.set( 5, TileShadowKind::Box );
    check( rules.kind( 5, true, Tile::kGround ) == TileShadowKind::Box,
           "explicit per-ID wall override wins over Ground type" );
    std::istringstream surfaces( "12 floor\n13 roof\n14 rail\n15 stair_sn\n16 auto\n" );
    rules.read( surfaces );
    check( rules.kind( 12, true ) == TileShadowKind::Floor &&
               rules.kind( 15, true ) == TileShadowKind::StairSN,
           "geometry names load from per-ID config" );
    source.grid = aboveFloor;
    receivers[112 * 256 + 224] = { 4, 4, 1 };
    receivers[64 * 256 + 128] = { 4, 4, 3 };
    field( { source } );
    check( shadowField[112 * 256 + 224] == 0.2f && shadowField[64 * 256 + 128] == 1,
           "volume field leaves floor-hidden receiver at ambient" );
    FlatLight under{ 128, 64, makeLayeredGridShadows( 4.5, 4.5, 1, 4, 6, 0, solidFloor ) };
    field( { source, under } );
    check( shadowField[112 * 256 + 224] == 1, "another source below slab can light the hidden receiver" );
    c.lightStats = c.shadowStats = false;
    c.execute( "lights.test 4" );
    check( c.lights.shadows == 1 && c.lights.slot == 1 && !c.shadowStats && !c.lightStats,
           "single shadow preset does not open statistics" );
    check( c.lights.shadowVolume == 1, "pseudo-3D is the default shadow model" );
    c.execute( "lights.test 5" );
    check( c.lights.shadows == 1 && c.lights.slot == 0, "squad shadow preset" );
    c.execute( "lights.shadow_steps 9" );
    check( c.lights.shadowSteps == 4, "invalid grid shadow level count preserves value" );
    c.execute( "lights.shadow_space 2" );
    check( c.lights.shadowSpace == 2, "indoor override console setting" );
    c.execute( "lights.shadow_debug 1" );
    check( c.lights.shadowDebug == 1, "shadow box overlay control" );
    c.execute( "stat shadows" );
    check( c.shadowStats, "independent shadow panel toggle" );
    c.execute( "lights.test 5" );
    check( c.shadowStats && !c.lightStats, "preset preserves explicitly enabled statistics" );
    c.execute( "stat shadows" );
    c.execute( "lights.test 2" );
    c.lightStats = false;
    check( c.lights.shadows == 0, "original preset disables shadows" );
    c.execute( "lights.enabled 1" );
    c.execute( "lights.radius 3" );
    check( c.lights.enabled == 1 && c.lights.radius == 3, "console enables light calculation" );
    c.execute( "lights.radius 0" );
    c.execute( "lights.dither 3" );
    check( c.lights.radius == 3 && c.lights.dither == 4, "invalid parameters preserve valid settings" );
    c.execute( "stat lights" );
    check( c.lightStats, "lights panel toggles" );
    c.execute( "stat lights" );
    c.execute( "lights.enabled 0" );
}

// Check row partitions, completion and worker error propagation.
void parallelRows( )
{
    fs_utl::ParallelRows pool;
    for ( int repeat = 0; repeat < 8; ++repeat )
    {
        for ( int count : { 1, 2, 4, 8 } )
        {
            for ( int size : { 0, 1, 7, 400 } )
            {
                std::vector<std::atomic<int>> visits( size );
                for ( auto& v : visits )
                {
                    v.store( 0 );
                }
                pool.run( size, count,
                          [&]( int first, int last )
                          {
                              for ( int i = first; i < last; ++i )
                              {
                                  ++visits[i];
                              }
                          } );
                for ( auto& v : visits )
                {
                    check( v.load( ) == 1,
                           "parallel rows partition each row exactly once and join before return" );
                }
            }
        }
    }
    for ( int failedRow : { 0, 12 } )
    {
        bool failed = false;
        try
        {
            pool.run( 16, 4,
                      [&]( int a, int b )
                      {
                          if ( a <= failedRow && failedRow < b )
                          {
                              throw std::runtime_error( "worker failure" );
                          }
                      } );
        }
        catch ( const std::runtime_error& )
        {
            failed = true;
        }
        check( failed, "row executor propagates main and worker exceptions after joining" );
    }
    int total = 0;
    pool.run( 3, 1,
              [&]( int a, int b )
              {
                  total += b - a;
              } );
    check( total == 3, "executor reusable after failure" );
    for ( int kind = 0; kind < 10; ++kind )
    {
        for ( int y = 0; y < 48; ++y )
        {
            for ( int x = 0; x < 64; ++x )
            {
                const auto a = fs_eng::tileLightReceiver( 3, 7, 11, x, y, fs_eng::TileShadowKind( kind ) );
                const auto b =
                    fs_eng::cachedTileLightReceiver( 3, 7, 11, x, y, fs_eng::TileShadowKind( kind ) );
                check( a.x == b.x && a.y == b.y && a.z == b.z && a.surface == b.surface &&
                           a.object == b.object && a.localX == b.localX && a.localY == b.localY &&
                           a.smooth == b.smooth,
                       "all cached tile shapes preserve scalar receiver geometry" );
            }
        }
    }
}

// Check the captured render timing and scene information.
void renderProfile( )
{
    using namespace fs_utl;
    auto& telemetry = Telemetry::instance( );
    auto& console = DebugConsole::instance( );
    telemetry.start( );
    const auto directory =
        std::filesystem::path( FS_TEST_ARTIFACTS ) /
        ("render-profile-" + std::to_string( DebugClock::now( ).time_since_epoch( ).count( ) ));
    std::filesystem::create_directories( directory );
    const auto path = directory / "frames.csv";
    telemetry.beginRenderProfile( 30, path );
    bool rejected = false;
    try
    {
        telemetry.beginRenderProfile( 30, directory / "second.csv" );
    }
    catch ( const std::invalid_argument& )
    {
        rejected = true;
    }
    check( rejected, "concurrent profile request rejected without replacing active capture" );
    console.open = true;
    for ( int i = 0; i < 3; ++i )
    {
        telemetry.add( Metric::Render, 999 );
        telemetry.endFrame( );
    }
    console.open = false;
    telemetry.endFrame( ); // skip closing/arming frame
    for ( int i = 1; i <= 30; ++i )
    {
        telemetry.renderScene( 7, 7, 1, 4864, 1360, 640, 400, 1 );
        telemetry.mission( 1, 0, 0 );
        telemetry.add( Metric::Render, i );
        telemetry.add( Metric::PixelShade, i / 2.0 );
        telemetry.endFrame( );
        check( i == 30 || !std::filesystem::exists( path ),
               "profile writes only after all frames have been measured" );
    }
    std::ifstream file( path );
    std::string line;
    std::getline( file, line );
    check( std::count( line.begin( ), line.end( ), ',' ) == metricCount + 9,
           "CSV header matches every timing column" );
    int rows = 0;
    while ( std::getline( file, line ) )
    {
        ++rows;
        std::istringstream stream( line );
        std::string item;
        for ( int i = 0; i < 11; ++i )
        {
            std::getline( stream, item, ',' );
            if ( i == 2 )
            {
                check( std::stoi( item ) == 7, "profile mission metadata works without stat world" );
            }
            if ( i == 9 )
            {
                check( std::stod( item ) == 1, "profile retains camera zoom metadata" );
            }
        }
        std::getline( stream, item, ',' );
        check( std::stod( item ) == rows, "CSV excludes console frames and retains each full frame timing" );
    }
    check( rows == 30, "CSV has the requested number of complete frames" );
    rejected = false;
    try
    {
        telemetry.beginRenderProfile( 30, path );
    }
    catch ( const std::invalid_argument& )
    {
        rejected = true;
    }
    check( rejected, "profile never overwrites an existing capture" );
}

// Verify the console requests for lighting captures.
void captureCommands( )
{
    auto& c = fs_utl::DebugConsole::instance( );
    auto& t = fs_utl::Telemetry::instance( );
    const auto world = t.world( );
    const auto settings = c.lights;
    const auto environment = c.environment;
    c.open = false;
    t.clearWorld( );
    check( c.execute( "debug.capture" ).starts_with( "ERROR:" ), "capture requires a mission" );
    t.renderScene( 1, 1, 1, 0, 0, 640, 400, 1 );
    check( !t.world( ).available, "capture availability is independent of stat world panel" );
    c.lights.enabled = 0;
    c.environment.enabled = 0;
    check( c.execute( "debug.capture" ).starts_with( "ERROR:" ),
           "disabled pipeline cannot produce stale capture" );
    c.lights.enabled = 1;
    check( c.execute( "debug.capture junk" ).starts_with( "ERROR:" ),
           "capture rejects unexpected arguments" );
    check( c.execute( "debug.capture" ).starts_with( "Debug capture armed:" ),
           "capture arms for next closed-console mission frame" );
    check( c.execute( "debug.capture" ).starts_with( "ERROR:" ),
           "second capture cannot replace pending request" );
    c.open = true;
    check( c.takeCaptureRequest( ).empty( ), "capture waits while console obscures the frame" );
    c.open = false;
    const auto first = c.takeCaptureRequest( );
    check( !first.empty( ) && c.takeCaptureRequest( ).empty( ), "capture request is consumed exactly once" );
    check( c.execute( "debug.capture" ).starts_with( "Debug capture armed:" ),
           "next capture reserves another directory" );
    const auto second = c.takeCaptureRequest( );
    check( first != second, "captures never reuse earlier directories" );
    c.execute( "debug.capture" );
    check( c.execute( "debug.capture cancel" ) == "Debug capture cancelled" &&
               c.takeCaptureRequest( ).empty( ),
           "capture cancellation prevents deferred capture" );
    check( c.configurationSnapshot( ).find( "lights.enabled 1\n" ) != std::string::npos,
           "capture snapshots current registered settings" );
    t.clearWorld( );
    t.world( world );
    c.lights = settings;
    c.environment = environment;
}

// Run the debug regression checks.
int main( )
{
    parallelRows( );
    renderProfile( );
    fs_utl::DebugConsole::instance( ).environment.enabled = 0; // independent lighting reference
    flatLighting( );
    agentGeometry( );
    logBackups( );
    logs( );
    console( );
    worldCommands( );
    simulationTime( );
    styleSettings( );
    scriptsAndHistory( );
    startupScript( );
    suggestions( );
    telemetry( );
    audioTelemetry( );
    captureCommands( );
    check( SDL_Init( SDL_INIT_VIDEO ) == 0, "SDL dummy video init" );
    overlay( 1280, 900, true );
    overlay( 1000, 700, false );
    clipboardInput( );
    input( );
    SDL_Quit( );
    std::puts( "Debug regression passed" );
}
