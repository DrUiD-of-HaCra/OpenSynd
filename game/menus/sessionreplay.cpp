// SPDX-License-Identifier: GPL-3.0-or-later
#include "gameplaymenu.h"
#include "core/gamecontroller.h"
#include "core/sessionconfig.h"
#include "core/sessionstate.h"
#include "core/savevalidation.h"
#include "menus/gamemenuid.h"
#include "fs-utils/log/log.h"
#include <map>
#include <cmath>
#include <fstream>
#include <utility>

namespace
{

// Convert recorded coordinates to a mission world point.
fs_knl::WorldPoint world( int64_t x, int64_t y, int64_t z )
{
    fs_knl::WorldPoint point;
    point.x = int( x );
    point.y = int( y );
    point.z = int( z );
    return point;
}

// Check the recorded command names and operands before playback.
void validateEvents( const fs_utl::SessionTape& tape )
{
    const auto initial = tape.directory / "initial.fsg";
    if ( std::filesystem::file_size( initial ) > 16 * 1024 * 1024 )
    {
        throw std::runtime_error( "Initial campaign exceeds size limit" );
    }
    std::ifstream file( initial, std::ios::binary );
    std::string bytes( (std::istreambuf_iterator<char>( file )), { } );
    if ( !validateCampaignSave( bytes ) )
    {
        throw std::runtime_error( "Invalid initial campaign" );
    }
    static const std::map<std::string, size_t> arities = {
        { "config", 37 }, { "initial", 4 },        { "tick", 1 },    { "check", 1 },  { "ipa", 5 },
        { "suicide", 2 }, { "weapon", 4 },         { "holster", 2 }, { "pickup", 4 }, { "follow", 3 },
        { "vehicle", 4 }, { "hijack", 3 },         { "move", 10 },   { "drive", 10 }, { "shoot", 5 },
        { "panic", 2 },   { "drop", 4 },           { "stop", 2 },    { "aim", 6 },    { "panic_shoot", 6 },
        { "release", 2 }, { "release_cancel", 2 }, { "end", 3 } };
    bool haveInitial = false;
    bool needCheck = false;
    for ( const auto& e : tape.events )
    {
        auto it = arities.find( e.name );
        if ( it == arities.end( ) || e.values.size( ) != it->second )
        {
            throw std::runtime_error( "Unknown or malformed session event: " + e.name );
        }
        if ( needCheck && e.name != "check" )
        {
            throw std::runtime_error( "Missing tick checksum" );
        }
        if ( e.name == "config" )
        {
            auto old = sessionConfiguration( );
            applySessionConfiguration( e.values );
            applySessionConfiguration( old );
        }
        else if ( e.name == "initial" )
        {
            if ( haveInitial || e.values[0] < 1 || e.values[0] > 255 || e.values[1] < 0 || e.values[1] > 255 )
            {
                throw std::runtime_error( "Invalid initial mission" );
            }
            haveInitial = true;
        }
        else
        {
            if ( !haveInitial )
            {
                throw std::runtime_error( "Session lacks initial state" );
            }
            if ( e.name == "tick" )
            {
                if ( e.values[0] < 1 || e.values[0] > 60000 )
                {
                    throw std::runtime_error( "Invalid simulation dt" );
                }
                needCheck = true;
            }
            else if ( e.name == "check" )
            {
                if ( !needCheck )
                {
                    throw std::runtime_error( "Unexpected checksum" );
                }
                needCheck = false;
            }
            else
            {
                if ( e.values[0] < 0 || e.values[0] > 15 || e.values[1] < 0 || e.values[1] > 3 ||
                     (e.values[0] && !(e.values[0] & (int64_t{ 1 } << e.values[1]))) )
                {
                    throw std::runtime_error( "Invalid command selection" );
                }
                for ( size_t i = 2; i < e.values.size( ); ++i )
                {
                    if ( e.values[i] < -65536 || e.values[i] > 65536 )
                    {
                        throw std::runtime_error( "Command argument out of range" );
                    }
                }
            }
        }
    }
    if ( !haveInitial || needCheck || tape.events.empty( ) || tape.events.front( ).name != "config" )
    {
        throw std::runtime_error( "Incomplete initial state or tick" );
    }
}
}

