#include <filesystem>
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <new>
#include "core/gamecontroller.h"
#include "core/gamesession.h"
#include "core/savevalidation.h"
#include "core/regionweather.h"
#include "fs-engine/appcontext.h"
#include "fs-utils/io/file.h"
#include "fs-utils/debug/debug.h"
#include "fs-kernel/model/ped.h"

// Test-only replacement: fail one selected nothrow array allocation.
// Successful allocations still use the standard matching new[]/delete[].
static int failArrayAllocationAfter = -1;

// Provide the allocation hook for the campaign failure case.
void* operator new[]( std::size_t size, const std::nothrow_t& ) noexcept
{
    if ( failArrayAllocationAfter == 0 )
    {
        failArrayAllocationAfter = -1;
        return nullptr;
    }
    if ( failArrayAllocationAfter > 0 )
    {
        --failArrayAllocationAfter;
    }
    try
    {
        return ::operator new[]( size );
    }
    catch ( ... )
    {
        return nullptr;
    }
}

class NavigationFailureMission : public fs_knl::Mission
{
public:

    // Create the mission used to exercise navigation failure.
    NavigationFailureMission( ) : Mission( LevelData::MapInfos{ }, nullptr )
    {
        mmax_x_ = 1;
        mmax_y_ = 1;
        mmax_z_ = 1;
    }
};

class RecruitmentPed : public fs_knl::PedInstance
{
public:
    using PedInstance::PedInstance;

    // Mark the fixture pedestrian as persuaded.
    void persuade( )
    {
        setDescStateMasks( pd_smControlled );
    }
};

class RecruitmentMission : public fs_knl::Mission
{
public:

    // Build the mission fixture for recruitment checks.
    RecruitmentMission( Status status, bool captured = true ) : Mission( LevelData::MapInfos{ }, nullptr )
    {
        stats( )->init( 0 );
        if ( captured )
        {
            stats( )->incrAgentCaptured( );
        }
        status_ = status;
    }

    // Add a potential recruit with the specified state.
    void candidate( uint16_t id, bool controlled, bool dead, bool agent = true )
    {
        auto* ped = new RecruitmentPed(
            id, nullptr, agent ? fs_knl::PedInstance::kPedTypeAgent : fs_knl::PedInstance::kPedTypeCivilian,
            false, 100 );
        ped->setObjGroupDef( agent ? fs_knl::PedInstance::og_dmAgent : fs_knl::PedInstance::og_dmCivilian );
        ped->setHealth( dead ? 0 : 16 );
        if ( controlled )
        {
            ped->persuade( );
        }
        addPed( ped );
    }
};

// Reject a failed precondition with the supplied diagnostic.
static void require( bool ok, const char* message )
{
    if ( !ok )
    {
        throw std::runtime_error( message );
    }
}

// Verify that weather settings survive saving and loading.
static void weatherSettingsRoundtrip( )
{
    const auto dir = std::filesystem::path( FS_TEST_ARTIFACTS ) / "weather-settings";
    std::filesystem::create_directories( dir );
    std::ofstream( dir / "freesynd.ini" )
        << "freesynd_data_dir = " FS_TEST_DATA "\ndata_dir = " FS_TEST_DATA "\n";
    std::ofstream( dir / "user.conf" ) << "language = 4\ncustom_marker = 99\n";
    {
        fs_eng::AppContext context;
        context.readConfiguration( dir.string( ), dir.string( ) );
        require( context.weatherEnabled( ), "weather defaults ON with older user.conf" );
        context.updateWeatherEnabled( false );
        require( !fs_utl::DebugConsole::instance( ).environment.weatherEffects,
                 "weather OFF reaches renderer settings" );
        ConfigFile saved( (dir / "user.conf").string( ) );
        require( !saved.read( "weather", true ) && saved.read( "custom_marker", 0 ) == 99,
                 "weather saves without discarding other settings" );
    }
    {
        fs_eng::AppContext context;
        context.readConfiguration( dir.string( ), dir.string( ) );
        require( !context.weatherEnabled( ), "weather OFF survives fresh application context" );
        require( !fs_utl::DebugConsole::instance( ).environment.weatherEffects,
                 "reloaded weather OFF reaches renderer settings" );
        std::filesystem::create_directory( dir / "user.conf.tmp" );
        bool failed = false;
        try
        {
            context.updateWeatherEnabled( true );
        }
        catch ( const std::exception& )
        {
            failed = true;
        }
        require( failed && !context.weatherEnabled( ), "failed setting save preserves active weather OFF" );
        std::filesystem::remove( dir / "user.conf.tmp" );
        context.updateWeatherEnabled( true );
    }
}

