#include "fs-engine/appcontext.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

// Fail with a specific description of the broken persistence contract.
static void require( bool condition, const char* message )
{
    if ( !condition )
    {
        throw std::runtime_error( message );
    }
}

// Read the complete configuration for byte-level rollback checks.
static std::string read( const std::filesystem::path& path )
{
    std::ifstream file( path, std::ios::binary );
    return std::string( std::istreambuf_iterator<char>( file ), std::istreambuf_iterator<char>( ) );
}

// Check restart persistence and that failed writes preserve both disk and memory.
int main( )
{
    try
    {
        const auto stamp = std::chrono::steady_clock::now( ).time_since_epoch( ).count( );
        const auto folder = std::filesystem::path( FS_TEST_ARTIFACTS ) / ("settings-" + std::to_string( stamp ));
        std::filesystem::create_directories( folder );
        const auto config = folder / "user.conf";
        {
            std::ofstream ini( folder / "freesynd.ini" );
            ini << "freesynd_data_dir = " << FS_TEST_DATA << "\ndata_dir = " << FS_TEST_DATA << "\n";
            std::ofstream user( config );
            user << "language = 4\nfullscreen = false\nwindow_scale = 2\nsound_volume = 64\nmusic_volume = 96\n";
            user << "save_data_dir = " << (folder / "save").string( ) << "\ncustom_keep = retained\n";
        }
        {
            fs_eng::AppContext context;
            context.readConfiguration( folder.string( ), folder.string( ) );
            require( !context.isFreeScaling( ), "integer scaling remains the default" );
            context.updateFreeScaling( true );
            context.updatePreferences( true, 3, 32, 128 );
            require( context.isFreeScaling( ), "other preferences preserve scale to fit" );
            require( context.isFullScreen( ) && context.getWindowScale( ) == 3, "display preferences applied" );
            require( context.getSoundVolume( ) == 32 && context.getMusicVolume( ) == 128, "audio preferences applied" );
            using Option = fs_eng::AppContext::CombatOption;
            require( context.experimentalIPA( ) && context.experimentalChest( ) && !context.friendlyFire( ) &&
                     context.flyingBullets( ) && context.aimCursor( ) && context.cooldownRing( ), "combat defaults" );
            context.updateCombatOption( Option::ExperimentalIPA, false );
            context.updateCombatOption( Option::ExperimentalChest, false );
            context.updateCombatOption( Option::FriendlyFire, true );
            context.updateCombatOption( Option::FlyingBullets, false );
            context.updateCombatOption( Option::AimCursor, false );
            context.updateCombatOption( Option::CooldownRing, false );
            const auto before = read( config );
            std::filesystem::create_directory( folder / "user.conf.tmp" );
            bool failed = false;
            try
            {
                context.updateFreeScaling( false );
            }
            catch ( const std::exception& )
            {
                failed = true;
            }
            require( failed, "blocked temporary write reported" );
            failed = false;
            try
            {
                context.updateCombatOption( Option::FriendlyFire, false );
            }
            catch ( const std::exception& )
            {
                failed = true;
            }
            require( failed && context.friendlyFire( ), "failed combat setting write preserves value" );
            require( context.isFreeScaling( ), "failed save preserves scaling mode" );
            failed = false;
            try
            {
                context.updatePreferences( false, 1, 0, 0 );
            }
            catch ( const std::exception& )
            {
                failed = true;
            }
            require( failed, "blocked preferences write reported" );
            require( read( config ) == before, "failed save preserves existing file" );
            require( context.isFullScreen( ) && context.getWindowScale( ) == 3, "failed save preserves display state" );
            require( context.getSoundVolume( ) == 32 && context.getMusicVolume( ) == 128, "failed save preserves audio state" );
            std::filesystem::remove( folder / "user.conf.tmp" );
        }
        {
            fs_eng::AppContext restored;
            restored.readConfiguration( folder.string( ), folder.string( ) );
            require( restored.isFullScreen( ) && restored.getWindowScale( ) == 3, "display restored after restart" );
            require( restored.getSoundVolume( ) == 32 && restored.getMusicVolume( ) == 128, "audio restored after restart" );
            require( restored.isFreeScaling( ), "scale to fit restored after restart" );
            require( !restored.experimentalIPA( ) && !restored.experimentalChest( ) && restored.friendlyFire( ) &&
                     !restored.flyingBullets( ) && !restored.aimCursor( ) && !restored.cooldownRing( ), "combat options survive restart" );
            restored.updateFreeScaling( false );
            restored.updatePreferences( false, 2, 64, 96 );
        }
        {
            fs_eng::AppContext restored;
            restored.readConfiguration( folder.string( ), folder.string( ) );
            require( !restored.isFreeScaling( ), "integer scaling restored after restart" );
        }
        require( read( config ).find( "custom_keep" ) != std::string::npos, "unrelated preferences retained" );
        std::cout << "PASS: settings persistence and failed-write rollback\n";
    }
    catch ( const std::exception& error )
    {
        std::cerr << error.what( ) << '\n';
        return 1;
    }
}