// Register the mission recording and playback console commands.
void GameplayMenu::registerSessionCommands( )
{
    auto& console = fs_utl::DebugConsole::instance( );
    console.registerCommand(
        "debug.record", "debug.record [stop|status]: save this campaign mission from its start",
        [this]( const auto& args )
        {
            auto& tape = fs_utl::SessionTape::instance( );
            if ( args.size( ) > 1 )
            {
                throw std::invalid_argument( "Usage: debug.record [stop|status]" );
            }
            if ( !args.empty( ) && args[0] == "status" )
            {
                return std::string( tape.playing        ? "REPLAY "
                                    : tape.recording( ) ? "RECORDING "
                                                        : "BUFFERING " ) +
                       tape.directory.string( ) + " events=" + std::to_string( tape.events.size( ) ) + " " +
                       tape.error;
            }
            if ( !args.empty( ) && args[0] == "stop" )
            {
                tape.finish( );
                return std::string( "Recording closed: " ) + tape.directory.string( );
            }
            if ( !args.empty( ) )
            {
                throw std::invalid_argument( "Usage: debug.record [stop|status]" );
            }
            if ( !mission_ || mission_->isTestLevel( ) )
            {
                throw std::runtime_error( "Session recording currently requires a campaign mission" );
            }
            return "Recording from mission start: " + tape.record( );
        } );
    console.registerCommand(
        "debug.replay",
        "debug.replay <session-N|directory|again|step|loop|status|stop>: replay commands; Esc exits",
        [this]( const auto& args )
        {
            auto& tape = fs_utl::SessionTape::instance( );
            if ( args.size( ) != 1 )
            {
                throw std::invalid_argument(
                    "Usage: debug.replay <session-N|directory|again|step|loop|status|stop>" );
            }
            if ( args[0] == "status" )
            {
                return std::string( tape.playing ? (tape.ended ? "REPLAY FINISHED " : "REPLAY ")
                                                 : "NO REPLAY " ) +
                       "ticks=" + std::to_string( replayTicks_ ) +
                       " events=" + std::to_string( tape.cursor ) + "/" +
                       std::to_string( tape.events.size( ) ) + " " + tape.error;
            }
            if ( args[0] == "step" || args[0] == "loop" )
            {
                if ( !tape.playing )
                {
                    throw std::runtime_error( "No replay is active" );
                }
                if ( args[0] == "step" )
                {
                    paused_ = true;
                    replayStepRequested_ = true;
                    return std::string( "One simulation tick queued; close console" );
                }
                replayLoop_ = !replayLoop_;
                return std::string( "Replay loop " ) + (replayLoop_ ? "on" : "off");
            }
            if ( args[0] == "stop" )
            {
                if ( !tape.playing )
                {
                    throw std::runtime_error( "No replay is active" );
                }
                stopReplayRequested_ = true;
                return std::string( "Replay exit queued" );
            }
            if ( !mission_ || mission_->isTestLevel( ) )
            {
                throw std::runtime_error( "Open a campaign mission before replaying" );
            }
            if ( !tape.playing && !std::filesystem::exists( tape.directory / "initial.fsg" ) )
            {
                throw std::runtime_error( "Missing current mission preparation; cannot safely enter replay" );
            }
            auto folder = args[0] == "again" ? tape.directory : std::filesystem::path( args[0] );
            if ( folder.is_relative( ) )
            {
                folder = fs_utl::DebugConsole::instance( ).storageDirectory( ) / "sessions" / folder;
            }
            fs_utl::SessionTape candidate;
            candidate.load( folder );
            validateEvents( candidate );
            if ( !std::filesystem::exists( folder / "initial.fsg" ) )
            {
                throw std::runtime_error( "Missing initial.fsg" );
            }
            pendingReplay_ = folder;
            return std::string(
                "Replay queued; close console. Recording progress is not settled into the campaign." );
        } );
    console.registerCommand(
        "debug.replay.speed", "debug.replay.speed <0.1..16>: replay presentation rate, original dt unchanged",
        [this]( const auto& args )
        {
            if ( args.size( ) != 1 )
            {
                throw std::invalid_argument( "Usage: debug.replay.speed <0.1..16>" );
            }
            size_t used = 0;
            double speed = std::stod( args[0], &used );
            if ( used != args[0].size( ) || !std::isfinite( speed ) || speed < 0.1 || speed > 16 )
            {
                throw std::invalid_argument( "Replay speed must be 0.1..16" );
            }
            replaySpeed_ = speed;
            return "Replay speed = " + std::to_string( speed );
        } );
}

