#include "fs-engine/camera_zoom.h"
#include "fs-engine/gfx/shadowcache.h"
#include "fs-engine/gfx/lightdebug.h"
#include "fs-engine/gfx/lightcapture.h"
#include "sdl/system_sdl.h"
#include "sdl/fstexture_sdl.h"
#include "fs-utils/debug/debug.h"
#include "fs-engine/enginecommon.h"
#include "fs-engine/gfx/tile.h"
#include "fs-engine/gfx/fstexture.h"
#include "fs-engine/gfx/foreground.h"
#include "fs-engine/gfx/emissive.h"
#include <SDL.h>
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string_view>
#include <vector>
#include <optional>
#undef main

namespace
{

// Report the regression failure when the condition is false.
void check( bool ok, const char* message )
{
    if ( !ok )
    {
        std::fprintf( stderr, "FAIL: %s (%s)\n", message, SDL_GetError( ) );
        std::exit( 1 );
    }
}

// Check tile coverage against opaque and transparent texels.
void tileInspection( )
{
    fs_eng::Tile tile( 156, true, fs_eng::Tile::kWall, { 0, 0 } );
    std::vector<uint8_t> pixels( fs_eng::Tile::kTileWidth * fs_eng::Tile::kTileHeight, 255 );
    pixels[2] = 0;
    pixels[(fs_eng::Tile::kTileHeight - 1) * fs_eng::Tile::kTileWidth + 7] = 14;
    tile.setOpaquePixels( pixels.data( ) );
    check( tile.opaqueAt( 7, 0 ) && tile.opaqueAt( 2, fs_eng::Tile::kTileHeight - 1 ),
           "tile pick mask matches bottom-up atlas conversion" );
    check( !tile.opaqueAt( 2, 0 ) && !tile.opaqueAt( 7, 1 ), "tile pick passes through transparent pixels" );
    check( !tile.opaqueAt( -1, 0 ) && !tile.opaqueAt( 0, -1 ) &&
               !tile.opaqueAt( fs_eng::Tile::kTileWidth, 0 ) &&
               !tile.opaqueAt( 0, fs_eng::Tile::kTileHeight ),
           "tile pick rejects coordinates outside image" );
}

class Display : public fs_eng::SystemSDL
{
public:

    // Verify that the initial integer-scaled window fits the desktop.
    // Check repeated live mode changes without replacing the window or renderer.
    void liveApply( bool accelerated )
    {
        check( SDL_Init( SDL_INIT_VIDEO ) == 0, "live display video init" );
        pWindow_ = createWindow( false, 1 );
        check( pWindow_ != nullptr, "live display window" );
        SDL_HideWindow( pWindow_ );
        pRenderer_ = SDL_CreateRenderer( pWindow_, -1,
            accelerated ? SDL_RENDERER_ACCELERATED : SDL_RENDERER_SOFTWARE );
        check( pRenderer_ != nullptr, "live display renderer" );
        configureRenderer( );
        const Uint32 windowId = SDL_GetWindowID( pWindow_ );
        auto* rendererBefore = pRenderer_;
        fs_eng::FSTextureSDL background( pRenderer_ );
        background.createRenderTargetTexture( 640, 400 );
        check( background.setAsRenderTarget( ), "background target" );
        SDL_SetRenderDrawColor( pRenderer_, 18, 52, 86, 255 );
        SDL_RenderClear( pRenderer_ );
        SDL_SetRenderTarget( pRenderer_, nullptr );
        for ( int pass = 0; pass < 2; ++pass )
        {
            for ( int mode = 0; mode < 4; ++mode )
            {
                const bool fullscreen = mode == 1 || mode == 2;
                const bool freeScaling = mode == 0 || mode == 1;
                check( background.backupRenderTarget( ), "cached background saved" );
                check( applyDisplaySettings( fullscreen, 2, freeScaling, 900, 550 ), "live display applied" );
                check( background.restoreRenderTarget( ), "cached background restored" );
                SDL_PumpEvents( );
                fs_eng::FS_Event event;
                int count = 0;
                while ( SDL_HasEvents( SDL_FIRSTEVENT, SDL_LASTEVENT ) )
                {
                    check( ++count < 200, "mode change events settle" );
                    pumpEvents( event );
                }
                check( SDL_GetWindowID( pWindow_ ) == windowId && pRenderer_ == rendererBefore,
                       "live apply preserves window and renderer" );
                check( bool( SDL_GetWindowFlags( pWindow_ ) & SDL_WINDOW_FULLSCREEN ) == fullscreen,
                       "fullscreen flag follows selection" );
                check( SDL_RenderGetIntegerScale( pRenderer_ ) == (freeScaling ? SDL_FALSE : SDL_TRUE),
                       "live scaling mode follows selection" );
                int width;
                int height;
                SDL_GetWindowSize( pWindow_, &width, &height );
                if ( !fullscreen )
                {
                    const Point2D maximum = getMaxWindowSize( pWindow_ );
                    const int scale = fitWindowScale( pWindow_, 2 );
                    check( width == (freeScaling ? std::min( 900, maximum.x ) : 640 * scale) &&
                           height == (freeScaling ? std::min( 550, maximum.y ) : 400 * scale),
                           "live window dimensions follow selection" );
                    check( SDL_GetWindowFlags( pWindow_ ) & SDL_WINDOW_RESIZABLE,
                           "window remains resizable after fullscreen" );
                }
                check( background.setAsRenderTarget( ), "read restored background" );
                Uint32 pixel = 0;
                const SDL_Rect sample{ 100, 100, 1, 1 };
                check( SDL_RenderReadPixels( pRenderer_, &sample, SDL_PIXELFORMAT_ARGB8888,
                                              &pixel, sizeof( pixel ) ) == 0, "background readback" );
                check( pixel == 0xff123456, "cached background survives mode changes" );
                SDL_SetRenderTarget( pRenderer_, nullptr );
                float x;
                float y;
                SDL_RenderWindowToLogical( pRenderer_, width / 2, height / 2, &x, &y );
                check( std::abs( x - 320 ) < 1 && std::abs( y - 200 ) < 1,
                       "pointer mapping follows live display" );
                SDL_SetRenderDrawColor( pRenderer_, 0, 0, 0, 255 );
                SDL_RenderClear( pRenderer_ );
                background.renderFullTextureStrech( 640, 400 );
                SDL_RenderPresent( pRenderer_ );
            }
        }
    }

    void startupScale( int requested )
    {
        check( SDL_Init( SDL_INIT_VIDEO ) == 0, "scaled window video init" );
        pWindow_ = createWindow( false, requested );
        check( pWindow_ != nullptr, "scaled window" );
        int w;
        int h;
        SDL_GetWindowSize( pWindow_, &w, &h );
        check( w % 640 == 0 && h % 400 == 0 && w / 640 == h / 400,
               "startup size is a whole multiple of 640x400" );
        check( w >= 640 && w <= 640 * std::clamp( requested, 1, 8 ), "scale respects request and minimum" );
        SDL_Rect usable;
        check( SDL_GetDisplayUsableBounds( SDL_GetWindowDisplayIndex( pWindow_ ), &usable ) == 0,
               "usable display area" );
        int top = 0;
        int left = 0;
        int bottom = 0;
        int right = 0;
        if ( SDL_GetWindowBordersSize( pWindow_, &top, &left, &bottom, &right ) < 0 )
        {
            top = left = bottom = right = 0;
        }
        if ( usable.w >= 640 + left + right && usable.h >= 400 + top + bottom )
        {
            check( w + left + right <= usable.w && h + top + bottom <= usable.h,
                   "scaled window including frame fits desktop" );
        }
        if ( w / 640 < std::clamp( requested, 1, 8 ) )
        {
            check( w + 640 + left + right > usable.w || h + 400 + top + bottom > usable.h,
                   "largest fitting whole scale is chosen" );
        }
    }

    // Open the SDL fixture used by this check.
    void open( int width, int height, bool freeScaling = false )
    {
        check( SDL_Init( SDL_INIT_VIDEO ) == 0, "video init" );
        pWindow_ = createWindow( false, 1, freeScaling, width, height );
        check( pWindow_ != nullptr, "window" );
        if ( freeScaling )
        {
            int w;
            int h;
            SDL_GetWindowSize( pWindow_, &w, &h );
            const Point2D maximum = getMaxWindowSize( pWindow_ );
            check( w == std::min( width, maximum.x ) && h == std::min( height, maximum.y ),
                   "free startup dimensions respect requested size and desktop" );
        }
        check( (SDL_GetWindowFlags( pWindow_ ) & SDL_WINDOW_RESIZABLE) != 0, "resizable window" );
        SDL_HideWindow( pWindow_ );
        pRenderer_ = SDL_CreateRenderer( pWindow_, -1, SDL_RENDERER_SOFTWARE );
        check( pRenderer_ != nullptr, "renderer" );
        configureRenderer( );
        SDL_SetWindowSize( pWindow_, width, height );
        SDL_PumpEvents( );
    }

    // Check fullscreen dimensions and the selected scaling mode.
    void fullscreen( bool freeScaling = false )
    {
        check( SDL_Init( SDL_INIT_VIDEO ) == 0, "fullscreen video init" );
        pWindow_ = createWindow( true, 8, freeScaling, 900, 550 );
        check( pWindow_ != nullptr, "fullscreen window" );
        check( (SDL_GetWindowFlags( pWindow_ ) & SDL_WINDOW_FULLSCREEN_DESKTOP) ==
                   SDL_WINDOW_FULLSCREEN_DESKTOP,
               "desktop fullscreen flag" );
        SDL_DisplayMode mode;
        check( SDL_GetDesktopDisplayMode( SDL_GetWindowDisplayIndex( pWindow_ ), &mode ) == 0,
               "desktop mode" );
        int w;
        int h;
        SDL_GetWindowSize( pWindow_, &w, &h );
        check( w == mode.w && h == mode.h, "fullscreen uses desktop resolution" );
        pRenderer_ = SDL_CreateRenderer( pWindow_, -1, SDL_RENDERER_SOFTWARE );
        check( pRenderer_ != nullptr, "fullscreen renderer" );
        configureRenderer( );
        check( SDL_RenderGetIntegerScale( pRenderer_ ) == (freeScaling ? SDL_FALSE : SDL_TRUE),
               "fullscreen respects scaling preference" );
        float sx;
        float sy;
        SDL_RenderGetScale( pRenderer_, &sx, &sy );
        const float fitting = std::min( static_cast<float>( w ) / 640, static_cast<float>( h ) / 400 );
        const float expected = freeScaling ? fitting : std::max( 1.0f, std::floor( fitting ) );
        check( std::abs( sx - expected ) < 0.001f && std::abs( sy - expected ) < 0.001f,
               "fullscreen fills largest area allowed by scaling mode" );
    }

    // Apply renderer settings to the SDL fixture.
    void configureRendererForTest( )
    {
        configureRenderer( );
    }

    // Return the fixture's SDL renderer.
    SDL_Renderer* renderer( )
    {
        return pRenderer_;
    }

