#pragma once
#include "fs-engine/enginecommon.h"
#include "fs-engine/gfx/gridshadow.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>
#include <unordered_map>

namespace fs_eng
{
struct FlatLight
{
    float x;
    float y;
    GridShadowVolume grid;
    float radius = 0;
};
struct FlatShadowStats
{
    size_t cells = 0;
    size_t spans = 0;
    size_t blocked = 0;
    size_t boxes = 0;
    size_t planes = 0;
    size_t indoor = 0;
    size_t outdoor = 0;
    size_t receivers = 0;
    size_t volumes = 0;
    size_t tests = 0;
    size_t voxelSteps = 0;
    size_t surfaceBlocks = 0;
    double milliseconds = 0;
};

// Retained as the scalar reference for regression comparisons.
inline double flatLightLevel( double x, double y, const std::vector<FlatLight>& lights, double radius,
                              double halfWidth, double halfHeight, double ambient, double intensity,
                              int falloff )
{
    double level = ambient;
    for ( const auto& light : lights )
    {
        const double a = (x-light.x) / halfWidth;
        const double b = (y-light.y) / halfHeight;
        const double distance = std::hypot( (a+b) * 0.5, (b-a) * 0.5 );
        const double weight =
            (std::max)( 0.0, 1.0 - distance / (light.radius > 0 ? light.radius : radius) );
        level =
            (std::max)( level, ambient + (intensity-ambient) * std::pow( weight, float( falloff ) ) );
    }
    return std::clamp( level, 0.0, 1.0 );
}

// Build only the affected rectangles. The remaining pixels share ambient light.
// Keep the original distance expression inside the ellipse to avoid moving
// palette/dither boundaries through a different order of floating-point sums.
inline void buildFlatLightLevels( std::vector<float>& levels, int width, int height, int left,
                                  const std::vector<FlatLight>& lights, float radius, float halfWidth,
                                  float halfHeight, float ambient, float intensity, int falloff )
{
    levels.assign( width * height, std::clamp( ambient, 0.0f, 1.0f ) );
    if ( intensity <= ambient || lights.empty( ) )
    {
        return;
    }
    for ( const auto& light : lights )
    {
        const float range = light.radius > 0 ? light.radius : radius;
        const float extentX = std::sqrt( 2.0f ) * halfWidth * range;
        const float extentY = std::sqrt( 2.0f ) * halfHeight * range;
        // Clamp in floating point before conversion, including offscreen sources.
        const int x0 =
            static_cast<int>( std::clamp( std::floor( light.x - extentX ), float( left ), float( width ) ) );
        const int x1 = static_cast<int>(
            std::clamp( std::ceil( light.x + extentX + 1 ), float( left ), float( width ) ) );
        const int y0 =
            static_cast<int>( std::clamp( std::floor( light.y - extentY ), 0.0f, float( height ) ) );
        const int y1 =
            static_cast<int>( std::clamp( std::ceil( light.y + extentY + 1 ), 0.0f, float( height ) ) );
        for ( int y = y0; y < y1; ++y )
        {
            const float b = (y-light.y) / halfHeight;
            for ( int x = x0; x < x1; ++x )
            {
                const float a = (x-light.x) / halfWidth;
                if ( (a * a + b * b) * 0.5f > range * range )
                {
                    continue;
                }
                const float distance = std::hypot( (a+b) * 0.5f, (b-a) * 0.5f );
                const float weight = (std::max)( 0.0f, 1.0f - distance / range );
                float power = weight;
                switch ( falloff )
                {
                    case 1:
                        break;
                    case 2:
                        power = weight * weight;
                        break;
                    case 3:
                        power = weight * weight * weight;
                        break;
                    case 4:
                        power = (weight*weight) * (weight*weight);
                        break;
                    default:
                        power = std::pow( weight, float( falloff ) );
                        break;
                }
                auto& level = levels[y * width + x];
                level = (std::max)( level,
                                      std::clamp( ambient + (intensity-ambient) * power, 0.0f, 1.0f ) );
            }
        }
    }
}
// MapRenderer projects sources to whole logical pixels. Cache their common
// radial profile, not a frame: moving sources still rebuild the maximum field.
class FlatLightKernel
{
public:

    // Fill the visible light levels using the current lights and geometry.
    void build( std::vector<float>& levels, int width, int height, int left,
                const std::vector<FlatLight>& lights, float radius, float halfWidth, float halfHeight,
                float ambient, float intensity, int falloff )
    {
        for ( const auto& light : lights )
        {
            if ( light.x != std::floor( light.x ) || light.y != std::floor( light.y ) )
            {
                buildFlatLightLevels( levels, width, height, left, lights, radius, halfWidth, halfHeight,
                                      ambient, intensity, falloff );
                return;
            }
        }
        levels.assign( width * height, std::clamp( ambient, 0.0f, 1.0f ) );
        if ( intensity <= ambient || lights.empty( ) )
        {
            return;
        }
        for ( const auto& light : lights )
        {
            const float range = light.radius > 0 ? light.radius : radius;
            const int cx = static_cast<int>( std::ceil( std::sqrt( 2.0f ) * halfWidth * range ) );
            const int cy = static_cast<int>( std::ceil( std::sqrt( 2.0f ) * halfHeight * range ) );
            if ( light.x + cx < left || light.x - cx >= width || light.y + cy < 0 || light.y - cy >= height )
            {
                continue;
            }
            if ( kernel_.empty( ) || radius_ != range || halfWidth_ != halfWidth ||
                 halfHeight_ != halfHeight || ambient_ != ambient || intensity_ != intensity ||
                 falloff_ != falloff )
            {
                buildFlatLightLevels( kernel_, cx * 2 + 1, cy * 2 + 1, 0, { { float( cx ), float( cy ) } },
                                      range, halfWidth, halfHeight, ambient, intensity, falloff );
                radius_ = range;
                halfWidth_ = halfWidth;
                halfHeight_ = halfHeight;
                ambient_ = ambient;
                intensity_ = intensity;
                falloff_ = falloff;
            }
            // Only visible sources reach the conversion; coordinates are bounded
            // by the view dimensions plus kernel extents even for offscreen input.
            const int lx = static_cast<int>( light.x );
            const int ly = static_cast<int>( light.y );
            const int x0 = (std::max)( left, lx - cx );
            const int x1 = (std::min)( width, lx + cx + 1 );
            const int y0 = (std::max)( 0, ly - cy );
            const int y1 = (std::min)( height, ly + cy + 1 );
            for ( int y = y0; y < y1; ++y )
            {
                auto* target = levels.data( ) + y * width + x0;
                const auto* source = kernel_.data( ) + (y - ly + cy) * (cx * 2 + 1) + x0 - lx + cx;
                for ( int x = x0; x < x1; ++x, ++target, ++source )
                {
                    *target = (std::max)( *target, *source );
                }
            }
        }
    }

private:
    std::vector<float> kernel_;
    float radius_ = 0;
    float halfWidth_ = 0;
    float halfHeight_ = 0;
    float ambient_ = 0;
    float intensity_ = 0;
    int falloff_ = 0;
};

// Fill the per-pixel brightness buffer for the visible lights.
inline void buildFlatLightLevels( std::vector<float>& levels, int width, int height, int left,
                                  const std::vector<FlatLight>& lights, float radius, float halfWidth,
                                  float halfHeight, float ambient, float intensity, int falloff,
                                  FlatLightKernel* cache )
{
    cache->build( levels, width, height, left, lights, radius, halfWidth, halfHeight, ambient, intensity,
                  falloff );
}
// Visibility and lighting have grid precision. Pixel ownership selects the
// actual receiving layer instead of flattening upper floors onto source Z.
class FlatShadowKernel
{
public:

    // Fill the visible light levels using the current lights and geometry.
    void build( std::vector<float>& levels, int width, int height, int left,
                const std::vector<FlatLight>& lights, float radius, float halfWidth, float halfHeight,
                float ambient, float intensity, int falloff, int steps, FlatLightKernel& radial,
                FlatShadowStats& stats, const std::vector<FlatLightReceiver>* receivers = nullptr,
                bool gouraud = false )
    {
        if ( !receivers || receivers->size( ) != size_t( width ) * height ||
             std::any_of( lights.begin( ), lights.end( ),
                          []( const auto& l )
                          {
                              return l.grid.size <= 0 || !l.grid.volume3D;
                          } ) )
        {
            buildReference( levels, width, height, left, lights, radius, halfWidth, halfHeight, ambient,
                            intensity, falloff, steps, radial, stats, receivers );
            return;
        }
        levels.assign( size_t( width ) * height, ambient );
        if ( lights.empty( ) )
        {
            return;
        }
        int x0 = lights[0].grid.x0;
        int y0 = lights[0].grid.y0;
        int z0 = lights[0].grid.z0;
        int x1 = x0;
        int y1 = y0;
        int z1 = z0;
        for ( const auto& l : lights )
        {
            const auto& g = l.grid;
            x0 = (std::min)( x0, g.x0 );
            y0 = (std::min)( y0, g.y0 );
            z0 = (std::min)( z0, g.z0 );
            x1 = (std::max)( x1, g.x0 + g.size );
            y1 = (std::max)( y1, g.y0 + g.size );
            z1 = (std::max)( z1, g.z0 + g.layers );
            stats.cells += g.cells;
            stats.spans += g.spans;
            stats.boxes += g.blockers;
            stats.planes += g.receivingPlanes( );
            stats.volumes += g.volume3D;
            stats.tests += g.tests;
            stats.voxelSteps += g.voxelSteps;
            stats.surfaceBlocks += g.verticalBlocks;
            if ( g.indoor )
            {
                ++stats.indoor;
            }
            else
            {
                ++stats.outdoor;
            }
        }
        const int nx = x1 - x0;
        const int ny = y1 - y0;
        const int nz = z1 - z0;
        // Rebuilt from retained source contributions: removing a winning source
        // must reveal the next strongest one, never leave stale maximum light.
        merged_.assign( size_t( nx ) * ny * nz, { 0, 0, 0 } );
        blocked_.assign( merged_.size( ), { false, false, false } );
        // Most volume cells do not own a visible pixel. Evaluate each needed
        // surface on first use, preserving source order and scalar arithmetic.
        ready_.assign( merged_.size( ), 0 );
        // Build vertices only for surfaces actually seen this frame. Visibility
        // stays local to each face: no averaging across occluders or storeys.
        corners_.clear( );
        size_t lastCorner = ~size_t( 0 );
        std::array<float, 4> currentCorners{ };
        for ( int y = 0; y < height; ++y )
        {
            for ( int x = left; x < width; ++x )
            {
                const size_t pixel = size_t( y ) * width + x;
                const auto r = (*receivers)[pixel];
                if ( r.x < 0 || r.y < 0 || r.z < 0 )
                {
                    continue;
                }
                ++stats.receivers;
                if ( r.x < x0 || r.x >= x1 || r.y < y0 || r.y >= y1 || r.z < z0 || r.z >= z1 )
                {
                    continue;
                }
                const size_t cell = (size_t( r.z - z0 ) * ny + r.y - y0) * nx + r.x - x0;
                const int side = int( r.surface );
                if ( !(ready_[cell] & (1 << side)) )
                {
                    ready_[cell] |= 1 << side;
                    for ( const auto& l : lights )
                    {
                        const auto& g = l.grid;
                        const int local = g.index( r.x, r.y, r.z );
                        if ( local < 0 || merged_[cell][side] >= 1 || (side && g.sideVisible.empty( )) )
                        {
                            continue;
                        }
                        const float visibility = float( gridShadowVisibility(
                            side ? g.sideVisible[local][side - 1] : g.visible[local], steps ) );
                        if ( visibility <= 0 )
                        {
                            blocked_[cell][side] = true;
                            continue;
                        }
                        const float range = l.radius > 0 ? l.radius : radius;
                        const float weight =
                            (std::max)( 0.0f,
                                          1 - float( gridSurfaceDistance( g, r.x, r.y, r.z, r.surface ) ) /
                                                  range );
                        const float upper = std::pow( weight, float( falloff ) );
                        blocked_[cell][side] = blocked_[cell][side] || (weight > 0 && visibility < 1);
                        if ( upper <= merged_[cell][side] )
                        {
                            continue;
                        }
                        merged_[cell][side] = (std::max)( merged_[cell][side], upper * visibility );
                    }
                }
                levels[pixel] = ambient + (intensity-ambient) * merged_[cell][side];
                if ( gouraud && r.smooth && !r.object )
                {
                    const size_t cornerKey = cell * 3 + side;
                    if ( cornerKey != lastCorner )
                    {
                        auto [it, inserted] =
                            corners_.try_emplace( cell * 3 + side, std::array<float, 4>{ } );
                        if ( inserted )
                        {
                            auto& vertices = it->second;
                            for ( const auto& light : lights )
                            {
                                const auto& g = light.grid;
                                const int local = g.index( r.x, r.y, r.z );
                                if ( local < 0 || (side && g.sideVisible.empty( )) )
                                {
                                    continue;
                                }
                                const float visibility = float( gridShadowVisibility(
                                    side ? g.sideVisible[local][side - 1] : g.visible[local], steps ) );
                                if ( visibility <= 0 )
                                {
                                    continue;
                                }
                                const float range = light.radius > 0 ? light.radius : radius;
                                for ( int corner = 0; corner < 4; ++corner )
                                {
                                    const auto p = lightReceiverCorner( r, corner );
                                    const float dx = float( p.x - g.sourceX );
                                    const float dy = float( p.y - g.sourceY );
                                    const float dz = float( p.z - g.sourceFootZ ) * 0.5f;
                                    const float distance = std::hypot( std::hypot( dx, dy ), dz );
                                    const float weight = (std::max)( 0.0f, 1 - distance / range );
                                    vertices[corner] =
                                        (std::max)( vertices[corner],
                                                      std::pow( weight, float( falloff ) ) * visibility );
                                }
                            }
                        }
                        currentCorners = it->second;
                        lastCorner = cornerKey;
                    }
                    levels[pixel] = ambient + (intensity-ambient) * gouraudLight( r, currentCorners );
                }
                stats.blocked += blocked_[cell][side];
            }
        }
    }

