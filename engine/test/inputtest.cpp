#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include "fs-utils/io/file.h"
#include "fs-engine/gfx/tilemanager.h"
#include "fs-engine/gfx/animationmanager.h"
#include "fs-engine/gfx/animationloader.h"
#include "fs-utils/io/dernc.h"
#include "fs-engine/events/event.h"
#include "fs-engine/camera_pan.h"
#include "fs-engine/camera_zoom.h"
#include "fs-utils/io/portablefile.h"
#include <cstdlib>
#include "fs-engine/appcontext.h"
#include "fs-utils/debug/debug.h"
#include "fs-engine/gfx/foreground.h"
#include "../../game/core/savevalidation.h"
#include "../../game/menus/missionkeys.h"
#include "../../game/menus/panicgesture.h"

TEST_CASE( "Movement extensions default on and load independent switches", "[P72]" )
{
    const auto folder = std::filesystem::path( FS_TEST_ARTIFACTS ) / "movement-options";
    std::filesystem::create_directories( folder / "lang" );
    std::ofstream( folder / "lang/english.lng" ) << "TEST = test\n";
    std::ofstream( folder / "freesynd.ini" )
        << "data_dir =\nfreesynd_data_dir = " << folder.string( ) << '\n';
    fs_eng::AppContext context;
    REQUIRE( context.flyingBullets( ) );
    REQUIRE( context.bulletProfile( 6 ).speed == 90 );
    REQUIRE( context.bulletProfile( 6 ).length == 200 );
    for ( int mode = 0; mode < 3; ++mode )
    {
        std::ofstream config( folder / "user.conf" );
        config << "language = 4\nsave_data_dir = " << (folder / "save").string( ) << '\n';
        if ( mode == 1 )
        {
            config << "squad_formation = false\nsoft_ped_collision = true\nmovement_smoothing = false\n";
        }
        if ( mode == 2 )
        {
            config << "squad_formation = true\nsoft_ped_collision = false\nmovement_smoothing = true\n";
        }
        if ( mode == 1 )
        {
            config << "foreground_cutout = false\n";
        }
        if ( mode == 1 )
        {
            config << "civilian_stress = false\n";
        }
        if ( mode == 2 )
        {
            config << "criminal_survival = false\n";
        }
        if ( mode == 1 )
        {
            config << "corpse_reactions = false\n";
        }
        if ( mode == 2 )
        {
            config << "agent_loot = false\n";
        }
        if ( mode == 1 )
        {
            config << "npc_flee_speed = 300\n";
        }
        if ( mode == 2 )
        {
            config << "npc_flee_speed = 999\n";
        }
        if ( mode == 1 )
        {
            config << "flying_bullets = true\n";
        }
        if ( mode == 2 )
        {
            config << "flying_bullets = false\n";
        }
        config.close( );
        context.readConfiguration( folder.string( ), folder.string( ) );
        REQUIRE( context.squadFormation( ) == (mode != 1) );
        REQUIRE( context.softPedCollision( ) == (mode != 2) );
        REQUIRE( context.movementSmoothing( ) == (mode != 1) );
        REQUIRE( context.foregroundCutout( ) == (mode != 1) );
        REQUIRE( context.civilianStress( ) == (mode != 1) );
        REQUIRE( context.criminalSurvival( ) == (mode != 2) );
        REQUIRE( context.corpseReactions( ) == (mode != 1) );
        REQUIRE( context.agentLoot( ) == (mode != 2) );
        REQUIRE( context.npcFleeSpeed( ) == (mode == 0 ? 250 : mode == 1 ? 300 : 500) );
        REQUIRE( context.flyingBullets( ) == (mode != 2) );
    }
}