// Apply a pending recording or replay request.
bool GameplayMenu::processSessionRequest( )
{
    auto& tape = fs_utl::SessionTape::instance( );
    if ( stopReplayRequested_ )
    {
        stopReplayRequested_ = false;
        replayLoop_ = replayStepRequested_ = false;
        pendingReplay_.clear( );
        handleLeave( );
        tape.playing = false;
        tape.active = false;
        if ( !returnConfiguration_.empty( ) )
        {
            applySessionConfiguration( returnConfiguration_ );
        }
        if ( !returnCampaign_.empty( ) && !g_gameCtrl.restoreSessionCampaign( returnCampaign_ ) )
        {
            Log::write( "ERROR", "Session",
                        "Could not restore pre-replay preparation; saved campaign files remain unchanged" );
        }
        returnCampaign_.clear( );
        returnConfiguration_.clear( );
        menu_manager_->gotoMenu( fs_game_menus::kMenuIdMain );
        return true;
    }
    if ( tape.playing && tape.ended && tape.error.empty( ) && replayLoop_ && !paused_ &&
         !fs_utl::DebugConsole::instance( ).open )
    {
        pendingReplay_ = tape.directory;
    }
    if ( pendingReplay_.empty( ) || fs_utl::DebugConsole::instance( ).open )
    {
        return false;
    }
    const auto folder = std::exchange( pendingReplay_, { } );
    try
    {
        // Validate the complete file before destroying the current mission.
        fs_utl::SessionTape candidate;
        candidate.load( folder );
        validateEvents( candidate );
        if ( !tape.playing )
        {
            returnCampaign_ = tape.directory / "initial.fsg";
            returnConfiguration_ = sessionConfiguration( );
        }
        tape.finish( );
        handleLeave( );
        tape.load( folder );
        applySessionConfiguration( tape.events.front( ).values );
        tape.cursor = 1;
        if ( !g_gameCtrl.loadSessionCampaign( folder ) )
        {
            throw std::runtime_error( "Failed to load initial campaign/mission" );
        }
        replayTimeBudget_ = 0;
        replayTicks_ = 0;
        handleBeforeShow( );
        paused_ = false;
        Log::write( "INFO", "Session", "Replay started: " + folder.string( ) );
    }
    catch ( const std::exception& error )
    {
        tape.fail( error.what( ) );
        Log::write( "ERROR", "Session", tape.error );
        if ( !mission_ )
        {
            stopReplayRequested_ = true;
            return processSessionRequest( );
        }
    }
    return true;
}

