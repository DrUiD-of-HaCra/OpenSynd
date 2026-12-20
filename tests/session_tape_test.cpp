// SPDX-License-Identifier: GPL-3.0-or-later
#include "fs-utils/debug/sessiontape.h"
#include <chrono>
#include <iostream>

// Reject a failed precondition with the supplied diagnostic.
void require( bool condition, const char* message )
{
    if ( !condition )
    {
        throw std::runtime_error( message );
    }
}

// Run the session tape regression checks.
int main( )
{
    try
    {
        const auto root =
            std::filesystem::path( FS_TEST_ARTIFACTS ) /
            ("session-" + std::to_string( std::chrono::steady_clock::now( ).time_since_epoch( ).count( ) ));
        fs_utl::SessionTape tape;
        tape.begin( root );
        const auto first = tape.directory;
        tape.append( "move", { 1, 0, 3, 4, 2, 128, 128, 0, 0, 0 } );
        tape.append( "tick", { 37 } );
        tape.append( "check", { 123 } );
        require( tape.record( ) == first.string( ), "record saves buffered commands from before invocation" );
        tape.append( "shoot", { 1, 0, 400, 500, 256 } );
        tape.finish( );
        fs_utl::SessionTape loaded;
        loaded.load( first );
        require( loaded.events.size( ) == 4 && loaded.events[0].name == "move" &&
                     loaded.events[3].name == "shoot",
                 "buffer and streamed orders survive round trip" );
        require( loaded.seed == tape.seed, "full unsigned RNG seed survives round trip" );
        auto& rng = fs_utl::SimulationRandom::instance( );
        rng.seed( loaded.seed );
        std::vector<int> samples;
        for ( int i = 0; i < 1000; ++i )
        {
            samples.push_back( fs_utl::simulationRandom( ) );
        }
        rng.seed( loaded.seed );
        for ( int value : samples )
        {
            require( fs_utl::simulationRandom( ) == value, "RNG sequence must repeat" );
        }
        bool rejected = false;
        try
        {
            tape.record( );
        }
        catch ( ... )
        {
            rejected = true;
        }
        require( rejected, "finished recording must not be overwritten" );
        tape.begin( root );
        require( tape.directory != first, "multiple recordings get distinct directories" );
        // Pending/crashed writes cannot be mistaken for complete deterministic recordings.
        {
            std::ofstream out( tape.directory / "commands.txt" );
            out << "FREESYND_SESSION 1 1\ntick 40\n";
        }
        rejected = false;
        try
        {
            loaded.load( tape.directory );
        }
        catch ( ... )
        {
            rejected = true;
        }
        require( rejected && loaded.directory == first, "truncated load preserves current playback" );
        {
            std::ofstream out( tape.directory / "commands.txt" );
            out << "FREESYND_SESSION 99 1\nEND\n";
        }
        rejected = false;
        try
        {
            loaded.load( tape.directory );
        }
        catch ( ... )
        {
            rejected = true;
        }
        require( rejected, "unsupported versions rejected" );
        {
            std::ofstream out( tape.directory / "commands.txt" );
            out << "FREESYND_SESSION 1 1\ntick nope\nEND\n";
        }
        rejected = false;
        try
        {
            loaded.load( tape.directory );
        }
        catch ( ... )
        {
            rejected = true;
        }
        require( rejected, "nonnumeric arguments rejected" );
        {
            std::ofstream out( tape.directory / "commands.txt", std::ios::binary );
            out << "FREESYND_SESSION 1 1\r\nmove 1 0 3 4\r\nEND\r\n";
        }
        loaded.load( tape.directory );
        require( loaded.events.size( ) == 1, "Windows CRLF text accepted" );
        auto& global = fs_utl::SessionTape::instance( );
        global.begin( root );
        {
            fs_utl::SessionTape::CommandScope outer( "move", { } );
            fs_utl::SessionTape::CommandScope inner( "drive", { } );
        }
        require( global.events.size( ) == 1 && !global.applying,
                 "nested semantic calls recorded once and suppression restored" );
        global.inTick = true;
        global.append( "stop", { } );
        global.inTick = false;
        require( global.events.size( ) == 1, "simulation-internal commands are recomputed, not duplicated" );
        global.configuration = []
        {
            return std::vector<int64_t>{ 1 };
        };
        global.append( "tick", { 40 } );
        require( global.events.size( ) == 3 && global.events[1].name == "config",
                 "settings changes precede the affected event" );
        global.active = false;
        global.configuration = { };
        std::cout << "Session tape round-trip, RNG, nesting and corruption checks passed\n";
        return 0;
    }
    catch ( const std::exception& error )
    {
        std::cerr << error.what( ) << '\n';
        return 1;
    }
}