TEST_CASE( "Bullet console profiles are independent, bounded and persist without replacing other options",
           "[P61]" )
{
    const auto folder = std::filesystem::path( FS_TEST_ARTIFACTS ) / "bullet-profiles";
    std::filesystem::create_directories( folder / "lang" );
    std::ofstream( folder / "lang/english.lng" ) << "TEST = test\n";
    std::ofstream( folder / "freesynd.ini" )
        << "data_dir =\nfreesynd_data_dir = " << folder.string( ) << '\n';
    std::ofstream( folder / "user.conf" )
        << "language = 4\ncamera_speed = 777\n"
        << "bullet.uzi.speed = -5\nbullet.uzi.length = 900\nbullet.uzi.intensity = -2\nbullet.uzi.fade_ms = 9000\n";
    fs_eng::AppContext context;
    context.readConfiguration( folder.string( ), folder.string( ) );
    REQUIRE( context.bulletProfile( 1 ).speed == 60 );
    REQUIRE( context.bulletProfile( 1 ).length == 25 );
    REQUIRE( context.bulletProfile( 1 ).intensity == 100 );
    REQUIRE( context.bulletProfile( 1 ).fadeMs == 120 );
    REQUIRE( context.bulletProfile( 4 ).speed == 1 );
    REQUIRE( context.bulletProfile( 4 ).length == 400 );
    REQUIRE( context.bulletProfile( 4 ).intensity == 0 );
    REQUIRE( context.bulletProfile( 4 ).fadeMs == 2000 );
    REQUIRE( context.bulletProfile( 6 ).speed == 90 );
    REQUIRE( context.bulletProfile( 6 ).length == 200 );
    REQUIRE_THROWS( context.bulletProfile( 2 ) );
    context.registerBulletConsole( );
    struct Cleanup
    {
        fs_eng::AppContext& context;

        // Unregister test commands when the fixture goes out of scope.
        ~Cleanup( )
        {
            context.unregisterBulletConsole( );
        }
    } cleanup{ context };
    auto& console = fs_utl::DebugConsole::instance( );
    for ( size_t i = 0; i < context.kBulletWeaponTypes.size( ); ++i )
    {
        const auto prefix = std::string( "gameplay.bullets." ) + context.kBulletWeaponNames[i];
        console.execute( prefix + ".speed " + std::to_string( 20 + i ) );
        console.execute( prefix + ".length " + std::to_string( 70 + i ) );
        console.execute( prefix + ".intensity " + std::to_string( 50 + i ) );
        console.execute( prefix + ".fade_ms " + std::to_string( 150 + i ) );
        const auto profile = context.bulletProfile( context.kBulletWeaponTypes[i] );
        REQUIRE( profile.speed == 20 + i );
        REQUIRE( profile.length == 70 + i );
        REQUIRE( profile.intensity == 50 + i );
        REQUIRE( profile.fadeMs == 150 + i );
    }
    console.execute( "gameplay.bullets.pistol.speed 0" );
    console.execute( "gameplay.bullets.pistol.length 401" );
    console.execute( "gameplay.bullets.pistol.intensity 101" );
    console.execute( "gameplay.bullets.pistol.fade_ms 2001" );
    console.execute( "gameplay.bullets.pistol.fade_ms -1" );
    REQUIRE( context.bulletProfile( 1 ).speed == 20 );
    REQUIRE( context.bulletProfile( 1 ).length == 70 );
    REQUIRE( context.bulletProfile( 1 ).intensity == 50 );
    REQUIRE( context.bulletProfile( 1 ).fadeMs == 150 );
    context.setFlyingBullets( true );
    REQUIRE( console.execute( "gameplay.bullets.save" ) == "Bullet profiles saved to user.conf" );
    context.setFlyingBullets( false );
    context.setBulletProfile( 1, { 60, 25, 100 } );
    context.readConfiguration( folder.string( ), folder.string( ) );
    REQUIRE( context.flyingBullets( ) );
    REQUIRE( context.cameraSpeed( ) == 777 );
    for ( size_t i = 0; i < context.kBulletWeaponTypes.size( ); ++i )
    {
        const auto profile = context.bulletProfile( context.kBulletWeaponTypes[i] );
        REQUIRE( profile.speed == 20 + i );
        REQUIRE( profile.length == 70 + i );
        REQUIRE( profile.intensity == 50 + i );
        REQUIRE( profile.fadeMs == 150 + i );
    }
}

TEST_CASE( "Foreground cutout respects painter order, supporting floors and overlapping agents", "[P83]" )
{
    using namespace fs_eng;
    REQUIRE( ForegroundFrame::active == nullptr );
    {
        ForegroundFrame frame;
        frame.scenery = true;
        frame.sceneryZ = 2;
        frame.agents[0] = { 300, 200, 2, false, false, 1 };
        REQUIRE_FALSE( frame.removes( 300, 200 ) ); // Scenery drawn before the agent.
        frame.agents[0].drawn = true;
        REQUIRE( frame.removes( 300, 200 ) );
        REQUIRE_FALSE( frame.removes( 348, 200 ) );
        REQUIRE_FALSE( frame.removes( 300, 232 ) );
        frame.flat = true;
        REQUIRE_FALSE( frame.removes( 300, 200 ) ); // Supporting floor or stairs.
        frame.sceneryZ = 3;
        REQUIRE( frame.removes( 300, 200 ) ); // Roof above the agent.
        frame.sceneryZ = 1;
        frame.flat = false;
        REQUIRE_FALSE( frame.removes( 300, 200 ) );
        frame.sceneryZ = 2;
        frame.observe( 300, 200 );
        REQUIRE( frame.agents[0].occluded );
        frame.agents[0].occluded = false;
        frame.observe( 320, 220 );
        REQUIRE_FALSE( frame.agents[0].occluded );
        frame.scenery = false;
        REQUIRE_FALSE( frame.removes( 300, 200 ) ); // People, vehicles, HUD.
        frame.scenery = true;
        frame.agents[1] = { 340, 200, 2, true, false, 1 };
        REQUIRE( frame.removes( 340, 200 ) );
        int removed = 0;
        int kept = 0;
        for ( int y = 190; y < 210; ++y )
        {
            for ( int x = 258; x < 264; ++x )
            {
                const bool before = frame.removes( x, y );
                if ( before )
                {
                    ++removed;
                }
                else
                {
                    ++kept;
                }
                frame.originX += 4;
                REQUIRE( frame.removes( x, y ) == before ); // Same Bayer phase.
            }
        }
        REQUIRE( removed > 0 );
        REQUIRE( kept > 0 );
        frame.agents[0].strength = 0;
        frame.agents[1].strength = 0;
        REQUIRE_FALSE( frame.removes( 300, 200 ) );
        {
            ForegroundFrame nested;
            REQUIRE( ForegroundFrame::active == &nested );
        }
        REQUIRE( ForegroundFrame::active == &frame );
    }
    REQUIRE( ForegroundFrame::active == nullptr );
}

