/*
 *  FreeSynd - a remake of the classic Bullfrog game "Syndicate".
 *
 *   Copyright (C) 2005  Stuart Binge  <skbinge@gmail.com>
 *   Copyright (C) 2005  Joost Peters  <joostp@users.sourceforge.net>
 *   Copyright (C) 2006  Trent Waddington <qg@biodome.org>
 *   Copyright (C) 2010, 2024-2025  Benoit Blancard <benblan@users.sourceforge.net>
 *
 *   This program is free software: you can redistribute it and/or
 *  modify it under the terms of the GNU General Public License as 
 *  published by the Free Software Foundation, either version 3 of the
 *  License, or (at your option) any later version.
 *
 *   This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of 
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 *  See the GNU General Public License for more details.
 *
 *   You should have received a copy of the GNU General Public License
 *  along with this program. If not, see <https://www.gnu.org/licenses/>. 
 * 
 */

#include "system_sdl.h"
#include "version.h"
#include "fs-engine/gfx/emissive.h"
#include "fs-engine/gfx/lightdebug.h"
#include "fs-engine/gfx/lightcapture.h"
#include "fs-engine/gfx/weather.h"
#include "debug_overlay.h"
#include "fs-utils/debug/debug.h"

#ifdef HAVE_SDL_MIXER

#include "mixer/sdlmixeraudio.h"

#endif // HAVE_SDL_MIXER

#include <SDL_image.h>
#include <algorithm>
#include <chrono>
#include <cstring>
#include <bit>
#include <cmath>
#include <limits>
#include <memory>
#include <format>
#include "utf8.h"

#include "fs-engine/config.h"
#include "fs-engine/sound/audio.h"
#include "fs-utils/io/file.h"
#include "fs-utils/log/log.h"
#include "fstexture_sdl.h"

