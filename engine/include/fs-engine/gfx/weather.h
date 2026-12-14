#pragma once
#include "fs-utils/environment.h"
#include "fs-engine/gfx/gridshadow.h"
#include <vector>

namespace fs_eng
{

// Presentation-only particles. Simulation time and fixed seeds keep pauses,
// screenshots and different frame rates consistent; no gameplay RNG is used.
inline double rainShower( double time )
{
    // Noticeable smooth showers (about 18 seconds), with smaller gusts.
    return 0.9 + 0.65 * std::sin( time * 0.35 ) + 0.15 * std::sin( time * 0.91 + 1.3 );
}

// Generate the visible particles for the current weather.
inline void weatherParticles( std::vector<uint32_t>& pixels, int width, int height,
                              const fs_utl::EnvironmentView& view, double time,
                              const std::vector<FlatLightReceiver>* receivers = nullptr,
                              LightViewport sampling = { }, const std::vector<float>* lightLevels = nullptr )
{
    if ( !view.enabled || (view.rain == 0 && view.snow == 0) || width <= 129 || height <= 0 )
    {
        return;
    }
    const int sourceWidth = 129 + (width-129) * sampling.step;
    const int sourceHeight = height * sampling.step;
    auto paint = [&]( int x, int y, bool snow, float alpha )
    {
        if ( x < 129 || x >= sourceWidth || y < 0 || y >= sourceHeight )
        {
            return;
        }
        if ( sampling.firstX( x ) != x || sampling.firstY( y ) != y )
        {
            return;
        }
        const size_t index = size_t( sampling.targetY( y ) ) * width + sampling.targetX( x );
        auto& pixel = pixels[index];
        uint32_t value = 0xff000000u;
        const std::array<int, 3> color =
            snow ? std::array<int, 3>{ 215, 225, 235 } : std::array<int, 3>{ 195, 220, 240 };
        // Screen-space approximation: use the lit surface behind the rain.
        // Snow retains its previous presentation; missing light data uses ambient.
        const float local = !snow && lightLevels && lightLevels->size( ) == pixels.size( )
                                ? (*lightLevels)[index]
                                : float( view.ambient );
        const float light = snow ? std::clamp( float( view.ambient ), 0.3f, 1.0f )
                                 : std::clamp( std::max( float( view.ambient ), local ), 0.0f, 1.0f );
        if ( !snow )
        {
            alpha *= 0.3f + 0.7f * light;
        }
        for ( int i = 0; i < 3; ++i )
        {
            const int shift = 16 - i * 8;
            value |=
                uint32_t( std::clamp(
                    int( ((pixel >> shift) & 255) * (1-alpha) + color[i] * light * alpha ), 0, 255 ) )
                << shift;
        }
        pixel = value;
    };
    const int span = sourceWidth - 129;
    for ( bool snow : { false, true } )
    {
        const double amount =
            snow ? view.snow : view.rain * view.rainDensity * (view.rainVariation ? rainShower( time ) : 1);
        const int count = int( double( span ) * sourceHeight / (snow ? 3000 : 2200) * amount );
        for ( int i = 0; i < count; ++i )
        {
            const auto seed = fs_utl::weatherHash( uint32_t( i ) + uint32_t( snow ? 3109 : 7103 ) );
            const double wave = snow ? std::sin( time * 0.7 + (seed%127) ) * 5 : 0;
            const int x =
                129 +
                int( std::fmod( seed % uint32_t( span ) + time * (snow ? 3 : 22) + wave + span, span ) );
            const int y =
                int( std::fmod( (seed >> 16) % uint32_t( sourceHeight + 10 ) + time * (snow ? 14 : 150),
                                sourceHeight + 10 ) ) -
                10;
            if ( snow )
            {
                paint( x, y, true, 0.7 );
                if ( seed & 1 )
                {
                    paint( x + 1, y, true, 0.3 );
                    paint( x, y + 1, true, 0.3 );
                }
            }
            else
            {
                const double opacity = 0.3 + 1.05 * (fs_utl::weatherHash( seed + 173 ) % 1024) / 1023.0;
                for ( int j = 0; j < 5; ++j )
                {
                    paint( x + j / 3, y + j, false, (0.35 + 0.075 * j) * opacity );
                }
            }
        }
    }
    if ( view.rain <= 0 || !view.splashes || !receivers || receivers->size( ) != pixels.size( ) )
    {
        return;
    }
    const auto ground = [&]( int x, int y )
    {
        if ( x < 129 || x >= sourceWidth || y < 0 || y >= sourceHeight )
        {
            return false;
        }
        const auto r = (*receivers)[size_t( sampling.targetY( y ) ) * width + sampling.targetX( x )];
        return r.x >= 0 && r.y >= 0 && r.z >= 0 && !r.object && r.surface == ReceiverSurface::Plane;
    };
    // Brief scattered impacts; never stamp walls, silhouettes, empty sky or HUD.
    const double density = view.rain * view.rainDensity * (view.rainVariation ? rainShower( time ) : 1);
    const int candidates = int( double( span ) * sourceHeight / 3500 * density );
    for ( int i = 0; i < candidates; ++i )
    {
        const double localTime = time + (fs_utl::weatherHash( uint32_t( i ) + 5741 ) % 450) / 1000.0;
        const uint32_t epoch = uint32_t( std::floor( localTime / 0.45 ) );
        const auto seed = fs_utl::weatherHash( uint32_t( i ) * 7919 + epoch * 104729 + 9311 );
        const double age = std::fmod( localTime, 0.45 );
        if ( age > 0.24 )
        {
            continue;
        }
        const int x = 129 + int( seed % uint32_t( span ) );
        const int y = int( (seed >> 16) % uint32_t( sourceHeight ) );
        if ( !ground( x, y ) )
        {
            continue;
        }
        const double opacity = (0.45 + 0.35 * (seed%256) / 255.0) * (1 - age / 0.24);
        if ( age < 0.06 )
        {
            paint( x, y, false, opacity );
        }
        else
        {
            const int radius = age < 0.14 ? 1 : 2;
            for ( const auto offset :
                  { Point2D{ -radius, 0 }, Point2D{ radius, 0 }, Point2D{ 0, -1 }, Point2D{ 0, 1 } } )
            {
                if ( ground( x + offset.x, y + offset.y ) )
                {
                    paint( x + offset.x, y + offset.y, false, opacity );
                }
            }
        }
    }
}
}