TEST_CASE( "Map zoom preserves cursor world point and supports reset and limits", "[P69]" )
{
    for ( Point2D cursor : { Point2D{ 129, 0 }, Point2D{ 384, 200 }, Point2D{ 639, 399 } } )
    {
        fs_eng::CameraZoom zoom;
        Point2D origin{ 1300, 700 };
        const Point2D world{ origin.x + cursor.x - 129, origin.y + cursor.y };
        for ( int steps : { -1, -1, -100, 1, 1, 1, 1, 1, 1, 100, -1, -1 } )
        {
            zoom.change( steps, cursor, origin );
            const auto point = zoom.mapPoint( cursor );
            REQUIRE( origin.x + point.x - 129 == world.x );
            REQUIRE( origin.y + point.y == world.y );
            REQUIRE( zoom.scale( ) >= 0.5 );
            REQUIRE( zoom.scale( ) <= 2.0 );
        }
        zoom.change( 0, cursor, origin, true );
        REQUIRE( zoom.scale( ) == 1.0 );
        REQUIRE( origin.x == 1300 );
        REQUIRE( origin.y == 700 );
        zoom.change( -100, cursor, origin );
        REQUIRE( zoom.width( ) == 1022 );
        REQUIRE( zoom.height( ) == 800 );
        const auto far = zoom.mapPoint( { 639, 399 } );
        REQUIRE( far.x == 1149 );
        REQUIRE( far.y == 798 );
    }
}

TEST_CASE( "Half zoom locks camera sampling without losing requested motion or mouse alignment", "[P69]" )
{
    fs_eng::CameraZoom zoom;
    Point2D dummy{ };
    zoom.change( -2, { 129, 0 }, dummy );
    for ( int value = -17; value < 18; ++value )
    {
        const Point2D requested{ value, value + 3 };
        const auto shown = zoom.renderOrigin( requested );
        REQUIRE( shown.x % 2 == 0 );
        REQUIRE( shown.y % 2 == 0 );
        REQUIRE( requested.x - shown.x >= 0 );
        REQUIRE( requested.x - shown.x < 2 );
        const auto next = zoom.renderOrigin( { value + 1, value + 4 } );
        REQUIRE( next.x - shown.x >= 0 );
        REQUIRE( next.x - shown.x <= 2 );
        for ( Point2D cursor : { Point2D{ 129, 0 }, Point2D{ 384, 200 }, Point2D{ 639, 399 } } )
        {
            const auto mapped = zoom.mapPoint( cursor, requested );
            const auto raw = zoom.mapPoint( cursor );
            REQUIRE( requested.x + mapped.x == shown.x + raw.x );
            REQUIRE( requested.y + mapped.y == shown.y + raw.y );
            REQUIRE( zoom.mapPoint( cursor, requested, false ).x == raw.x );
        }
    }
    zoom.change( 0, { 129, 0 }, dummy, true );
    REQUIRE( zoom.renderOrigin( { 101, 203 } ).x == 101 );
    REQUIRE( zoom.renderOrigin( { 101, 203 } ).y == 203 );
}

TEST_CASE( "Panic chord consumes both buttons in either order", "[P49]" )
{
    for ( int first : { 1, 3 } )
    {
        PanicGesture gesture;
        REQUIRE( gesture.press( first ) == PanicGesture::None );
        REQUIRE( gesture.tick( 50 ) == PanicGesture::None );
        REQUIRE( gesture.press( first == 1 ? 3 : 1 ) == PanicGesture::Panic );
        REQUIRE( gesture.takeClick( ) == 0 );
        REQUIRE( gesture.active( ) );
        REQUIRE( gesture.release( first ) == PanicGesture::None );
        REQUIRE( gesture.press( first ) == PanicGesture::None );
        REQUIRE( gesture.release( first ) == PanicGesture::None );
        REQUIRE( gesture.release( first == 1 ? 3 : 1 ) == PanicGesture::None );
        REQUIRE_FALSE( gesture.active( ) );
    }
    PanicGesture click;
    click.press( 1 );
    REQUIRE( click.release( 1 ) == PanicGesture::Click );
    REQUIRE( click.takeClick( ) == 1 );
    click.press( 3 );
    REQUIRE( click.tick( 100 ) == PanicGesture::Click );
    REQUIRE( click.takeClick( ) == 3 );
    REQUIRE( click.release( 3 ) == PanicGesture::None );
}