    // Draw the cursor at the requested shot readiness.
    void cooldownCursor( double progress, bool red = false )
    {
        if ( red )
        {
            useTargetRedCursor( );
        }
        else
        {
            usePointerCursor( );
        }
        cursor_x_ = 200;
        cursor_y_ = 200;
        setTargetReadiness( progress );
        drawTargetReadiness( );
    }

    // Resize the fixture window and verify its resulting scale.
    void resizeAndCheck( int width, int height, int expectedScale )
    {
        SDL_SetWindowSize( pWindow_, width, height );
        SDL_PumpEvents( );
        fs_eng::FS_Event event;
        int count = 0;
        while ( SDL_HasEvents( SDL_FIRSTEVENT, SDL_LASTEVENT ) )
        {
            check( ++count < 200, "resize events settle without a loop" );
            pumpEvents( event );
        }
        int w;
        int h;
        SDL_GetWindowSize( pWindow_, &w, &h );
        if ( expectedScale == 0 )
        {
            check( w == width && h == height, "free resize keeps exact dimensions" );
        }
        else
        {
            check( w == 640 * fitWindowScale( pWindow_, expectedScale ) &&
                       h == 400 * fitWindowScale( pWindow_, expectedScale ),
                   "resize snaps to expected multiple" );
        }
    }

    // Maximize the fixture window and check its resulting dimensions.
    void maximizeAndCheck( bool freeScaling = false )
    {
        SDL_ShowWindow( pWindow_ );
        SDL_MaximizeWindow( pWindow_ );
        for ( int pass = 0; pass < 20; ++pass )
        {
            SDL_PumpEvents( );
            fs_eng::FS_Event event;
            int count = 0;
            while ( SDL_HasEvents( SDL_FIRSTEVENT, SDL_LASTEVENT ) )
            {
                check( ++count < 200, "maximize events settle without a loop" );
                pumpEvents( event );
            }
            SDL_Delay( 10 );
        }
        if ( freeScaling )
        {
            check( (SDL_GetWindowFlags( pWindow_ ) & SDL_WINDOW_MAXIMIZED) != 0,
                   "free mode preserves ordinary maximization" );
            check( SDL_RenderGetIntegerScale( pRenderer_ ) == SDL_FALSE,
                   "maximized free window allows fractional scale" );
            return;
        }
        check( (SDL_GetWindowFlags( pWindow_ ) & SDL_WINDOW_MAXIMIZED) == 0,
               "maximize returns to an ordinary window" );
        int w;
        int h;
        SDL_GetWindowSize( pWindow_, &w, &h );
        const int largestScale = fitWindowScale( pWindow_, 8 );
        check( w == 640 * largestScale && h == 400 * largestScale,
               "maximize chooses largest fitting integer scale" );
    }

    // Map test mouse coordinates through the window input transform.
    void mouse( int x, int y )
    {
        SDL_WarpMouseInWindow( pWindow_, x, y );
        SDL_PumpEvents( );
    }