// Dispatch a command from the recorded session.
void GameplayMenu::applySessionEvent( const fs_utl::SessionEvent& e )
{
    const auto& v = e.values;
    if ( e.name == "config" )
    {
        applySessionConfiguration( v );
        return;
    }
    if ( e.name == "initial" )
    {
        if ( v[0] != mission_->sourceMissionId( ) || v[1] != mission_->sourcePaletteId( ) ||
             uint64_t( v[2] ) != sessionStateHash( mission_ ) ||
             uint64_t( v[3] ) != sessionMapHash( mission_ ) )
        {
            throw std::runtime_error( "Initial state differs (build, data, loadout or RNG)" );
        }
        return;
    }
    if ( e.name == "check" )
    {
        const auto actual = sessionStateHash( mission_ );
        if ( uint64_t( v[0] ) != actual )
        {
            throw std::runtime_error( "DESYNC tick=" + std::to_string( replayTicks_ ) + " expected=" +
                                      std::to_string( v[0] ) + " actual=" + std::to_string( actual ) +
                                      " mission=" + std::to_string( mission_->sourceMissionId( ) ) +
                                      " elapsed_ms=" + std::to_string( mission_->stats( )->missionDuration( ) ) +
                                      " (verify recording version, data and settings)" );
        }
        return;
    }
    selection_.restoreReplaySelection( size_t( v[0] ), size_t( v[1] ) );
    auto ped = [&]( int64_t id )
    {
        for ( size_t i = 0; i < mission_->numPeds( ); ++i )
        {
            if ( mission_->ped( i )->id( ) == id )
            {
                return mission_->ped( i );
            }
        }
        throw std::runtime_error( "Missing replay ped " + std::to_string( id ) );
    };
    auto vehicle = [&]( int64_t id )
    {
        for ( size_t i = 0; i < mission_->numVehicles( ); ++i )
        {
            if ( mission_->vehicle( i )->id( ) == id )
            {
                return mission_->vehicle( i );
            }
        }
        throw std::runtime_error( "Missing replay vehicle " + std::to_string( id ) );
    };
    const auto flag = [&]( size_t index )
    {
        if ( v[index] != 0 && v[index] != 1 )
        {
            throw std::runtime_error( "Invalid command flag" );
        }
        return v[index] != 0;
    };
    if ( e.name == "move" || e.name == "drive" )
    {
        if ( e.name == "move" &&
             (v[2] < 0 || v[2] >= mission_->mmax_x_ || v[3] < 0 || v[3] >= mission_->mmax_y_ || v[4] < 0 ||
               v[4] >= mission_->mmax_z_ || v[5] < 0 || v[5] > 255 || v[6] < 0 || v[6] > 255 || v[7] < 0 ||
               v[7] > 127) )
        {
            throw std::runtime_error( "Invalid move destination" );
        }
        fs_knl::TilePoint point{ int( v[2] ), int( v[3] ), int( v[4] ),
                                 int( v[5] ), int( v[6] ), int( v[7] ) };
        if ( e.name == "move" )
        {
            selection_.moveTo( point, flag( 8 ), flag( 9 ) );
        }
        else
        {
            selection_.moveVehiclesTo( point, flag( 8 ), flag( 9 ) );
        }
    }
    else if ( e.name == "shoot" )
    {
        selection_.shootAt( world( v[2], v[3], v[4] ) );
        isPlayerShooting_ = true;
    }
    else if ( e.name == "aim" )
    {
        ped( v[2] )->updateShootingTarget( world( v[3], v[4], v[5] ) );
    }
    else if ( e.name == "panic_shoot" )
    {
        ped( v[2] )->addActionShootAt( world( v[3], v[4], v[5] ) );
        isPlayerShooting_ = true;
    }
    else if ( e.name == "stop" )
    {
        stopShootingEvent( );
    }
    else if ( e.name == "release" )
    {
        stopShootingAfterTick_ = true;
    }
    else if ( e.name == "release_cancel" )
    {
        stopShootingAfterTick_ = false;
    }
    else if ( e.name == "panic" )
    {
        selection_.preparePanicWeapons( );
    }
    else if ( e.name == "follow" )
    {
        selection_.followPed( ped( v[2] ) );
    }
    else if ( e.name == "vehicle" )
    {
        selection_.enterOrLeaveVehicle( vehicle( v[2] ), flag( 3 ) );
    }
    else if ( e.name == "hijack" )
    {
        selection_.hijackVehicle( dynamic_cast<fs_knl::GenericCar*>( vehicle( v[2] ) ) );
    }
    else if ( e.name == "pickup" )
    {
        if ( v[2] < 0 || size_t( v[2] ) >= mission_->numWeaponsOnGround( ) )
        {
            throw std::runtime_error( "Missing replay ground weapon" );
        }
        selection_.pickupWeapon( mission_->weaponOnGround( size_t( v[2] ) ), flag( 3 ) );
    }
    else if ( e.name == "weapon" || e.name == "drop" )
    {
        if ( !selection_.leader( ) || v[2] < 0 || size_t( v[2] ) >= selection_.leader( )->numWeapons( ) )
        {
            throw std::runtime_error( "Missing replay inventory slot" );
        }
        if ( e.name == "weapon" )
        {
            selection_.selectWeaponFromLeader( uint8_t( v[2] ), flag( 3 ) );
        }
        else
        {
            selection_.leader( )->addActionPutdown( uint8_t( v[2] ), flag( 3 ) );
        }
    }
    else if ( e.name == "holster" )
    {
        if ( !selection_.leader( ) || !selection_.leader( )->selectedWeapon( ) )
        {
            throw std::runtime_error( "No selected weapon to holster" );
        }
        selection_.deselectWeaponOfSameCategory( selection_.leader( )->selectedWeapon( )->getClass( ) );
    }
    else if ( e.name == "ipa" )
    {
        if ( v[2] < 0 || v[2] > 3 || v[3] < 0 || v[3] > 2 || v[4] < 0 || v[4] > 100 )
        {
            throw std::runtime_error( "Invalid IPA command" );
        }
        selection_.setIPAFromAgent( size_t( v[2] ), IPAStim::IPAType( v[3] ), uint8_t( v[4] ) );
    }
    else if ( e.name == "suicide" )
    {
        selection_.selfDestructActive( mission_ );
    }
    else if ( e.name == "end" )
    {
        if ( v[2] != fs_knl::Mission::kMissionStatusCompleted &&
             v[2] != fs_knl::Mission::kMissionStatusFailed )
        {
            throw std::runtime_error( "Invalid mission result" );
        }
        mission_->endWithStatus( static_cast<fs_knl::Mission::Status>( v[2] ) );
    }
}