TEST_CASE( "Mission inventory shortcuts cover all shifted slots and four direct slots", "[P39][P54]" )
{
    for ( int index = 0; index < 8; ++index )
    {
        const auto key = static_cast<fs_eng::FS_KeyCode>( fs_eng::kKeyCode_F1 + index );
        REQUIRE( missionInventorySlot( key, true ) == index );
        REQUIRE( missionInventorySlot( key, false ) == (index >= 4 ? index - 4 : -1) );
    }
    REQUIRE( missionInventorySlot( fs_eng::kKeyCode_F9, true ) == -1 );
    REQUIRE( missionInventorySlot( fs_eng::kKeyCode_1, true ) == -1 );
}

TEST_CASE( "Empty original data path in INI uses the configured asset directory", "[P44]" )
{
    const auto folder = std::filesystem::path( FS_TEST_ARTIFACTS ) / "empty-path";
    std::filesystem::create_directories( folder / "lang" );
    std::ofstream( folder / "lang/english.lng" ) << "TEST = test\n";
    std::ofstream( folder / "freesynd.ini" )
        << "data_dir =\nfreesynd_data_dir = " << folder.string( ) << '\n';
    std::ofstream( folder / "user.conf" )
        << "language = 4\nsave_data_dir = " << (folder / "save").string( ) << '\n';
    fs_eng::AppContext context;
    REQUIRE_NOTHROW( context.readConfiguration( folder.string( ), folder.string( ) ) );
    REQUIRE( std::filesystem::path( fs_utl::File::getOriginalDataFullPath( "missing.dat", false ) )
                 .parent_path( ) == folder );
}

TEST_CASE( "Cursor settings persist independently and preserve other settings", "[cursor-settings]" )
{
    const auto folder = std::filesystem::path( FS_TEST_ARTIFACTS ) / "cursor-settings";
    std::filesystem::create_directories( folder / "lang" );
    std::ofstream( folder / "lang/english.lng" ) << "TEST = test\n";
    std::ofstream( folder / "freesynd.ini" )
        << "data_dir =\nfreesynd_data_dir = " << folder.string( ) << '\n';
    std::ofstream( folder / "user.conf" )
        << "language = 4\ncamera_speed = 600\nsave_data_dir = " << (folder / "save").string( ) << '\n';
    fs_eng::AppContext context;
    context.readConfiguration( folder.string( ), folder.string( ) );
    REQUIRE( context.aimCursor( ) );
    REQUIRE( context.cooldownRing( ) );
    for ( bool aim : { false, true } )
    {
        for ( bool ring : { false, true } )
        {
            context.updateAimCursor( aim );
            context.updateCooldownRing( ring );
            ConfigFile saved( (folder / "user.conf").string( ) );
            REQUIRE( saved.read<bool>( "aim_cursor" ) == aim );
            REQUIRE( saved.read<bool>( "cooldown_ring" ) == ring );
            REQUIRE( saved.read<int>( "camera_speed" ) == 600 );
            context.setAimCursor( !aim );
            context.setCooldownRing( !ring );
            context.readConfiguration( folder.string( ), folder.string( ) );
            REQUIRE( context.aimCursor( ) == aim );
            REQUIRE( context.cooldownRing( ) == ring );
        }
    }
    std::filesystem::rename( folder / "user.conf", folder / "previous.conf" );
    std::filesystem::create_directory( folder / "user.conf" );
    REQUIRE_THROWS( context.updateAimCursor( false ) );
    REQUIRE_THROWS( context.updateCooldownRing( false ) );
    REQUIRE( context.aimCursor( ) );
    REQUIRE( context.cooldownRing( ) );
    std::filesystem::remove( folder / "user.conf" );
    std::filesystem::rename( folder / "previous.conf", folder / "user.conf" );
}

TEST_CASE( "Friendly fire defaults off and persists without changing other settings", "[friendly-fire]" )
{
    const auto folder = std::filesystem::path( FS_TEST_ARTIFACTS ) / "friendly-fire";
    std::filesystem::create_directories( folder / "lang" );
    std::ofstream( folder / "lang/english.lng" ) << "TEST = test\n";
    std::ofstream( folder / "freesynd.ini" )
        << "data_dir =\nfreesynd_data_dir = " << folder.string( ) << '\n';
    std::ofstream( folder / "user.conf" )
        << "language = 4\ncamera_speed = 600\nsave_data_dir = " << (folder / "save").string( ) << '\n';
    fs_eng::AppContext context;
    REQUIRE_FALSE( context.friendlyFire( ) );
    context.readConfiguration( folder.string( ), folder.string( ) );
    REQUIRE_FALSE( context.friendlyFire( ) ); // old config without the key
    for ( bool enabled : { true, false } )
    {
        context.updateFriendlyFire( enabled );
        ConfigFile saved( (folder / "user.conf").string( ) );
        REQUIRE( saved.read<bool>( "friendly_fire" ) == enabled );
        REQUIRE( saved.read<int>( "camera_speed" ) == 600 );
        context.setFriendlyFire( !enabled );
        context.readConfiguration( folder.string( ), folder.string( ) );
        REQUIRE( context.friendlyFire( ) == enabled );
    }
    // A failed save must not make the in-memory toggle claim success.
    std::filesystem::rename( folder / "user.conf", folder / "previous.conf" );
    std::filesystem::create_directory( folder / "user.conf" );
    REQUIRE_THROWS( context.updateFriendlyFire( true ) );
    REQUIRE_FALSE( context.friendlyFire( ) );
    std::filesystem::remove( folder / "user.conf" );
    std::filesystem::rename( folder / "previous.conf", folder / "user.conf" );
}

