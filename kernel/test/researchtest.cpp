#include <catch2/catch_test_macros.hpp>
#include "fs-kernel/model/research.h"
#include <filesystem>
#include <fstream>
#include <iterator>

TEST_CASE( "Research funding can stop and resume without spending or losing progress", "[kernel][P47]" )
{
    fs_knl::Research research( fs_knl::Weapon::Uzi, "Test research", 240, fs_knl::Weapon::Unknown );
    research.start( );
    REQUIRE( research.updateProgression( 12, 1000 ) == 120 );
    const auto progress = research.getProgressList( ).back( ).percentage;
    REQUIRE( research.decrFunding( ) );
    REQUIRE( research.getCurrFunding( ) == 0 );
    REQUIRE_FALSE( research.decrFunding( ) );
    REQUIRE( research.updateProgression( 120, 100000 ) == 0 );
    REQUIRE( research.getProgressList( ).back( ).percentage == progress );

    // Check the stored funding too: the UI getter already masked the old invalid read.
    const auto path = std::filesystem::path( FS_TEST_ARTIFACTS ) / "research-funding-off.bin";
    std::filesystem::create_directories( path.parent_path( ) );
    fs_utl::PortableFile output;
    output.open_to_write( path.string( ).c_str( ) );
    REQUIRE( research.saveToFile( output ) );
    REQUIRE( output.closeAfterWrite( ) );
    fs_utl::PortableFile input;
    input.open_to_read( path.string( ).c_str( ) );
    REQUIRE( input.read32( ) == fs_knl::Weapon::Uzi );
    fs_knl::Research restored( fs_knl::Weapon::Uzi, "Unused", 240, fs_knl::Weapon::Unknown );
    REQUIRE( restored.loadFromFile( input, fs_knl::Research::EQUIPS, fs_utl::FormatVersion( 1, 4 ) ) );
    REQUIRE( restored.getCurrFunding( ) == 0 );
    // Funding field follows weapon, ID and fixed-width name.
    std::ifstream bytes( path, std::ios::binary );
    const std::string data{ std::istreambuf_iterator<char>( bytes ), { } };
    REQUIRE( data.substr( 23, 4 ) == std::string( 4, '\0' ) );
    REQUIRE( restored.updateProgression( 24, 100000 ) == 0 );
    REQUIRE( restored.incrFunding( ) );
    REQUIRE( restored.getCurrFunding( ) == 240 );
    REQUIRE( restored.updateProgression( 12, 1000 ) == 120 );
    REQUIRE( restored.getProgressList( ).back( ).percentage > progress );
    for ( int i = 0; i < 9; ++i )
    {
        REQUIRE( restored.incrFunding( ) );
    }
    REQUIRE_FALSE( restored.incrFunding( ) );
    REQUIRE( restored.getCurrFunding( ) == restored.getMaxFunding( ) );
    for ( int i = 0; i < 10; ++i )
    {
        REQUIRE( restored.decrFunding( ) );
    }
    REQUIRE( restored.getCurrFunding( ) == 0 );
    REQUIRE_FALSE( restored.decrFunding( ) );
}
