#include "core/gamecontroller.h"
#include "fs-utils/debug/debug.h"
#include "fs-kernel/model/ped.h"
#include "fs-utils/log/log.h"
#include <filesystem>
#include <format>
#include <stdexcept>

namespace
{

// Locate the test scenario save beside the executable.
std::filesystem::path testSavePath( )
{
    return fs_utl::DebugConsole::instance( ).scriptDirectory( ) / "test-level.save";
}

// Check whether the position is inside the test reset area.
bool inResetZone( fs_knl::Mission* mission )
{
    if ( !mission || !mission->testResetZone )
    {
        return false;
    }
    for ( size_t i = 0; i < mission->numPeds( ); ++i )
    {
        auto* ped = mission->ped( i );
        if ( ped->isOurAgent( ) && ped->isAlive( ) && ped->tileX( ) >= 40 && ped->tileX( ) < 44 &&
             ped->tileY( ) >= 40 && ped->tileY( ) < 44 )
        {
            return true;
        }
    }
    return false;
}
}

// Start the test scene from defaults or its saved scenario.
bool GameController::startTestLevel( bool loadSave )
{
    try
    {
        // Tile 2 is ground in COL01 but has no visible pixels. Prefer the
        // plain paved tile; alternate asset sets must also supply visible ground.
        uint8_t floor = 39;
        auto visibleGround = [&]( uint8_t id )
        {
            auto* tile = tileMgr_.getTile( id );
            return tile->type( ) == fs_eng::Tile::kGround && tile->notTransparent( );
        };
        if ( !visibleGround( floor ) )
        {
            floor = 0;
            for ( int id = 1; id < 256; ++id )
            {
                if ( visibleGround( static_cast<uint8_t>( id ) ) )
                {
                    floor = static_cast<uint8_t>( id );
                    break;
                }
            }
            if ( !floor )
            {
                throw std::runtime_error( "No visible ground tile available for test level" );
            }
        }
        auto scene = loadSave ? fs_knl::TestLevelScene::load( testSavePath( ) )
                              : fs_knl::TestLevelScene::defaults( floor );
        missionMgr_.loadTestLevel( scene );
        initialTestLevel_ = scene;
        insideTestResetZone_ = inResetZone( missionMgr_.mission( ) );
        Log::write( "INFO", "TestLevel",
                    loadSave ? "Test level loaded directly from test-level.save"
                             : "Generated test level: 256 tiles, 4 agents, 8 targets; no menus" );
        return true;
    }
    catch ( const std::exception& e )
    {
        Log::write( "ERROR", "TestLevel", e.what( ) );
        return false;
    }
}