TEST_CASE( "Experimental Chest persists independently of IPA and friendly fire", "[experimental-chest]" )
{
    const auto folder = std::filesystem::path( FS_TEST_ARTIFACTS ) / "experimental-chest";
    std::filesystem::create_directories( folder / "lang" );
    std::ofstream( folder / "lang/english.lng" ) << "TEST = test\n";
    std::ofstream( folder / "freesynd.ini" )
        << "data_dir =\nfreesynd_data_dir = " << folder.string( ) << '\n';
    std::ofstream( folder / "user.conf" )
        << "language = 4\nexperimental_ipa = false\nfriendly_fire = true\nsave_data_dir = "
        << (folder / "save").string( ) << '\n';
    fs_eng::AppContext context;
    context.readConfiguration( folder.string( ), folder.string( ) );
    REQUIRE( context.experimentalChest( ) ); // existing profile with no Chest key
    for ( bool enabled : { false, true, false } )
    {
        context.updateExperimentalChest( enabled );
        context.setExperimentalChest( !enabled );
        context.readConfiguration( folder.string( ), folder.string( ) );
        REQUIRE( context.experimentalChest( ) == enabled );
        REQUIRE_FALSE( context.experimentalIPA( ) );
        REQUIRE( context.friendlyFire( ) );
    }
    std::filesystem::rename( folder / "user.conf", folder / "previous.conf" );
    std::filesystem::create_directory( folder / "user.conf" );
    REQUIRE_THROWS( context.updateExperimentalChest( true ) );
    REQUIRE_FALSE( context.experimentalChest( ) );
    std::filesystem::remove( folder / "user.conf" );
    std::filesystem::rename( folder / "previous.conf", folder / "user.conf" );
}

TEST_CASE( "Settings preserve the previous file when temporary writing fails", "[P06]" )
{
    const auto folder = std::filesystem::path( FS_TEST_ARTIFACTS ) / "atomic-settings";
    std::filesystem::create_directories( folder / "lang" );
    std::ofstream( folder / "lang/english.lng" ) << "TEST = test\n";
    std::ofstream( folder / "freesynd.ini" )
        << "data_dir =\nfreesynd_data_dir = " << folder.string( ) << '\n';
    std::ofstream( folder / "user.conf" )
        << "language = 4\ncamera_speed = 600\nsave_data_dir = " << (folder / "save").string( ) << '\n';
    fs_eng::AppContext context;
    context.readConfiguration( folder.string( ), folder.string( ) );
    auto contents = [&]
    {
        std::ifstream file( folder / "user.conf" );
        return std::string( std::istreambuf_iterator<char>( file ), { } );
    };
    const auto previous = contents( );
    std::filesystem::remove( folder / "user.conf.tmp" );
    std::filesystem::create_directory( folder / "user.conf.tmp" );
    REQUIRE_THROWS( context.updateCameraSpeed( 900 ) );
    REQUIRE( contents( ) == previous );
    REQUIRE( context.cameraSpeed( ) == 600 );
    std::filesystem::remove( folder / "user.conf.tmp" );
    REQUIRE_NOTHROW( context.updateCameraSpeed( 900 ) );
    REQUIRE( contents( ) != previous );
    REQUIRE_FALSE( std::filesystem::exists( folder / "user.conf.tmp" ) );
}