// Advance playback and compare the resulting state hash.
void GameplayMenu::replaySessionTick( uint32_t elapsed )
{
    auto& tape = fs_utl::SessionTape::instance( );
    const bool singleStep = std::exchange( replayStepRequested_, false );
    if ( tape.ended )
    {
        return;
    }
    replayTimeBudget_ =
        singleStep ? 60000.0 : std::min( replayTimeBudget_ + elapsed * replaySpeed_, 60000.0 );
    size_t ticks = 0;
    try
    {
        tape.applying = true;
        while ( tape.cursor < tape.events.size( ) )
        {
            const auto& event = tape.events[tape.cursor];
            if ( event.name == "tick" )
            {
                if ( replayTimeBudget_ < event.values[0] || ticks >= (singleStep ? 1u : 64u) )
                {
                    break;
                }
                replayTimeBudget_ -= event.values[0];
                tape.inTick = true;
                advanceSessionSimulation( uint32_t( event.values[0] ) );
                tape.inTick = false;
                ++replayTicks_;
                ++ticks;
            }
            else
            {
                applySessionEvent( event );
            }
            ++tape.cursor;
        }
        if ( tape.cursor == tape.events.size( ) )
        {
            tape.ended = true;
            Log::write( "INFO", "Session",
                        "Replay COMPLETE: " + std::to_string( replayTicks_ ) +
                            " ticks verified; debug.replay again to repeat" );
        }
    }
    catch ( const std::exception& error )
    {
        tape.fail( error.what( ) );
        paused_ = true;
        Log::write( "ERROR", "Session", tape.error );
    }
    tape.applying = false;
    tape.inTick = false;
    if ( singleStep )
    {
        replayTimeBudget_ = 0;
    }
}