    // Verify the map viewport in physical pixels.
    SDL_Rect pixelViewport( )
    {
        float sx;
        float sy;
        SDL_RenderGetScale( pRenderer_, &sx, &sy );
        SDL_RenderSetScale( pRenderer_, 1, 1 );
        SDL_Rect rect;
        SDL_RenderGetViewport( pRenderer_, &rect );
        SDL_RenderSetScale( pRenderer_, sx, sy );
        return rect;
    }
};

// Verify cooldown cursor behavior.
void exerciseCooldownCursor( )
{
    Display display;
    display.open( 640, 400 );
    display.setPresentationTime( 0, 0 );
    auto* renderer = display.renderer( );
    std::vector<uint32_t> pixels( 640 * 400 );
    const auto draw = [&]( double progress, bool red = false )
    {
        SDL_SetRenderDrawBlendMode( renderer, SDL_BLENDMODE_NONE );
        SDL_SetRenderDrawColor( renderer, 0, 0, 0, 255 );
        SDL_RenderClear( renderer );
        display.cooldownCursor( progress, red );
        SDL_BlendMode blend;
        SDL_GetRenderDrawBlendMode( renderer, &blend );
        check( blend == SDL_BLENDMODE_NONE, "cooldown restores renderer blend mode" );
        check( SDL_RenderReadPixels( renderer, nullptr, SDL_PIXELFORMAT_ARGB8888, pixels.data( ), 640 * 4 ) ==
                   0,
               "read cooldown cursor pixels" );
    };
    draw( 0 );
    const auto dim = (pixels[195 * 640 + 200] >> 16) & 255;
    check( dim >= 117 && dim <= 118, "ordinary pointer has a 50 percent cooldown outline" );
    draw( 0.5 );
    check( (pixels[195 * 640 + 200] & 0xffffff) == 0xebebff, "cooldown fills clockwise from the top" );
    check( ((pixels[205 * 640 + 200] >> 16) & 255) == dim, "unfilled half keeps 50 percent opacity" );
    for ( int y = 180; y <= 220; ++y )
    {
        for ( int x = 180; x <= 220; ++x )
        {
            if ( std::abs( x - 200 ) > 5 || std::abs( y - 200 ) > 5 )
            {
                check( (pixels[y * 640 + x] & 0xffffff) == 0, "cooldown stays within five pixel radius" );
            }
        }
    }
    check( (pixels[200 * 640 + 200] & 0xffffff) == 0, "cooldown leaves the aim point clear" );
    draw( 1, true );
    check( (pixels[195 * 640 + 200] & 0xffffff) == 0xff3c08, "cooldown follows red target color" );
    display.setPresentationTime( 0.125, 0.125 );
    draw( 1, true );
    const auto half = (pixels[195 * 640 + 200] >> 16) & 255;
    check( half >= 127 && half <= 128, "ready ring fades to half opacity at 125 ms" );
    draw( 1, true );
    check( ((pixels[195 * 640 + 200] >> 16) & 255) == half, "pause freezes readiness fade" );
    display.setPresentationTime( 0.25, 0.125 );
    draw( 1, true );
    check( (pixels[195 * 640 + 200] & 0xffffff) == 0, "ready ring disappears after 250 ms" );
    draw( 0.5 );
    check( (pixels[195 * 640 + 200] & 0xffffff) == 0xebebff, "new shot restores visible ring after fade" );
    draw( -1 );
    check( (pixels[195 * 640 + 200] & 0xffffff) == 0, "disabled gameplay ring leaves menus clear" );
    draw( 1 );
    check( (pixels[195 * 640 + 200] & 0xffffff) == 0, "enabling ring while ready does not flash it" );
}

// Verify display and input scaling at the requested window size.
void exercise( int width, int height, bool freeScaling = false )
{
    Display display;
    display.open( width, height, freeScaling );
    auto* renderer = display.renderer( );
    const SDL_Rect base = display.pixelViewport( );
    float sx;
    float sy;
    SDL_RenderGetScale( renderer, &sx, &sy );
    check( std::abs( sx - sy ) < 0.001f, "aspect ratio" );
    if ( freeScaling )
    {
        check( std::abs( sx - std::min( static_cast<float>( width ) / 640,
                                        static_cast<float>( height ) / 400 ) ) < 0.001f,
               "free scaling fills largest fitting area" );
    }
    else
    {
        check( sx >= 1 && sx == std::floor( sx ), "only integer pixel scaling" );
        check( base.w == 640 * static_cast<int>( sx ) && base.h == 400 * static_cast<int>( sy ),
               "viewport is a whole multiple of game image" );
    }
    check( base.x >= 0 && base.y >= 0 && base.x * 2 + base.w <= width + 1 &&
               base.y * 2 + base.h <= height + 1,
           "centered, complete image" );

    display.mouse( width / 2, height / 2 );
    Point2D point;
    display.getMousePos( point );
    check( std::abs( point.x - 320 ) <= 1 && std::abs( point.y - 200 ) <= 1,
           "polled mouse maps to game center" );
    display.mouse( 0, 0 );
    display.getMousePos( point );
    check( (base.x == 0 || point.x < 0) && (base.y == 0 || point.y < 0),
           "bars remain outside game input" );

    display.clearScreen( );
    check( display.setViewport( 8, 100, 128, 128 ), "minimap viewport" );
    const SDL_Rect mini = display.pixelViewport( );
    check( mini.x == base.x + std::lround( 8 * sx ) && mini.y == base.y + std::lround( 100 * sy ),
           "minimap includes bar offset" );
    check( display.resetViewport( ), "restore viewport" );
    const SDL_Rect restored = display.pixelViewport( );
    check( SDL_RectEquals( &base, &restored ), "viewport restored exactly" );

    SDL_SetRenderDrawColor( renderer, 255, 255, 255, 255 );
    SDL_Rect game{ 0, 0, 640, 400 };
    check( SDL_RenderFillRect( renderer, &game ) == 0, "game rectangle" );
    fs_eng::Palette palette{ };
    for ( int i = 0; i < 256; ++i )
    {
        palette[i] = { static_cast<uint8_t>( i ), static_cast<uint8_t>( i ), static_cast<uint8_t>( i ), 255 };
    }
    auto& lighting = fs_utl::DebugConsole::instance( ).lights;
    lighting.ambient = 20;
    lighting.intensity = 100;
    lighting.color = -1;
    check( display.beginFlatLighting( ), "begin map light target" );
    SDL_SetRenderDrawColor( renderer, 255, 255, 255, 255 );
    SDL_RenderFillRect( renderer, &game );
    check( display.endFlatLighting( palette, { { 320, 200 } }, 32, 16 ), "shade map with palette" );
    const auto afterLight = display.pixelViewport( );
    float lightSx;
    float lightSy;
    SDL_RenderGetScale( renderer, &lightSx, &lightSy );
    check( SDL_RectEquals( &base, &afterLight ) && lightSx == sx && lightSy == sy,
           "lighting restores viewport and scale" );
    // Read the entire output with no viewport or scale to verify the bars.
    SDL_RenderSetScale( renderer, 1, 1 );
    SDL_RenderSetViewport( renderer, nullptr );
    std::vector<Uint32> pixels( width * height );
    check( SDL_RenderReadPixels( renderer, nullptr, SDL_PIXELFORMAT_ARGB8888, pixels.data( ),
                                 width * sizeof(Uint32) ) == 0,
           "read pixels" );
    check( (pixels[(height/2) * width + width / 2] & 0xffffff) == 0xffffff, "game center visible" );
    auto sample = [&]( int x, int y )
    {
        return pixels[(base.y + int( (y+0.5) * sy )) * width + base.x + int( (x+0.5) * sx )] &
               0xffffff;
    };
    check( sample( 50, 200 ) == 0xffffff, "lighting leaves HUD untouched" );
    check( sample( 630, 200 ) < 0x404040, "unlit map is dark" );
    if ( base.x || base.y )
    {
        check( (pixels[0] & 0xffffff) == 0, "black bars survive minimap rendering" );
    }
}

// P69: exercise the real SDL render targets, including nested light readback.
void exerciseMapZoom( )
{
    for ( bool freeScaling : { false, true } )
    {
        Display display;
        display.open( freeScaling ? 930 : 1280, freeScaling ? 570 : 800, freeScaling );
        auto* renderer = display.renderer( );
        auto& settings = fs_utl::DebugConsole::instance( ).lights;
        const auto saved = settings;
        settings.ambient = settings.intensity = 100;
        settings.color = -1;
        fs_eng::Palette palette{ };
        for ( int i = 0; i < 256; ++i )
        {
            palette[i] = { uint8_t( i ), uint8_t( i ), uint8_t( i ), 255 };
        }
        for ( double zoom : { 0.5, 0.75, 1.0, 1.25, 1.5, 1.75, 2.0, 0.5, 1.0 } )
        {
            for ( bool lights : { false, true } )
            {
                display.clearScreen( );
                const auto base = display.pixelViewport( );
                float sx;
                float sy;
                SDL_RenderGetScale( renderer, &sx, &sy );
                display.drawFillRect( { 0, 0 }, 129, 400, { 255, 0, 0, 255 } );
                int inputWindowW;
                int inputWindowH;
                int inputOutputW;
                int inputOutputH;
                SDL_GetWindowSize( SDL_RenderGetWindow( renderer ), &inputWindowW, &inputWindowH );
                SDL_GetRendererOutputSize( renderer, &inputOutputW, &inputOutputH );
                const auto inputAt = [&]( int x, int y )
                {
                    const int windowW = inputWindowW;
                    const int windowH = inputWindowH;
                    const int outputW = inputOutputW;
                    const int outputH = inputOutputH;
                    display.mouse( int( (base.x + (x+0.5) * sx) * windowW / outputW ),
                                   int( (base.y + (y+0.5) * sy) * windowH / outputH ) );
                    Point2D polled;
                    display.getMousePos( polled );
                    check(
                        std::abs( polled.x - x ) <= 1 && std::abs( polled.y - y ) <= 1,
                        "map/light render targets preserve window mouse coordinates at edges and targets" );
                };
                check( display.beginMapView( 129 + int( std::ceil( 511 / zoom ) ),
                                             int( std::ceil( 400 / zoom ) ), zoom ),
                       "begin zoom map" );
                for ( auto point : { Point2D{ 2, 200 }, Point2D{ 638, 200 }, Point2D{ 384, 2 },
                                     Point2D{ 384, 398 }, Point2D{ 450, 180 } } )
                {
                    inputAt( point.x, point.y );
                }
                if ( lights )
                {
                    check( display.beginFlatLighting( ), "begin zoom lighting" );
                    for ( auto point : { Point2D{ 2, 200 }, Point2D{ 638, 200 }, Point2D{ 384, 2 },
                                         Point2D{ 384, 398 }, Point2D{ 450, 180 } } )
                    {
                        inputAt( point.x, point.y );
                    }
                }
                display.drawFillRect( { 129, 0 }, 1200, 800, { 255, 255, 255, 255 } );
                display.drawFillRect( { 229, 100 }, 20, 20, { 0, 0, 0, 255 } );
                if ( lights )
                {
                    check( display.endFlatLighting( palette, { }, 32, 16 ), "finish zoom lighting" );
                }
                display.endMapView( );
                check( SDL_GetRenderTarget( renderer ) == nullptr, "zoom returns to window target" );
                const auto restored = display.pixelViewport( );
                float ax;
                float ay;
                SDL_RenderGetScale( renderer, &ax, &ay );
                check( SDL_RectEquals( &base, &restored ) && sx == ax && sy == ay,
                       "zoom restores window scale and bars" );
                int w;
                int h;
                SDL_GetRendererOutputSize( renderer, &w, &h );
                SDL_RenderSetScale( renderer, 1, 1 );
                SDL_RenderSetViewport( renderer, nullptr );
                std::vector<uint32_t> pixels( w * h );
                check( SDL_RenderReadPixels( renderer, nullptr, SDL_PIXELFORMAT_ARGB8888, pixels.data( ),
                                             w * 4 ) == 0,
                       "read zoom result" );
                const auto sample = [&]( double x, double y )
                {
                    return pixels[(base.y + int( y * sy )) * w + base.x + int( x * sx )] & 0xffffff;
                };
                check( sample( 50, 200 ) == 0xff0000, "map zoom leaves HUD unchanged" );
                check( sample( 129 + 110 * zoom, 110 * zoom ) == 0,
                       "zoom transforms map probe about panel edge" );
                check( sample( 630, 390 ) == 0xffffff, "zoom fills distant edge including zoom out" );
                if ( base.x || base.y )
                {
                    check( (pixels[0] & 0xffffff) == 0, "zoom keeps black bars" );
                }
                display.configureRendererForTest( );
            }
        }
        settings = saved;
    }
}

// Verify lighting reference behavior.
void exerciseLightingReference( )
{
    Display display;
    display.open( 640, 400 );
    auto* renderer = display.renderer( );
    fs_eng::Palette palette{ };
    for ( int i = 0; i < 256; ++i )
    {
        palette[i] = { uint8_t( i ), uint8_t( i ), uint8_t( i ), 255 };
    }
    auto& settings = fs_utl::DebugConsole::instance( ).lights;
    const auto saved = settings;
    settings.radius = 3;
    settings.ambient = 20;
    settings.intensity = 100;
    std::vector<fs_eng::FlatLight> lights{ { 320, 200 }, { 360, 220 }, { -10000, 40 }, { 639, 399 } };
    std::vector<uint32_t> pixels( 640 * 400 );
    for ( int pass = 0; pass < 3; ++pass )
    {
        const int tint = pass == 1 ? 64 : -1;
        settings.color = tint;
        // Final pass also invalidates the palette with the tint back at neutral.
        if ( pass == 2 )
        {
            palette[128] = { 255, 0, 0, 255 };
        }
        std::array<uint32_t, 33> expected;
        const auto color = tint < 0 ? fs_eng::FSColor{ 255, 255, 255, 255 } : palette[tint];
        for ( int i = 0; i <= 32; ++i )
        {
            const auto c = palette[fs_eng::nearestLightColor( palette, color.r * i / 32.0, color.g * i / 32.0,
                                                              color.b * i / 32.0 )];
            expected[i] = (uint32_t( c.r ) << 16) | (uint32_t( c.g ) << 8) | c.b;
        }
        for ( int radius : { 3, 8 } )
        {
            for ( int falloff : { 1, 2, 4 } )
            {
                for ( int dither : { 0, 2, 4, 8 } )
                {
                    settings.radius = radius;
                    settings.falloff = falloff;
                    settings.dither = dither;
                    // Translation must use the warm mask without retaining the old frame.
                    lights[0].x += 1;
                    lights[1].y -= 1;
                    check( display.beginFlatLighting( ), "begin reference lighting" );
                    SDL_SetRenderDrawColor( renderer, 255, 255, 255, 255 );
                    check( SDL_RenderClear( renderer ) == 0, "clear reference input" );
                    fs_eng::LightInspection probe;
                    probe.x = 370;
                    probe.y = 220;
                    fs_eng::LightInspectionScope inspection( &probe );
                    check( display.endFlatLighting( palette, lights, 32, 16 ), "render reference lighting" );
                    const double sampled =
                        fs_eng::flatLightLevel( probe.x, probe.y, lights, radius, 32, 16, 0.2, 1.0, falloff );
                    check( probe.valid && std::abs( probe.agentLevel - sampled ) < 2e-6 &&
                               probe.localLevel == probe.agentLevel,
                           "inspector captures actual flat render stages without changing lighting" );
                    check( probe.shade == fs_eng::lightShade( sampled, probe.x, probe.y, dither ) &&
                               (probe.rgb & 0xffffff) == expected[probe.shade],
                           "inspector reports actual dither shade and rendered RGB" );
                    check( SDL_RenderReadPixels( renderer, nullptr, SDL_PIXELFORMAT_ARGB8888, pixels.data( ),
                                                 640 * 4 ) == 0,
                           "read reference lighting output" );
                    for ( int y = 0; y < 400; ++y )
                    {
                        for ( int x = 129; x < 640; ++x )
                        {
                            const double level =
                                fs_eng::flatLightLevel( x, y, lights, radius, 32, 16, 0.2, 1.0, falloff );
                            const int shade = fs_eng::lightShade( level, x, y, dither );
                            check( (pixels[y * 640 + x] & 0xffffff) == expected[shade],
                                   "SDL pixels match original scalar lighting" );
                        }
                    }
                }
            }
        }
    }
    // Real SDL palette output with a wall in +X world direction.
    settings.radius = 4;
    settings.ambient = 20;
    settings.intensity = 100;
    settings.color = -1;
    settings.dither = 0;
    settings.shadows = 1;
    settings.falloff = 1;
    palette = { };
    for ( int i = 0; i < 256; ++i )
    {
        palette[i] = { uint8_t( i ), uint8_t( i ), uint8_t( i ), 255 };
    }
    fs_eng::FlatLight source{ 320, 200 };
    source.grid = fs_eng::makeGridShadows(
        4.5, 4.5, 1, 4, 5, 1,
        []( int x, int y, int z )
        {
            return x == 6 && y == 4 && (z == 1 || z == 3);
        },
        []( int, int, int )
        {
            return false;
        } );
    std::vector<fs_eng::FlatLightReceiver> owners( 640 * 400 );
    for ( int y = 0; y < 400; ++y )
    {
        for ( int x = 129; x < 640; ++x )
        {
            owners[y * 640 + x] = { 4, 4, 1 };
        }
    }
    owners[248 * 640 + 416] = { 7, 4, 1 };
    owners[40 * 640 + 416] = { 7, 4, 3 };
    owners[210 * 640 + 410] = { 7, 5, 1 };
    const int enabledStates[] = { 1, 0, 1, 1 };
    for ( int pass = 0; pass < 4; ++pass )
    {
        const int enabled = enabledStates[pass];
        if ( pass == 3 )
        {
            source.grid.opaque[source.grid.index( 6, 4, 3 )] = 0;
            fs_eng::castGridShadows( source.grid );
        }
        settings.shadows = enabled;
        fs_eng::FlatShadowStats stats;
        SDL_SetRenderDrawColor( renderer, 255, 255, 255, 255 );
        SDL_RenderClear( renderer );
        check( display.beginFlatLighting( ), "begin SDL shadows" );
        SDL_SetRenderDrawColor( renderer, 255, 255, 255, 255 );
        SDL_RenderClear( renderer );
        check( display.endFlatLighting( palette, { source }, 32, 16, &stats, &owners ),
               "SDL shadow render succeeds" );
        check( SDL_RenderReadPixels( renderer, nullptr, SDL_PIXELFORMAT_ARGB8888, pixels.data( ), 640 * 4 ) ==
                   0,
               "read SDL shadow frame" );
        const auto behind = pixels[248 * 640 + 416] & 0xffffff;
        check( enabled ? behind < 0x404040 : behind > 0x404040, "shadow toggle changes wall receiver" );
        if ( enabled )
        {
            check( pass == 3 ? (pixels[40 * 640 + 416] & 0xffffff) > 0x404040
                             : (pixels[40 * 640 + 416] & 0xffffff) < 0x404040,
                   "SDL upper floor changes from shadow to light when only its blocker is removed" );
            check( (pixels[210 * 640 + 410] & 0xffffff) > 0x333333 &&
                       (pixels[210 * 640 + 410] & 0xffffff) < 0xffffff,
                   "SDL partial visibility produces intermediate shade" );
        }

        check( (pixels[200 * 640 + 320] & 0xffffff) == 0xffffff, "SDL shadow preserves source" );
        check( (pixels[200 * 640 + 50] & 0xffffff) == 0xffffff, "SDL shadow preserves HUD" );
        check( enabled ? stats.blocked > 0 : stats.blocked == 0, "SDL shadow stats reset when disabled" );
    }
    // A sprite drawn over a shadow boundary owns its opaque pixels. Transparent
    // holes keep the floor receiver; a later foreground tile can still occlude.
    {
        settings.shadows = 1;
        auto sprite = display.createTexture( );
        const uint8_t texels[] = { 255, 255, 200, 255, 255, 200, 200, 255,
                                   255, 255, 200, 255, 255, 255, 255, 255 };
        check( sprite->create8bitsSurfaceFromData( texels, 4, 4, 255 ) && sprite->setPalette( palette ) &&
                   sprite->loadTextureFromSurface( ),
               "create diagnostic transparent sprite" );
        for ( auto& owner : owners )
        {
            owner = { 7, 4, 1 };
        }
        check( display.beginFlatLighting( ), "begin object receiver regression" );
        SDL_SetRenderDrawColor( renderer, 255, 255, 255, 255 );
        SDL_RenderClear( renderer );
        check( fs_eng::FlatObjectReceiverScope::active == nullptr, "object tracking initially disabled" );
        {
            fs_eng::FlatObjectReceiverScope scope( &owners, 640, 400, { 4, 4, 1 } );
            sprite->renderExtended( { 0, 0 }, { 416, 248 }, 4, 4, 2, true );
        }
        check( fs_eng::FlatObjectReceiverScope::active == nullptr, "object tracking restored after draw" );
        check( owners[248 * 640 + 418].x == 4 && owners[249 * 640 + 419].x == 4,
               "flipped scaled opaque sprite pixels replace floor receivers" );
        check( owners[248 * 640 + 416].x == 7 && owners[250 * 640 + 420].x == 4,
               "transparent sprite holes preserve floor while its next part owns its pixels" );
        owners[250 * 640 + 420] = { 7, 4, 1 };
        SDL_SetRenderDrawColor( renderer, 255, 255, 255, 255 );
        SDL_RenderDrawPoint( renderer, 420, 250 );
        check( display.endFlatLighting( palette, { source }, 32, 16, nullptr, &owners ),
               "shade sprite on floor boundary" );
        check( SDL_RenderReadPixels( renderer, nullptr, SDL_PIXELFORMAT_ARGB8888, pixels.data( ), 640 * 4 ) ==
                   0,
               "read sprite light frame" );
        check( (pixels[248 * 640 + 418] & 0xffffff) > 0x666666,
               "lit sprite does not inherit shadow from tile behind it" );
        check( (pixels[248 * 640 + 416] & 0xffffff) < 0x404040,
               "transparent sprite hole still shows shadowed floor" );
        check( (pixels[250 * 640 + 420] & 0xffffff) < 0x404040,
               "later foreground tile retains its own shadow over sprite" );
    }
    // Coupled volume: view below through a hole, but not through floor/rail.
    settings.shadows = 1;
    settings.radius = 4;
    for ( int shape = 0; shape < 3; ++shape )
    {
        source.grid =
            fs_eng::makeLayeredGridShadows( 4.5, 4.5, 3, 4, 6, 0,
                                            [&]( int, int, int z )
                                            {
                                                return z == 2 ? shape == 1   ? fs_eng::TileShadowKind::Floor
                                                                : shape == 2 ? fs_eng::TileShadowKind::Rail
                                                                             : fs_eng::TileShadowKind::None
                                                              : fs_eng::TileShadowKind::None;
                                            } );
        owners[200 * 640 + 320] = { 4, 4, 3 };
        owners[248 * 640 + 416] = { 4, 4, 1 };
        check( display.beginFlatLighting( ), "begin coupled volume lighting" );
        SDL_SetRenderDrawColor( renderer, 255, 255, 255, 255 );
        SDL_RenderClear( renderer );
        check( display.endFlatLighting( palette, { source }, 32, 16, nullptr, &owners ),
               "shade coupled floors" );
        check( SDL_RenderReadPixels( renderer, nullptr, SDL_PIXELFORMAT_ARGB8888, pixels.data( ), 640 * 4 ) ==
                   0,
               "read coupled floor pixels" );
        const auto lower = pixels[248 * 640 + 416] & 0xffffff;
        check( shape == 0 ? lower > 0x404040 : lower < 0x404040,
               "lower receiver visible through air and shadowed by floor or rail plate" );
        check( (pixels[200 * 640 + 320] & 0xffffff) == 0xffffff,
               "upper floor remains lit above blocking plate" );
    }
    // Side light is evaluated outside the visible face, not below its plate.
    for ( auto kind :
          { fs_eng::TileShadowKind::Floor, fs_eng::TileShadowKind::Roof, fs_eng::TileShadowKind::Box } )
    {
        for ( int axis = 0; axis < 2; ++axis )
        {
            for ( int blocker = 0; blocker < 2; ++blocker )
            {
                const double offset = blocker ? 6.5 : 5.05;
                const double sx = axis == 0 ? offset : 4.5;
                const double sy = axis == 0 ? 4.5 : offset;
                source.grid = fs_eng::makeLayeredGridShadows(
                    sx, sy, blocker ? 1 : 2, 4, 5, 0,
                    [&]( int x, int y, int z )
                    {
                        if ( blocker && z == 1 && (axis == 0 ? x == 5 && y == 4 : x == 4 && y == 5) )
                        {
                            return fs_eng::TileShadowKind::Box;
                        }
                        return x == 4 && y == 4 && z == 1 ? kind : fs_eng::TileShadowKind::None;
                    } );
                owners[248 * 640 + 416] = { 4, 4, 1, fs_eng::ReceiverSurface::SideX };
                owners[248 * 640 + 417] = { 4, 4, 1, fs_eng::ReceiverSurface::SideY };
                check( display.beginFlatLighting( ), "begin side surface lighting" );
                SDL_SetRenderDrawColor( renderer, 255, 255, 255, 255 );
                SDL_RenderClear( renderer );
                check( display.endFlatLighting( palette, { source }, 32, 16, nullptr, &owners ),
                       "shade side receivers" );
                check( SDL_RenderReadPixels( renderer, nullptr, SDL_PIXELFORMAT_ARGB8888, pixels.data( ),
                                             640 * 4 ) == 0,
                       "read side surface pixels" );
                check( blocker ? (pixels[248 * 640 + 416 + axis] & 0xffffff) < 0x404040
                               : (pixels[248 * 640 + 416 + axis] & 0xffffff) > 0x666666,
                       "facing side is lit unless another solid cell obstructs it" );
                check( (pixels[248 * 640 + 417 - axis] & 0xffffff) < 0x404040,
                       "opposite side stays at ambient" );
            }
        }
    }
    for ( const auto point :
          { Point2D{ 128, 0 }, Point2D{ 640, 0 }, Point2D{ 300, -1 }, Point2D{ 300, 400 } } )
    {
        display.clearScreen( );
        check( display.beginFlatLighting( ), "begin invalid probe frame" );
        fs_eng::LightInspection probe;
        probe.x = point.x;
        probe.y = point.y;
        probe.valid = true;
        fs_eng::LightInspectionScope inspection( &probe );
        check( display.endFlatLighting( palette, { }, 32, 16 ),
               "invalid diagnostic coordinates preserve rendering" );
        check( !probe.valid, "HUD and outside coordinates invalidate a previous diagnostic sample" );
    }
    settings = saved;
}

// Verify stable pan behavior.
void exerciseStablePan( )
{
    using namespace fs_eng;
    Display display;
    display.open( 640, 400 );
    auto* renderer = display.renderer( );
    auto& console = fs_utl::DebugConsole::instance( );
    const auto saved = console.lights;
    const auto oldStable = console.zoomStable;
    auto& settings = console.lights;
    settings.ambient = settings.intensity = 37;
    settings.shadows = 0;
    settings.dither = 4;
    settings.color = -1;
    Palette palette;
    for ( int i = 0; i < 256; ++i )
    {
        palette[i] = { uint8_t( i ), uint8_t( i ), uint8_t( i ), 255 };
    }
    std::vector<uint8_t> art( 64 * 64 );
    for ( int y = 0; y < 64; ++y )
    {
        for ( int x = 0; x < 64; ++x )
        {
            art[y * 64 + x] = uint8_t( ((x+y) % 2 ? 160 : 240) - ((x / 8 + y / 8) % 2) * 40 );
        }
    }
    auto texture = display.createTexture( );
    check( texture->create8bitsSurfaceFromData( art.data( ), 64, 64, 0 ) && texture->setPalette( palette ) &&
               texture->loadTextureFromSurface( ),
           "stable-pan checkerboard sprite" );
    CameraZoom zoom;
    Point2D dummy{ };
    zoom.change( -2, { 129, 0 }, dummy );
    bool previousShimmer = false;
    for ( int screenSpace : { 0, 1 } )
    {
        for ( int stable : { 0, 1 } )
        {
            for ( int axis = 0; axis < 2; ++axis )
            {
                settings.screenSpace = screenSpace;
                console.zoomStable = stable;
                std::vector<uint32_t> reference;
                for ( int delta = 0; delta < 4; ++delta )
                {
                    const Point2D requested = axis ? Point2D{ 0, delta } : Point2D{ delta, 0 };
                    const auto shown = stable ? zoom.renderOrigin( requested ) : requested;
                    display.clearScreen( );
                    check( display.beginMapView( 1151, 800, 0.5 ) && display.beginFlatLighting( ),
                           "begin stable-pan scene" );
                    display.setMapOrigin( shown );
                    texture->render( { 0, 0 }, { 129 - shown.x, -shown.y }, 64, 64 );
                    check( display.endFlatLighting( palette, { }, 16, 8 ), "finish stable-pan shading" );
                    display.endMapView( );
                    std::vector<uint32_t> pixels( 640 * 400 );
                    check( SDL_RenderReadPixels( renderer, nullptr, SDL_PIXELFORMAT_ARGB8888, pixels.data( ),
                                                 640 * 4 ) == 0,
                           "read stable-pan frame" );
                    if ( delta == 0 )
                    {
                        reference = pixels;
                        continue;
                    }
                    for ( int y = 2; y < 10; ++y )
                    {
                        for ( int x = 131; x < 145; ++x )
                        {
                            const auto current = pixels[y * 640 + x];
                            const auto original = reference[(y + shown.y / 2) * 640 + x + shown.x / 2];
                            if ( stable )
                            {
                                check(
                                    current == original,
                                    "camera pan translates checkerboard and light dithering without changing map pixels" );
                            }
                            else
                            {
                                previousShimmer = previousShimmer || current != original;
                            }
                        }
                    }
                }
            }
        }
    }
    check( previousShimmer, "reference reproduces odd-pixel zoom-out shimmer" );
    settings = saved;
    console.zoomStable = oldStable;
}

// Verify screen light behavior.
void exerciseScreenLight( )
{
    using namespace fs_eng;
    Display display;
    display.open( 640, 400 );
    auto* renderer = display.renderer( );
    auto& settings = fs_utl::DebugConsole::instance( ).lights;
    const auto saved = settings;
    settings.ambient = settings.intensity = 37;
    settings.shadows = 0;
    settings.dither = 4;
    settings.color = -1;
    Palette palette;
    for ( int i = 0; i < 256; ++i )
    {
        palette[i] = { uint8_t( i ), uint8_t( i ), uint8_t( i ), 255 };
    }
    std::vector<uint32_t> reference;
    for ( int reduced : { 0, 1, 0, 1 } )
    {
        settings.screenSpace = reduced;
        display.clearScreen( );
        display.drawFillRect( { 0, 0 }, 129, 400, { 255, 0, 0, 255 } );
        check( display.beginMapView( 1151, 800, 0.5 ) && display.beginFlatLighting( ),
               "begin reduced lighting scene" );
        display.drawFillRect( { 129, 0 }, 1022, 800, { 128, 128, 128, 255 } );
        // Distinct neighboring texels expose the nearest-neighbor phase.
        for ( int y = 0; y < 8; ++y )
        {
            for ( int x = 0; x < 8; ++x )
            {
                const auto c = uint8_t( 8 + x * 24 + y );
                display.drawFillRect( { 329 + x, 200 + y }, 1, 1, { c, c, c, 255 } );
            }
        }
        LightInspection probe;
        probe.x = reduced ? 230 : 331;
        probe.y = reduced ? 100 : 201;
        LightInspectionScope inspection( &probe );
        check( display.endFlatLighting( palette, { }, 16, 8 ), "shade reduced lighting scene" );
        display.endMapView( );
        check( probe.valid && std::abs( probe.finalLevel - 0.37 ) < 2e-6,
               "probe reads actual reduced/full lighting sample" );
        std::vector<uint32_t> pixels( 640 * 400 );
        check( SDL_RenderReadPixels( renderer, nullptr, SDL_PIXELFORMAT_ARGB8888, pixels.data( ), 640 * 4 ) ==
                   0,
               "read reduced lighting output" );
        if ( reference.empty( ) )
        {
            reference = pixels;
        }
        else
        {
            check(
                reference == pixels,
                "reduced color samples match full-resolution nearest presentation; toggles reallocate safely" );
        }
        check( (pixels[200 * 640 + 50] & 0xffffff) == 0xff0000, "reduced lighting preserves HUD" );
    }
    settings = saved;
}

// Verify cell cache behavior.
void exerciseCellCache( )
{
    using namespace fs_eng;
    auto shape = []( int x, int y, int z )
    {
        return x == 5 && y == 4 && z == 1 ? TileShadowKind::Box : TileShadowKind::None;
    };
    const auto key = ShadowSourceCell::at( 4.2, 4.8, 1.125, 4, 5, 0 );
    check( key == ShadowSourceCell::at( 4.8, 4.1, 1.125, 4, 5, 0 ),
           "subcell XY movement shares visibility cache" );
    check( !(key == ShadowSourceCell::at( 4.2, 4.8, 1.375, 4, 5, 0 )),
           "stair height invalidates cached source" );
    std::array<std::optional<ShadowSourceCell>, 4> sources;
    sources[0] = key;
    sources[1] = key;
    std::vector<FlatLightReceiver> targets = { { 4, 4, 1 }, { 5, 4, 1 }, { 6, 4, 1 },
                                               { 5, 4, 2 }, { 4, 4, 0 }, { 4, 4, 3 } };
    ShadowCellCache cache;
    for ( int frame = 0; frame < 20; ++frame )
    {
        cache.update( sources, targets, 1, shape );
        if ( !cache.pending )
        {
            break;
        }
    }
    check( cache.pending == 0 && cache.grid( 0 ) && cache.grid( 1 ), "queued source fields converge" );
    const auto reference = makeLayeredGridShadows( 4.5, 4.5, key.height / 8.0, 4, 5, 0, shape );
    for ( int slot = 0; slot < 2; ++slot )
    {
        for ( const auto r : targets )
        {
            const auto& g = *cache.grid( slot );
            const int i = g.index( r.x, r.y, r.z );
            const int j = reference.index( r.x, r.y, r.z );
            check( g.visible[i] == reference.visible[j] && g.sideVisible[i] == reference.sideVisible[j],
                   "incremental cells equal full nine-sample reference on all surfaces" );
        }
    }
    cache.update( sources, targets, 1, shape );
    check( cache.updated == 0 && cache.pending == 0, "stationary source does no FOV work" );
    targets.push_back( { 7, 5, 1 } );
    for ( int frame = 0; frame < 20; ++frame )
    {
        cache.update( sources, targets, 1, shape );
        if ( !cache.pending )
        {
            break;
        }
    }
    check( cache.grid( 0 )->visible[reference.index( 7, 5, 1 )] ==
               reference.visible[reference.index( 7, 5, 1 )],
           "camera reveals missing cells without rebuilding old cells" );
    FlatLight a{ 320, 200, *cache.grid( 0 ), 4 };
    FlatLight b = a;
    b.grid = makeLayeredGridShadows( 6.5, 4.5, 1.125, 4, 5, 0, shape );
    std::vector<FlatLightReceiver> owners( 12 );
    for ( int i = 0; i < 12; ++i )
    {
        owners[i] = { int16_t( 4 + i % 4 ), 4, int16_t( 1 + i / 4 ), ReceiverSurface( i % 3 ) };
    }
    FlatShadowKernel kernel;
    FlatLightKernel radial;
    FlatShadowStats stats;
    FlatShadowStats refStats;
    std::vector<float> actual;
    std::vector<float> expected;
    for ( const auto lights :
          { std::vector<FlatLight>{ a, b }, std::vector<FlatLight>{ b }, std::vector<FlatLight>{ } } )
    {
        for ( double ambient : { 0.0, 0.2, 0.9, 1.0 } )
        {
            kernel.build( actual, 12, 1, 0, lights, 4, 32, 16, ambient, 1, 1, 4, radial, stats, &owners );
            kernel.buildReference( expected, 12, 1, 0, lights, 4, 32, 16, ambient, 1, 1, 4, radial, refStats,
                                   &owners );
            for ( size_t i = 0; i < actual.size( ); ++i )
            {
                check( std::abs( actual[i] - expected[i] ) < 2e-6,
                       "shared cell maximum matches per-source reference, including removal of winner" );
            }
        }
    }
    sources[0].reset( );
    sources[1].reset( );
    cache.update( sources, targets, 1, shape );
    check( !cache.grid( 0 ) && !cache.grid( 1 ), "retiring sources removes their contributions immediately" );
    cache.clear( );
    check( !cache.grid( 0 ), "geometry invalidation discards old visibility" );
    for ( int i = 0; i < 4; ++i )
    {
        sources[i] = key;
        sources[i]->x += i;
    }
    cache.update( sources, targets, 16, shape );
    check( cache.grid( 0 ) && !cache.grid( 1 ) && !cache.grid( 2 ) && !cache.grid( 3 ),
           "only one distinct source is updated per frame" );
    for ( int frame = 0; frame < 3; ++frame )
    {
        cache.update( sources, targets, 16, shape );
    }
    check( cache.pending == 0,
           "fair queue converges four dirty sources in four frames when each fits its budget" );
    sources[0]->radius = 14;
    sources[0]->maxZ = 13;
    std::vector<FlatLightReceiver> many;
    for ( int z = 0; z < 14; ++z )
    {
        for ( int y = -10; y < 19; ++y )
        {
            for ( int x = -10; x < 19; ++x )
            {
                many.push_back( { int16_t( x ), int16_t( y ), int16_t( z ) } );
            }
        }
    }
    const auto oldRadius = cache.grid( 0 )->radius;
    cache.update( sources, many, 1, shape );
    check( cache.pending > 0 && cache.grid( 0 )->radius == oldRadius,
           "large FOV job spans frames and retains previous completed field" );
}

// Verify tile stamp cache behavior.
void exerciseTileStampCache( )
{
    using namespace fs_eng;
    Display display;
    display.open( 640, 400 );
    std::array<uint8_t, 64 * 48> original{ }, authored{ }, replacement{ };
    for ( int y = 0; y < 48; ++y )
    {
        for ( int x = 0; x < 64; ++x )
        {
            const uint8_t pixel = (x + 2 * y) % 5 == 0 ? 255 : uint8_t( 1 + (x+y) % 6 );
            original[(47-y) * 64 + x] = pixel;
            authored[y * 64 + x] = pixel;
            replacement[y * 64 + x] = (x+y) % 7 == 0 ? 255 : uint8_t( 1 + (x * 3 + y) % 6 );
        }
    }
    Tile tile( 3, true, Tile::kWall, { 0, 0 } );
    tile.setOpaquePixels( original.data( ) );
    for ( int y = 0; y < 48; ++y )
    {
        for ( int x = 0; x < 64; ++x )
        {
            check( bool( (tile.opaqueRow( y ) >> x) & 1 ) == tile.opaqueAt( x, y ),
                   "cached opacity keeps loader orientation" );
        }
    }
    Palette palette{ };
    for ( int i = 0; i < 256; ++i )
    {
        palette[i] = { uint8_t( i ), uint8_t( i ), uint8_t( i ), 255 };
    }
    auto texture = display.createTexture( );
    struct Result
    {
        std::vector<FlatLightReceiver> owners;
        std::vector<uint8_t> mask;
        size_t count = 0;
        double sx = 0;
        double sy = 0;
    };
    for ( bool replaced : { false, true } )
    {
        check(
            texture->create8bitsSurfaceFromData( (replaced ? replacement : authored).data( ), 64, 48, 255 ),
            "stamp source surface" );
        check( texture->setPalette( palette ) && texture->loadTextureFromSurface( ), "stamp source palette" );
        for ( int step : { 1, 2 } )
        {
            for ( bool cutout : { false, true } )
            {
                for ( bool emissive : { false, true } )
                {
                    for ( auto origin : { Point2D{ 130, -7 }, Point2D{ 98, 10 }, Point2D{ 620, 375 } } )
                    {
                        auto run = [&]( bool merged )
                        {
                            const LightViewport sampling{ step };
                            const int w = sampling.width( 640 );
                            const int h = sampling.height( 400 );
                            Result out;
                            out.owners.assign( size_t( w ) * h, { 2, 3, 4 } );
                            ForegroundFrame foreground;
                            foreground.scenery = cutout;
                            foreground.sceneryZ = 2;
                            foreground.agents[0] = { 149, 14, 0, true, false, 0.7 };
                            std::optional<EmissionFrame> frame;
                            if ( emissive )
                            {
                                frame.emplace( w, h, 1.01, 0.033, true, true, true, true, sampling );
                                std::fill( frame->mask.begin( ), frame->mask.end( ), 200 );
                            }
                            EmissionRule rule{ uint16_t( (1 << 1) | (1 << 3) ), 3, 4, 40, 32, 2, 50, -1 };
                            std::optional<EmissionDrawScope> draw;
                            if ( emissive )
                            {
                                draw.emplace( &rule, origin.x, origin.y, 13 );
                            }
                            std::optional<FlatTileReceiverScope> owners;
                            if ( merged )
                            {
                                owners.emplace( &tile, &out.owners, w, h, 4, 5, 1, TileShadowKind::Box,
                                                sampling );
                            }
                            texture->render( { 0, 0 }, origin, 64, 48 );
                            if ( !merged )
                            {
                                for ( int y = sampling.firstY( std::max( 0, origin.y ) );
                                      y < std::min( 400, origin.y + 48 ); y += step )
                                {
                                    for ( int x = sampling.firstX( std::max( 129, origin.x ) );
                                          x < std::min( 640, origin.x + 64 ); x += step )
                                    {
                                        if ( tile.opaqueAt( x - origin.x, y - origin.y ) &&
                                             !foreground.removes( x, y ) )
                                        {
                                            out.owners[size_t( sampling.targetY( y ) ) * w +
                                                       sampling.targetX( x )] =
                                                tileLightReceiver( 4, 5, 1, x - origin.x, y - origin.y,
                                                                   TileShadowKind::Box );
                                        }
                                    }
                                }
                            }
                            if ( draw )
                            {
                                out.count = draw->pixels;
                                out.sx = draw->sumX;
                                out.sy = draw->sumY;
                            }
                            if ( frame )
                            {
                                out.mask = frame->mask;
                            }
                            return out;
                        };
                        const auto a = run( false );
                        const auto b = run( true );
                        check(
                            a.mask == b.mask && a.count == b.count && a.sx == b.sx && a.sy == b.sy,
                            "merged emission preserves holes, occlusion, flicker and skipped lamp samples" );
                        for ( size_t i = 0; i < a.owners.size( ); ++i )
                        {
                            const auto& x = a.owners[i];
                            const auto& y = b.owners[i];
                            check(
                                x.x == y.x && x.y == y.y && x.z == y.z && x.surface == y.surface &&
                                    x.object == y.object && x.localX == y.localX && x.localY == y.localY &&
                                    x.smooth == y.smooth,
                                "cached receivers preserve original geometry despite different displayed opacity" );
                        }
                    }
                }
            }
        }
    }
}

// Verify cpu map behavior.
void exerciseCpuMap( )
{
    Display display;
    display.open( 640, 400 );
    auto& c = fs_utl::DebugConsole::instance( );
    const auto saved = c.lights;
    const auto env = c.environment;
    c.environment.enabled = 0;
    c.lights.shadows = 0;
    c.lights.ambient = 100;
    c.lights.intensity = 100;
    fs_eng::Palette palette{ };
    palette[1] = { 255, 0, 0, 255 };
    palette[2] = { 0, 255, 0, 255 };
    palette[3] = { 0, 0, 255, 255 };
    const uint8_t data[]{ 0, 1, 2, 3, 1, 0, 3, 2, 2, 3, 0, 1, 3, 2, 1, 0 };
    auto texture = display.createTexture( );
    check( texture->create8bitsSurfaceFromData( data, 4, 4, 0 ), "CPU test indexed surface" );
    auto draw = [&]( int mode, int width )
    {
        c.cpuMap = mode;
        check( display.beginMapView( width, 400, 1 ), "CPU test map target" );
        check( display.beginFlatLighting( ), "CPU test light target" );
        texture->render( { 0, 0 }, { 130, 3 }, 4, 4 );
        texture->renderStretch( { 0, 0 }, { 138, 12 }, 4, 4, 3 );
        texture->renderExtended( { 0, 0 }, { 150, 20 }, 4, 4, 2, true );
        texture->renderExtended( { 0, 0 }, { 127, 30 }, 4, 4, 2, false );
        // P61 traces use primitives and must survive CPU composition too.
        display.drawLine( { 180, 70 }, { 188, 74 }, { 255, 209, 96, 255 } );
        display.drawPoint( { 188, 74 }, { 255, 250, 220, 255 } );
        {
            fs_eng::ForegroundFrame cutout;
            cutout.scenery = true;
            cutout.sceneryZ = 1;
            cutout.agents[0] = { 166, 50, 0, true, false, 0.65 };
            texture->renderExtended( { 0, 0 }, { 145, 40 }, 4, 4, 8, true );
        }
        check( display.endFlatLighting( palette, { }, 32, 16 ), "CPU test shade" );
        display.endMapView( );
        std::vector<uint32_t> pixels( 640 * 400 );
        check( SDL_RenderReadPixels( display.renderer( ), nullptr, SDL_PIXELFORMAT_ARGB8888, pixels.data( ),
                                     640 * 4 ) == 0,
               "CPU test final pixels" );
        return pixels;
    };
    for ( int pass = 0; pass < 2; ++pass )
    {
        if ( pass )
        {
            palette[1] = { 128, 128, 0, 255 };
        }
        check( texture->setPalette( palette ) && texture->loadTextureFromSurface( ),
               "CPU texture palette refresh" );
        if ( pass )
        {
            texture->setColorModulation( { 200, 170, 230, 255 } );
        }
        const auto reference = draw( 0, 640 );
        check( draw( 1, 640 ) == reference,
               "CPU composition preserves pixels, transparency, flip, scale, overlap and clipping" );
        check( draw( 2, 640 ) == reference, "dual composition retains reference presentation" );
        for ( int workers : { 2, 4 } )
        {
            c.lightWorkers = workers;
            check( draw( 0, 640 ) == reference, "parallel final-color rows preserve the full image" );
        }
        c.lightWorkers = 1;
        draw( 1, 700 ); // destroys the first CPU renderer and its textures
        check( draw( 1, 640 ) == reference,
               "CPU texture cache survives target resize and renderer replacement" );
    }
    c.cpuMap = 0;
    c.lights = saved;
    c.environment = env;
}

// Verify bullet emission behavior.
void exerciseBulletEmission( )
{
    using namespace fs_eng;
    Display display;
    display.open( 640, 400 );
    auto& c = fs_utl::DebugConsole::instance( );
    const auto saved = c.lights;
    const auto environment = c.environment;
    const int cpuMode = c.cpuMap;
    c.environment.enabled = 0;
    c.lights.shadows = 0;
    c.lights.ambient = 20;
    c.lights.intensity = 100;
    Palette palette{ };
    for ( int i = 0; i < 256; ++i )
    {
        palette[i] = { uint8_t( i ), uint8_t( i ), uint8_t( i ), 255 };
    }
    const uint8_t wall[]{ 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128 };
    std::array<uint8_t, 64 * 48> transparentTile;
    transparentTile.fill( 255 );
    Tile replacedTile( 3, false, Tile::kWall, { 0, 0 } );
    replacedTile.setOpaquePixels( transparentTile.data( ) );
    auto texture = display.createTexture( );
    check( texture->create8bitsSurfaceFromData( wall, 4, 4, 0 ), "bullet occluder surface" );
    check( texture->setPalette( palette ) && texture->loadTextureFromSurface( ), "bullet occluder texture" );
    for ( int mode : { 0, 1, 2 } )
    {
        c.cpuMap = mode;
        check( display.beginMapView( 640, 400, 1 ), "bullet map target" );
        check( display.beginFlatLighting( ), "bullet light target" );
        EmissionFrame emission( 640, 400, 0, 1.0 / 30, false, true, true, true );
        std::vector<FlatLightReceiver> owners( 640 * 400 );
        {
            FlatObjectReceiverScope owner( &owners, 640, 400, { 2, 3, 1, ReceiverSurface::Plane, true } );
            EmissivePrimitiveScope trace;
            display.drawLine( { 180, 70 }, { 188, 74 }, { 255, 255, 255, 255 } );
            display.drawPoint( { 188, 74 }, { 255, 255, 255, 255 } );
        }
        check( emission.mask[70 * 640 + 180] == 255 && emission.mask[74 * 640 + 188] == 255,
               "moving trace stamps its actual pixels as emissive" );
        check( emission.mask[70 * 640 + 179] == 0, "trace emission stays inside rasterized pixels" );
        check( owners[74 * 640 + 188].x == 2 && owners[74 * 640 + 188].object,
               "trace receives its own object ownership" );
        check( owners[74 * 640 + 188].projectile, "trace glow is tagged for the day/night fade" );
        {
            FlatObjectReceiverScope owner( &owners, 640, 400, { 4, 3, 1, ReceiverSurface::Plane, true } );
            texture->render( { 0, 0 }, { 180, 70 }, 4, 4 );
        }
        check( emission.mask[70 * 640 + 180] == 0 && emission.mask[74 * 640 + 188] == 255,
               "later opaque wall removes covered trace emission, retaining the uncovered head" );
        check( owners[70 * 640 + 180].x == 4, "later wall replaces trace ownership too" );
        check( !owners[70 * 640 + 180].projectile, "later wall removes the projectile-only glow tag" );
        {
            FlatObjectReceiverScope owner( &owners, 640, 400, { 2, 3, 1, ReceiverSurface::Plane, true } );
            EmissivePrimitiveScope trace;
            display.drawPoint( { 200, 90 }, { 255, 255, 255, 255 } );
        }
        {
            FlatTileReceiverScope replaced( &replacedTile, &owners, 640, 400, 4, 3, 1, TileShadowKind::Box,
                                            { } );
            texture->render( { 0, 0 }, { 200, 90 }, 4, 4 );
        }
        check( !owners[90 * 640 + 200].projectile,
               "displayed tile replacement clears the glow kind even outside original geometry ownership" );
        check( display.endFlatLighting( palette, { }, 32, 16, nullptr, &owners ), "night bullet shading" );
        display.endMapView( );
        std::vector<uint32_t> pixels( 640 * 400 );
        check( SDL_RenderReadPixels( display.renderer( ), nullptr, SDL_PIXELFORMAT_ARGB8888, pixels.data( ),
                                     640 * 4 ) == 0,
               "night bullet pixels" );
        check( (pixels[74 * 640 + 188] & 0xffffffu) == 0xffffffu,
               "emissive bullet stays bright in the night ambient" );
        check( (pixels[70 * 640 + 180] & 0xffffffu) < 0x808080u,
               "covered bullet does not illuminate the wall pixel as emission" );
    }
    // At 0.5x, a skipped source pixel must not mark a different visible pixel.
    {
        EmissionFrame emission( 640, 400, 0, 1.0 / 30, false, true, true, true, LightViewport{ 2 } );
        EmissivePrimitiveScope trace;
        trace.stamp( 182, 71 ); // sampled coordinates for target (155,35)
        check( emission.mask[35 * 640 + 155] == 255, "half-zoom emission follows the common sampling phase" );
        trace.stamp( 180, 70 );
        check( std::count( emission.mask.begin( ), emission.mask.end( ), uint8_t( 255 ) ) == 1,
               "half-zoom skipped pixels do not emit or glow through the sampled background" );
    }
    c.cpuMap = cpuMode;
    c.lights = saved;
    c.environment = environment;
}

// Verify pause key repeat behavior.
void exercisePauseKeyRepeat( )
{
    Display display;
    display.open( 640, 400 );
    SDL_FlushEvents( SDL_FIRSTEVENT, SDL_LASTEVENT );
    // SDL's poll sentinel can terminate one pass before a newly pushed event.
    auto next = [&]( fs_eng::FS_Event& event )
    {
        for ( int attempt = 0; attempt < 3; ++attempt )
        {
            if ( display.pumpEvents( event ) )
            {
                return true;
            }
        }
        return false;
    };
    for ( const auto symbol : { SDLK_SPACE, SDLK_p } )
    {
        SDL_Event key{ };
        key.type = SDL_KEYDOWN;
        key.key.keysym.sym = symbol;
        key.key.keysym.scancode = SDL_GetScancodeFromKey( symbol );
        fs_eng::FS_Event event;
        check( SDL_PushEvent( &key ) == 1 && next( event ), "initial pause key is delivered" );
        check( event.key.key.keyCode ==
                   (symbol == SDLK_SPACE ? fs_eng::kKeyCode_Space : fs_eng::kKeyCode_P),
               "pause key translates correctly" );
        key.key.repeat = 1;
        check( SDL_PushEvent( &key ) == 1 && !next( event ), "held pause key cannot repeatedly toggle" );
        key.key.repeat = 0;
        check( SDL_PushEvent( &key ) == 1 && next( event ), "next physical pause press is delivered" );
    }
    SDL_Event repeated{ };
    repeated.type = SDL_KEYDOWN;
    repeated.key.keysym.sym = SDLK_a;
    repeated.key.repeat = 1;
    fs_eng::FS_Event event;
    check( SDL_PushEvent( &repeated ) == 1 && next( event ), "other key repetition stays available" );
    SDL_Event text{ };
    text.type = SDL_TEXTINPUT;
    text.text.text[0] = ' ';
    text.text.text[1] = '\0';
    check( SDL_PushEvent( &text ) == 1 && next( event ) && event.key.key.keyCode == fs_eng::kKeyCode_Text &&
               event.key.key.codePoint == ' ',
           "spaces in text fields still arrive through text input" );
}

// Verify resizing behavior.
void exerciseResizing( )
{
    Display resizing;
    resizing.open( 640, 400 );
    resizing.resizeAndCheck( 1000, 400, 2 ); // Horizontal edge alone.
    resizing.resizeAndCheck( 640, 400, 1 );
    resizing.resizeAndCheck( 640, 650, 2 );   // Vertical edge alone.
    resizing.resizeAndCheck( 710, 430, 1 );   // Round down to nearest scale.
    resizing.resizeAndCheck( 1900, 1150, 3 ); // Corner drag, limited by desktop.
    resizing.resizeAndCheck( 640, 400, 1 );
}

// Verify free resizing behavior.
void exerciseFreeResizing( )
{
    Display resizing;
    resizing.open( 900, 550, true );
    resizing.resizeAndCheck( 930, 570, 0 );
    resizing.resizeAndCheck( 970, 570, 0 );
    resizing.resizeAndCheck( 970, 630, 0 );
}
}