TEST_CASE( "Campaign save preflight rejects every truncation before applying state", "[C03]" )
{
    const auto path = (std::filesystem::path( FS_TEST_ARTIFACTS ) / "campaign-validation.fsg").string( );
    fs_utl::PortableFile out;
    out.open_to_overwrite( path.c_str( ) );
    out.write8( 1 );
    out.write8( 3 );
    out.write_string( "test", 31 );
    out.write_string( "company", 16 );
    out.write_string( "player", 16 );
    for ( int i = 0; i < 6; ++i )
    {
        out.write32( 0 );
    }
    for ( int i = 0; i < 50; ++i )
    {
        for ( int f = 0; f < 6; ++f )
        {
            out.write32( 0 );
        }
        for ( int f = 0; f < 3; ++f )
        {
            out.write8( 0 );
        }
    }
    out.write32( 0 );
    out.write32( 0 );
    out.write32( 0 );
    for ( int i = 0; i < 18; ++i )
    {
        out.write8( 0 );
    }
    for ( int i = 0; i < 7; ++i )
    {
        out.write32( 0 );
    }
    REQUIRE( out.closeAfterWrite( ) );
    std::ifstream file( path, std::ios::binary );
    const std::string bytes( (std::istreambuf_iterator<char>( file )), { } );
    REQUIRE( validateCampaignSave( bytes ) );
    for ( size_t end = 0; end < bytes.size( ); ++end )
    {
        REQUIRE_FALSE( validateCampaignSave( bytes.substr( 0, end ) ) );
    }
    auto invalid = bytes;
    invalid[1] = 4;
    REQUIRE_FALSE( validateCampaignSave( invalid ) );
    invalid = bytes;
    invalid.append( "garbage" );
    REQUIRE_FALSE( validateCampaignSave( invalid ) );
}

TEST_CASE( "Tile import rejects truncated types, headers, subtiles and palettes", "[C02]" )
{
    const auto folder = std::filesystem::path( FS_TEST_ARTIFACTS ) / "tile-input";
    std::filesystem::create_directories( folder );
    fs_utl::File::setOriginalDataFolder( folder.string( ) );
    auto write = [&]( const char* name, const std::vector<uint8_t>& bytes )
    {
        std::ofstream file( folder / name, std::ios::binary | std::ios::trunc );
        file.write( reinterpret_cast<const char*>( bytes.data( ) ),
                    static_cast<std::streamsize>( bytes.size( ) ) );
    };
    fs_eng::TileManager tiles;
    write( "col01.dat", std::vector<uint8_t>( 255 ) );
    REQUIRE_THROWS( tiles.loadTiles( ) );
    write( "col01.dat", std::vector<uint8_t>( 256 ) );
    write( "hblk01.dat", std::vector<uint8_t>( 6143 ) );
    REQUIRE_THROWS( tiles.loadTiles( ) );
    std::vector<uint8_t> header( 6144 );
    header[1] = 24; // first subtile begins exactly at EOF
    write( "hblk01.dat", header );
    REQUIRE_THROWS( tiles.loadTiles( ) );
    header[0] = header[1] = header[2] = header[3] = 255;
    write( "hblk01.dat", header );
    REQUIRE_THROWS( tiles.loadTiles( ) );
    write( "hpal01.dat", std::vector<uint8_t>( 767 ) );
    REQUIRE_FALSE( tiles.setPalette( 1 ) );
}

TEST_CASE( "Optional installed assets pass bounded decompression", "[C01][assets]" )
{
    const char* folder = std::getenv( "FS_ORIGINAL_DATA" );
    if ( !folder )
    {
        return;
    }
    fs_utl::File::setOriginalDataFolder( folder );
    size_t count = 0;
    for ( const auto& entry : std::filesystem::directory_iterator( folder ) )
    {
        if ( !entry.is_regular_file( ) || entry.file_size( ) == 0 )
        {
            continue;
        }
        INFO( entry.path( ).filename( ).string( ) );
        size_t size = 0;
        std::unique_ptr<uint8_t[]> bytes(
            fs_utl::File::loadOriginalFile( entry.path( ).filename( ).string( ), size ) );
        REQUIRE( bytes );
        REQUIRE( size > 0 );
        ++count;
    }
    REQUIRE( count > 100 );
}

TEST_CASE( "Camera movement is independent of frame subdivision", "[P04]" )
{
    for ( const int fps : { 30, 60, 144 } )
    {
        for ( const int speed : { 60, 480, 1200 } )
        {
            fs_eng::CameraPan pan;
            int total = 0;
            for ( int frame = 0; frame < fps; ++frame )
            {
                const auto move =
                    pan.step( { 1, 0 }, (frame+1) * 1000 / fps - frame * 1000 / fps, speed );
                total += move.x;
                REQUIRE( move.y == 0 );
            }
            REQUIRE( std::abs( total - speed ) <= 1 );
            REQUIRE( pan.step( { 0, 0 }, 100, speed ).x == 0 );
            const auto diagonal = pan.step( { 1, 1 }, 100, speed );
            REQUIRE( diagonal.x == diagonal.y );
            REQUIRE( diagonal.x <= static_cast<int>( speed * 0.1 / std::sqrt( 2.0 ) ) );
        }
    }
}

