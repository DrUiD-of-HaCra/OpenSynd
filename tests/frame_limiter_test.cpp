#include "fs-engine/frame_limiter.h"
#include "fs-utils/debug/debug.h"
#include <cstdio>
#include <cstdlib>

namespace
{

// Report the regression failure when the condition is false.
void check( bool ok, const char* message )
{
    if ( !ok )
    {
        std::fprintf( stderr, "FAIL: %s\n", message );
        std::exit( 1 );
    }
}

// Verify frame deadlines across the requested presentation schedule.
void schedule( int fps )
{
    using namespace std::chrono;
    const fs_eng::FrameLimiter::Clock::time_point start{ };
    auto now = start;
    fs_eng::FrameLimiter limiter( now );
    limiter.setFps( fps, now );
    int frames = 0;
    while ( now < start + seconds( 60 ) )
    {
        const auto delay = limiter.delayMilliseconds( now );
        check( delay > 0, "no catch-up frame after regular frame" );
        now += milliseconds( delay );
        check( limiter.delayMilliseconds( now ) == 0, "frame ready after requested delay" );
        if ( now <= start + seconds( 60 ) )
        {
            ++frames;
        }
        limiter.beginFrame( now );
    }
    check( frames == fps * 60, "correct frame count over one minute without rounding drift" );
    now += seconds( 5 );
    check( limiter.delayMilliseconds( now ) == 0, "late frame allowed" );
    limiter.beginFrame( now );
    check( limiter.delayMilliseconds( now ) > 0, "stall does not trigger catch-up burst" );
    limiter.setFps( 30, now );
    check( limiter.delayMilliseconds( now ) == 34, "changing limit resets deadline" );
}
}

// Run the frame limiter regression checks.
int main( )
{
    for ( int fps : { 1, 30, 60, 144, 240 } )
    {
        schedule( fps );
    }
    fs_eng::FrameLimiter limiter;
    check( limiter.fps( ) == 30, "default is 30 FPS" );
    auto& console = fs_utl::DebugConsole::instance( );
    console.registerVariable(
        "video.max_fps", "Frame limit 1..240 FPS",
        [&]
        {
            return std::to_string( limiter.fps( ) );
        },
        [&]( const std::string& value )
        {
            limiter.setFps( fs_utl::DebugInteger( value, 1, 240 ) );
        } );
    check( console.execute( "video.max_fps 60" ) == "video.max_fps = 60" && limiter.fps( ) == 60,
           "console changes frame limit" );
    for ( const char* value : { "0", "-1", "241", "30.5", "30junk", "99999999999999999999" } )
    {
        check( console.execute( std::string( "video.max_fps " ) + value ).starts_with( "ERROR:" ) &&
                   limiter.fps( ) == 60,
               "invalid input leaves frame limit unchanged" );
    }
    check( console.execute( "set video.max_fps 30" ) == "video.max_fps = 30", "restore default" );
    check( console.execute( "get video.max_fps" ) == "video.max_fps = 30", "read current limit" );
    console.unregisterVariable( "video.max_fps" );
    std::puts( "Frame limiter regression passed." );
}