// Verify gouraud behavior.
void exerciseGouraud( )
{
    using namespace fs_eng;
    // Every raster position and face must keep exactly the scalar weights.
    for ( int side = 0; side < 3; ++side )
    {
        for ( int y = 0; y < 48; ++y )
        {
            for ( int x = 0; x < 64; ++x )
            {
                FlatLightReceiver sample;
                sample.surface = ReceiverSurface( side );
                sample.localX = uint8_t( x );
                sample.localY = uint8_t( y );
                for ( const auto corners : { std::array<float, 4>{ 0.2, 0.7, 0.4, 1 },
                                             std::array<float, 4>{ 0.9, 0.1, 0.6, 0.3 } } )
                {
                    check( std::bit_cast<uint32_t>( gouraudLight( sample, corners ) ) ==
                               std::bit_cast<uint32_t>( gouraudLightReference( sample, corners ) ),
                           "cached triangle weights are bit-identical for every tile pixel and surface" );
                }
            }
        }
    }
    auto r = tileLightReceiver( 2, 2, 0, 40, 16, TileShadowKind::Floor );
    check( r.smooth && r.z == 1 && r.surface == ReceiverSurface::Plane,
           "tile stamps local coordinates and upper plane" );
    const std::array<float, 4> linear = { 0, 0.5, 0.5, 1 };
    check( std::abs( gouraudLight( r, linear ) - 0.5 ) < 2e-6,
           "plane interpolation follows world coordinates" );
    check( !tileLightReceiver( 2, 2, 0, 40, 16, TileShadowKind::StairSN ).smooth,
           "ramps retain flat receiver pending raster geometry" );
    for ( auto surface : { ReceiverSurface::Plane, ReceiverSurface::SideX, ReceiverSurface::SideY } )
    {
        r.surface = surface;
        check( std::abs( gouraudLight( r, { 0.7, 0.7, 0.7, 0.7 } ) - 0.7 ) < 2e-6,
               "constant light is preserved on every face" );
        for ( int c = 0; c < 4; ++c )
        {
            const auto p = lightReceiverCorner( r, c );
            check( (surface != ReceiverSurface::SideX || p.x > r.x + 1) &&
                       (surface != ReceiverSurface::SideY || p.y > r.y + 1),
                   "side vertices remain on their own face" );
        }
    }
    for ( auto surface : { ReceiverSurface::SideX, ReceiverSurface::SideY } )
    {
        r.surface = surface;
        r.localX = surface == ReceiverSurface::SideX ? 48 : 15;
        r.localY = 24;
        const double top = gouraudLight( r, { 0, 0, 1, 1 } );
        r.localY = 40;
        check( top - gouraudLight( r, { 0, 0, 1, 1 } ) > 0.95,
               "side height interpolation follows raster top and bottom" );
    }
    GridShadowVolume grid;
    grid.size = 5;
    grid.layers = 3;
    grid.volume3D = true;
    grid.sourceX = 2.2;
    grid.sourceY = 2.7;
    grid.sourceFootZ = 1;
    grid.opaque.assign( 75, 0 );
    grid.visible.assign( 75, 1 );
    grid.sideVisible.assign( 75, { 1, 1 } );
    grid.geometry.assign( 75, TileShadowKind::None );
    FlatLight light{ 0, 0, grid, 5 };
    std::vector<FlatLightReceiver> owners;
    for ( int x : { 16, 32, 48 } )
    {
        owners.push_back( tileLightReceiver( 2, 2, 0, x, 16, TileShadowKind::Floor ) );
    }
    auto object = owners[1];
    object.object = true;
    owners.push_back( object );
    FlatShadowKernel kernel;
    FlatLightKernel radial;
    FlatShadowStats stats;
    std::vector<float> flat;
    std::vector<float> smooth;
    kernel.build( flat, 4, 1, 0, { light }, 5, 32, 16, 0.2, 1, 1, 4, radial, stats, &owners, false );
    kernel.build( smooth, 4, 1, 0, { light }, 5, 32, 16, 0.2, 1, 1, 4, radial, stats, &owners, true );
    check( flat[0] == flat[1] && flat[1] == flat[2], "disabled Gouraud retains constant cell shading" );
    check( std::abs( smooth[0] - smooth[2] ) > 0.001, "Gouraud varies light within a tile" );
    check( smooth[3] == flat[3], "objects retain their original receiver lighting" );
    for ( size_t i = 0; i < owners.size( ); ++i )
    {
        LightInspection probe;
        probe.owner = true;
        probe.receiver = owners[i];
        probe.ambient = 0.2f;
        probe.intensity = 1;
        inspectLightContributions( probe, { light }, nullptr, 5, 32, 16, 1, 4, true, true );
        check( std::abs( probe.sources[0].level - smooth[i] ) < 2e-6,
               "source inspector agrees with Gouraud and object render values" );
        if ( !owners[i].object )
        {
            check( std::abs( gouraudLight( owners[i], probe.agentCorners ) - smooth[i] ) < 2e-6,
                   "reported merged corners reproduce rendered Gouraud value" );
        }
    }
    // A bright neighbour/source never interpolates into a fully occluded face.
    light.grid.visible[light.grid.index( 2, 2, 1 )] = 0;
    kernel.build( smooth, 4, 1, 0, { light }, 5, 32, 16, 0.2, 1, 1, 4, radial, stats, &owners, true );
    check( smooth[0] == 0.2f && smooth[1] == 0.2f && smooth[2] == 0.2f,
           "full shadow remains ambient despite lit neighbours" );
    light.grid.visible.assign( 75, 0 );
    light.grid.sideVisible.assign( 75, { 0, 0 } );
    kernel.build( smooth, 4, 1, 0, { light }, 5, 32, 16, 0.2, 1, 1, 4, radial, stats, &owners, true );
    check( smooth[0] == 0.2f, "vertex cache is rebuilt after visibility changes" );
    kernel.build( smooth, 4, 1, 0, { }, 5, 32, 16, 0.2, 1, 1, 4, radial, stats, &owners, true );
    check( smooth[0] == 0.2f, "removing sources leaves ambient" );
    auto wall = []( int x, int y, int z )
    {
        return x == 5 && y == 4 && z == 1 ? TileShadowKind::Box : TileShadowKind::None;
    };
    light.grid = makeLayeredGridShadows( 4.5, 4.5, 1, 4, 4, 0, wall );
    light.radius = 4;
    const auto before = light.grid.voxelSteps;
    LightInspection empty;
    empty.ownerBuffer = true;
    empty.ambient = 0.2f;
    empty.intensity = 1;
    inspectLightContributions( empty, { light }, nullptr, 4, 32, 16, 1, 4, true, true );
    check( empty.sources[0].level == 0.2f,
           "missing owner inside an ownership buffer stays ambient instead of inferring XY" );
    const auto blocked =
        inspectAgentLight( light, 0, { 6, 4, 1 }, 0, 0, 4, 32, 16, 0.2, 1, 1, 4, true, false, true, true );
    check( blocked.level == 0.2f && blocked.visibility == 0, "inspector explains full shadow as ambient" );
    check( blocked.rays.size( ) == 9 && std::all_of( blocked.rays.begin( ), blocked.rays.end( ),
                                                     []( const auto& ray )
                                                     {
                                                         return !ray.clear && ray.hit.x == 5 &&
                                                                ray.hit.y == 4 && ray.hit.z == 1 &&
                                                                ray.hit.kind == TileShadowKind::Box;
                                                     } ),
           "diagnostic rays identify the actual first blocking wall" );
    check( light.grid.voxelSteps == before, "debug trace leaves cached FOV counters unchanged" );
}

