#include "sdl/system_sdl.h"
#include "sdl/fstexture_sdl.h"
#include "fs-engine/enginecommon.h"
#include <SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string_view>
#include <vector>
#undef main

namespace {
void check(bool ok, const char* message) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s (%s)\n", message, SDL_GetError());
        std::exit(1);
    }
}

class Display : public fs_eng::SystemSDL {
public:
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

    void startupScale(int requested) {
        check(SDL_Init(SDL_INIT_VIDEO) == 0, "scaled window video init");
        pWindow_ = createWindow(false, requested);
        check(pWindow_ != nullptr, "scaled window");
        int w, h;
        SDL_GetWindowSize(pWindow_, &w, &h);
        check(w % 640 == 0 && h % 400 == 0 && w / 640 == h / 400,
              "startup size is a whole multiple of 640x400");
        check(w >= 640 && w <= 640 * std::clamp(requested, 1, 8),
              "scale respects request and minimum");
        SDL_Rect usable;
        check(SDL_GetDisplayUsableBounds(SDL_GetWindowDisplayIndex(pWindow_), &usable) == 0,
              "usable display area");
        int top = 0, left = 0, bottom = 0, right = 0;
        if (SDL_GetWindowBordersSize(pWindow_, &top, &left, &bottom, &right) < 0) {
            top = left = bottom = right = 0;
        }
        if (usable.w >= 640 + left + right && usable.h >= 400 + top + bottom) {
            check(w + left + right <= usable.w && h + top + bottom <= usable.h,
                  "scaled window including frame fits desktop");
        }
        if (w / 640 < std::clamp(requested, 1, 8)) {
            check(w + 640 + left + right > usable.w || h + 400 + top + bottom > usable.h,
                  "largest fitting whole scale is chosen");
        }
    }
    void open(int width, int height, bool freeScaling = false) {
        check(SDL_Init(SDL_INIT_VIDEO) == 0, "video init");
        pWindow_ = createWindow(false, 1, freeScaling, width, height);
        check(pWindow_ != nullptr, "window");
        if (freeScaling) {
            int w, h;
            SDL_GetWindowSize(pWindow_, &w, &h);
            const Point2D maximum = getMaxWindowSize(pWindow_);
            check(w == std::min(width, maximum.x) && h == std::min(height, maximum.y),
                  "free startup dimensions respect requested size and desktop");
        }
        check((SDL_GetWindowFlags(pWindow_) & SDL_WINDOW_RESIZABLE) != 0, "resizable window");
        SDL_HideWindow(pWindow_);
        pRenderer_ = SDL_CreateRenderer(pWindow_, -1, SDL_RENDERER_SOFTWARE);
        check(pRenderer_ != nullptr, "renderer");
        configureRenderer();
        SDL_SetWindowSize(pWindow_, width, height);
        SDL_PumpEvents();
    }
    void fullscreen(bool freeScaling = false) {
        check(SDL_Init(SDL_INIT_VIDEO) == 0, "fullscreen video init");
        pWindow_ = createWindow(true, 8, freeScaling, 900, 550);
        check(pWindow_ != nullptr, "fullscreen window");
        check((SDL_GetWindowFlags(pWindow_) & SDL_WINDOW_FULLSCREEN_DESKTOP) ==
              SDL_WINDOW_FULLSCREEN_DESKTOP, "desktop fullscreen flag");
        SDL_DisplayMode mode;
        check(SDL_GetDesktopDisplayMode(SDL_GetWindowDisplayIndex(pWindow_), &mode) == 0,
              "desktop mode");
        int w, h;
        SDL_GetWindowSize(pWindow_, &w, &h);
        check(w == mode.w && h == mode.h, "fullscreen uses desktop resolution");
        pRenderer_ = SDL_CreateRenderer(pWindow_, -1, SDL_RENDERER_SOFTWARE);
        check(pRenderer_ != nullptr, "fullscreen renderer");
        configureRenderer();
        check(SDL_RenderGetIntegerScale(pRenderer_) == (freeScaling ? SDL_FALSE : SDL_TRUE),
              "fullscreen respects scaling preference");
        float sx, sy;
        SDL_RenderGetScale(pRenderer_, &sx, &sy);
        const float fitting = std::min(static_cast<float>(w) / 640, static_cast<float>(h) / 400);
        const float expected = freeScaling ? fitting : std::max(1.0f, std::floor(fitting));
        check(std::abs(sx - expected) < 0.001f && std::abs(sy - expected) < 0.001f,
              "fullscreen fills largest area allowed by scaling mode");
    }
    SDL_Renderer* renderer() { return pRenderer_; }
    void resizeAndCheck(int width, int height, int expectedScale) {
        SDL_SetWindowSize(pWindow_, width, height);
        SDL_PumpEvents();
        fs_eng::FS_Event event;
        int count = 0;
        while (SDL_HasEvents(SDL_FIRSTEVENT, SDL_LASTEVENT)) {
            check(++count < 200, "resize events settle without a loop");
            pumpEvents(event);
        }
        int w, h;
        SDL_GetWindowSize(pWindow_, &w, &h);
        if (expectedScale == 0) {
            check(w == width && h == height, "free resize keeps exact dimensions");
        } else {
            check(w == 640 * fitWindowScale(pWindow_, expectedScale) &&
                  h == 400 * fitWindowScale(pWindow_, expectedScale), "resize snaps to expected multiple");
        }
    }
    void maximizeAndCheck(bool freeScaling = false) {
        SDL_ShowWindow(pWindow_);
        SDL_MaximizeWindow(pWindow_);
        for (int pass = 0; pass < 20; ++pass) {
            SDL_PumpEvents();
            fs_eng::FS_Event event;
            int count = 0;
            while (SDL_HasEvents(SDL_FIRSTEVENT, SDL_LASTEVENT)) {
                check(++count < 200, "maximize events settle without a loop");
                pumpEvents(event);
            }
            SDL_Delay(10);
        }
        if (freeScaling) {
            check((SDL_GetWindowFlags(pWindow_) & SDL_WINDOW_MAXIMIZED) != 0,
                  "free mode preserves ordinary maximization");
            check(SDL_RenderGetIntegerScale(pRenderer_) == SDL_FALSE,
                  "maximized free window allows fractional scale");
            return;
        }
        check((SDL_GetWindowFlags(pWindow_) & SDL_WINDOW_MAXIMIZED) == 0,
              "maximize returns to an ordinary window");
        int w, h;
        SDL_GetWindowSize(pWindow_, &w, &h);
        const int largestScale = fitWindowScale(pWindow_, 8);
        check(w == 640 * largestScale && h == 400 * largestScale,
              "maximize chooses largest fitting integer scale");
    }
    void mouse(int x, int y) {
        SDL_WarpMouseInWindow(pWindow_, x, y);
        SDL_PumpEvents();
    }
    SDL_Rect pixelViewport() {
        float sx, sy;
        SDL_RenderGetScale(pRenderer_, &sx, &sy);
        SDL_RenderSetScale(pRenderer_, 1, 1);
        SDL_Rect rect;
        SDL_RenderGetViewport(pRenderer_, &rect);
        SDL_RenderSetScale(pRenderer_, sx, sy);
        return rect;
    }
};