namespace fs_eng {
namespace
{

// Write captured pixels to a PNG file.
void saveCapturePng( const std::filesystem::path& path, int width, int height,
                     const std::vector<uint32_t>& pixels )
{
    if ( std::filesystem::exists( path ) )
    {
        throw std::runtime_error( "Capture image already exists" );
    }
    auto* surface = SDL_CreateRGBSurfaceWithFormatFrom( const_cast<uint32_t*>( pixels.data( ) ), width,
                                                        height, 32, width * 4, SDL_PIXELFORMAT_ARGB8888 );
    if ( !surface )
    {
        throw std::runtime_error( SDL_GetError( ) );
    }
    const int result = IMG_SavePNG( surface, Log::pathText( path ).c_str( ) );
    SDL_FreeSurface( surface );
    if ( result != 0 )
    {
        throw std::runtime_error( IMG_GetError( ) );
    }
}
}

SDL_Joystick *joy = NULL;

const int SystemSDL::kCursorWidth = 24;

SystemSDL::SystemSDL() {
    keyModState_ = 0;

    pCursorTexture_ = nullptr;
    pWindow_ = nullptr;
    pRenderer_ = nullptr;
    cursor_visible_ = false;
    cursor_x_ = cursor_y_ = 0;
    update_cursor_ = false;
    viewportActive_ = false;
}

SystemSDL::~SystemSDL() {
    CpuMapFrame::active.reset( );
    cpuMap_.reset( );
    if ( mapTarget_ )
    {
        SDL_DestroyTexture( mapTarget_ );
    }
    if ( lightTarget_ )
    {
        SDL_DestroyTexture( lightTarget_ );
    }
    if ( lightOutput_ )
    {
        SDL_DestroyTexture( lightOutput_ );
    }
    if ( debugFont_ )
    {
        SDL_DestroyTexture( debugFont_ );
    }
    if (pCursorTexture_) {
        SDL_DestroyTexture(pCursorTexture_);
        pCursorTexture_ = nullptr;
    }

    if (audio_) {
        audio_->quit();
    }

    // Destroy SDL_Image Lib
    IMG_Quit();

    if (pRenderer_) {
        SDL_DestroyRenderer(pRenderer_);
        pRenderer_ = nullptr;
    }

    if (pWindow_) {
        SDL_DestroyWindow( pWindow_ );
        pWindow_ = nullptr;
    }

    SDL_Quit();
}

// Initialize SDL and create the game display.
void SystemSDL::initialize( bool fullscreen, int windowScale, bool freeScaling, int windowWidth,
                            int windowHeight )
{
    LOG(Log::k_FLG_INFO, "SystemSDL", "initialize", ("initializing System SDL"))

    if (SDL_Init( SDL_INIT_VIDEO ) < 0) {
        throw InitializationFailedException(std::format("Critical error, SDL could not be initialized! SDL Error :  {}", SDL_GetError()));
    }

    // Console scripts belong to the game directory, independent of the process cwd.
    const std::unique_ptr<char, decltype( &SDL_free )> basePath( SDL_GetBasePath( ), SDL_free );
    if ( !basePath )
    {
        throw InitializationFailedException(
            std::format( "Cannot locate game directory: {}", SDL_GetError( ) ) );
    }
    const std::string baseDirectory( basePath.get( ) );
    fs_utl::DebugConsole::instance( ).setScriptDirectory(
        std::filesystem::path( std::u8string( baseDirectory.begin( ), baseDirectory.end( ) ) ) );

    // Preserve the complete image and use crisp pixels at any output size.
    SDL_SetHint( SDL_HINT_RENDER_LOGICAL_SIZE_MODE, "letterbox" );
    SDL_SetHint( SDL_HINT_RENDER_SCALE_QUALITY, "nearest" );
    pWindow_ = createWindow( fullscreen, windowScale, freeScaling, windowWidth, windowHeight );

    if (pWindow_ == nullptr) {
        throw InitializationFailedException(std::format("Critical error, SDL could not be initialized! SDL Error :  {}", SDL_GetError()));
    }

    pRenderer_ = SDL_CreateRenderer(pWindow_, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (pRenderer_ == nullptr) {
        throw InitializationFailedException(std::format("Critical error, SDL could not be initialized! SDL Error :  {}", SDL_GetError()));
    }

    SDL_RendererInfo rendererInfo{ };
    if ( SDL_GetRendererInfo( pRenderer_, &rendererInfo ) == 0 )
    {
        FSINFO( Log::k_FLG_GFX, "SystemSDL", "initialize",
                ("Renderer: %s, accelerated=%d, vsync=%d; GPU timestamps unavailable", rendererInfo.name,
                  (rendererInfo.flags & SDL_RENDERER_ACCELERATED) != 0,
                  (rendererInfo.flags & SDL_RENDERER_PRESENTVSYNC) != 0) )
    }

    // initialize the screen to black
    SDL_SetRenderDrawColor(pRenderer_, 0, 0, 0, 255);
    SDL_RenderClear(pRenderer_);
    configureRenderer( );

    // Init SDL_Image library
    int sdlImgFlags = IMG_INIT_PNG;
    int initted = IMG_Init(sdlImgFlags);
    if ( (initted & sdlImgFlags) != sdlImgFlags ) {
        throw InitializationFailedException(std::format("Critical error, SDL_Image could not be initialized! SDL Error :  {}", IMG_GetError()));
    } else {
        // Load the cursor sprites
        if (loadCursorSprites()) {
            // Cursor movement is managed by the application
            SDL_ShowCursor(SDL_DISABLE);
        }
        // At first the cursor is hidden
        hideCursor();
        useMenuCursor();
    }

    // Audio initialization
#ifdef HAVE_SDL_MIXER
    audio_ = std::make_unique<SdlMixerAudio>();
#else
    audio_ = std::make_unique<DefaultAudio>();
#endif

    audio_->setWindowFocus( (SDL_GetWindowFlags( pWindow_ ) & SDL_WINDOW_INPUT_FOCUS) != 0 );
    if (!audio_->init()) {
        FSINFO(Log::k_FLG_SND, "SystemSDL", "Init", ("Couldn't initialize Sound System : no sound will be played."))
    }

    // Be sure that we don't receive unusefull text events
    // TextInput are activated when user clicks in a textfield
    SDL_StopTextInput();
}

// Configure SDL rendering for the current display settings.
void SystemSDL::configureRenderer( )
{
    if ( SDL_RenderSetLogicalSize( pRenderer_, fs_eng::kScreenWidth, fs_eng::kScreenHeight ) < 0 ||
         SDL_RenderSetIntegerScale( pRenderer_, freeScaling_ ? SDL_FALSE : SDL_TRUE ) < 0 )
    {
        throw InitializationFailedException(
            std::format( "Could not set screen scale: {}", SDL_GetError( ) ) );
    }
    captureWindowInputTransform( );
}

// Capture the mapping between window pixels and logical coordinates.
void SystemSDL::captureWindowInputTransform( )
{
    float sx;
    float sy;
    SDL_RenderGetScale( pRenderer_, &sx, &sy );
    inputScaleX_ = sx;
    inputScaleY_ = sy;
    SDL_RenderSetScale( pRenderer_, 1, 1 );
    SDL_RenderGetViewport( pRenderer_, &inputViewport_ );
    SDL_RenderSetScale( pRenderer_, sx, sy );
    int windowWidth;
    int windowHeight;
    int outputWidth;
    int outputHeight;
    SDL_GetWindowSize( pWindow_, &windowWidth, &windowHeight );
    SDL_GetRendererOutputSize( pRenderer_, &outputWidth, &outputHeight );
    inputPixelRatioX_ = double( outputWidth ) / windowWidth;
    inputPixelRatioY_ = double( outputHeight ) / windowHeight;
}

// Check whether the current input state allows camera movement.
bool SystemSDL::acceptsCameraInput( )
{
    return pWindow_ && (SDL_GetWindowFlags( pWindow_ ) & SDL_WINDOW_INPUT_FOCUS) &&
           !SDL_IsTextInputActive( ) && !(SDL_GetModState( ) & (KMOD_CTRL | KMOD_ALT));
}

// Check whether this window receives pointer events.
bool SystemSDL::hasMouseFocus( )
{
    return pWindow_ && SDL_GetMouseFocus( ) == pWindow_;
}

// Return the requested horizontal and vertical camera motion.
Point2D SystemSDL::cameraPanDirection( )
{
    if ( !acceptsCameraInput( ) )
    {
        return { 0, 0 };
    }
    const Uint8* keys = SDL_GetKeyboardState( nullptr );
    return { int( keys[SDL_SCANCODE_D] || keys[SDL_SCANCODE_RIGHT] ) -
                 int( keys[SDL_SCANCODE_A] || keys[SDL_SCANCODE_LEFT] ),
             int( keys[SDL_SCANCODE_S] || keys[SDL_SCANCODE_DOWN] ) -
                 int( keys[SDL_SCANCODE_W] || keys[SDL_SCANCODE_UP] ) };
}

// Create the SDL game window with the selected scaling mode.
SDL_Window* SystemSDL::createWindow( bool fullscreen, int windowScale, bool freeScaling, int windowWidth,
                                     int windowHeight )
{
    freeScaling_ = freeScaling;
    SDL_Window *sdlWindow = nullptr;
    if (fullscreen) {
        sdlWindow =
            SDL_CreateWindow( FS_APPLICATION_TITLE,
                             SDL_WINDOWPOS_UNDEFINED,
                             SDL_WINDOWPOS_UNDEFINED,
                              fs_eng::kScreenWidth, fs_eng::kScreenHeight, SDL_WINDOW_FULLSCREEN_DESKTOP );
    } else {
        sdlWindow = SDL_CreateWindow( FS_APPLICATION_TITLE,
                          SDL_WINDOWPOS_UNDEFINED,
                          SDL_WINDOWPOS_UNDEFINED,
                          fs_eng::kScreenWidth, fs_eng::kScreenHeight,
                                      SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE
                          );
    }

    if ( sdlWindow )
    {
        SDL_SetWindowMinimumSize( sdlWindow, fs_eng::kScreenWidth, fs_eng::kScreenHeight );
        if ( !fullscreen )
        {
            if ( freeScaling_ )
            {
                const Point2D maximum = getMaxWindowSize( sdlWindow );
                SDL_SetWindowSize( sdlWindow,
                                   std::min( std::clamp( windowWidth, kScreenWidth, 16384 ), maximum.x ),
                                   std::min( std::clamp( windowHeight, kScreenHeight, 16384 ), maximum.y ) );
            }
            else
            {
                const int scale = fitWindowScale( sdlWindow, windowScale );
                windowScale_ = scale;
                SDL_SetWindowSize( sdlWindow, fs_eng::kScreenWidth * scale, fs_eng::kScreenHeight * scale );
                FSINFO( Log::k_FLG_GFX, "SystemSDL", "createWindow",
                        ("Window scale: requested %d, using %d (%dx%d)", windowScale, scale,
                          fs_eng::kScreenWidth * scale, fs_eng::kScreenHeight * scale) );
            }
            SDL_SetWindowPosition( sdlWindow, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED );
        }
    }
    return sdlWindow;
}

// Return the maximum usable window dimensions.
Point2D SystemSDL::getMaxWindowSize( SDL_Window* window )
{
    SDL_Rect usable;
    if ( SDL_GetDisplayUsableBounds( SDL_GetWindowDisplayIndex( window ), &usable ) == 0 )
    {
        int top = 0;
        int left = 0;
        int bottom = 0;
        int right = 0;
        if ( SDL_GetWindowBordersSize( window, &top, &left, &bottom, &right ) < 0 )
        {
            top = left = bottom = right = 0;
        }
        return { std::max( kScreenWidth, usable.w - left - right ),
                 std::max( kScreenHeight, usable.h - top - bottom ) };
    }
    return { std::numeric_limits<int>::max( ), std::numeric_limits<int>::max( ) };
}

// Choose the largest integer scale that fits the available space.
int SystemSDL::fitWindowScale( SDL_Window* window, int requestedScale )
{
    const Point2D maximum = getMaxWindowSize( window );
    return std::min( std::clamp( requestedScale, 1, 8 ),
                     std::min( maximum.x / kScreenWidth, maximum.y / kScreenHeight ) );
}

// Adjust the window to an integer multiple of the logical resolution.
void SystemSDL::snapWindowSize( int width, int height )
{
    if ( freeScaling_ ||
         (SDL_GetWindowFlags( pWindow_ ) & (SDL_WINDOW_FULLSCREEN_DESKTOP | SDL_WINDOW_MINIMIZED)) )
    {
        return;
    }
    int currentWidth;
    int currentHeight;
    SDL_GetWindowSize( pWindow_, &currentWidth, &currentHeight );
    // Resizing creates more size events. Ignore stale events to prevent a loop.
    if ( width != currentWidth || height != currentHeight )
    {
        return;
    }
    const float widthScale = static_cast<float>( width ) / fs_eng::kScreenWidth;
    const float heightScale = static_cast<float>( height ) / fs_eng::kScreenHeight;
    // Let either edge drive the resize, including when the other edge is fixed.
    const float requested = std::abs( widthScale - windowScale_ ) >= std::abs( heightScale - windowScale_ )
                                ? widthScale
                                : heightScale;
    windowScale_ = fitWindowScale( pWindow_, static_cast<int>( std::lround( requested ) ) );
    const int snappedWidth = fs_eng::kScreenWidth * windowScale_;
    const int snappedHeight = fs_eng::kScreenHeight * windowScale_;
    if ( SDL_GetWindowFlags( pWindow_ ) & SDL_WINDOW_MAXIMIZED )
    {
        SDL_RestoreWindow( pWindow_ );
    }
    SDL_GetWindowSize( pWindow_, &currentWidth, &currentHeight );
    if ( currentWidth != snappedWidth || currentHeight != snappedHeight )
    {
        SDL_SetWindowSize( pWindow_, snappedWidth, snappedHeight );
    }
}

// Apply presentation preferences to the existing window and renderer.
bool SystemSDL::applyDisplaySettings( bool fullscreen, int windowScale, bool freeScaling,
                                      int windowWidth, int windowHeight )
{
    if ( !pWindow_ || !pRenderer_ || SDL_GetRenderTarget( pRenderer_ ) )
    {
        return false;
    }
    const Uint32 previousFlags = SDL_GetWindowFlags( pWindow_ );
    const bool previousFreeScaling = freeScaling_;
    const int previousScale = windowScale_;
    int previousWidth;
    int previousHeight;
    int previousX;
    int previousY;
    SDL_GetWindowSize( pWindow_, &previousWidth, &previousHeight );
    SDL_GetWindowPosition( pWindow_, &previousX, &previousY );
    const Uint32 fullscreenFlags = fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0;
    if ( SDL_SetWindowFullscreen( pWindow_, fullscreenFlags ) != 0 )
    {
        return false;
    }
    try
    {
        freeScaling_ = freeScaling;
        if ( !fullscreen )
        {
            SDL_RestoreWindow( pWindow_ );
            SDL_SetWindowResizable( pWindow_, SDL_TRUE );
            if ( freeScaling_ )
            {
                const Point2D maximum = getMaxWindowSize( pWindow_ );
                SDL_SetWindowSize( pWindow_,
                    std::min( std::clamp( windowWidth, kScreenWidth, 16384 ), maximum.x ),
                    std::min( std::clamp( windowHeight, kScreenHeight, 16384 ), maximum.y ) );
            }
            else
            {
                windowScale_ = fitWindowScale( pWindow_, windowScale );
                SDL_SetWindowSize( pWindow_, kScreenWidth * windowScale_, kScreenHeight * windowScale_ );
            }
            SDL_SetWindowPosition( pWindow_, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED );
        }
        configureRenderer( );
        return true;
    }
    catch ( const std::exception& )
    {
        freeScaling_ = previousFreeScaling;
        windowScale_ = previousScale;
        SDL_SetWindowFullscreen( pWindow_, previousFlags & SDL_WINDOW_FULLSCREEN_DESKTOP );
        SDL_SetWindowResizable( pWindow_, (previousFlags & SDL_WINDOW_RESIZABLE) ? SDL_TRUE : SDL_FALSE );
        if ( !(previousFlags & SDL_WINDOW_FULLSCREEN) )
        {
            SDL_SetWindowSize( pWindow_, previousWidth, previousHeight );
            SDL_SetWindowPosition( pWindow_, previousX, previousY );
            if ( previousFlags & SDL_WINDOW_MAXIMIZED )
            {
                SDL_MaximizeWindow( pWindow_ );
            }
        }
        try
        {
            configureRenderer( );
        }
        catch ( const std::exception& )
        {
            return false;
        }
        return false;
    }
}

void SystemSDL::showError(const char *errorMsg) {
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,
                                "Error in OpenSynd",
                                errorMsg,
                                pWindow_);
    FSERR(Log::k_FLG_IO, "SystemSDL", "showError", (errorMsg));
}

/*!
 * Clear the screen with the black color.
 * @return True if ok.
 */
bool SystemSDL::clearScreen() {
    mapZoom_ = 1;
    SDL_SetRenderDrawColor(pRenderer_, 0x00, 0x00, 0x00, 0xFF);
    return SDL_RenderClear(pRenderer_);
}

void SystemSDL::updateScreen() {        
    {
        fs_utl::DebugScope render( fs_utl::Metric::Render );
        if ( cursor_visible_ )
        {
            SDL_Rect dst;

            dst.x = cursor_x_ - cursor_hs_x_;
            dst.y = cursor_y_ - cursor_hs_y_;
            dst.w = dst.h = kCursorWidth;

            SDL_RenderCopy( pRenderer_, pCursorTexture_, &cursor_rect_, &dst );
            drawTargetReadiness( );
            update_cursor_ = false;
        }

        RenderDebugOverlay( pRenderer_, debugFont_, mapZoom_ );
    }
    if ( !captureScreenshot_.empty( ) )
    {
        const auto directory = std::move( captureScreenshot_ );
        captureScreenshot_.clear( );
        try
        {
            int width = 0;
            int height = 0;
            if ( SDL_GetRendererOutputSize( pRenderer_, &width, &height ) != 0 || width <= 0 || height <= 0 ||
                 size_t( width ) * height > 32 * 1024 * 1024 )
            {
                throw std::runtime_error( "Invalid screenshot output size" );
            }
            std::vector<uint32_t> pixels( size_t( width ) * height );
            if ( SDL_RenderReadPixels( pRenderer_, nullptr, SDL_PIXELFORMAT_ARGB8888, pixels.data( ),
                                       width * 4 ) != 0 )
            {
                throw std::runtime_error( SDL_GetError( ) );
            }
            saveCapturePng( directory / "screen.png", width, height, pixels );
            std::ofstream manifest( directory / "manifest.txt", std::ios::app );
            float sx = 1;
            float sy = 1;
            SDL_RenderGetScale( pRenderer_, &sx, &sy );
            SDL_RenderSetScale( pRenderer_, 1, 1 );
            SDL_Rect physical;
            SDL_RenderGetViewport( pRenderer_, &physical );
            SDL_RenderSetScale( pRenderer_, sx, sy );
            manifest << "\nSCREEN output_size " << width << ' ' << height << "\nSCREEN physical_viewport "
                     << physical.x << ' ' << physical.y << ' ' << physical.w << ' ' << physical.h
                     << "\nSCREEN logical_scale " << sx << ' ' << sy
                     << "\nSCREEN analysis_coordinates 640 400\n"
                     << "SCREEN render_frame " << fs_utl::Telemetry::instance( ).renderFrame( ) << '\n';
            manifest.close( );
            if ( manifest.fail( ) )
            {
                throw std::runtime_error( "Cannot append screenshot transform" );
            }
            std::ofstream status( directory / "status.txt" );
            status << "COMPLETE: frame.bin, map-input.png, map-lit.png and screen.png\n";
            status.close( );
            if ( status.fail( ) )
            {
                throw std::runtime_error( "Cannot finish capture status" );
            }
            Log::write( "INFO", "DebugCapture", "Capture complete: " + Log::pathText( directory ) );
        }
        catch ( const std::exception& e )
        {
            std::ofstream( directory / "status.txt" )
                << "PARTIAL: lighting data saved; screenshot/status failed: " << e.what( ) << '\n';
            Log::write( "ERROR", "DebugCapture", e.what( ) );
        }
    }
    // Present can wait for VSync: keep it out of CPU Render.
    fs_utl::DebugScope present( fs_utl::Metric::Present );
    SDL_RenderPresent( pRenderer_ );
}

// Update the shot cycle displayed at the cursor.
void SystemSDL::setTargetReadiness( double readiness )
{
    readiness = std::clamp( readiness, -1.0, 1.0 );
    if ( readiness < 1 )
    {
        readinessFadeStart_ = -1;
    }
    else if ( targetReadiness_ >= 0 && targetReadiness_ < 1 )
    {
        readinessFadeStart_ = presentationTime_;
    }
    targetReadiness_ = readiness;
}

// Draw the cooldown ring for the current shot cycle.
void SystemSDL::drawTargetReadiness( )
{
    double opacity = 1;
    if ( targetReadiness_ == 1 )
    {
        if ( readinessFadeStart_ < 0 )
        {
            return;
        } // Already ready when entering or enabling the HUD.
        const double t = std::clamp( (presentationTime_-readinessFadeStart_) / 0.25, 0.0, 1.0 );
        opacity = 1 - t * t * (3 - 2 * t);
    }
    if ( targetReadiness_ >= 0 && opacity > 0 )
    {
        SDL_BlendMode previousBlend;
        SDL_GetRenderDrawBlendMode( pRenderer_, &previousBlend );
        SDL_SetRenderDrawBlendMode( pRenderer_, SDL_BLENDMODE_BLEND );
        // Clockwise ring from twelve o'clock. The dim remainder stays at 50% opacity.
        const bool red = cursor_rect_.x == 72;
        struct RingPixel
        {
            int x;
            int y;
            double angle;
        };
        static const auto ring = []
        {
            std::vector<RingPixel> pixels;
            for ( int y = -5; y <= 5; ++y )
            {
                for ( int x = -5; x <= 5; ++x )
                {
                    const int r2 = x * x + y * y;
                    if ( r2 < 21 || r2 > 30 )
                    {
                        continue;
                    }
                    double angle = std::atan2( double( x ), double( -y ) );
                    if ( angle < 0 )
                    {
                        angle += 6.283185307179586;
                    }
                    pixels.push_back( { x, y, angle } );
                }
            }
            std::sort( pixels.begin( ), pixels.end( ),
                       []( auto a, auto b )
                       {
                           return a.angle < b.angle;
                       } );
            return pixels;
        }( );
        const auto filled = static_cast<size_t>( targetReadiness_ * ring.size( ) );
        for ( size_t i = 0; i < ring.size( ); ++i )
        {
            SDL_SetRenderDrawColor(
                pRenderer_, red ? 255 : 235, red ? 60 : 235, red ? 8 : 255,
                static_cast<Uint8>( std::lround( (i < filled ? 255 : 128) * opacity ) ) );
            SDL_RenderDrawPoint( pRenderer_, cursor_x_ + ring[i].x, cursor_y_ + ring[i].y );
        }
        SDL_SetRenderDrawBlendMode( pRenderer_, previousBlend );
    }
}

// Prepare the map rendering target for this view.
bool SystemSDL::beginMapView( int width, int height, double zoom )
{
    captureWindowInputTransform( );
    if ( mapTarget_ && (width != mapWidth_ || height != mapHeight_) )
    {
        SDL_DestroyTexture( mapTarget_ );
        mapTarget_ = nullptr;
    }
    mapWidth_ = width;
    mapHeight_ = height;
    mapZoom_ = zoom;
    if ( !mapTarget_ )
    {
        mapTarget_ = SDL_CreateTexture( pRenderer_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, width,
                                        height );
    }
    if ( !mapTarget_ || SDL_SetRenderTarget( pRenderer_, mapTarget_ ) != 0 )
    {
        throw InitializationFailedException( "Cannot create map zoom render target" );
    }
    SDL_SetTextureBlendMode( mapTarget_, SDL_BLENDMODE_NONE );
    SDL_SetTextureScaleMode( mapTarget_, SDL_ScaleModeNearest );
    SDL_RenderSetScale( pRenderer_, 1, 1 );
    SDL_RenderSetViewport( pRenderer_, nullptr );
    SDL_RenderSetClipRect( pRenderer_, nullptr );
    SDL_SetRenderDrawColor( pRenderer_, 0, 0, 0, 255 );
    SDL_RenderClear( pRenderer_ );
    return true;
}

// Finish the map rendering pass.
void SystemSDL::endMapView( )
{
    fs_utl::DebugScope profile( fs_utl::Metric::MapCompose );
    SDL_SetRenderTarget( pRenderer_, nullptr );
    configureRenderer( );
    const SDL_Rect source{ 129, 0, mapWidth_ - 129, mapHeight_ };
    const SDL_FRect destination{ 129, 0, static_cast<float>( (mapWidth_-129) * mapZoom_ ),
                                 static_cast<float>( mapHeight_ * mapZoom_ ) };
    const SDL_Rect clip{ 129, 0, 511, 400 };
    SDL_RenderSetClipRect( pRenderer_, &clip );
    SDL_RenderCopyF( pRenderer_, mapTarget_, &source, &destination );
    SDL_RenderSetClipRect( pRenderer_, nullptr );
}

// Prepare the per-pixel lighting buffers for the frame.
bool SystemSDL::beginFlatLighting( )
{
    const int mode = fs_utl::DebugConsole::instance( ).cpuMap;
    if ( mode != cpuMode_ )
    {
        cpuMode_ = mode;
        cpuCompared_ = false;
    }
    if ( mode )
    {
        if ( !cpuMap_ || cpuMap_->surface->w != mapWidth_ || cpuMap_->surface->h != mapHeight_ )
        {
            cpuMap_ = std::make_shared<CpuMapFrame>( );
            cpuMap_->surface =
                SDL_CreateRGBSurfaceWithFormat( 0, mapWidth_, mapHeight_, 32, SDL_PIXELFORMAT_ARGB8888 );
            if ( !cpuMap_->surface )
            {
                throw InitializationFailedException( SDL_GetError( ) );
            }
            cpuMap_->renderer = SDL_CreateSoftwareRenderer( cpuMap_->surface );
            if ( !cpuMap_->renderer )
            {
                throw InitializationFailedException( SDL_GetError( ) );
            }
        }
        cpuMap_->verify = mode == 2;
        CpuMapFrame::active = cpuMap_;
        SDL_SetRenderDrawColor( cpuMap_->renderer, 0, 0, 0, 255 );
        SDL_RenderClear( cpuMap_->renderer );
    }
    const int step = fs_utl::DebugConsole::instance( ).lights.screenSpace && mapZoom_ == 0.5 ? 2 : 1;
    if ( lightSourceWidth_ != mapWidth_ || lightSourceHeight_ != mapHeight_ || step != lightSampling_.step )
    {
        if ( lightTarget_ )
        {
            SDL_DestroyTexture( lightTarget_ );
        }
        if ( lightOutput_ )
        {
            SDL_DestroyTexture( lightOutput_ );
        }
        lightTarget_ = lightOutput_ = nullptr;
        lightSourceWidth_ = mapWidth_;
        lightSourceHeight_ = mapHeight_;
        lightSampling_.step = step;
        lightWidth_ = lightSampling_.width( mapWidth_ );
        lightHeight_ = lightSampling_.height( mapHeight_ );
    }
    if ( !lightTarget_ )
    {
        lightTarget_ = SDL_CreateTexture( pRenderer_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET,
                                          lightSourceWidth_, lightSourceHeight_ );
    }
    if ( !lightOutput_ )
    {
        lightOutput_ = SDL_CreateTexture( pRenderer_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING,
                                          lightWidth_, lightHeight_ );
    }
    if ( !lightTarget_ || !lightOutput_ )
    {
        CpuMapFrame::active.reset( );
        return false;
    }
    lightPreviousTarget_ = SDL_GetRenderTarget( pRenderer_ );
    if ( SDL_SetRenderTarget( pRenderer_, lightTarget_ ) != 0 )
    {
        CpuMapFrame::active.reset( );
        return false;
    }
    SDL_RenderSetScale( pRenderer_, 1, 1 );
    SDL_RenderSetViewport( pRenderer_, nullptr );
    SDL_RenderSetClipRect( pRenderer_, nullptr );
    SDL_SetRenderDrawColor( pRenderer_, 0, 0, 0, 255 );
    SDL_RenderClear( pRenderer_ );
    return true;
}

// Sample the environmental lighting for a map pixel.
fs_utl::EnvironmentView SystemSDL::sampleEnvironment( )
{
    const auto& console = fs_utl::DebugConsole::instance( );
    return environmentState_.sample( console.environment, presentationTime_,
                                     console.lights.enabled ? console.lights.ambient / 100.0 : 1.0,
                                     campaignHour_ );
}

// Apply the lighting accumulated for this frame.
bool SystemSDL::endFlatLighting( const Palette& palette, const std::vector<FlatLight>& lights, int halfWidth,
                                 int halfHeight, FlatShadowStats* shadowStats,
                                 const std::vector<FlatLightReceiver>* receivers )
{
    auto* capture = LightCapture::active;
    auto* probe = LightInspection::active;
    const bool sample =
        probe && probe->x >= 129 && probe->x < lightWidth_ && probe->y >= 0 && probe->y < lightHeight_;
    const size_t probeIndex = sample ? size_t( probe->y ) * lightWidth_ + probe->x : 0;
    if ( probe )
    {
        probe->valid = false;
    }
    if ( shadowStats )
    {
        *shadowStats = { };
    }
    const auto settings = fs_utl::DebugConsole::instance( ).lights;
    const auto environment = sampleEnvironment( );
    const float ambient = float( std::clamp( environment.ambient, 0.0, 1.0 ) );
    const float intensity =
        ambient + ((std::max)( ambient, settings.intensity / 100.0f ) - ambient) *
                      float( environment.artificialLightStrength( settings.dayAuto != 0 ) );
    if ( fs_utl::DebugConsole::instance( ).weatherStats )
    {
        fs_utl::DebugScreenText(
            136, 380,
            std::format( "ENV {} {:05.2f}h / ambient {:.0f}% / steps {} / flash {}",
                         fs_utl::weatherNames[int( fs_utl::DebugConsole::instance( ).environment.weather )],
                         environment.hour, environment.ambient * 100,
                         fs_utl::DebugConsole::instance( ).environment.steps,
                         environment.flash > 0 ? "ON" : "off" ) );
    }
    lightPixels_.resize( lightWidth_ * lightHeight_ );
    auto& readPixels = lightSampling_.step == 1 ? lightPixels_ : lightSourcePixels_;
    readPixels.resize( size_t( lightSourceWidth_ ) * lightSourceHeight_ );
    bool success;
    {
        fs_utl::DebugScope profile( fs_utl::Metric::LightReadback );
        if ( CpuMapFrame::active && !cpuMap_->verify )
        {
            success = SDL_RenderFlush( cpuMap_->renderer ) == 0;
            for ( int y = 0; y < lightSourceHeight_; ++y )
            {
                std::memcpy( readPixels.data( ) + size_t( y ) * lightSourceWidth_,
                             static_cast<const uint8_t*>( cpuMap_->surface->pixels ) +
                                 size_t( y ) * cpuMap_->surface->pitch,
                             lightSourceWidth_ * 4 );
            }
        }
        else
        {
            success = SDL_RenderReadPixels( pRenderer_, nullptr, SDL_PIXELFORMAT_ARGB8888, readPixels.data( ),
                                            lightSourceWidth_ * 4 ) == 0;
        }
    }
    if ( CpuMapFrame::active && cpuMap_->verify && !cpuCompared_ )
    {
        if ( SDL_RenderFlush( cpuMap_->renderer ) != 0 )
        {
            throw InitializationFailedException( SDL_GetError( ) );
        }
        size_t different = 0;
        int maxChannelDelta = 0;
        for ( int y = 0; y < lightSourceHeight_; ++y )
        {
            for ( int x = 129; x < lightSourceWidth_; ++x )
            {
                const auto a = readPixels[size_t( y ) * lightSourceWidth_ + x];
                const auto b = static_cast<const uint32_t*>(
                    cpuMap_->surface->pixels )[size_t( y ) * (cpuMap_->surface->pitch/4) + x];
                if ( (a & 0xffffff) != (b & 0xffffff) )
                {
                    ++different;
                }
                for ( int shift : { 0, 8, 16 } )
                {
                    maxChannelDelta = std::max( maxChannelDelta, std::abs( int( (a >> shift) & 255 ) -
                                                                           int( (b >> shift) & 255 ) ) );
                }
            }
        }
        Log::write( "INFO", "CpuMap",
                    std::format( "RGB comparison: different={} pixels={} max_channel_delta={}", different,
                                 (lightSourceWidth_-129) * lightSourceHeight_, maxChannelDelta ) );
        cpuCompared_ = true;
    }
    CpuMapFrame::active.reset( );
    if ( success && lightSampling_.step > 1 )
    {
        for ( int y = 0; y < lightHeight_; ++y )
        {
            for ( int x = 129; x < lightWidth_; ++x )
            {
                lightPixels_[size_t( y ) * lightWidth_ + x] =
                    readPixels[size_t( lightSampling_.sourceY( y ) ) * lightSourceWidth_ +
                               lightSampling_.sourceX( x )];
            }
        }
    }
    if ( capture && success )
    {
        capture->width = lightWidth_;
        capture->height = lightHeight_;
        capture->sampling = lightSampling_.step;
        capture->halfWidth = halfWidth;
        capture->halfHeight = halfHeight;
        capture->radius = settings.radius;
        capture->ambient = ambient;
        capture->intensity = intensity;
        capture->falloff = settings.falloff;
        capture->steps = settings.shadowSteps;
        capture->shadows = settings.shadows != 0;
        capture->gouraud = settings.gouraud != 0;
        capture->lights = lights;
        capture->input = lightPixels_;
        if ( receivers )
        {
            capture->receivers = *receivers;
        }
    }
    {
        fs_utl::DebugScope profile( fs_utl::Metric::LightPalette );
        bool changed = !lightPaletteValid_;
        for ( int i = 0; i < 256; ++i )
        {
            const auto a = lightPalette_[i];
            const auto b = palette[i];
            changed = changed || a.r != b.r || a.g != b.g || a.b != b.b;
        }
        if ( success && changed )
        {
            lightRgb_.clear( );
            for ( int i = 0; i < 256; ++i )
            {
                const auto c = palette[i];
                // Keep 4-bit material slots ahead of duplicate lookup/filler colors.
                lightRgb_.try_emplace( (uint32_t( c.r ) << 16) | (uint32_t( c.g ) << 8) | c.b,
                                       static_cast<uint8_t>( i ) );
            }
            for ( int rgb = 0; rgb < 32768; ++rgb )
            {
                lightNearest_[rgb] = static_cast<uint8_t>(
                    nearestLightColor( palette, ((rgb >> 10) & 31) * 255.0f / 31,
                                       ((rgb >> 5) & 31) * 255.0f / 31, (rgb & 31) * 255.0f / 31 ) );
            }
        }
        if ( success && (changed || lightTint_ != settings.color) )
        {
            const auto tint = settings.color < 0 ? FSColor{ 255, 255, 255, 255 } : palette[settings.color];
            for ( int i = 0; i < 256; ++i )
            {
                for ( int level = 0; level <= 32; ++level )
                {
                    const auto source = palette[i];
                    const float factor = level / 32.0f;
                    const auto index = nearestLightColor( palette, source.r * factor * tint.r / 255,
                                                          source.g * factor * tint.g / 255,
                                                          source.b * factor * tint.b / 255 );
                    lightShadeIndices_[i][level] = uint8_t( index );
                    const auto c = palette[index];
                    lightShades_[i][level] =
                        0xff000000u | (uint32_t( c.r ) << 16) | (uint32_t( c.g ) << 8) | c.b;
                }
            }
            lightPalette_ = palette;
            lightTint_ = settings.color;
            lightPaletteValid_ = true;
        }
    }
    if ( success )
    {
        {
            fs_utl::DebugScope profile( fs_utl::Metric::AgentLight );
            FlatShadowStats stats;
            if ( settings.shadows )
            {
                const auto start = std::chrono::steady_clock::now( );
                shadowKernel_.build( lightLevels_, lightWidth_, lightHeight_, 129, lights, settings.radius,
                                     halfWidth, halfHeight, ambient, intensity, settings.falloff,
                                     settings.shadowSteps, lightKernel_, stats, receivers,
                                     settings.gouraud != 0 );
                stats.milliseconds =
                    std::chrono::duration<double, std::milli>( std::chrono::steady_clock::now( ) - start )
                        .count( );
            }
            else
            {
                buildFlatLightLevels( lightLevels_, lightWidth_, lightHeight_, 129, lights, settings.radius,
                                      halfWidth, halfHeight, ambient, intensity, settings.falloff,
                                      &lightKernel_ );
            }
            if ( shadowStats )
            {
                *shadowStats = stats;
            }
            if ( capture )
            {
                capture->agentLevels.assign( lightLevels_.begin( ), lightLevels_.end( ) );
            }
            if ( sample )
            {
                probe->ambient = ambient;
                probe->intensity = intensity;
                probe->shadowed = settings.shadows != 0;
                probe->ownerBuffer = receivers && receivers->size( ) == lightLevels_.size( );
                probe->owner = probe->ownerBuffer && (*receivers)[probeIndex].x >= 0 &&
                               (*receivers)[probeIndex].y >= 0 && (*receivers)[probeIndex].z >= 0;
                probe->receiver = probe->owner ? (*receivers)[probeIndex] : FlatLightReceiver{ };
                probe->agentLevel = lightLevels_[probeIndex];
            }
        }
        auto* emission = EmissionFrame::active;
        if ( emission && emission->mask.size( ) == lightPixels_.size( ) )
        {
            {
                fs_utl::DebugScope profile( fs_utl::Metric::LocalLight );
                emission->illuminate( lightLevels_, receivers, ambient, settings.gouraud != 0 );
            }
            emission->emissivePixels = std::count_if( emission->mask.begin( ), emission->mask.end( ),
                                                      []( auto value )
                                                      {
                                                          return value != 0;
                                                      } );
            {
                fs_utl::DebugScope profile( fs_utl::Metric::Glow );
                emission->buildGlow( emissionGlow_, lightPixels_, receivers );
            }
        }
        else
        {
            emission = nullptr;
        }
        if ( capture )
        {
            capture->localLevels.assign( lightLevels_.begin( ), lightLevels_.end( ) );
            if ( emission )
            {
                capture->local = emission->local;
                capture->locals = emission->sources;
                capture->mask = emission->mask;
            }
        }
        if ( sample )
        {
            probe->localLevel = lightLevels_[probeIndex];
            probe->emission = emission ? emission->mask[probeIndex] / 255.0f : 0;
            probe->finalLevel = (std::max)( probe->localLevel, probe->emission );
            inspectLightContributions( *probe, lights, emission, settings.radius, halfWidth, halfHeight,
                                       settings.falloff, settings.shadowSteps, settings.shadows != 0,
                                       settings.gouraud != 0 );
        }
        bool paletteWeather = false;
        {
            fs_utl::DebugScope profile( fs_utl::Metric::WeatherPalette );
            if ( environment.enabled )
            {
                weatherPalettes_.loadOriginals( );
            }
            paletteWeather = environment.enabled && weatherPalettes_.available( );

            if ( paletteWeather )
            {
                weatherPaletteLighting_.prepare( palette, lightShades_, weatherPalettes_, environment,
                                                 settings.color );
            }
            else if ( environment.enabled )
            {
                environmentPalette_.prepare( palette, environment );
            }
        }
        int phaseX = 0;
        int phaseY = 0;
        {
            fs_utl::DebugScope profile( fs_utl::Metric::PixelShade );
            std::array<int, 64> ambientShades;
            std::array<float, 64> thresholds;
            const int period = settings.dither ? settings.dither : 1;
            for ( int y = 0; y < period; ++y )
            {
                for ( int x = 0; x < period; ++x )
                {
                    thresholds[y * period + x] =
                        settings.dither ? (lightBayer( x, y, period ) + 0.5f) / (period*period) : 0.5f;
                    ambientShades[y * period + x] = lightShade( ambient, x, y, settings.dither );
                }
            }
            const bool stableDither = fs_utl::DebugConsole::instance( ).zoomStable && mapZoom_ < 1;
            phaseX = stableDither ? ((lightMapOrigin_.x-129) % period + period) % period : 0;
            phaseY = stableDither ? (lightMapOrigin_.y % period + period) % period : 0;
            const auto& rgbSources = lightRgb_;
            const int workers =
                environment.enabled && !paletteWeather ? 1 : fs_utl::DebugConsole::instance( ).lightWorkers;
            colorRows_.run(
                lightHeight_, workers,
                [&]( int first, int last )
                {
                    for ( int y = first; y < last; ++y )
                    {
                        for ( int x = 129; x < lightWidth_; ++x )
                        {
                            auto& pixel = lightPixels_[y * lightWidth_ + x];
                            const auto rgb = ((pixel >> 19) & 31) * 1024 + ((pixel >> 11) & 31) * 32 +
                                             ((pixel >> 3) & 31);
                            const size_t index = size_t( y ) * lightWidth_ + x;
                            const float level =
                                emission ? (std::max)( lightLevels_[index], emission->mask[index] / 255.0f )
                                         : lightLevels_[index];
                            const int dx = lightSampling_.sourceX( x ) + phaseX;
                            const int dy = lightSampling_.sourceY( y ) + phaseY;
                            const int phase = (dy%period) * period + dx % period;
                            const float scaled = level * 32;
                            const int base = static_cast<int>( scaled );
                            const int shade =
                                level == ambient
                                    ? ambientShades[phase]
                                    : (std::min)( 32, base + ((scaled-base) > thresholds[phase]) );
                            const auto exact = rgbSources.find( pixel & 0xffffffu );
                            const auto source =
                                exact == rgbSources.end( ) ? lightNearest_[rgb] : exact->second;
                            auto outputIndex = lightShadeIndices_[source][shade];
                            pixel = lightShades_[source][shade];
                            const bool ground = receivers && receivers->size( ) == lightPixels_.size( ) &&
                                                (*receivers)[index].x >= 0 &&
                                                !(*receivers)[index].object &&
                                                (*receivers)[index].surface == ReceiverSurface::Plane;
                            if ( paletteWeather )
                            {
                                pixel = weatherPaletteLighting_.color(
                                    source, shade, emission ? emission->mask[index] : 0, ground );
                            }
                            if ( emission && emission->glow && emissionGlow_[index] )
                            {
                                const auto bloom = emissionGlow_[index];
                                const int red = (std::min)( 255, int( (pixel >> 16) & 255 ) +
                                                                       int( (bloom >> 16) & 255 ) );
                                const int green = (std::min)( 255, int( (pixel >> 8) & 255 ) +
                                                                         int( (bloom >> 8) & 255 ) );
                                const int blue = (std::min)( 255, int( pixel & 255 ) + int( bloom & 255 ) );
                                if ( paletteWeather )
                                {
                                    pixel = 0xff000000u | (uint32_t( red ) << 16) |
                                            (uint32_t( green ) << 8) | blue;
                                }
                                else
                                {
                                    outputIndex = lightNearest_[((red >> 3) << 10) |
                                                                ((green >> 3) << 5) | (blue >> 3)];
                                    const auto color = palette[outputIndex];
                                    pixel = 0xff000000u | (uint32_t( color.r ) << 16) |
                                            (uint32_t( color.g ) << 8) | color.b;
                                }
                            }
                            if ( environment.enabled && !paletteWeather )
                            {
                                pixel = environmentPalette_.color(
                                    outputIndex, emission ? emission->mask[index] : 0, ground );
                            }
                        }
                    }
                } );
        }
        {
            fs_utl::DebugScope profile( fs_utl::Metric::WeatherParticles );
            weatherParticles( lightPixels_, lightWidth_, lightHeight_, environment, presentationTime_,
                              receivers, lightSampling_, &lightLevels_ );
        }
        if ( sample )
        {
            probe->shade = lightShade( probe->finalLevel, lightSampling_.sourceX( probe->x ) + phaseX,
                                       lightSampling_.sourceY( probe->y ) + phaseY, settings.dither );
            probe->rgb = lightPixels_[probeIndex];
        }
        auto& console = fs_utl::DebugConsole::instance( );
        if ( console.renderDigest && !console.open )
        {
            console.renderDigest = false;
            uint64_t rgb = 14695981039346656037ull;
            uint64_t owners = rgb;
            uint64_t mask = rgb;
            uint64_t levels = rgb;
            auto mix = []( uint64_t& hash, uint64_t value )
            {
                for ( int b = 0; b < 8; ++b )
                {
                    hash ^= uint8_t( value >> (b*8) );
                    hash *= 1099511628211ull;
                }
            };
            for ( int y = 0; y < lightHeight_; ++y )
            {
                for ( int x = 129; x < lightWidth_; ++x )
                {
                    const size_t i = size_t( y ) * lightWidth_ + x;
                    mix( rgb, lightPixels_[i] & 0xffffffu );
                    mix( levels, std::bit_cast<uint32_t>( lightLevels_[i] ) );
                    if ( receivers && receivers->size( ) == lightPixels_.size( ) )
                    {
                        const auto& r = (*receivers)[i];
                        mix( owners, uint16_t( r.x ) );
                        mix( owners, uint16_t( r.y ) );
                        mix( owners, uint16_t( r.z ) );
                        mix( owners, uint8_t( r.surface ) );
                        mix( owners, r.object );
                        mix( owners, r.localX );
                        mix( owners, r.localY );
                        mix( owners, r.smooth );
                    }
                    if ( emission )
                    {
                        mix( mask, emission->mask[i] );
                    }
                }
            }
            Log::write( "INFO", "RenderDigest", std::format( "rgb={:016x} rec={:016x}", rgb, owners ) );
            Log::write( "INFO", "RenderDigest", std::format( "mask={:016x} levels={:016x}", mask, levels ) );
        }
        {
            fs_utl::DebugScope profile( fs_utl::Metric::LightUpload );
            success = SDL_UpdateTexture( lightOutput_, nullptr, lightPixels_.data( ), lightWidth_ * 4 ) == 0;
        }
    }
    fs_utl::DebugScope copyProfile( fs_utl::Metric::LightCopy );
    SDL_SetRenderTarget( pRenderer_, lightPreviousTarget_ );
    const SDL_Rect area{ 129, 0, lightSourceWidth_ - 129, lightSourceHeight_ };
    const SDL_Rect reduced{ 129, 0, lightWidth_ - 129, lightHeight_ };
    SDL_SetTextureScaleMode( lightOutput_, SDL_ScaleModeNearest );
    // Readback failure still presents the original map, never a black frame.
    if ( SDL_RenderCopy( pRenderer_, success ? lightOutput_ : lightTarget_, success ? &reduced : &area,
                         &area ) != 0 )
    {
        success = false;
    }
    if ( probe )
    {
        probe->valid = sample && success;
    }
    if ( capture && success )
    {
        try
        {
            capture->output = lightPixels_;
            capture->save( capture->directory / "frame.bin" );
            saveCapturePng( capture->directory / "map-input.png", lightWidth_, lightHeight_, capture->input );
            saveCapturePng( capture->directory / "map-lit.png", lightWidth_, lightHeight_, capture->output );
            std::ofstream manifest( capture->directory / "manifest.txt" );
            manifest.precision( 17 );
            SDL_RendererInfo rendererInfo{ };
            SDL_GetRendererInfo( pRenderer_, &rendererInfo );
            manifest << "Renderer " << (rendererInfo.name ? rendererInfo.name : "unknown") << "\nSDL "
                     << SDL_GetRevision( ) << "\nBuild " << __DATE__ << ' ' << __TIME__;
#ifdef _DEBUG
            manifest << " Debug\n";
#else
            manifest << " Release\n";
#endif
            manifest << capture->metadata << "\nSAMPLED PIPELINE\nsize " << lightWidth_ << ' ' << lightHeight_
                     << "\nsampling " << lightSampling_.step << "\npresentation_time " << presentationTime_
                     << "\nexposure " << presentationExposure_ << "\neffective_hour " << environment.hour
                     << "\nambient " << ambient << "\npeak " << intensity << "\nweather_flash "
                     << environment.flash << "\nweather_rain " << environment.rain << "\nweather_snow "
                     << environment.snow << "\nweather_palette_weights";
            for ( auto weight : environment.paletteWeights )
            {
                manifest << ' ' << weight;
            }
            manifest
                << "\nREPLAY: light_capture.exe <this-directory> [screenX screenY]\n"
                << "Frozen renderer inputs and retained FOV; does not resume AI or campaign actions.\n"
                << "Field replay covers agent/local brightness (float/P125); schema 1 retains binary64 storage.\n"
                << "Final RGB/weather/glow are retained as images, not recalculated.\n"
                << "No original GAME/MAP/HPAL/HBLK files are copied. Images are rendered diagnostics.\n";
            manifest.close( );
            if ( manifest.fail( ) )
            {
                throw std::runtime_error( "Cannot write capture manifest" );
            }
            std::ofstream shades( capture->directory / "palette-shades.csv" );
            shades << "material,shade,argb_before_weather\n";
            for ( int i = 0; i < 256; ++i )
            {
                for ( int j = 0; j < 33; ++j )
                {
                    shades << i << ',' << j << ',' << lightShades_[i][j] << '\n';
                }
            }
            shades.close( );
            if ( shades.fail( ) )
            {
                throw std::runtime_error( "Cannot write palette diagnostics" );
            }
            captureScreenshot_ = capture->directory;
            capture->rendered = true;
            std::ofstream( capture->directory / "status.txt" )
                << "LIGHTING SAVED: waiting for same-frame screenshot before Present\n";
        }
        catch ( const std::exception& e )
        {
            std::ofstream( capture->directory / "status.txt" )
                << "ERROR writing lighting capture: " << e.what( ) << '\n';
            Log::write( "ERROR", "DebugCapture", e.what( ) );
        }
    }
    return success;
}

bool SystemSDL::resetRenderTarget() {
    if (SDL_SetRenderTarget( pRenderer_, NULL )) {
        FSERR(Log::k_FLG_GFX, "SystemSDL", "resetRenderTarget", ("Critical error, Could not reset target texture! SDL Error : %s", SDL_GetError()))
        return false;
    }

    return true;
}

/*!
 * Set the viewport
 * @param x Origin of the viewport on the screen
 * @param y Origin of the viewport on the screen
 * @param width Width of the viewport
 * @param height Height of the viewport
 * @return True if setting the viewport is ok
 */
bool SystemSDL::setViewport(int x, int y, int width, int height) {
    // SDL viewport origins are absolute, including the letterbox offset.
    // Save/restore in output pixels to avoid rounding a fractional scale twice.
    float sx;
    float sy;
    SDL_RenderGetScale( pRenderer_, &sx, &sy );
    SDL_RenderSetScale( pRenderer_, 1.0f, 1.0f );
    if ( !viewportActive_ )
    {
        SDL_RenderGetViewport( pRenderer_, &viewportBeforeClip_ );
    }
    SDL_Rect rect{ viewportBeforeClip_.x + static_cast<int>( std::lround( x * sx ) ),
                   viewportBeforeClip_.y + static_cast<int>( std::lround( y * sy ) ),
                   static_cast<int>( std::lround( width * sx ) ),
                   static_cast<int>( std::lround( height * sy ) ) };
    const int result = SDL_RenderSetViewport( pRenderer_, &rect );
    SDL_RenderSetScale( pRenderer_, sx, sy );
    if ( result )
    {
        FSERR(Log::k_FLG_GFX, "SystemSDL", "setViewport", ("Critical error, Could not set viewport! SDL Error : %s", SDL_GetError()))
        return false;
    }

    viewportActive_ = true;
    return true;
}
    
/*!
 * Reset the viewport to the default one
 * @return True if ok
 */
bool SystemSDL::resetViewport() {
    if ( !viewportActive_ )
    {
        return true;
    }
    float sx;
    float sy;
    SDL_RenderGetScale( pRenderer_, &sx, &sy );
    SDL_RenderSetScale( pRenderer_, 1.0f, 1.0f );
    const int result = SDL_RenderSetViewport( pRenderer_, &viewportBeforeClip_ );
    SDL_RenderSetScale( pRenderer_, sx, sy );
    if ( result )
    {
        FSERR(Log::k_FLG_GFX, "SystemSDL", "resetViewport", ("Critical error, Could not reset viewport! SDL Error : %s", SDL_GetError()))
        return false;
    }

    viewportActive_ = false;
    return true;
}

/*!
 * Using the keysym parameter, verify if the given key is a function key (ie
 * a not printable key) returns the corresponding entry in the KeyFunc enumeration.
 * \returns If key code is not a function key, returns KEY_UNKNOWN.
 */
void SystemSDL::fillKeyEvent(SDL_Keysym keysym, FS_Event &evtOut) {
    evtOut.type = EVT_KEY_DOWN;
    FS_Key key;
    key.keyCode = kKeyCode_Unknown;
    switch(keysym.sym) {
        case SDLK_ESCAPE: key.keyCode = kKeyCode_Escape; break;
        case SDLK_BACKSPACE: key.keyCode = kKeyCode_Backspace;break;
        case SDLK_SPACE: key.keyCode = kKeyCode_Space;break;
        case SDLK_RETURN: key.keyCode = kKeyCode_Return; break;
        case SDLK_DELETE: key.keyCode = kKeyCode_Delete;break;
        case SDLK_UP: key.keyCode = kKeyCode_Up;break;
        case SDLK_DOWN: key.keyCode = kKeyCode_Down;break;
        case SDLK_RIGHT: key.keyCode = kKeyCode_Right;break;
        case SDLK_LEFT: key.keyCode = kKeyCode_Left;break;
        case SDLK_INSERT: key.keyCode = kKeyCode_Insert;break;
        case SDLK_HOME: key.keyCode = kKeyCode_Home;break;
        case SDLK_END: key.keyCode = kKeyCode_End;break;
        case SDLK_PAGEUP: key.keyCode = kKeyCode_PageUp;break;
        case SDLK_PAGEDOWN: key.keyCode = kKeyCode_PageDown;break;
        case SDLK_F1: case SDLK_F2: case SDLK_F3: case SDLK_F4:
        case SDLK_F5: case SDLK_F6: case SDLK_F7: case SDLK_F8:
        case SDLK_F9: case SDLK_F10: case SDLK_F11: case SDLK_F12:
            key.keyCode = static_cast < FS_KeyCode > (kKeyCode_F1 + (keysym.sym - SDLK_F1));
            break;
        case SDLK_0:case SDLK_1:case SDLK_2:case SDLK_3:case SDLK_4:
            key.keyCode = static_cast < FS_KeyCode > (kKeyCode_0 + (keysym.sym - SDLK_0));
            break;
        case SDLK_a: case SDLK_b: case SDLK_c: case SDLK_d: case SDLK_e:
        case SDLK_f: case SDLK_g: case SDLK_h: case SDLK_i: case SDLK_j:
        case SDLK_k: case SDLK_l: case SDLK_m: case SDLK_n: case SDLK_o:
        case SDLK_p: case SDLK_q: case SDLK_r: case SDLK_s: case SDLK_t:
        case SDLK_u: case SDLK_v: case SDLK_w: case SDLK_x: case SDLK_y:
        case SDLK_z:
            key.keyCode = static_cast < FS_KeyCode > (kKeyCode_A + (keysym.sym - SDLK_a));
            break;
        case SDLK_KP_PLUS: key.keyCode = kKeyCode_Plus; break;
        case SDLK_KP_MINUS: key.keyCode = kKeyCode_Minus; break;
        default:
            // unused key
            break;
    }

    evtOut.key.key = key;
    evtOut.key.keyMods = keyModState_;
}

//! Pumps an event from the event queue
/*!
 * Watch the event queue and dispatch events.
 * - keyboard events : when a modifier key is pressed,
 * the system does not dispatch the event to the application:
 * it stores the key state and then passes the complete state
 * when a regular key is pressed. So that the application knows
 * if multiple modifier keys are pressed at the same time (ie Ctrl/Shift)
 */
bool SystemSDL::pumpEvents(FS_Event &evtOut) {
    SDL_Event evtIn;

    evtOut.type = EVT_NONE;

    while ( SDL_PollEvent( &evtIn ) )
    {
        if ( HandleDebugEvent( evtIn, debugPreviousTextInput_ ) )
        {
            continue;
        }
        switch (evtIn.type) {
        case SDL_QUIT:
            evtOut.quit.type = EVT_QUIT;
            break;
        case SDL_WINDOWEVENT:
            if ( evtIn.window.windowID == SDL_GetWindowID( pWindow_ ) && audio_ )
            {
                switch ( evtIn.window.event )
                {
                    case SDL_WINDOWEVENT_FOCUS_LOST:
                    case SDL_WINDOWEVENT_MINIMIZED:
                    case SDL_WINDOWEVENT_HIDDEN:
                        audio_->setWindowFocus( false );
                        break;
                    case SDL_WINDOWEVENT_FOCUS_GAINED:
                        audio_->setWindowFocus( true );
                        break;
                    default:
                        break;
                }
            }
            if ( evtIn.window.windowID == SDL_GetWindowID( pWindow_ ) &&
                 evtIn.window.event == SDL_WINDOWEVENT_SIZE_CHANGED )
            {
                snapWindowSize( evtIn.window.data1, evtIn.window.data2 );
            }
            break;
        case SDL_TEXTINPUT:
            {
            evtOut.key.type = EVT_KEY_DOWN;
            evtOut.key.key.keyCode = kKeyCode_Text;
            // ensure we have only one character in the event as SDL_TEXTINPUT can have a long text
            // which should not be the case in our game
            char* w = evtIn.text.text;
            evtOut.key.key.codePoint = utf8::next(w, evtIn.text.text + SDL_TEXTINPUTEVENT_TEXT_SIZE);
            evtOut.key.keyMods = keyModState_;
            }
            break;
        case SDL_KEYDOWN:
            {
                // Pause keys are edge-triggered. Text repetition uses SDL_TEXTINPUT.
                if ( evtIn.key.repeat &&
                     (evtIn.key.keysym.sym == SDLK_SPACE || evtIn.key.keysym.sym == SDLK_p) )
                {
                    break;
                }
            // Check if key pressed is a modifier
            switch(evtIn.key.keysym.sym) {
                case SDLK_RSHIFT:
                    keyModState_ = keyModState_ | KMD_RSHIFT;
                    break;
                case SDLK_LSHIFT:
                    keyModState_ = keyModState_ | KMD_LSHIFT;
                    break;
                case SDLK_RCTRL:
                    keyModState_ = keyModState_ | KMD_RCTRL;
                    break;
                case SDLK_LCTRL:
                    keyModState_ = keyModState_ | KMD_LCTRL;
                    break;
                case SDLK_RALT:
                    keyModState_ = keyModState_ | KMD_RALT;
                    break;
                case SDLK_LALT:
                    keyModState_ = keyModState_ | KMD_LALT;
                    break;
                default:
                    // We pass the event only if it's not a allowed modifier key
                    // Plus, the application receives event only when key is pressed
                    // not released.
                    fillKeyEvent(evtIn.key.keysym, evtOut);
                    break;
                } // end switch
            } // end case SDL_KEYDOWN
            break;
        case SDL_KEYUP:
            {
            switch(evtIn.key.keysym.sym) {
                case SDLK_RSHIFT:
                    keyModState_ = keyModState_ & ~KMD_RSHIFT;
                    break;
                case SDLK_LSHIFT:
                    keyModState_ = keyModState_ & ~KMD_LSHIFT;
                    break;
                case SDLK_RCTRL:
                    keyModState_ = keyModState_ & ~KMD_RCTRL;
                    break;
                case SDLK_LCTRL:
                    keyModState_ = keyModState_ & ~KMD_LCTRL;
                    break;
                case SDLK_RALT:
                    keyModState_ = keyModState_ & ~KMD_RALT;
                    break;
                case SDLK_LALT:
                    keyModState_ = keyModState_ & ~KMD_LALT;
                    break;
                default:
                    break;
            }
            }
            break;
            case SDL_MOUSEWHEEL:
            {
                Point2D mouse;
                getMousePos( mouse );
                evtOut.wheel.type = EVT_MSE_WHEEL;
                evtOut.wheel.x = mouse.x;
                evtOut.wheel.y = mouse.y;
                evtOut.wheel.steps =
                    evtIn.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -evtIn.wheel.y : evtIn.wheel.y;
                break;
            }
        case SDL_MOUSEBUTTONUP:
            evtOut.button.type = EVT_MSE_UP;
            evtOut.button.x = cursor_x_ = evtIn.button.x;
            evtOut.button.y = cursor_y_ = evtIn.button.y;
            evtOut.button.button = evtIn.button.button;
            evtOut.button.keyMods = keyModState_;
            break;
        case SDL_MOUSEBUTTONDOWN:
            evtOut.button.type = EVT_MSE_DOWN;
            evtOut.button.x = cursor_x_ = evtIn.button.x;
            evtOut.button.y = cursor_y_ = evtIn.button.y;
            evtOut.button.button = evtIn.button.button;
            evtOut.button.keyMods = keyModState_;
            break;
        case SDL_MOUSEMOTION:
            update_cursor_ = true;
            evtOut.motion.type = EVT_MSE_MOTION;
            evtOut.motion.x = cursor_x_ = evtIn.motion.x;
            evtOut.motion.y = cursor_y_ = evtIn.motion.y;
            evtOut.motion.state = evtIn.motion.state;
            evtOut.motion.keyMods = keyModState_;
            break;
        default:
            break;
        }
        if ( evtOut.type != EVT_NONE )
        {
            return true;
        }
    }

    return false;
}

void SystemSDL::delay(uint32_t msec) {
    SDL_Delay(msec);
}

uint32_t SystemSDL::getTicks() {
    return SDL_GetTicks();
}

bool like(int a, int b) {
    return a == b || a == b - 1 || a == b + 1;
}

/*!
 * Draw a point on the screen at given position
 * @param position 
 * @param color 
 */
void SystemSDL::drawPoint (Point2D position, fs_eng::FSColor color) {
    if ( const auto* emission = EmissivePrimitiveScope::active )
    {
        emission->stamp( position.x, position.y );
    }
    if ( const auto cpu = CpuMapFrame::active )
    {
        SDL_SetRenderDrawColor( cpu->renderer, color.r, color.g, color.b, color.a );
        SDL_RenderDrawPoint( cpu->renderer, position.x, position.y );
        if ( !cpu->verify )
        {
            return;
        }
    }
    SDL_SetRenderDrawColor( pRenderer_, color.r, color.g, color.b, color.a );
    SDL_RenderDrawPoint(pRenderer_, position.x, position.y);
}

/*!
 * Draw a vertical line with given length and color
 * @param start The starting point of the line
 * @param length The length of the line
 * @param color Color of the line
 */
void SystemSDL::drawVLine(Point2D start, int length, fs_eng::FSColor color) {
    SDL_SetRenderDrawColor( pRenderer_, color.r, color.g, color.b, color.a );
    SDL_RenderDrawLine( pRenderer_, start.x, start.y, start.x, start.y + length );
}

/*!
 * Draw a horizontal line with given length and color
 * @param start The starting point of the line
 * @param length The length of the line
 * @param color Color of the line
 */
void SystemSDL::drawHLine(Point2D start, int length, fs_eng::FSColor color) {
    SDL_SetRenderDrawColor( pRenderer_, color.r, color.g, color.b, color.a );
    SDL_RenderDrawLine( pRenderer_, start.x, start.y, start.x + length, start.y );
}

/*!
 * Draw a vertical line of the given length which is composed of segments of dashLength and space of same size.
 * @param start The starting point of the line
 * @param length The length of the line
 * @param dashLength This is the length of a segment. Drawn segments and not drawn segment have the same size
 * @param dashOffset This value is used to animate the dashline. Its maximum is twice of dashLength.
 * @param color Color of the line
 */
void SystemSDL::drawDashedVLine(Point2D start, int length, int dashLength, int dashOffset, fs_eng::FSColor color) {
    // dashOffset cannot be longer than 2 times the length of a segment
    // knowing that drawn and non drawn segments are equals
    dashOffset %= 2 * dashLength;
    Point2D end = start.add(0, length);

    SDL_SetRenderDrawColor( pRenderer_, color.r, color.g, color.b, color.a );
   
    Point2D segmentStart = start;
    Point2D segmentEnd = start;

    if (dashOffset <= dashLength) {
        segmentEnd.y += dashOffset;
    } else {
        segmentStart.y += (dashOffset - dashLength);
        segmentEnd.y = (segmentStart.y + dashLength);
    }
    SDL_RenderDrawLine(pRenderer_, segmentStart.x, segmentStart.y, segmentEnd.x, segmentEnd.y);
    // distance done is the accumulation of draw segment and non drawn segment
    int distanceDone = dashOffset;

    int i=0;
    while (distanceDone < length && i < 100) {
        if (segmentEnd.y + dashLength > end.y) {
            break;
        }
        segmentStart.y = segmentEnd.y + dashLength;
        segmentEnd.y = (segmentStart.y + dashLength > end.y) ? end.y : segmentStart.y + dashLength;
        SDL_RenderDrawLine(pRenderer_, segmentStart.x, segmentStart.y, segmentEnd.x, segmentEnd.y);
        distanceDone += dashLength + (segmentEnd.y - segmentStart.y);
        i++;
    }
}

/*!
 * Draw a horizontal line of the given length which is composed of segments of dashLength and space of same size.
 * @param start The starting point of the line
 * @param length The length of the line
 * @param dashLength This is the length of a segment. Drawn segments and not drawn segment have the same size
 * @param dashOffset This value is used to animate the dashline. Its maximum is twice of dashLength.
 * @param color Color of the line
 */
void SystemSDL::drawDashedHLine(Point2D start, int length, int dashLength, int dashOffset, fs_eng::FSColor color) {
    // dashOffset cannot be longer than 2 times the length of a segment
    // knowing that drawn and non drawn segments are equals
    dashOffset %= 2 * dashLength;
    Point2D end = start.add(length, 0);

    SDL_SetRenderDrawColor( pRenderer_, color.r, color.g, color.b, color.a );
   
    Point2D segmentStart = start;
    Point2D segmentEnd = start;

    if (dashOffset <= dashLength) {
        segmentEnd.x += dashOffset;
    } else {
        segmentStart.x += (dashOffset - dashLength);
        segmentEnd.x = (segmentStart.x + dashLength);
    }
    SDL_RenderDrawLine(pRenderer_, segmentStart.x, segmentStart.y, segmentEnd.x, segmentEnd.y);
    // distance done is the accumulation of draw segment and non drawn segment
    int distanceDone = dashOffset;

    int i=0;
    while (distanceDone < length && i < 100) {
        if (segmentEnd.x + dashLength > end.x) {
            break;
        }
        segmentStart.x = segmentEnd.x + dashLength;
        segmentEnd.x = (segmentStart.x + dashLength > end.x) ? end.x : segmentStart.x + dashLength;
        SDL_RenderDrawLine(pRenderer_, segmentStart.x, segmentStart.y, segmentEnd.x, segmentEnd.y);
        distanceDone += dashLength + (segmentEnd.x - segmentStart.x);
        i++;
    }
}

/*!
 * Draw a line from start to end points with given color.
 * @param start 
 * @param end 
 * @param color 
 */
void SystemSDL::drawLine(Point2D start, Point2D end, fs_eng::FSColor color) {
    if ( EmissivePrimitiveScope::active )
    {
        // Rasterize once for both color and ownership/emission. This avoids
        // a mask at pixels that SDL's independent line rasterizer did not draw.
        const int dx = std::abs( end.x - start.x );
        const int dy = -std::abs( end.y - start.y );
        const int sx = start.x < end.x ? 1 : -1;
        const int sy = start.y < end.y ? 1 : -1;
        int error = dx + dy;
        for ( ;; )
        {
            drawPoint( start, color );
            if ( start.x == end.x && start.y == end.y )
            {
                break;
            }
            const int twice = 2 * error;
            if ( twice >= dy )
            {
                error += dy;
                start.x += sx;
            }
            if ( twice <= dx )
            {
                error += dx;
                start.y += sy;
            }
        }
        return;
    }
    if ( const auto cpu = CpuMapFrame::active )
    {
        SDL_SetRenderDrawColor( cpu->renderer, color.r, color.g, color.b, color.a );
        SDL_RenderDrawLine( cpu->renderer, start.x, start.y, end.x, end.y );
        if ( !cpu->verify )
        {
            return;
        }
    }
    SDL_SetRenderDrawColor( pRenderer_, color.r, color.g, color.b, color.a );
    SDL_RenderDrawLine( pRenderer_, start.x, start.y, end.x, end.y );
}

/*!
 * Draw a rect with given color
 * @param pos
 * @param width 
 * @param height 
 * @param color 
 */
void SystemSDL::drawRect(Point2D pos, int width, int height, fs_eng::FSColor color) {
    SDL_Rect outlineRect = { pos.x, pos.y, width, height};
    SDL_SetRenderDrawColor( pRenderer_, color.r, color.g, color.b, color.a );
    SDL_RenderDrawRect( pRenderer_, &outlineRect );
}

/*!
 * Draw a rect filled with given color
 * @param pos 
 * @param width 
 * @param height 
 * @param color 
 */
void SystemSDL::drawFillRect(Point2D pos, int width, int height, fs_eng::FSColor color) {
    SDL_Rect outlineRect = { pos.x, pos.y, width, height};
    SDL_SetRenderDrawColor( pRenderer_, color.r, color.g, color.b, color.a );
    SDL_RenderFillRect( pRenderer_, &outlineRect );
}

/*!
 * This method uses the SDL_Image library to load a file called
 * cursors/cursors.png under the root path.
 * The file is loaded into the cursor surface.
 * \return False if the loading has failed. If it's the case,
 * pCursorSurface_ will be NULL.
 */
bool SystemSDL::loadCursorSprites() {
    LOG(Log::k_FLG_GFX, "SystemSDL", "loadCursorSprites", ("loading cursor sprites from file cursors/cursors.png"))
    cursor_rect_.w = cursor_rect_.h = kCursorWidth;

    SDL_Surface* pLoadedSurface = IMG_Load(fs_utl::File::getFreesyndDataFullPath("cursors/cursors.png").c_str());

    if (!pLoadedSurface) {
        FSERR(Log::k_FLG_GFX, "SystemSDL", "loadCursorSprites", ("Cannot load cursors image : %s", IMG_GetError()))
        return false;
    }

    pCursorTexture_ = SDL_CreateTextureFromSurface( pRenderer_, pLoadedSurface );

    //Get rid of old loaded surface
    SDL_FreeSurface( pLoadedSurface );

    if( pCursorTexture_ == nullptr ) {
        FSERR(Log::k_FLG_GFX, "SystemSDL", "loadCursorSprites", ("Cannot create cursor texture : %s", SDL_GetError()))
        return false;
    }

    return true;
}

/*!
 * Returns the mouse pointer coordinates using SDL_GetMouseState.
 * \param point The mouse coordinate.
 * \return See SDL_GetMouseState.
 */
uint32_t SystemSDL::getMousePos(Point2D &point) {
    int x;
    int y;
    const uint32_t state = SDL_GetMouseState( &x, &y );
    if ( !SDL_GetRenderTarget( pRenderer_ ) )
    {
        captureWindowInputTransform( );
    }
    const double logicalX = (x * inputPixelRatioX_ - inputViewport_.x) / inputScaleX_;
    const double logicalY = (y * inputPixelRatioY_ - inputViewport_.y) / inputScaleY_;
    // Keep points in the bars outside the game, including just left/above it.
    point.x = cursor_x_ = static_cast<int>( std::floor( logicalX ) );
    point.y = cursor_y_ = static_cast<int>( std::floor( logicalY ) );
    return state;
}

void SystemSDL::hideCursor() {
    if (pCursorTexture_!= NULL) {
        cursor_visible_ = false;
    } else {
        // Custom cursor surface doesn't
        // exists so use the default SDL Cursor
        SDL_ShowCursor(SDL_DISABLE);
    }
}

void SystemSDL::showCursor() {
    if (pCursorTexture_ != NULL) {
        cursor_visible_ = true;
    } else {
        // Custom cursor surface doesn't
        // exists so use the default SDL Cursor
        SDL_ShowCursor(SDL_ENABLE);
    }
}

void SystemSDL::useMenuCursor() {
    update_cursor_ = true;
    cursor_rect_.x = cursor_rect_.y = 0;
    cursor_hs_x_ = cursor_hs_y_ = 0;
}

void SystemSDL::usePointerCursor() {
    update_cursor_ = true;
    cursor_rect_.x = 24;
    cursor_rect_.y = 0;
    cursor_hs_x_ = cursor_hs_y_ = 0;
}

void SystemSDL::usePointerYellowCursor() {
    update_cursor_ = true;
    cursor_rect_.x = 24;
    cursor_rect_.y = 24;
    cursor_hs_x_ = cursor_hs_y_ = 0;
}

void SystemSDL::useTargetCursor() {
    update_cursor_ = true;
    cursor_rect_.x = 48;
    cursor_rect_.y = 0;
    cursor_hs_x_ = cursor_hs_y_ = 10;
}

void SystemSDL::useTargetRedCursor() {
    update_cursor_ = true;
    cursor_rect_.x = 72;
    cursor_rect_.y = 0;
    cursor_hs_x_ = cursor_hs_y_ = 10;
}

void SystemSDL::usePickupCursor() {
    update_cursor_ = true;
    cursor_rect_.x = 0;
    cursor_rect_.y = 24;
    cursor_hs_x_ = cursor_hs_y_ = 2;
}

/*!
 * Calls SDL_StartTextInput() will tell SDL2 to send SDL_TEXTINPUT events.
 * This method is called when a textfield widget receives focus.
 */
void SystemSDL::startReceiveText() {
    SDL_StartTextInput();
}

/*!
 * Calls SDL_StartTextInput() will tell SDL2 to stop sendeing SDL_TEXTINPUT events.
 * This method is called when a textfield widget loses focus.
 */
void SystemSDL::stopReceiveText() {
    SDL_StopTextInput();
}

std::unique_ptr<FSTexture> SystemSDL::createTexture() {
    return std::make_unique<FSTextureSDL>(pRenderer_);
}

/*!
 * Call SDL_GetPreferredLocales() to get the locales for the system.
 * If there is an error, return English silently.
 * @return If no language matches the system locales, return English
 */
fs_eng::FS_Lang SystemSDL::getLanguageFromSystem() {
    fs_eng::FS_Lang resLang = fs_eng::ENGLISH;
    SDL_Locale * locales = SDL_GetPreferredLocales();
    if (locales != NULL) {
        SDL_Locale *pLocale = locales;
        while (pLocale->language != NULL) {
            std::string lang(pLocale->language);
            if (lang.compare("en") == 0) {
                resLang = fs_eng::ENGLISH;
                break;
            } else if (lang.compare("fr") == 0) {
                resLang = fs_eng::FRENCH;
                break;
            } else if (lang.compare("it") == 0) {
                resLang = fs_eng::ITALIAN;
                break;
            } if (lang.compare("de") == 0) {
                resLang = fs_eng::GERMAN;
                break;
            }
            pLocale++;
        }
    }

    SDL_free(locales);
    return resLang;
}

}