// Verify light capture behavior.
void exerciseLightCapture( )
{
    using namespace fs_eng;
    Display display;
    display.open( 640, 400 );
    auto& console = fs_utl::DebugConsole::instance( );
    const auto saved = console.lights;
    const auto savedEnv = console.environment;
    const auto cpu = console.cpuMap;
    console.environment.enabled = 0;
    console.cpuMap = 0;
    console.lights.ambient = 20;
    console.lights.intensity = 100;
    console.lights.shadowSteps = 4;
    console.lights.shadows = 1;
    console.lights.gouraud = 1;
    console.lights.falloff = 2;
    Palette palette{ };
    for ( int i = 0; i < 256; ++i )
    {
        palette[i] = { uint8_t( i ), uint8_t( i ), uint8_t( i ), 255 };
    }
    const auto root = std::filesystem::path( FS_TEST_ARTIFACTS ) / "light-capture";
    std::filesystem::create_directories( root );
    std::filesystem::path first;
    for ( int reduced : { 0, 1 } )
    {
        console.lights.screenSpace = reduced;
        std::filesystem::path path;
        for ( int n = 1;; ++n )
        {
            path = root / ("case-" + std::to_string( n ));
            if ( std::filesystem::create_directory( path ) )
            {
                break;
            }
        }
        if ( first.empty( ) )
        {
            first = path;
        }
        check( display.beginMapView( 1151, 800, 0.5 ) && display.beginFlatLighting( ),
               "begin diagnostic capture target" );
        SDL_SetRenderDrawColor( display.renderer( ), 160, 160, 160, 255 );
        SDL_RenderClear( display.renderer( ) );
        for ( int x = 129; x < 1151; ++x )
        {
            const auto value = uint8_t( (x*23) % 256 );
            SDL_SetRenderDrawColor( display.renderer( ), value, value, value, 255 );
            SDL_RenderDrawLine( display.renderer( ), x, 0, x, 799 );
        }
        LightViewport sampling;
        sampling.step = reduced ? 2 : 1;
        const int w = sampling.width( 1151 );
        const int h = sampling.height( 800 );
        auto shape = []( int x, int y, int z )
        {
            return x == 5 && y == 4 && z == 1 ? TileShadowKind::Box : TileShadowKind::None;
        };
        FlatLight light{ 200, 80, makeLayeredGridShadows( 4.5, 4.5, 1, 5, 4, 0, shape ), 5 };
        std::vector<FlatLightReceiver> owners( size_t( w ) * h );
        for ( size_t i = 0; i < owners.size( ); ++i )
        {
            owners[i] = tileLightReceiver( 6, 4, 0, int( i % 64 ), 16, TileShadowKind::Floor );
        }
        owners[150].object = true;
        owners[151].projectile = true;
        EmissionFrame emissions( w, h, 0, 0, false, true, false, false, sampling );
        emissions.sources = { { 6.1, 4.2, 1, 3, 0.8 }, { 6.3, 4.9, 3, 2, 0.5, 0, 0, -1, true } };
        emissions.mask[150] = 255;
        const auto expectedFrame = fs_utl::Telemetry::instance( ).renderFrame( ) + 1;
        LightCapture frame;
        frame.directory = path;
        frame.zoom = 0.5;
        frame.metadata = "test fixture\nrender_frame " + std::to_string( expectedFrame ) + "\n";
        {
            LightCaptureScope scope( &frame );
            check( display.endFlatLighting( palette, { light }, 32 / sampling.step, 16 / sampling.step,
                                            nullptr, &owners ),
                   "capture preserves successful rendering" );
        }
        check( frame.rendered, "capture was persisted before presentation" );
        display.endMapView( );
        std::vector<uint32_t> screen( 640 * 400 );
        check( SDL_RenderReadPixels( display.renderer( ), nullptr, SDL_PIXELFORMAT_ARGB8888, screen.data( ),
                                     640 * 4 ) == 0,
               "read captured nearest zoom presentation" );
        bool floorDiffers = false;
        for ( int y : { 5, 100, 200, 399 } )
        {
            for ( int x = 129; x < 640; x += 37 )
            {
                check( (screen[size_t( y ) * 640 + x] & 0xffffff) ==
                           (frame.output[frame.sampleIndex( x, y )] & 0xffffff),
                       "pixel inspection maps to the exact nearest displayed lighting sample" );
                const size_t floorSample =
                    size_t( sampling.targetY( y * 2 ) ) * w + sampling.targetX( 129 + (x-129) * 2 );
                floorDiffers = floorDiffers || ((screen[size_t( y ) * 640 + x] & 0xffffff) !=
                                                 (frame.output[floorSample] & 0xffffff));
            }
        }
        if ( !reduced )
        {
            check(
                floorDiffers,
                "nearest presentation differs from floor-only cursor sampling at full-resolution half zoom" );
        }
        display.updateScreen( );
        auto loaded = LightCapture::load( path / "frame.bin" );
        check( loaded.sampling == sampling.step && loaded.zoom == 0.5 && loaded.lights.size( ) == 1 &&
                   loaded.locals.size( ) == 2,
               "capture round trip metadata" );
        check( loaded.receivers[150].object && loaded.receivers[151].projectile,
               "capture preserves receiver flags" );
        check( loaded.lights[0].grid.geometry == light.grid.geometry &&
                   loaded.lights[0].grid.visible == light.grid.visible,
               "capture preserves exact retained FOV and geometry" );
        const auto [agent, local] = loaded.replay( );
        for ( size_t i = 0; i < agent.size( ); ++i )
        {
            if ( i % w >= 129 )
            {
                check( agent[i] == loaded.agentLevels[i] && local[i] == loaded.localLevels[i],
                       "cold replay exactly matches actual SDL brightness stages" );
            }
        }
        bool rejected = false;
        try
        {
            loaded.save( path / "frame.bin" );
        }
        catch ( const std::exception& )
        {
            rejected = true;
        }
        check( rejected && LightCapture::load( path / "frame.bin" ).output == loaded.output,
               "capture refuses replacement of existing data" );
        for ( const auto* image : { "map-input.png", "map-lit.png", "screen.png" } )
        {
            std::ifstream file( path / image, std::ios::binary );
            char signature[8]{ };
            file.read( signature, 8 );
            check( file.good( ) &&
                       std::string_view( signature, 8 ) == std::string_view( "\x89PNG\r\n\x1a\n", 8 ),
                   "capture creates valid PNG files" );
        }
        std::ifstream status( path / "status.txt" );
        std::string state;
        std::getline( status, state );
        check( state.starts_with( "COMPLETE" ),
               "capture status is complete only after same-frame screenshot" );
        std::ifstream metadata( path / "manifest.txt" );
        const std::string manifest( (std::istreambuf_iterator<char>( metadata )), { } );
        check( manifest.find( "SCREEN render_frame " + std::to_string( expectedFrame ) + "\n" ) !=
                   std::string::npos,
               "capture manifest and screenshot use the same presented frame number" );
    }
    const auto malformed = root / "malformed.bin";
    {
        std::ofstream file( malformed, std::ios::binary );
        file << "LCAP\1\0\0\0";
    }
    bool rejected = false;
    try
    {
        LightCapture::load( malformed );
    }
    catch ( const std::exception& )
    {
        rejected = true;
    }
    check( rejected, "truncated capture rejected" );
    {
        std::ifstream source( first / "frame.bin", std::ios::binary );
        std::string data( (std::istreambuf_iterator<char>( source )), { } );
        data[8] = char( 0xff );
        data[9] = char( 0xff );
        data[10] = char( 0xff );
        data[11] = 0x7f;
        std::ofstream file( malformed, std::ios::binary | std::ios::trunc );
        file.write( data.data( ), std::streamsize( data.size( ) ) );
    }
    rejected = false;
    try
    {
        LightCapture::load( malformed );
    }
    catch ( const std::exception& )
    {
        rejected = true;
    }
    check( rejected, "oversized capture rejected before frame allocation" );
    LightCapture distant;
    distant.width = 130;
    distant.height = 1;
    distant.agentLevels.assign( 130, 0.2 );
    distant.localLevels = distant.agentLevels;
    distant.input.assign( 130, 0xff000000 );
    distant.output = distant.input;
    distant.receivers.assign( 130, { 0, 0, 0 } );
    FlatLight light{ 0, 0,
                     makeLayeredGridShadows( 1.5, 1.5, 1, 2, 2, 0,
                                             []( int, int, int )
                                             {
                                                 return TileShadowKind::None;
                                             } ),
                     2 };
    distant.lights = { light, light };
    distant.lights[0].grid.x0 = distant.lights[0].grid.y0 = -65536;
    distant.lights[1].grid.x0 = distant.lights[1].grid.y0 = 65536;
    distant.save( first / "bad-union.bin" );
    rejected = false;
    try
    {
        LightCapture::load( first / "bad-union.bin" );
    }
    catch ( const std::exception& )
    {
        rejected = true;
    }
    check( rejected, "capture bounds combined grid allocation, not just individual grids" );
    console.lights = saved;
    console.environment = savedEnv;
    console.cpuMap = cpu;
}

