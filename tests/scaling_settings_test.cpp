#include "fs-engine/appcontext.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

// Report a broken persistence contract.
static void require( bool condition, const char* message )
{
    if ( !condition )
    {
        throw std::runtime_error( message );
    }
}

// Read the configuration for rollback and unrelated-preference checks.
static std::string read( const std::filesystem::path& path )
{
    std::ifstream file( path, std::ios::binary );
    return std::string( std::istreambuf_iterator<char>( file ), std::istreambuf_iterator<char>( ) );
}

// Exercise both scaling modes across restarts, other settings and write failures.
int main( )
{
    try
    {
        const auto stamp = std::chrono::steady_clock::now( ).time_since_epoch( ).count( );
        const auto folder = std::filesystem::path( FS_TEST_ARTIFACTS ) / ("scaling-" + std::to_string( stamp ));
        std::filesystem::create_directories( folder );
        const auto config = folder / "user.conf";
        {
            std::ofstream ini( folder / "freesynd.ini" );
            ini << "freesynd_data_dir = " << FS_TEST_DATA << "\ndata_dir = " << FS_TEST_DATA << "\n";
            std::ofstream user( config );
            user << "language = 4\nwindow_scale = 2\nwindow_width = 1000\nwindow_height = 700\n";
            user << "save_data_dir = " << (folder / "save").string( ) << "\ncustom_keep = retained\n";
        }
        {
            fs_eng::AppContext context;
            context.readConfiguration( folder.string( ), folder.string( ) );
            require( !context.isFreeScaling( ), "integer scaling remains the default" );
            context.updateFreeScaling( true );
            context.updateCameraSpeed( 720 );
            require( context.isFreeScaling( ), "camera setting preserves scale to fit" );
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
            require( context.isFreeScaling( ), "failed write preserves in-memory mode" );
            require( read( config ) == before, "failed write preserves configuration" );
            std::filesystem::remove( folder / "user.conf.tmp" );
        }
        {
            fs_eng::AppContext context;
            context.readConfiguration( folder.string( ), folder.string( ) );
            require( context.isFreeScaling( ), "scale to fit restored after restart" );
            require( context.cameraSpeed( ) == 720, "other settings retained" );
            require( context.getWindowWidth( ) == 1000 && context.getWindowHeight( ) == 700,
                     "custom window dimensions retained" );
            context.updateFreeScaling( false );
        }
        {
            fs_eng::AppContext context;
            context.readConfiguration( folder.string( ), folder.string( ) );
            require( !context.isFreeScaling( ), "integer scaling restored after restart" );
        }
        require( read( config ).find( "custom_keep" ) != std::string::npos, "unrelated preference retained" );
        std::cout << "PASS: scaling modes, persistence and failed-write rollback\n";
    }
    catch ( const std::exception& error )
    {
        std::cerr << error.what( ) << '\n';
        return 1;
    }
}
