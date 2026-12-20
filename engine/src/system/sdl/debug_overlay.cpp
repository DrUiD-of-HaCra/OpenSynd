#include "debug_overlay.h"
#include "fs-utils/debug/debug.h"
#include "fs-utils/log/log.h"
#include <algorithm>
#include <cmath>
#include <array>
#include <cctype>
#include <format>
#include <string_view>
#include <vector>

namespace fs_eng
{
namespace
{
// Original 5x7 diagnostic bitmap alphabet; no external font or game assets.
// Rows use the low five bits, with the leftmost pixel in bit 4.
using Glyph = std::array<unsigned char, 7>;

// Return the pixel pattern for a debug font character.
Glyph glyph( unsigned char c )
{
    switch ( c )
    {
        case 'a':
            return { 0, 0, 14, 1, 15, 17, 15 };
        case 'b':
            return { 16, 16, 30, 17, 17, 17, 30 };
        case 'c':
            return { 0, 0, 14, 17, 16, 17, 14 };
        case 'd':
            return { 1, 1, 15, 17, 17, 17, 15 };
        case 'e':
            return { 0, 0, 14, 17, 31, 16, 14 };
        case 'f':
            return { 6, 9, 8, 28, 8, 8, 8 };
        case 'g':
            return { 0, 15, 17, 17, 15, 1, 14 };
        case 'h':
            return { 16, 16, 30, 17, 17, 17, 17 };
        case 'i':
            return { 4, 0, 12, 4, 4, 4, 14 };
        case 'j':
            return { 2, 0, 6, 2, 2, 18, 12 };
        case 'k':
            return { 16, 16, 18, 20, 24, 20, 18 };
        case 'l':
            return { 12, 4, 4, 4, 4, 4, 14 };
        case 'm':
            return { 0, 0, 26, 21, 21, 21, 21 };
        case 'n':
            return { 0, 0, 30, 17, 17, 17, 17 };
        case 'o':
            return { 0, 0, 14, 17, 17, 17, 14 };
        case 'p':
            return { 0, 30, 17, 17, 30, 16, 16 };
        case 'q':
            return { 0, 15, 17, 17, 15, 1, 1 };
        case 'r':
            return { 0, 0, 22, 25, 16, 16, 16 };
        case 's':
            return { 0, 0, 15, 16, 14, 1, 30 };
        case 't':
            return { 8, 8, 28, 8, 8, 9, 6 };
        case 'u':
            return { 0, 0, 17, 17, 17, 19, 13 };
        case 'v':
            return { 0, 0, 17, 17, 17, 10, 4 };
        case 'w':
            return { 0, 0, 17, 17, 21, 21, 10 };
        case 'x':
            return { 0, 0, 17, 10, 4, 10, 17 };
        case 'y':
            return { 0, 17, 17, 17, 15, 1, 14 };
        case 'z':
            return { 0, 0, 31, 2, 4, 8, 31 };
        case 'A':
            return { 14, 17, 17, 31, 17, 17, 17 };
        case 'B':
            return { 30, 17, 17, 30, 17, 17, 30 };
        case 'C':
            return { 14, 17, 16, 16, 16, 17, 14 };
        case 'D':
            return { 30, 17, 17, 17, 17, 17, 30 };
        case 'E':
            return { 31, 16, 16, 30, 16, 16, 31 };
        case 'F':
            return { 31, 16, 16, 30, 16, 16, 16 };
        case 'G':
            return { 14, 17, 16, 23, 17, 17, 15 };
        case 'H':
            return { 17, 17, 17, 31, 17, 17, 17 };
        case 'I':
            return { 14, 4, 4, 4, 4, 4, 14 };
        case 'J':
            return { 7, 2, 2, 2, 18, 18, 12 };
        case 'K':
            return { 17, 18, 20, 24, 20, 18, 17 };
        case 'L':
            return { 16, 16, 16, 16, 16, 16, 31 };
        case 'M':
            return { 17, 27, 21, 21, 17, 17, 17 };
        case 'N':
            return { 17, 25, 21, 19, 17, 17, 17 };
        case 'O':
            return { 14, 17, 17, 17, 17, 17, 14 };
        case 'P':
            return { 30, 17, 17, 30, 16, 16, 16 };
        case 'Q':
            return { 14, 17, 17, 17, 21, 18, 13 };
        case 'R':
            return { 30, 17, 17, 30, 20, 18, 17 };
        case 'S':
            return { 15, 16, 16, 14, 1, 1, 30 };
        case 'T':
            return { 31, 4, 4, 4, 4, 4, 4 };
        case 'U':
            return { 17, 17, 17, 17, 17, 17, 14 };
        case 'V':
            return { 17, 17, 17, 17, 17, 10, 4 };
        case 'W':
            return { 17, 17, 17, 21, 21, 21, 10 };
        case 'X':
            return { 17, 17, 10, 4, 10, 17, 17 };
        case 'Y':
            return { 17, 17, 10, 4, 4, 4, 4 };
        case 'Z':
            return { 31, 1, 2, 4, 8, 16, 31 };
        case '0':
            return { 14, 17, 19, 21, 25, 17, 14 };
        case '1':
            return { 4, 12, 4, 4, 4, 4, 14 };
        case '2':
            return { 14, 17, 1, 2, 4, 8, 31 };
        case '3':
            return { 30, 1, 1, 14, 1, 1, 30 };
        case '4':
            return { 2, 6, 10, 18, 31, 2, 2 };
        case '5':
            return { 31, 16, 16, 30, 1, 1, 30 };
        case '6':
            return { 14, 16, 16, 30, 17, 17, 14 };
        case '7':
            return { 31, 1, 2, 4, 8, 8, 8 };
        case '8':
            return { 14, 17, 17, 14, 17, 17, 14 };
        case '9':
            return { 14, 17, 17, 15, 1, 1, 14 };
        case '.':
            return { 0, 0, 0, 0, 0, 12, 12 };
        case ',':
            return { 0, 0, 0, 0, 0, 4, 8 };
        case ':':
            return { 0, 12, 12, 0, 12, 12, 0 };
        case ';':
            return { 0, 12, 12, 0, 4, 4, 8 };
        case '-':
            return { 0, 0, 0, 31, 0, 0, 0 };
        case '_':
            return { 0, 0, 0, 0, 0, 0, 31 };
        case '+':
            return { 0, 4, 4, 31, 4, 4, 0 };
        case '=':
            return { 0, 0, 31, 0, 31, 0, 0 };
        case '/':
            return { 1, 2, 2, 4, 8, 8, 16 };
        case '\\':
            return { 16, 8, 8, 4, 2, 2, 1 };
        case '[':
            return { 14, 8, 8, 8, 8, 8, 14 };
        case ']':
            return { 14, 2, 2, 2, 2, 2, 14 };
        case '(':
            return { 2, 4, 8, 8, 8, 4, 2 };
        case ')':
            return { 8, 4, 2, 2, 2, 4, 8 };
        case '{':
            return { 3, 4, 4, 8, 4, 4, 3 };
        case '}':
            return { 24, 4, 4, 2, 4, 4, 24 };
        case '<':
            return { 1, 2, 4, 8, 4, 2, 1 };
        case '>':
            return { 16, 8, 4, 2, 4, 8, 16 };
        case '!':
            return { 4, 4, 4, 4, 4, 0, 4 };
        case '?':
            return { 14, 17, 1, 2, 4, 0, 4 };
        case '%':
            return { 25, 25, 2, 4, 8, 19, 19 };
        case '*':
            return { 0, 21, 14, 31, 14, 21, 0 };
        case '#':
            return { 10, 10, 31, 10, 31, 10, 10 };
        case '|':
            return { 4, 4, 4, 4, 4, 4, 4 };
        case '"':
            return { 10, 10, 10, 0, 0, 0, 0 };
        case '\'':
            return { 4, 4, 8, 0, 0, 0, 0 };
        case '`':
            return { 8, 4, 2, 0, 0, 0, 0 };
        case '~':
            return { 0, 0, 9, 22, 0, 0, 0 };
        case '^':
            return { 4, 10, 17, 0, 0, 0, 0 };
        case '&':
            return { 12, 18, 20, 8, 21, 18, 13 };
        case '@':
            return { 14, 17, 23, 21, 23, 16, 14 };
        case '$':
            return { 4, 15, 20, 14, 5, 30, 4 };
        case ' ':
            return { };
        default:
            return { 31, 17, 5, 9, 5, 17, 31 };
    }
}

// Build the bitmap font for the debug overlay.
SDL_Texture* makeFont( SDL_Renderer* renderer )
{
    auto* surface = SDL_CreateRGBSurfaceWithFormat( 0, 128 * 8, 20, 32, SDL_PIXELFORMAT_RGBA32 );
    if ( !surface )
    {
        return nullptr;
    }
    const auto white = SDL_MapRGBA( surface->format, 255, 255, 255, 255 );
    SDL_FillRect( surface, nullptr, SDL_MapRGBA( surface->format, 0, 0, 0, 0 ) );
    for ( int ch = 32; ch < 128; ++ch )
    {
        const auto bits = glyph( static_cast<unsigned char>( ch ) );
        for ( int pass = 0; pass < 2; ++pass )
        {
            for ( int y = 0; y < 7; ++y )
            {
                for ( int x = 0; x < 5; ++x )
                {
                    if ( bits[y] & (16 >> x) )
                    {
                        SDL_Rect rect{ ch * 8 + x + 1 - (pass == 0 ? 1 : 0),
                                       y + 1 - (pass == 0 ? 1 : 0) + pass * 10, pass == 0 ? 3 : 1,
                                       pass == 0 ? 3 : 1 };
                        SDL_FillRect( surface, &rect, white );
                    }
                }
            }
        }
    }
    auto* font = SDL_CreateTextureFromSurface( renderer, surface );
    SDL_FreeSurface( surface );
    if ( font )
    {
        SDL_SetTextureBlendMode( font, SDL_BLENDMODE_BLEND );
    }
    return font;
}

// Draw text using the bitmap glyphs.
void pixelText( SDL_Renderer* renderer, SDL_Texture* font, int x, int y, std::string_view value )
{
    const auto& style = fs_utl::DebugStyle::instance( );
    // Tint each mask once per string so SDL can batch consecutive glyph copies.
    for ( int pass = 0; pass < 2; ++pass )
    {
        const auto& color = pass == 0 ? style.outline : style.text;
        if ( !color.alpha )
        {
            continue;
        }
        SDL_SetTextureColorMod( font, color.red, color.green, color.blue );
        int column = x;
        int textRow = y;
        for ( unsigned char ch : value )
        {
            if ( (ch & 0xc0) == 0x80 )
            {
                continue;
            } // one fallback glyph per unsupported UTF-8 codepoint
            if ( ch == '\n' )
            {
                column = x;
                textRow += 10;
                continue;
            }
            if ( ch >= 128 )
            {
                ch = '?';
            }
            if ( column > -8 && column < 640 && textRow > -10 && textRow < 400 )
            {
                SDL_Rect src{ ch * 8, pass * 10, 8, 10 };
                SDL_Rect dst{ column, textRow, 8, 10 };
                SDL_RenderCopy( renderer, font, &src, &dst );
            }
            column += 8;
        }
    }
}

// Draw a line of overlay text.
void text( SDL_Renderer* renderer, SDL_Texture* font, int col, int row, std::string_view value )
{
    pixelText( renderer, font, col * 8, row * 10, value );
}

// Draw the background of an overlay panel.
void panel( SDL_Renderer* renderer, int column, int row, int columns, int rows )
{
    SDL_SetRenderDrawBlendMode( renderer, SDL_BLENDMODE_BLEND );
    SDL_SetRenderDrawColor(
        renderer, 8, 12, 18,
        static_cast<Uint8>( (fs_utl::DebugStyle::instance( ).panelOpacity * 255 + 50) / 100 ) );
    SDL_Rect rect{ column * 8, row * 10, columns * 8, rows * 10 };
    SDL_RenderFillRect( renderer, &rect );
}
}

// Route SDL input to the debug console and overlay.
bool HandleDebugEvent( const SDL_Event& event, bool& previousTextInput )
{
    static bool discardToggleText = false;
    if ( event.type == SDL_TEXTINPUT && discardToggleText )
    {
        discardToggleText = false;
        if ( std::string_view( event.text.text ) == "`" || std::string_view( event.text.text ) == "~" )
        {
            return true;
        }
    }
    if ( event.type == SDL_KEYDOWN )
    {
        discardToggleText = false;
    }
    auto& console = fs_utl::DebugConsole::instance( );
    const bool toggle = event.type == SDL_KEYDOWN && event.key.keysym.scancode == SDL_SCANCODE_GRAVE;
    if ( console.open && event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_ESCAPE &&
         !console.suggestions( ).empty( ) )
    {
        console.cancelSuggestions( );
        return true;
    }
    if ( toggle || (console.open && event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_ESCAPE) )
    {
        if ( event.key.repeat )
        {
            return true;
        }
        discardToggleText = true;
        console.open = !console.open;
        console.cancelSuggestions( );
        if ( console.open )
        {
            previousTextInput = SDL_IsTextInputActive( ) == SDL_TRUE;
            SDL_StartTextInput( );
        }
        else if ( !previousTextInput )
        {
            SDL_StopTextInput( );
        }
        return true;
    }
    if ( !console.open )
    {
        return false;
    }
    if ( event.type == SDL_TEXTINPUT )
    {
        const auto modifiers = SDL_GetModState( );
        if ( (modifiers & KMOD_CTRL) && !(modifiers & KMOD_ALT) )
        {
            return true;
        }
        // SDL can enqueue the opening key's text event in the same pump.
        if ( std::string_view( event.text.text ) != "`" && std::string_view( event.text.text ) != "~" )
        {
            console.append( event.text.text );
        }
        return true;
    }
    if ( event.type == SDL_KEYDOWN )
    {
        if ( (event.key.keysym.mod & KMOD_CTRL) && !(event.key.keysym.mod & (KMOD_ALT | KMOD_GUI)) )
        {
            switch ( event.key.keysym.sym )
            {
                case SDLK_a:
                    console.selectAll( );
                    return true;
                case SDLK_c:
                    if ( console.inputSelected( ) )
                    {
                        SDL_SetClipboardText( console.input( ).c_str( ) );
                    }
                    return true;
                case SDLK_v:
                    if ( auto* text = SDL_GetClipboardText( ) )
                    {
                        console.paste( text );
                        SDL_free( text );
                    }
                    return true;
                default:
                    break;
            }
        }
        if ( event.key.repeat &&
             (event.key.keysym.sym == SDLK_RETURN || event.key.keysym.sym == SDLK_KP_ENTER) )
        {
            return true;
        }
        switch ( event.key.keysym.sym )
        {
            case SDLK_RETURN:
            case SDLK_KP_ENTER:
                console.submit( );
                break;
            case SDLK_BACKSPACE:
                console.backspace( );
                break;
            case SDLK_DELETE:
                if ( console.inputSelected( ) )
                {
                    console.backspace( );
                }
                break;
            case SDLK_UP:
                if ( event.key.keysym.mod & KMOD_CTRL )
                {
                    console.history( -1 );
                }
                else
                {
                    console.navigateSuggestions( -1 );
                }
                break;
            case SDLK_DOWN:
                if ( event.key.keysym.mod & KMOD_CTRL )
                {
                    console.history( 1 );
                }
                else
                {
                    console.navigateSuggestions( 1 );
                }
                break;
            case SDLK_TAB:
                console.complete( );
                break;
            case SDLK_PAGEUP:
                console.scroll = std::min( console.scroll + 12, 4096 );
                break;
            case SDLK_PAGEDOWN:
                console.scroll = std::max( console.scroll - 12, 0 );
                break;
            default:
                break;
        }
        return true;
    }
    if ( event.type == SDL_MOUSEWHEEL )
    {
        console.scroll = std::clamp( console.scroll + event.wheel.y * 3, 0, 4096 );
        return true;
    }
    return event.type == SDL_MOUSEBUTTONDOWN || event.type == SDL_MOUSEBUTTONUP ||
           event.type == SDL_MOUSEMOTION;
}

// Draw the enabled debug panels over the game view.
void RenderDebugOverlay( SDL_Renderer* renderer, SDL_Texture*& font, double mapZoom )
{
    auto& console = fs_utl::DebugConsole::instance( );
    fs_utl::Telemetry::instance( ).advanceRenderFrame( );
    auto labels = fs_utl::TakeDebugText( );
    auto worldDrawing = fs_utl::TakeDebugWorldDrawing( );
    if ( !console.open && !console.unit && !console.game && !console.audio && !console.world &&
         !console.output && labels.empty( ) && worldDrawing.lines.empty( ) && worldDrawing.labels.empty( ) )
    {
        return;
    }
    if ( !font )
    {
        font = makeFont( renderer );
    }
    if ( !font )
    {
        return;
    }
    // Render to the logical window, preserving target, viewport, scale and clip.
    auto* target = SDL_GetRenderTarget( renderer );
    SDL_Rect viewport{ };
    SDL_Rect clip{ };
    const auto clipped = SDL_RenderIsClipEnabled( renderer );
    float sx;
    float sy;
    SDL_RenderGetScale( renderer, &sx, &sy );
    // Save physical rectangles: querying at a fractional scale rounds coordinates.
    SDL_RenderSetScale( renderer, 1, 1 );
    SDL_RenderGetViewport( renderer, &viewport );
    SDL_RenderGetClipRect( renderer, &clip );
    SDL_RenderSetScale( renderer, sx, sy );
    Uint8 r;
    Uint8 g;
    Uint8 b;
    Uint8 a;
    SDL_GetRenderDrawColor( renderer, &r, &g, &b, &a );
    SDL_BlendMode blend;
    SDL_GetRenderDrawBlendMode( renderer, &blend );
    SDL_SetRenderTarget( renderer, nullptr );
    SDL_RenderSetLogicalSize( renderer, 640, 400 );
    SDL_RenderSetClipRect( renderer, nullptr );
    if ( !worldDrawing.lines.empty( ) || !worldDrawing.labels.empty( ) )
    {
        SDL_Rect mapClip{ 129, 0, 511, 400 };
        SDL_RenderSetClipRect( renderer, &mapClip );
        SDL_SetRenderDrawBlendMode( renderer, SDL_BLENDMODE_BLEND );
        for ( const auto& segment : worldDrawing.lines )
        {
            const auto& color = segment.color;
            SDL_SetRenderDrawColor( renderer, color.red, color.green, color.blue, color.alpha );
            const auto x = [&]( int v )
            {
                return static_cast<int>( std::lround( 129 + (v-129) * mapZoom ) );
            };
            const auto y = [&]( int v )
            {
                return static_cast<int>( std::lround( v * mapZoom ) );
            };
            SDL_RenderDrawLine( renderer, x( segment.x1 ), y( segment.y1 ), x( segment.x2 ),
                                y( segment.y2 ) );
        }
        for ( const auto& label : worldDrawing.labels )
        {
            const int x = label.screenSpace
                              ? label.x
                              : static_cast<int>( std::lround( 129 + (label.x-129) * mapZoom ) );
            const int y = label.screenSpace ? label.y : static_cast<int>( std::lround( label.y * mapZoom ) );
            pixelText( renderer, font, x, y, label.text );
        }
        SDL_RenderSetClipRect( renderer, nullptr );
    }
    for ( const auto& label : labels )
    {
        text( renderer, font, label.column, label.row, label.text );
    }
    const auto& stats = fs_utl::Telemetry::instance( ).snapshot( );
    int row = 0;
    const int col = 42;
    auto line = [&]( const std::string& value )
    {
        text( renderer, font, col, row++, value );
    };
    auto timing = [&]( const char* name, fs_utl::Metric metric, bool available = true )
    {
        auto i = static_cast<size_t>( metric );
        line( available ? std::format( "{:<18} {:7.3f} {:7.3f}", name, stats.average[i], stats.maximum[i] )
                        : std::format( "{:<18} N/A", name ) );
    };
    auto audioTiming = [&]( const char* name, size_t i )
    {
        line( stats.audioAvailable ? std::format( "{:<18} {:7.3f} {:7.3f}", name, stats.audioAverage[i],
                                                  stats.audioMaximum[i] )
                                   : std::format( "{:<18} N/A", name ) );
    };
    if ( console.unit )
    {
        panel( renderer, col, row, 38, 11 );
        line( "STAT UNIT           AVG ms  MAX ms" );
        line( std::format( "FPS {:6.1f} Frame# {}", stats.frameAverage > 0 ? 1000.0 / stats.frameAverage : 0,
                           fs_utl::Telemetry::instance( ).renderFrame( ) ) );
        line( std::format( "{:<18} {:7.3f} {:7.3f}", "Frame", stats.frameAverage, stats.frameMaximum ) );
        timing( "CPU Logic", fs_utl::Metric::Logic );
        timing( "CPU Render", fs_utl::Metric::Render );
        audioTiming( "CPU Audio", 0 );
        timing( "Present / wait", fs_utl::Metric::Present );
        timing( "Idle", fs_utl::Metric::Idle );
        line( "GPU Render         N/A" );
        line( stats.audioDropped ? std::format( "Audio dropped {} samples", stats.audioDropped )
                                 : "CPU elapsed; audio on separate thread" );
        ++row;
    }
    if ( console.game )
    {
        panel( renderer, col, row, 38, 16 );
        line( "STAT GAME           AVG ms  MAX ms" );
        timing( "AI*", fs_utl::Metric::AI, stats.mission );
        timing( "Pathfinding*", fs_utl::Metric::Pathfinding, stats.mission );
        timing( "Actions / movement*", fs_utl::Metric::Actions, stats.mission );
        timing( "Projectiles / FX", fs_utl::Metric::Projectiles, stats.mission );
        timing( "Objectives", fs_utl::Metric::Objectives, stats.mission );
        timing( "Map draw", fs_utl::Metric::MapDraw, stats.mission );
        timing( "HUD / minimap", fs_utl::Metric::HudDraw, stats.mission );
        timing( "Input", fs_utl::Metric::Input );
        audioTiming( "SFX / mixer", 2 );
        line( stats.mission ? std::format( "Peds {:5}  Vehicles {:5}", stats.peds, stats.vehicles )
                            : "Peds / Vehicles    N/A" );
        line( stats.mission ? std::format( "Projectiles {:5}", stats.projectiles )
                            : "Projectiles        N/A" );
        line( stats.mission
                  ? std::format( "Paths/frame {:6.1f} max {:5}", stats.pathAverage, stats.pathMaximum )
                  : "Paths/frame        N/A" );
        line( "* Inclusive; do not add rows" );
        line( std::format( "Window {}ms / {} frames", fs_utl::Telemetry::instance( ).refreshMs( ),
                           stats.frames ) );
    }
    if ( console.audio )
    {
        const int savedRow = row;
        row = 0;
        panel( renderer, 0, 0, 40, 9 );
        auto audioLine = [&]( const std::string& value )
        {
            text( renderer, font, 0, row++, value );
        };
        audioLine( "STAT AUDIO          AVG ms  MAX ms" );
        for ( size_t i = 0; i < 3; ++i )
        {
            const char* name = i == 0 ? "CPU Audio" : i == 1 ? "Music / ADLMIDI" : "SFX / mixer";
            audioLine( stats.audioAvailable ? std::format( "{:<18} {:7.3f} {:7.3f}", name,
                                                           stats.audioAverage[i], stats.audioMaximum[i] )
                                            : std::format( "{:<18} N/A", name ) );
        }
        audioLine( std::format( "Callbacks/window {}", stats.audioCallbacks ) );
        audioLine( std::format( "Dropped/window {}", stats.audioDropped ) );
        audioLine( "Elapsed ms / presented frame" );
        audioLine( "Separate thread; SFX = total - music" );
        audioLine( std::format( "Window {}ms / {} frames", fs_utl::Telemetry::instance( ).refreshMs( ),
                                stats.frames ) );
        row = savedRow;
    }
    if ( console.world )
    {
        const auto& world = fs_utl::Telemetry::instance( ).world( );
        int worldRow = console.audio ? 10 : 0;
        panel( renderer, 0, worldRow, 40, 17 );
        auto worldLine = [&]( const std::string& value )
        {
            text( renderer, font, 0, worldRow++, value.substr( 0, 40 ) );
        };
        worldLine( "STAT WORLD" );
        if ( !world.available )
        {
            worldLine( "N/A - outside mission" );
        }
        else
        {
            worldLine( std::format( "Name: {}", world.name ) );
            constexpr std::array<const char*, 4> states{ "running", "aborted", "failed", "complete" };
            worldLine( std::format( "Mission {} Map {} {}", world.missionId, world.mapId,
                                    world.status >= 0 && world.status < 4
                                        ? states[static_cast<size_t>( world.status )]
                                        : "unknown" ) );
            worldLine( std::format( "Palette {} hpal0{}.dat", world.paletteId, world.paletteId ) );
            worldLine( std::format( "Tiles {} x {} x {}", world.x, world.y, world.z ) );
            worldLine( std::format( "Isometric pixels {} x {}", world.width, world.height ) );
            worldLine(
                std::format( "Bounds ({},{})-({},{})", world.minX, world.minY, world.maxX, world.maxY ) );
            worldLine( std::format( "Peds {} Alive {} Dead {}", world.total, world.alive, world.dead ) );
            worldLine( std::format( "Agents {} Ours {} Persuaded {}", world.types[1], world.ours,
                                    world.persuaded ) );
            worldLine( std::format( "Civilians {} Police {}", world.types[0], world.types[2] ) );
            worldLine( std::format( "Guards {} Criminals {} Other {}", world.types[3], world.types[4],
                                    world.types[5] ) );
            worldLine( std::format( "Vehicles {} Wrecks {} Statics {}", world.vehicles, world.deadVehicles,
                                    world.statics ) );
            worldLine(
                std::format( "Weapons {} FX {} Shots {}", world.weapons, world.effects, world.projectiles ) );
            worldLine( std::format( "Routes {} Last-failed {}", world.routes, world.failed ) );
            worldLine( std::format( "Route requests {} Queries {}", world.routeRequests, stats.pathTotal ) );
            worldLine( std::format( "Queries/frame {:5.1f} max {}", stats.pathAverage, stats.pathMaximum ) );
            worldLine( "Live types; searches synchronous" );
        }
    }
    if ( console.open )
    {
        panel( renderer, 0, 0, 80, 22 );
        text( renderer, font, 0, 0, "CONSOLE [Up/Down suggest] [Enter select/run] [Esc cancel/close]" );
        const auto& suggestions = console.suggestions( );
        const int suggestionCount = static_cast<int>( std::min<size_t>( 8, suggestions.size( ) ) );
        const int logRows = 19 - (suggestionCount ? suggestionCount + 1 : 0);
        std::vector<std::string> wrapped;
        for ( const auto& log : Log::consoleRecent( ) )
        {
            if ( log.sequence >= console.firstLogSequence )
            {
                for ( size_t offset = 0; offset < log.text.size( ); offset += 80 )
                {
                    wrapped.push_back( log.text.substr( offset, 80 ) );
                }
            }
        }
        const int size = static_cast<int>( wrapped.size( ) );
        console.scroll = std::min( console.scroll, std::max( 0, size - logRows ) );
        const int end = size - console.scroll;
        const int start = std::max( 0, end - logRows );
        for ( int i = start; i < end; ++i )
        {
            text( renderer, font, 0, 1 + i - start, wrapped[static_cast<size_t>( i )] );
        }
        if ( suggestionCount )
        {
            const auto selected = console.selectedSuggestion( );
            const auto first = selected >= 8 ? selected - 7 : 0;
            const int firstRow = 20 - suggestionCount;
            for ( int i = 0; i < suggestionCount; ++i )
            {
                const auto index = first + static_cast<size_t>( i );
                if ( index == selected )
                {
                    SDL_SetRenderDrawColor(
                        renderer, 25, 70, 115,
                        static_cast<Uint8>( (fs_utl::DebugStyle::instance( ).panelOpacity * 255 + 50) /
                                            100 ) );
                    SDL_Rect highlight{ 0, (firstRow+i) * 10, 640, 10 };
                    SDL_RenderFillRect( renderer, &highlight );
                }
                text( renderer, font, 0, firstRow + i,
                      (index == selected ? "> " : "  ") + suggestions[index].text );
            }
            text( renderer, font, 0, 20, suggestions[selected].help );
        }
        auto input = console.input( );
        if ( input.size( ) > 76 )
        {
            input = input.substr( input.size( ) - 76 );
        }
        if ( console.inputSelected( ) )
        {
            SDL_SetRenderDrawColor( renderer, 45, 75, 115, 255 );
            SDL_Rect selection{ 16, 210, static_cast<int>( input.size( ) ) * 8, 10 };
            SDL_RenderFillRect( renderer, &selection );
        }
        text( renderer, font, 0, 21, "> " + input + "_" );
    }
    if ( console.output )
    {
        constexpr int top = 27;
        constexpr int rows = 12;
        panel( renderer, 0, top, 80, rows + 1 );
        text( renderer, font, 0, top, "DEBUG OUTPUT [debug.output: toggle] - latest logs" );
        std::vector<std::string> wrapped;
        for ( const auto& log : Log::recent( ) )
        {
            for ( size_t offset = 0; offset < log.text.size( ); offset += 80 )
            {
                wrapped.push_back( log.text.substr( offset, 80 ) );
            }
        }
        const auto first = wrapped.size( ) > rows ? wrapped.size( ) - rows : 0;
        for ( size_t i = first; i < wrapped.size( ); ++i )
        {
            text( renderer, font, 0, top + 1 + static_cast<int>( i - first ), wrapped[i] );
        }
    }
    SDL_SetRenderTarget( renderer, target );
    SDL_RenderSetScale( renderer, 1, 1 );
    SDL_RenderSetViewport( renderer, &viewport );
    SDL_RenderSetClipRect( renderer, clipped ? &clip : nullptr );
    SDL_RenderSetScale( renderer, sx, sy );
    SDL_SetRenderDrawColor( renderer, r, g, b, a );
    SDL_SetRenderDrawBlendMode( renderer, blend );
}
} // namespace fs_eng