// Run the display regression checks.
int main( int argc, char** argv )
{
    if ( argc == 1 || (argc == 2 && std::string_view( argv[1] ) == "--apply-native") )
    {
        Display live;
        live.liveApply( argc == 2 && std::string_view( argv[1] ) == "--apply-native" );
    }
    if ( argc == 2 && std::string_view( argv[1] ) == "--apply-native" )
    {
        std::puts( "Native live display regression passed." );
        return 0;
    }

    fs_utl::DebugConsole::instance( ).environment.enabled =
        0; // isolate display/light regressions from day cycle
    if ( argc == 2 && std::string_view( argv[1] ) == "--lighting-only" )
    {
        exerciseLightCapture( );
        exerciseStablePan( );
        exerciseScreenLight( );
        exerciseCellCache( );
        exerciseGouraud( );
        exerciseLightingReference( );
        std::puts( "Lighting regression passed (flat reference and per-floor grid shadows)." );
        return 0;
    }
    tileInspection( );
    if ( argc == 2 && std::string_view( argv[1] ) == "--init-failure" )
    {
        try
        {
            Display display;
            display.initialize( false );
        }
        catch ( const std::exception& )
        {
            std::puts( "Initialization failure handled; partial SDL resources destroyed." );
            return 0;
        }
        check( false, "invalid driver must fail initialization" );
    }
    if ( argc == 2 && std::string_view( argv[1] ) == "--resize-only" )
    {
        exerciseResizing( );
        exerciseFreeResizing( );
        for ( bool freeScaling : { false, true } )
        {
            Display maximized;
            maximized.open( 900, 550, freeScaling );
            maximized.maximizeAndCheck( freeScaling );
        }
        std::puts( "Native window resize regression passed." );
        return 0;
    }
    for ( int scale : { 0, 1, 2, 3, 8, 1000000 } )
    {
        Display startup;
        startup.startupScale( scale );
    }
    exercise( 640, 400 );
    exercise( 1920, 1080 );
    exercise( 1280, 1024 );
    exercise( 1366, 768 );
    exercise( 1920, 1080, true );
    exercise( 1280, 1024, true );
    exercise( 1366, 768, true );
    exerciseMapZoom( );
    exerciseCooldownCursor( );
    exercisePauseKeyRepeat( );
    exerciseCpuMap( );
    exerciseBulletEmission( );
    exerciseTileStampCache( );
    exerciseResizing( );
    exerciseFreeResizing( );
    for ( bool freeScaling : { false, true } )
    {
        Display desktop;
        desktop.fullscreen( freeScaling );
    }
    std::puts( "Display regression passed (integer and free scaling)." );
}