// Run the campaign regression checks.
int main( )
{
    try
    {
        weatherSettingsRoundtrip( );
        for ( int allocation = 0; allocation < 3; ++allocation )
        {
            NavigationFailureMission mission;
            failArrayAllocationAfter = allocation;
            require( !mission.setSurfaces( ), "failed navigation allocation" );
            require( failArrayAllocationAfter == -1, "selected allocation failed" );
            require( !mission.mtsurfaces_ && !mission.mdpoints_ && !mission.mdpoints_cp_,
                     "partial navigation buffers released" );
        }
        fs_utl::File::setFreesyndDataFolder( FS_TEST_DATA );
        fs_utl::File::upsertSaveDataFolder( FS_TEST_ARTIFACTS "/campaign" );
        fs_eng::AppContext context;
        GameController controller;
        require( controller.reset( ), "reset" );
        for ( int i = 0; i < 50; ++i )
        {
            require( region_weather::regions[i].mission == g_Session.getBlock( i ).mis_id,
                     "weather matches campaign geography" );
        }
        // Deterministic checkpoint/history tests in their own local directory.
        const auto checkpointDir = std::filesystem::path( FS_TEST_ARTIFACTS ) / "checkpoint";
        std::filesystem::create_directories( checkpointDir );
        for ( const auto& entry : std::filesystem::directory_iterator( checkpointDir ) )
        {
            if ( entry.is_regular_file( ) )
            {
                std::filesystem::remove( entry.path( ) );
            }
        }
        fs_utl::File::upsertSaveDataFolder( checkpointDir.string( ) );
        require( !controller.hasContinue( ), "no continue without save" );
        g_Session.setSelectedBlockId( 12 );
        g_Session.setCompanyName( "Checkpoint Co" );
        g_Session.setMoney( 1000 );
        const auto firstAgent = controller.agents( ).squadMember( 0 )->getId( );
        const auto firstWeapons = controller.agents( ).squadMember( 0 )->numWeapons( );
        require( controller.saveMissionCheckpoint( ), "first checkpoint" );
        require( controller.hasContinue( ) && controller.hasAutosave( 0 ), "continue offered" );
        g_Session.setMoney( 2000 );
        require( controller.saveMissionCheckpoint( ), "second checkpoint" );
        g_Session.setMoney( 3000 );
        require( controller.saveMissionCheckpoint( ), "third checkpoint" );
        g_Session.setMoney( 4000 );
        require( controller.saveMissionCheckpoint( ), "fourth checkpoint bounded history" );
        require( controller.loadAutosave( 2 ), "load oldest retained checkpoint" );
        require( g_Session.getMoney( ) == 2000, "oldest retained is second of four" );
        require( g_Session.getSelectedBlockId( ) == 12 &&
                     std::string( g_Session.getCompanyName( ) ) == "Checkpoint Co",
                 "region and company restored" );
        require( controller.agents( ).squadMember( 0 )->getId( ) == firstAgent &&
                     controller.agents( ).squadMember( 0 )->numWeapons( ) == firstWeapons,
                 "squad and equipment restored" );
        require( controller.resumesMission( ), "checkpoint resumes mission preparation" );
        g_Session.setMoney( 4500 ); // preparation edits must survive the next deployment
        require( controller.saveMissionCheckpoint( ),
                 "accept preparation persists changed state and rotates history" );
        require( !controller.resumesMission( ), "resume marker consumed" );
        require( controller.continueGame( ) && g_Session.getMoney( ) == 4500,
                 "continue picks current checkpoint" );
        require( controller.saveMissionCheckpoint( ), "consume current resume" );
        // Failure at the pending write cannot destroy current autosave.
        std::filesystem::create_directory( checkpointDir / "autosave0.fsg.pending.tmp" );
        g_Session.setMoney( 9000 );
        require( !controller.saveMissionCheckpoint( ), "failed write reported" );
        require( controller.loadAutosave( 0 ) && g_Session.getMoney( ) == 4500,
                 "failed write preserves previous checkpoint" );
        std::filesystem::remove( checkpointDir / "autosave0.fsg.pending.tmp" );
        require( controller.saveMissionCheckpoint( ), "consume resume before settlement" );
        g_Session.setMoney( 5000 );
        require( controller.saveCampaignCheckpoint( ), "post-mission checkpoint" );
        require( controller.continueGame( ) && g_Session.getMoney( ) == 5000 && !controller.resumesMission( ),
                 "settled campaign resumes strategic map" );
        std::ofstream( checkpointDir / "autosave0.fsg", std::ios::binary | std::ios::trunc ) << "broken";
        require( controller.continueGame( ) && g_Session.getMoney( ) == 4500,
                 "corrupt latest falls back to valid history" );
        require( !controller.loadAutosave( -1 ) && !controller.loadAutosave( 3 ), "history index guard" );
        g_Session.setMoney( 6000 );
        require( controller.saveGameToFile( 0, "manual newest" ), "manual save alongside history" );
        std::string manualPath;
        fs_utl::File::getFullPathForSaveSlot( 0, manualPath );
        std::filesystem::last_write_time( manualPath, std::filesystem::file_time_type::clock::now( ) +
                                                          std::chrono::seconds( 5 ) );
        require( controller.continueGame( ) && g_Session.getMoney( ) == 6000 && !controller.resumesMission( ),
                 "newer manual save resumes campaign" );
        std::vector<std::string> names( 10 );
        fs_utl::File::getGameSavedNames( names );
        require( names[0] == "manual newest", "1.4 names visible; autosaves do not occupy manual slots" );
        fs_utl::File::upsertSaveDataFolder( FS_TEST_ARTIFACTS "/campaign" );
        require( controller.reset( ), "reset after checkpoint tests" );
        g_Session.setMoney( 1234567 );
        g_Session.setCompanyName( "Roundtrip" );
        g_Session.addElapsedTime( 123456 );
        auto timeBefore = g_Session.currentTime( );
        for ( int i = 8; i < 18; ++i )
        {
            require( controller.agents( ).createAgent( false ) != nullptr, "full roster" );
        }
        require( controller.saveGameToFile( 0, "regression" ), "save" );
        std::string path;
        fs_utl::File::getFullPathForSaveSlot( 0, path );
        std::ifstream input( path, std::ios::binary );
        std::string bytes( (std::istreambuf_iterator<char>( input )), { } );
        input.close( );
        require( validateCampaignSave( bytes ), "validate real save" );
        auto legacy = bytes;
        legacy[1] = 3;
        legacy.resize( legacy.size( ) - 2 );
        require( validateCampaignSave( legacy ), "1.3 layout remains accepted" );
        auto badRegion = bytes;
        badRegion[badRegion.size( ) - 2] = 50;
        require( !validateCampaignSave( badRegion ), "invalid checkpoint region rejected" );
        auto badDestination = bytes;
        badDestination.back( ) = 2;
        require( !validateCampaignSave( badDestination ), "invalid checkpoint destination rejected" );
        g_Session.setMoney( 42 );
        require( controller.loadGameFromFile( 0 ), "load" );
        require( g_Session.getMoney( ) == 1234567, "money roundtrip" );
        auto timeAfter = g_Session.currentTime( );
        require( timeAfter.currentYear( ) == timeBefore.currentYear( ) &&
                     timeAfter.currentDay( ) == timeBefore.currentDay( ) &&
                     timeAfter.currentHour( ) == timeBefore.currentHour( ),
                 "calendar roundtrip" );
        for ( uint8_t i = 0; i < 18; ++i )
        {
            require( controller.agents( ).agent( i ) != nullptr, "roster roundtrip" );
        }
        for ( size_t length : { size_t( 0 ), size_t( 2 ), bytes.size( ) / 2, bytes.size( ) - 1 } )
        {
            std::ofstream broken( path, std::ios::binary | std::ios::trunc );
            broken.write( bytes.data( ), static_cast<std::streamsize>( length ) );
            broken.close( );
            require( !controller.loadGameFromFile( 0 ), "reject truncation" );
            require( g_Session.getMoney( ) == 1234567, "preserve session" );
        }
        require( !controller.saveGameToFile( -1, "invalid" ), "slot guard" );
        require( controller.reset( ), "sparse roster reset" );
        controller.agents( ).setSquadMember( 0, controller.agents( ).agent( 4 ) );
        controller.agents( ).destroyAgentSlot( 0 );
        require( controller.saveGameToFile( 0, "sparse reserve" ), "save sparse reserve" );
        require( controller.loadGameFromFile( 0 ), "load sparse reserve" );
        require( controller.agents( ).agent( 4 ) == nullptr, "absent reserve index is not a squad index" );
        require( controller.agents( ).agent( 0 ) != nullptr, "unrelated agent preserved" );
        using Status = fs_knl::Mission::Status;
        for ( const auto status : { Status::kMissionStatusFailed, Status::kMissionStatusAborted,
                                    Status::kMissionStatusCompleted } )
        {
            require( controller.reset( ), "recruit reset" );
            // No enemy moves are needed to verify recruitment.
            for ( int i = 0; i < GameSession::NB_MISSION; ++i )
            {
                g_Session.getBlock( i ).status = BLK_FINISHED;
            }
            RecruitmentMission mission( status );
            mission.candidate( 10, true, false );
            mission.candidate( 11, false, false );
            mission.candidate( 12, true, true );
            mission.candidate( 13, true, false, false );
            mission.candidate( 14, true, true, false );
            mission.candidate( 15, false, false, false );
            g_Session.setMoney( 5000 );
            controller.handle_mission_end( &mission );
            const auto expectedMoney = status == Status::kMissionStatusCompleted ? 6100u : 5000u;
            require( g_Session.getMoney( ) == expectedMoney, "living persuaded NPC rewards only on success" );
            controller.handle_mission_end( &mission );
            require( g_Session.getMoney( ) == expectedMoney, "settlement cannot pay twice" );
            require( (controller.agents( ).agent( 8 ) != nullptr) ==
                         (status == Status::kMissionStatusCompleted),
                     "recruit only on success" );
            require( controller.agents( ).agent( 9 ) == nullptr, "reject unpersuaded, dead and civilian" );
        }
        while ( controller.agents( ).createAgent( false ) )
        {
        }
        RecruitmentMission full( Status::kMissionStatusCompleted );
        full.candidate( 20, true, false );
        g_Session.setMoney( UINT32_MAX - 500u );
        controller.handle_mission_end( &full );
        require( g_Session.getMoney( ) == UINT32_MAX, "full reserve pays and balance saturates" );
        require( controller.agents( ).agent( 17 ) != nullptr, "full reserve survives" );
        require( controller.reset( ), "no capture reset" );
        for ( int i = 0; i < GameSession::NB_MISSION; ++i )
        {
            g_Session.getBlock( i ).status = BLK_FINISHED;
        }
        RecruitmentMission none( Status::kMissionStatusCompleted, false );
        none.candidate( 30, false, false );
        controller.handle_mission_end( &none );
        require( controller.agents( ).agent( 8 ) == nullptr, "no captures leave reserve unchanged" );
        controller.destroy( );
        std::cout << "Campaign roundtrip, 18 agents, truncated saves: passed\n";
    }
    catch ( const std::exception& error )
    {
        std::cerr << error.what( ) << '\n';
        return 1;
    }
}