void exercise(int width, int height, bool freeScaling = false) {
    Display display;
    display.open(width, height, freeScaling);
    auto* renderer = display.renderer();
    const SDL_Rect base = display.pixelViewport();
    float sx, sy;
    SDL_RenderGetScale(renderer, &sx, &sy);
    check(std::abs(sx - sy) < 0.001f, "aspect ratio");
    if (freeScaling) {
        check(std::abs(sx - std::min(static_cast<float>(width) / 640,
                                    static_cast<float>(height) / 400)) < 0.001f,
              "free scaling fills largest fitting area");
    } else {
        check(sx >= 1 && sx == std::floor(sx), "only integer pixel scaling");
        check(base.w == 640 * static_cast<int>(sx) && base.h == 400 * static_cast<int>(sy),
              "viewport is a whole multiple of game image");
    }
    check(base.x >= 0 && base.y >= 0 && base.x * 2 + base.w <= width + 1 &&
          base.y * 2 + base.h <= height + 1, "centered, complete image");

    display.mouse(width / 2, height / 2);
    Point2D point;
    display.getMousePos(point);
    check(std::abs(point.x - 320) <= 1 && std::abs(point.y - 200) <= 1,
          "polled mouse maps to game center");
    display.mouse(0, 0);
    display.getMousePos(point);
    check((base.x == 0 || point.x < 0) && (base.y == 0 || point.y < 0),
          "bars remain outside game input");

    display.clearScreen();
    check(display.setViewport(8, 100, 128, 128), "minimap viewport");
    const SDL_Rect mini = display.pixelViewport();
    check(mini.x == base.x + std::lround(8 * sx) &&
          mini.y == base.y + std::lround(100 * sy), "minimap includes bar offset");
    check(display.resetViewport(), "restore viewport");
    const SDL_Rect restored = display.pixelViewport();
    check(SDL_RectEquals(&base, &restored), "viewport restored exactly");

    SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
    SDL_Rect game{0, 0, 640, 400};
    check(SDL_RenderFillRect(renderer, &game) == 0, "game rectangle");
    // Read the entire output with no viewport or scale to verify the bars.
    SDL_RenderSetScale(renderer, 1, 1);
    SDL_RenderSetViewport(renderer, nullptr);
    std::vector<Uint32> pixels(width * height);
    check(SDL_RenderReadPixels(renderer, nullptr, SDL_PIXELFORMAT_ARGB8888,
                              pixels.data(), width * sizeof(Uint32)) == 0, "read pixels");
    check((pixels[(height / 2) * width + width / 2] & 0xffffff) == 0xffffff,
          "game center visible");
    if (base.x || base.y) {
        check((pixels[0] & 0xffffff) == 0, "black bars survive minimap rendering");
    }
}