    // Compute reference light levels for comparison with the cached path.
    void buildReference( std::vector<float>& levels, int width, int height, int left,
                         const std::vector<FlatLight>& lights, float radius, float halfWidth,
                         float halfHeight, float ambient, float intensity, int falloff, int steps,
                         FlatLightKernel& radial, FlatShadowStats& stats,
                         const std::vector<FlatLightReceiver>* receivers = nullptr )
    {
        levels.assign( size_t( width ) * height, ambient );
        const bool owners = receivers && receivers->size( ) == levels.size( );
        if ( owners )
        {
            stats.receivers = std::count_if( receivers->begin( ), receivers->end( ),
                                             []( const auto& r )
                                             {
                                                 return r.x >= 0 && r.y >= 0 && r.z >= 0;
                                             } );
        }
        for ( const auto& light : lights )
        {
            const auto& grid = light.grid;
            const float range = light.radius > 0 ? light.radius : radius;
            if ( grid.size <= 0 || grid.visible.size( ) != grid.opaque.size( ) )
            {
                // Callers without map data retain the unshadowed reference path.
                radial.build( single_, width, height, left, { light }, range, halfWidth, halfHeight, ambient,
                              intensity, falloff );
                for ( size_t i = 0; i < levels.size( ); ++i )
                {
                    levels[i] = (std::max)( levels[i], single_[i] );
                }
                continue;
            }
            stats.cells += grid.cells;
            stats.spans += grid.spans;
            stats.boxes += grid.blockers;
            stats.planes += grid.receivingPlanes( );
            stats.volumes += grid.volume3D;
            stats.tests += grid.tests;
            stats.voxelSteps += grid.voxelSteps;
            stats.surfaceBlocks += grid.verticalBlocks;
            if ( grid.indoor )
            {
                ++stats.indoor;
            }
            else
            {
                ++stats.outdoor;
            }
            cellLevels_.assign( grid.visible.size( ), ambient );
            cellShadow_.assign( grid.visible.size( ), false );
            const bool surfaces = grid.volume3D && grid.sideVisible.size( ) == grid.visible.size( );
            if ( surfaces )
            {
                sideLevels_.assign( grid.visible.size( ), { ambient, ambient } );
                sideShadow_.assign( grid.visible.size( ), { false, false } );
            }
            for ( int z = grid.z0; z < grid.z0 + grid.layers; ++z )
            {
                for ( int y = grid.y0; y < grid.y0 + grid.size; ++y )
                {
                    for ( int x = grid.x0; x < grid.x0 + grid.size; ++x )
                    {
                        const int index = grid.index( x, y, z );
                        const bool origin =
                            x == int( std::floor( grid.sourceX ) ) && y == int( std::floor( grid.sourceY ) );
                        const float horizontal = origin ? 0
                                                        : std::hypot( float( x + 0.5 - grid.sourceX ),
                                                                      float( y + 0.5 - grid.sourceY ) );
                        const float vertical =
                            grid.volume3D
                                ? float( gridReceiverHeight( grid, x, y, z ) - grid.sourceFootZ ) * 0.5f
                                : 0;
                        const float distance = std::hypot( horizontal, vertical );
                        const float weight = (std::max)( 0.0f, 1 - distance / range );
                        const float visibility = float( gridShadowVisibility( grid.visible[index], steps ) );
                        cellLevels_[index] = ambient + (intensity-ambient) *
                                                           std::pow( weight, float( falloff ) ) * visibility;
                        cellShadow_[index] = weight > 0 && visibility < 1;
                        if ( surfaces && grid.geometry[index] != TileShadowKind::None &&
                             !shadowStair( grid.geometry[index] ) )
                        {
                            for ( int side = 0; side < 2; ++side )
                            {
                                const auto surface =
                                    side == 0 ? ReceiverSurface::SideX : ReceiverSurface::SideY;
                                const float sideWeight =
                                    (std::max)( 0.0f,
                                                  1 - float( gridSurfaceDistance( grid, x, y, z, surface ) ) /
                                                          range );
                                const float sideVisibility =
                                    float( gridShadowVisibility( grid.sideVisible[index][side], steps ) );
                                sideLevels_[index][side] =
                                    ambient + (intensity-ambient) *
                                                  std::pow( sideWeight, float( falloff ) ) * sideVisibility;
                                sideShadow_[index][side] = sideWeight > 0 && sideVisibility < 1;
                            }
                        }
                    }
                }
            }
            for ( int y = 0; y < height; ++y )
            {
                for ( int x = left; x < width; ++x )
                {
                    const size_t pixel = size_t( y ) * width + x;
                    int index;
                    auto surface = ReceiverSurface::Plane;
                    if ( owners )
                    {
                        const auto r = (*receivers)[pixel];
                        index = r.x < 0 || r.y < 0 || r.z < 0 ? -1 : grid.index( r.x, r.y, r.z );
                        surface = r.surface;
                    }
                    else
                    {
                        const float a = (x-light.x) / halfWidth;
                        const float b = (y-light.y) / halfHeight;
                        index =
                            grid.index( int( std::floor( grid.sourceX + (a+b) * 0.5f ) ),
                                        int( std::floor( grid.sourceY + (b-a) * 0.5f ) ), grid.sourceZ );
                    }
                    if ( index < 0 )
                    {
                        continue;
                    }
                    if ( surfaces && surface != ReceiverSurface::Plane )
                    {
                        const int side = int( surface ) - 1;
                        if ( sideShadow_[index][side] )
                        {
                            ++stats.blocked;
                        }
                        levels[pixel] = (std::max)( levels[pixel], sideLevels_[index][side] );
                        continue;
                    }
                    if ( cellShadow_[index] )
                    {
                        ++stats.blocked;
                    }
                    levels[pixel] = (std::max)( levels[pixel], cellLevels_[index] );
                }
            }
        }
    }

private:
    std::unordered_map<size_t, std::array<float, 4>> corners_;
    std::vector<std::array<float, 3>> merged_;
    std::vector<std::array<bool, 3>> blocked_;
    std::vector<uint8_t> ready_;
    std::vector<float> single_;
    std::vector<float> cellLevels_;
    std::vector<bool> cellShadow_;
    std::vector<std::array<float, 2>> sideLevels_;
    std::vector<std::array<bool, 2>> sideShadow_;
};

// Look up the ordered dithering threshold at this pixel.
inline int lightBayer( int x, int y, int size )
{
    int value = 0;
    for ( int bit = size / 2; bit; bit /= 2 )
    {
        const int a = (x & bit) != 0;
        const int b = (y & bit) != 0;
        value = value * 4 + ((a ^ b) * 2 + b);
    }
    return value;
}

// Map brightness to a palette shade using the pixel's dither threshold.
inline int lightShade( float level, int x, int y, int size )
{
    const float scaled = std::clamp( level, 0.0f, 1.0f ) * 32;
    int index = static_cast<int>( scaled );
    const float threshold = size ? (lightBayer( x, y, size ) + 0.5f) / (size*size) : 0.5f;
    return (std::min)( 32, index + ((scaled-index) > threshold) );
}

// Find the allowed palette entry closest to the requested RGB color.
inline int nearestLightColor( const Palette& palette, float r, float g, float b )
{
    int best = 0;
    float distance = 1e30f;
    for ( int i = 0; i < 256; ++i )
    {
        const auto c = palette[i];
        const float d = (c.r-r) * (c.r-r) + (c.g-g) * (c.g-g) + (c.b-b) * (c.b-b);
        if ( d < distance )
        {
            distance = d;
            best = i;
        }
    }
    return best;
}
}