// Dispatch a console command for the test scenario.
std::string GameController::testLevelCommand( const std::string& command,
                                              const std::vector<std::string>& args )
{
    auto* mission = missionMgr_.mission( );
    if ( !mission || !mission->isTestLevel( ) )
    {
        throw std::invalid_argument( "Start with --test-level to use test commands" );
    }
    if ( command == "test.move" || command == "test.shoot" )
    {
        if ( args.size( ) != (command == "test.move" ? 3u : 2u) )
        {
            throw std::invalid_argument( command == "test.move" ? "Usage: test.move ID tileX tileY"
                                                                : "Usage: test.shoot shooterID targetID" );
        }
        auto find = [&]( const std::string& value )
        {
            const int id = fs_utl::DebugInteger( value, 0, 65535 );
            for ( size_t i = 0; i < mission->numPeds( ); ++i )
            {
                if ( mission->ped( i )->id( ) == id && mission->ped( i )->isAlive( ) )
                {
                    return mission->ped( i );
                }
            }
            throw std::invalid_argument( "No living ped with this ID" );
        };
        auto* ped = find( args[0] );
        if ( command == "test.move" )
        {
            fs_knl::TilePoint point( fs_utl::DebugInteger( args[1], 0, mission->mmax_x_ - 1 ),
                                     fs_utl::DebugInteger( args[2], 0, mission->mmax_y_ - 1 ),
                                     ped->tileZ( ) );
            if ( !mission->getWalkable( point ) )
            {
                throw std::invalid_argument( "Destination is not walkable" );
            }
            ped->addActionWalk( point, false );
        }
        else
        {
            auto* target = find( args[1] );
            fs_knl::WorldPoint point( target->position( ) );
            point.z += target->sizeZ( ) >> 1;
            if ( ped->addActionShootAt( point ) == fs_knl::ShootAction::kShootActionNotAdded )
            {
                throw std::invalid_argument( "Shooter has no ready shooting weapon" );
            }
        }
        return command + " issued";
    }
    if ( command == "test.ai" || command == "test.reset_zone" )
    {
        if ( args.size( ) != 1 || (args[0] != "on" && args[0] != "off") )
        {
            throw std::invalid_argument( "Use on or off" );
        }
        const bool enabled = args[0] == "on";
        if ( command == "test.ai" )
        {
            for ( size_t i = 0; i < mission->numPeds( ); ++i )
            {
                auto* ped = mission->ped( i );
                if ( ped->isOurAgent( ) )
                {
                    continue;
                }
                ped->behaviour( ).setEnabled( enabled );
                if ( !enabled )
                {
                    ped->destroyUseWeaponAction( );
                    ped->stop( );
                    // Accepted hits apply damage after recoil; turning AI off must not erase them.
                    if ( !ped->isCurrentActionOfType( fs_knl::Action::kActTypeHit ) )
                    {
                        ped->destroyAllActions( );
                        if ( ped->isAlive( ) )
                        {
                            ped->switchActionStateTo( fs_knl::PedInstance::pa_smStanding );
                            ped->playStandOrWalkAnimation( );
                        }
                    }
                }
            }
        }
        else
        {
            mission->testResetZone = enabled;
            insideTestResetZone_ = inResetZone( mission );
        }
        return command + " " + args[0];
    }
    if ( !args.empty( ) )
    {
        throw std::invalid_argument( "This test command takes no arguments" );
    }
    if ( command == "test.save" )
    {
        auto scene = fs_knl::TestLevelScene::capture( *mission );
        scene.save( testSavePath( ) );
        return "Test scenario saved: " + testSavePath( ).string( );
    }
    if ( pendingTestLevel_ )
    {
        throw std::invalid_argument( "A test-level reload is already queued" );
    }
    if ( command == "test.load" )
    {
        pendingTestLevel_ = fs_knl::TestLevelScene::load( testSavePath( ) );
        testReloadUpdatesBaseline_ = true;
    }
    else if ( command == "test.reset" )
    {
        if ( !initialTestLevel_ )
        {
            throw std::invalid_argument( "Missing initial test scenario" );
        }
        pendingTestLevel_ = *initialTestLevel_;
        testReloadUpdatesBaseline_ = false;
    }
    else
    {
        throw std::invalid_argument( "Unknown test command" );
    }
    return command + " queued";
}

// Rebuild the test scene from the pending scenario.
bool GameController::applyTestLevelReload( )
{
    if ( !pendingTestLevel_ )
    {
        return true;
    }
    try
    {
        missionMgr_.loadTestLevel( *pendingTestLevel_ );
        if ( testReloadUpdatesBaseline_ )
        {
            initialTestLevel_ = *pendingTestLevel_;
        }
        pendingTestLevel_.reset( );
        insideTestResetZone_ = inResetZone( missionMgr_.mission( ) );
        Log::write( "INFO", "TestLevel", "Test scenario restored; action queues restarted" );
        return true;
    }
    catch ( const std::exception& e )
    {
        pendingTestLevel_.reset( );
        Log::write( "ERROR", "TestLevel", e.what( ) );
        return false;
    }
}

// Check the reset area after advancing the test scene.
void GameController::updateTestLevelResetZone( )
{
    if ( !missionMgr_.mission( ) || !missionMgr_.mission( )->isTestLevel( ) )
    {
        return;
    }
    const bool inside = inResetZone( missionMgr_.mission( ) );
    if ( inside && !insideTestResetZone_ && !pendingTestLevel_ && initialTestLevel_ )
    {
        pendingTestLevel_ = *initialTestLevel_;
        testReloadUpdatesBaseline_ = false;
        Log::write( "INFO", "TestLevel", "Reset zone entered" );
    }
    insideTestResetZone_ = inside;
}
