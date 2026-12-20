#include <catch2/catch_test_macros.hpp>
#include "fs-kernel/model/testlevel.h"
#include "fs-kernel/model/map.h"
#include "fs-kernel/model/ipastim.h"
#include "fs-kernel/model/ped.h"
#include "fs-engine/appcontext.h"
#include "fs-engine/gfx/tilemanager.h"
#include <fstream>
#include <set>

namespace
{
class TestTiles : public fs_eng::TileManager
{
public:

    // Initialize the tile manager for the test scene.
    TestTiles( )
    {
        for ( int i = 0; i < 256; ++i )
        {
            tiles_[i] = new fs_eng::Tile( i, false, i == 12 ? fs_eng::Tile::kGround : fs_eng::Tile::kNone,
                                          Point2D{ } );
        }
    }
};
}

TEST_CASE( "Test level contains every tile around a traversable central plaza", "[kernel][test-level]" )
{
    auto scene = fs_knl::TestLevelScene::defaults( 12 );
    scene.validate( );
    TestTiles tiles;
    fs_knl::Map map( &tiles, 65535 );
    const auto data = scene.mapData( );
    REQUIRE( map.loadMap( data.data( ), data.size( ) ) );
    REQUIRE( map.maxX( ) == 96 );
    REQUIRE( map.maxY( ) == 96 );
    REQUIRE( map.maxZ( ) == 5 );
    std::set<int> gallery;
    for ( int y = 0; y < 96; ++y )
    {
        for ( int x = 0; x < 96; ++x )
        {
            gallery.insert( map.tileAt( x, y, 1 ) );
            REQUIRE( map.tileAt( x, y, 0 ) == 12 );
            if ( x >= 24 && x < 72 && y >= 24 && y < 72 )
            {
                REQUIRE( map.tileAt( x, y, 1 ) == 0 );
            }
        }
    }
    REQUIRE( gallery.size( ) == 256 );
    REQUIRE( scene.peds.size( ) == 12 );
    REQUIRE( scene.groundWeapons.size( ) == 14 );
    REQUIRE_FALSE( scene.ai );
}

TEST_CASE( "Test-level agents start without an inventory speed penalty", "[kernel][test-level]" )
{
    fs_eng::AppContext appCtx;
    ConfigFile config( FS_TEST_WEAPONS );
    const auto scene = fs_knl::TestLevelScene::defaults( 39 );
    for ( const auto& actor : scene.peds )
    {
        if ( actor.slot < 0 )
        {
            continue;
        }
        std::vector<std::unique_ptr<fs_knl::Weapon>> classes;
        std::vector<std::unique_ptr<fs_knl::WeaponInstance>> inventory;
        fs_knl::PedInstance ped( actor.id, nullptr, fs_knl::PedInstance::kPedTypeAgent, true, 256 );
        for ( const auto& weapon : actor.weapons )
        {
            classes.push_back( std::make_unique<fs_knl::Weapon>(
                static_cast<fs_knl::Weapon::WeaponType>( weapon.type ), config ) );
            inventory.push_back( std::make_unique<fs_knl::WeaponInstance>(
                classes.back( ).get( ), static_cast<uint16_t>( inventory.size( ) ), nullptr ) );
            ped.addWeapon( inventory.back( ).get( ) );
        }
        REQUIRE( ped.getInventoryWeight( ) <= ped.getMaxWeight( ) );
        ped.setSpeedToMax( );
        REQUIRE( ped.speed( ) == 256 );
    }
}

TEST_CASE( "Test-level scenario round trips and rejects corrupt input", "[kernel][test-level]" )
{
    IPAStim stim( IPAStim::Intelligence );
    REQUIRE( stim.restorePercentages( 50, 50, 50 ) );
    stim.processTicks( 5000 );
    REQUIRE( stim.amount( ) == 50 );
    REQUIRE( stim.dependency( ) == 50 );
    REQUIRE( stim.effect( ) == 50 );
    REQUIRE_FALSE( stim.restorePercentages( 101, 50, 50 ) );
    REQUIRE( stim.amount( ) == 50 );
    const auto directory = std::filesystem::path( FS_TEST_ARTIFACTS ) / "test-level-unit";
    std::filesystem::create_directories( directory );
    const auto path = directory / "test-level.save";
    auto scene = fs_knl::TestLevelScene::defaults( 12 );
    scene.ai = true;
    scene.resetZone = false;
    scene.palette = 3;
    scene.peds[0].health = 7;
    scene.peds[0].weapons[0].ammo = 4;
    scene.peds[1].position.x += 128;
    scene.tiles[100] = 200;
    scene.save( path );
    auto loaded = fs_knl::TestLevelScene::load( path );
    REQUIRE( loaded.ai );
    REQUIRE_FALSE( loaded.resetZone );
    REQUIRE( loaded.palette == 3 );
    REQUIRE( loaded.tiles == scene.tiles );
    REQUIRE( loaded.peds[0].health == 7 );
    REQUIRE( loaded.peds[0].weapons[0].ammo == 4 );
    REQUIRE( loaded.peds[1].position.x == scene.peds[1].position.x );
    // Validation must happen before replacing an existing valid scenario.
    auto invalid = scene;
    invalid.peds[1].id = invalid.peds[0].id;
    REQUIRE_THROWS( invalid.save( path ) );
    REQUIRE( fs_knl::TestLevelScene::load( path ).peds[0].health == 7 );
    invalid = scene;
    invalid.peds[0].position.x = -1;
    REQUIRE_THROWS( invalid.validate( ) );
    invalid = scene;
    invalid.peds[0].weapons.resize( 9 );
    REQUIRE_THROWS( invalid.validate( ) );
    invalid = scene;
    invalid.peds[4].owner = 999;
    REQUIRE_THROWS( invalid.validate( ) );
    invalid = scene;
    invalid.width = 1000000;
    REQUIRE_THROWS( invalid.validate( ) );
    {
        std::ofstream out( path, std::ios::trunc );
        out << "FREESYND_TEST_LEVEL 1\n96 96 4 1 0 1\n0";
    }
    REQUIRE_THROWS( fs_knl::TestLevelScene::load( path ) );
    {
        std::ofstream out( path, std::ios::trunc );
        out << "FREESYND_TEST_LEVEL 99\n";
    }
    REQUIRE_THROWS( fs_knl::TestLevelScene::load( path ) );
}