TEST_CASE( "Completed temporary save replaces destination; failed replacement preserves it", "[C03]" )
{
    const std::filesystem::path folder = FS_TEST_ARTIFACTS "/atomic-save";
    std::filesystem::create_directories( folder );
    const auto target = (folder / "slot.fsg").string( );
    const auto temp = (folder / "slot.tmp").string( );
    std::ofstream( target ) << "old";
    REQUIRE_FALSE( fs_utl::File::replaceFile( (folder / "missing.tmp").string( ), target ) );
    std::string content;
    {
        std::ifstream in( target );
        in >> content;
    }
    REQUIRE( content == "old" );
    fs_utl::PortableFile file;
    file.open_to_overwrite( temp.c_str( ) );
    file.write32( 123 );
    REQUIRE( file.closeAfterWrite( ) );
    REQUIRE( fs_utl::File::replaceFile( temp, target ) );
    fs_utl::PortableFile read;
    read.open_to_read( target.c_str( ) );
    REQUIRE( read.read32( ) == 123 );
}

TEST_CASE( "Recycled listener handles remove the correct callback", "[P46]" )
{
    CallbackContainer<int> listeners( 1 );
    int a = 0;
    int b = 0;
    int c = 0;
    auto first = listeners.add_callback(
        [&]( int* )
        {
            ++a;
        } );
    listeners.add_callback(
        [&]( int* )
        {
            ++b;
        } );
    listeners.remove_callback( first );
    auto replacement = listeners.add_callback(
        [&]( int* )
        {
            ++c;
        } );
    listeners.remove_callback( first ); // stale generation must be ignored
    listeners.remove_callback( replacement );
    for ( auto& callback : listeners.callbacks )
    {
        callback( nullptr );
    }
    REQUIRE( a == 0 );
    REQUIRE( b == 1 );
    REQUIRE( c == 0 );
}

TEST_CASE( "RNC rejects incomplete input and malformed compressed streams", "[C01]" )
{
    std::vector<uint8_t> packed( 22 );
    std::vector<uint8_t> output( 32, 0x55 );
    packed[0] = 'R';
    packed[1] = 'N';
    packed[2] = 'C';
    packed[3] = 1;
    packed[7] = 16;
    packed[11] = 4;
    for ( size_t size = 0; size < 22; ++size )
    {
        size_t written = 99;
        REQUIRE( rnc::unpack( packed.data( ), size, output.data( ), output.size( ), written ) != rnc::kOk );
        REQUIRE( written == 0 );
    }
    size_t written = 99;
    REQUIRE( rnc::unpack( packed.data( ), packed.size( ), output.data( ), output.size( ), written ) !=
             rnc::kOk );
    REQUIRE( rnc::crc( packed.data( ), 0 ) == 0 );
    uint32_t rng = 0x12345678;
    for ( int sample = 0; sample < 2000; ++sample )
    {
        packed.resize( 18 + 2 + sample % 63 );
        packed[11] = static_cast<uint8_t>( packed.size( ) - 18 );
        for ( size_t i = 18; i < packed.size( ); ++i )
        {
            rng = rng * 1664525u + 1013904223u;
            packed[i] = static_cast<uint8_t>( rng >> 24 );
        }
        const auto crc = rnc::crc( packed.data( ) + 18, packed.size( ) - 18 );
        packed[14] = static_cast<uint8_t>( crc >> 8 );
        packed[15] = static_cast<uint8_t>( crc );
        output.assign( 32, 0x55 );
        written = 0;
        rnc::unpack( packed.data( ), packed.size( ), output.data( ), 16, written );
        REQUIRE( written <= 16 );
        for ( size_t i = 16; i < output.size( ); ++i )
        {
            REQUIRE( output[i] == 0x55 );
        }
    }
}

class TestAnimations : public fs_eng::AnimationManager
{
public:
    using AnimationManager::elements_;
    using AnimationManager::frames_;
};

TEST_CASE( "Custom animation parsing checks fields and wide indices", "[P27]" )
{
    const std::filesystem::path folder = FS_TEST_ARTIFACTS "/animation-input";
    std::filesystem::create_directories( folder );
    fs_utl::File::setOriginalDataFolder( folder.string( ) );
    std::ofstream( folder / "HELE-0.TXT" ) << "0 -2 3 f 0\n";
    std::ofstream( folder / "HFRA-0.TXT" ) << "0 64 48 0 0\n";
    std::ofstream( folder / "HSTA-0.TXT" ) << "0\n";
    TestAnimations animations;
    fs_eng::CustomFilesAnimationLoader loader;
    loader.loadAnimations( animations );
    REQUIRE( animations.elements_[0].off_x == -2 );
    REQUIRE( animations.frames_[0].width == 64 );
    for ( const auto* invalid :
          { "0 1", "0 1 2 f -1", "0 1 2 f 4294967296", "0 1 2 f 18446744073709551616" } )
    {
        std::ofstream( folder / "HELE-0.TXT" ) << invalid << '\n';
        REQUIRE_THROWS( loader.loadAnimations( animations ) );
        REQUIRE( animations.elements_.size( ) == 1 );
    }
}

class TestTiles : public fs_eng::TileManager
{
public:
    using TileManager::loadTile;
};