void exerciseResizing() {
    Display resizing;
    resizing.open(640, 400);
    resizing.resizeAndCheck(1000, 400, 2); // Horizontal edge alone.
    resizing.resizeAndCheck(640, 400, 1);
    resizing.resizeAndCheck(640, 650, 2);  // Vertical edge alone.
    resizing.resizeAndCheck(710, 430, 1);  // Round down to nearest scale.
    resizing.resizeAndCheck(1900, 1150, 3); // Corner drag, limited by desktop.
    resizing.resizeAndCheck(640, 400, 1);
}

void exerciseFreeResizing() {
    Display resizing;
    resizing.open(900, 550, true);
    resizing.resizeAndCheck(930, 570, 0);
    resizing.resizeAndCheck(970, 570, 0);
    resizing.resizeAndCheck(970, 630, 0);
}
}

int main(int argc, char** argv) {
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

    if (argc == 2 && std::string_view(argv[1]) == "--resize-only") {
        exerciseResizing();
        exerciseFreeResizing();
        for (bool freeScaling : {false, true}) {
            Display maximized;
            maximized.open(900, 550, freeScaling);
            maximized.maximizeAndCheck(freeScaling);
        }
        std::puts("Native window resize regression passed.");
        return 0;
    }
    for (int scale : {0, 1, 2, 3, 8, 1000000}) {
        Display startup;
        startup.startupScale(scale);
    }
    exercise(640, 400);
    exercise(1920, 1080);
    exercise(1280, 1024);
    exercise(1366, 768);
    exercise(1920, 1080, true);
    exercise(1280, 1024, true);
    exercise(1366, 768, true);
    exerciseResizing();
    exerciseFreeResizing();
    for (bool freeScaling : {false, true}) {
        Display desktop;
        desktop.fullscreen(freeScaling);
    }
    std::puts("Display regression passed (integer and free scaling).");
}