TEST_CASE( "Tile opacity includes the last row", "[C08]" )
{
    TestTiles tiles;
    std::vector<uint8_t> data( 6144 + 320, 255 );
    std::vector<uint8_t> types( 256, 5 );
    std::fill( data.begin( ), data.begin( ) + 6144, 0 );
    // First subtile occupies rows 32..47; its first encoded row becomes row 47.
    data[0] = 0;
    data[1] = 24;
    std::vector<uint8_t> pixels( 256 * 64 * 48 );
    tiles.loadTile( 0, data.data( ), types.data( ), pixels.data( ) );
    REQUIRE_FALSE( tiles.getTile( 0 )->notTransparent( ) );
    data[24] = 0;
    data[25] = 24;
    data[6144] = 127; // Only pixel (0,47) is opaque.
    tiles.loadTile( 1, data.data( ), types.data( ), pixels.data( ) );
    REQUIRE( tiles.getTile( 1 )->notTransparent( ) );
}

TEST_CASE( "Save listing rejects malformed indices and truncated names", "[C04]" )
{
    const std::filesystem::path folder = FS_TEST_ARTIFACTS "/save-indices";
    std::filesystem::create_directories( folder );
    fs_utl::File::upsertSaveDataFolder( folder.string( ) );
    for ( const auto* name : { "-1", "x", "0junk", "99999999999999999999999", "00", "09" } )
    {
        std::ofstream out( folder / (std::string( name ) + ".fsg"), std::ios::binary );
        out.put( 1 );
        out.put( 3 );
        std::string title( 31, '\0' );
        title.replace( 0, 4, "good" );
        out.write( title.data( ), title.size( ) );
    }
    std::vector<std::string> names( 10 );
    fs_utl::File::getGameSavedNames( names );
    REQUIRE( names[0] == "good" );
    REQUIRE( names[9] == "good" );
    for ( size_t i = 1; i < 9; ++i )
    {
        REQUIRE( names[i].empty( ) );
    }
    names.resize( 1 );
    REQUIRE_NOTHROW( fs_utl::File::getGameSavedNames( names ) );
    std::ofstream( folder / "00.fsg", std::ios::binary ).put( 1 );
    names[0] = "unchanged";
    fs_utl::File::getGameSavedNames( names );
    REQUIRE( names[0] == "unchanged" );
}

#include "../../game/menus/mapviewbounds.h"

TEST_CASE( "Zoom tile bounds cover every overlapping tile on all levels", "[P69]" )
{
    fs_eng::CameraZoom zoom;
    Point2D anchor{ 384, 200 };
    Point2D origin{ };
    zoom.change( -6, anchor, origin );
    for ( int level = 0; level < 7; ++level )
    {
        int visible = 0;
        for ( Point2D requested : { Point2D{ 0, 0 }, Point2D{ 2801, 1301 }, Point2D{ 4000, 500 },
                                    Point2D{ 1600, 2200 }, Point2D{ -180, -90 } } )
        {
            const auto view = zoom.renderOrigin( requested );
            const auto bounds = MapViewBounds::visible( view, zoom.width( ), zoom.height( ), 96, 96, 8 );
            for ( int z = 0; z <= 9; ++z )
            {
                for ( int y = 0; y < 96; ++y )
                {
                    for ( int x = 0; x < 96; ++x )
                    {
                        const int px = (96 + x - y) * 32;
                        const int py = (8 + x + y - z + 1) * 16;
                        if ( px + 128 < view.x || px - 128 >= view.x + zoom.width( ) || py + 128 < view.y ||
                             py - 128 >= view.y + zoom.height( ) )
                        {
                            continue;
                        }
                        ++visible;
                        REQUIRE( x >= bounds.minX );
                        REQUIRE( x <= bounds.maxX );
                        REQUIRE( y >= bounds.minY );
                        REQUIRE( y <= bounds.maxY );
                    }
                }
            }
        }
        REQUIRE( visible > 0 );
        zoom.change( 1, anchor, origin );
    }
}

TEST_CASE( "Zoomed out top right tiles extend past the former eight-row margin", "[P69]" )
{
    const Point2D origin{ 2800, 1300 };
    const auto bounds = MapViewBounds::visible( origin, 1022, 800, 96, 96, 8 );
    // Atlas anchor just inside the top-right corner, at Z=0.
    const int x = 48;
    const int y = 26;
    const int z = 0;
    const int px = (96 + x - y) * 32;
    const int py = (8 + x + y - z + 1) * 16;
    REQUIRE( px >= origin.x );
    REQUIRE( px < origin.x + 1022 );
    REQUIRE( py + 48 >= origin.y );
    REQUIRE( py < origin.y + 800 );
    REQUIRE( x >= bounds.minX );
    REQUIRE( x <= bounds.maxX );
    REQUIRE( y >= bounds.minY );
    REQUIRE( y <= bounds.maxY );
    const double oldDifference = origin.x / 32.0 - 97;
    const double oldSum = origin.y / 16.0 - 9;
    REQUIRE( y < int( (oldSum-oldDifference) / 2 ) - 8 );
}
