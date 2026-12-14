#pragma once
#include "fs-engine/gfx/lightviewport.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>
#include "fs-engine/gfx/tileshadows.h"

namespace fs_eng
{
enum class ReceiverSurface : uint8_t
{
    Plane,
    SideX,
    SideY
};

// Return the diagnostic name of the receiver surface.
inline const char* receiverSurfaceName( ReceiverSurface surface )
{
    return surface == ReceiverSurface::SideX   ? "side +X"
           : surface == ReceiverSurface::SideY ? "side +Y"
                                               : "plane";
}
struct FlatLightReceiver
{
    int16_t x = -1;
    int16_t y = -1;
    int16_t z = -1;
    ReceiverSurface surface = ReceiverSurface::Plane;
    bool object = false;
    uint8_t localX = 0;
    uint8_t localY = 0;
    bool smooth = false;
    bool projectile = false; // Only the glow halo of bullet/laser pixels follows the day/night light fade.
};

// Active only while an object is drawn. Texture copies stamp their opaque
// pixels so the object receives its own light, rather than the tile behind it.
struct FlatObjectReceiverScope
{
    inline static thread_local FlatObjectReceiverScope* active = nullptr;
    std::vector<FlatLightReceiver>* pixels;
    int width;
    int height;
    FlatLightReceiver receiver;
    LightViewport sampling;
    FlatObjectReceiverScope* previous;

    // Tag subsequently drawn object pixels with this light receiver.
    FlatObjectReceiverScope( std::vector<FlatLightReceiver>* p, int w, int h, FlatLightReceiver r,
                             LightViewport sample = { } )
        : pixels( p ), width( w ), height( h ), receiver( r ), sampling( sample ), previous( active )
    {
        active = p ? this : nullptr;
    }

    // Restore the previous flat object receiver context.
    ~FlatObjectReceiverScope( )
    {
        active = previous;
    }

    // Keep ownership of this scope with its original instance.
    FlatObjectReceiverScope( const FlatObjectReceiverScope& ) = delete;

    // Keep ownership of this scope with its original instance.
    FlatObjectReceiverScope& operator=( const FlatObjectReceiverScope& ) = delete;
};

// Coarse box surface ownership: the upper diamond receives at Z+1,
// side faces at Z. This also keeps the supporting floor below the agent
// out of the obstacle slice through the agent's body.
inline int tileReceiverPlane( int x, int y, int z, TileShadowKind kind = TileShadowKind::Box )
{
    if ( shadowStair( kind ) )
    {
        return z;
    }
    // HBLK raster rows: the widest row is Y=16, with two edge pixels
    // removed per side on each adjacent row. Testing Y+0.5 mislabels the
    // lower diamond outline as a side face and produces dark seams.
    return z + (std::abs( 2 * x + 1 - 64 ) + 4 * std::abs( y - 16 ) <= 64 ? 1 : 0);
}

// Identify the top or side represented by this tile texel.
inline ReceiverSurface tileReceiverSurface( int x, int y, TileShadowKind kind )
{
    if ( shadowStair( kind ) || kind == TileShadowKind::None || tileReceiverPlane( x, y, 0, kind ) == 1 )
    {
        return ReceiverSurface::Plane;
    }
    // Isometric projection: the screen-left face is world +Y, right is +X.
    return x < 32 ? ReceiverSurface::SideY : ReceiverSurface::SideX;
}

// Tile-local coordinates travel with ownership, including reduced zoom samples.
// Sprites and ramps retain their existing, single receiver value.
inline FlatLightReceiver tileLightReceiver( int x, int y, int z, int lx, int ly, TileShadowKind kind )
{
    return { int16_t( x ),
             int16_t( y ),
             int16_t( tileReceiverPlane( lx, ly, z, kind ) ),
             tileReceiverSurface( lx, ly, kind ),
             false,
             uint8_t( lx ),
             uint8_t( ly ),
             !shadowStair( kind ) };
}

// Reuse the tile's receiver geometry when sampling this texel.
inline FlatLightReceiver cachedTileLightReceiver( int x, int y, int z, int lx, int ly, TileShadowKind kind )
{
    static const auto table = []
    {
        std::array<FlatLightReceiver, 10 * 64 * 48> data{ };
        for ( int k = 0; k < 10; ++k )
        {
            for ( int py = 0; py < 48; ++py )
            {
                for ( int px = 0; px < 64; ++px )
                {
                    data[(k * 48 + py) * 64 + px] =
                        tileLightReceiver( 0, 0, 0, px, py, TileShadowKind( k ) );
                }
            }
        }
        return data;
    }( );
    if ( lx < 0 || lx >= 64 || ly < 0 || ly >= 48 || int( kind ) >= 10 )
    {
        return tileLightReceiver( x, y, z, lx, ly, kind );
    }
    auto r = table[(int( kind ) * 48 + ly) * 64 + lx];
    r.x = int16_t( x );
    r.y = int16_t( y );
    r.z = int16_t( r.z + z );
    return r;
}

// The original tile owns receivers; a baked display replacement may have a
// different opaque shape. Keep both masks in the same traversal, independently.
struct FlatTileReceiverScope
{
    inline static thread_local FlatTileReceiverScope* active = nullptr;
    FlatTileReceiverScope* previous;
    const Tile* tile;
    std::vector<FlatLightReceiver>* pixels;
    int width;
    int height;
    int x;
    int y;
    int z;
    TileShadowKind kind;
    LightViewport sampling;

    // Tag subsequently drawn tile pixels with their receiver geometry.
    FlatTileReceiverScope( const Tile* t, std::vector<FlatLightReceiver>* p, int w, int h, int tx, int ty,
                           int tz, TileShadowKind k, LightViewport sample )
        : previous( active ), tile( t ), pixels( p ), width( w ), height( h ), x( tx ), y( ty ), z( tz ),
          kind( k ), sampling( sample )
    {
        active = this;
    }

    // Restore the previous flat tile receiver context.
    ~FlatTileReceiverScope( )
    {
        active = previous;
    }
};

// Interpolate corner brightness using the reference calculation.
inline float gouraudLightReference( const FlatLightReceiver& r, const std::array<float, 4>& corners )
{
    float u;
    float v;
    const float x = r.localX + 0.5f;
    const float y = r.localY;
    if ( r.surface == ReceiverSurface::SideX )
    {
        u = (64-x) / 32;
        v = (32 + 16 * u - y) / 16;
    }
    else if ( r.surface == ReceiverSurface::SideY )
    {
        u = x / 32;
        v = (32 + 16 * u - y) / 16;
    }
    else
    {
        u = (x-32) / 64 + y / 32;
        v = -(x-32) / 64 + y / 32;
    }
    u = std::clamp( u, 0.0f, 1.0f );
    v = std::clamp( v, 0.0f, 1.0f );
    // Two triangles along 00--11; affine (Gouraud) interpolation, not a blur.
    return v <= u ? corners[0] * (1-u) + corners[1] * (u-v) + corners[3] * v
                  : corners[0] * (1-v) + corners[2] * (v-u) + corners[3] * u;
}

// Tile projection is fixed: reuse its triangle weights in both light passes.
// Keep the scalar reference for unusual callers and exhaustive regression.
inline float gouraudLight( const FlatLightReceiver& r, const std::array<float, 4>& corners )
{
    if ( r.localX >= 64 || r.localY >= 48 )
    {
        return gouraudLightReference( r, corners );
    }
    struct Weights
    {
        float a;
        float b;
        float c;
        uint8_t middle;
    };
    static const auto weights = []
    {
        std::array<Weights, 3 * 64 * 48> table{ };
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
                    const bool first = gouraudLightReference( sample, { 0, 1, 0, 0 } ) != 0;
                    table[(side * 48 + y) * 64 + x] = { gouraudLightReference( sample, { 1, 0, 0, 0 } ),
                                                          gouraudLightReference( sample, { 0, 1, 1, 0 } ),
                                                          gouraudLightReference( sample, { 0, 0, 0, 1 } ),
                                                          uint8_t( first ? 1 : 2 ) };
                }
            }
        }
        return table;
    }( );
    const auto& w = weights[(int( r.surface ) * 48 + r.localY) * 64 + r.localX];
    return corners[0] * w.a + corners[w.middle] * w.b + corners[3] * w.c;
}

struct GridShadowVolume
{
    int x0 = 0;
    int y0 = 0;
    int z0 = 0;
    int size = 0;
    int layers = 0;
    int sourceZ = 0;
    int radius = 0;
    double sourceX = 0.5;
    double sourceY = 0.5;
    bool indoor = false;
    bool volume3D = false;
    int restrictedPlane = -1;
    double sourceFootZ = 0;
    double sourceEyeZ = 0;
    size_t tests = 0;
    size_t voxelSteps = 0;
    size_t verticalBlocks = 0;
    size_t cells = 0;
    size_t spans = 0;
    size_t blockers = 0;
    std::vector<uint8_t> opaque;
    std::vector<TileShadowKind> geometry;
    std::vector<float> visible;
    std::vector<std::array<float, 2>> sideVisible;

    // Flatten the grid coordinates to a visibility buffer index.
    int index( int x, int y, int z ) const
    {
        x -= x0;
        y -= y0;
        z -= z0;
        return x >= 0 && y >= 0 && z >= 0 && x < size && y < size && z < layers ? (z * size + y) * size + x
                                                                                : -1;
    }

    // Count the height layers included in this shadow volume.
    int receivingPlanes( ) const
    {
        return restrictedPlane >= 0 ? 1 : layers;
    }
};

// Eight-octant interval shadowcasting. A tile's visibility is the fraction
// of its angular interval not covered by nearer opaque cells. No ray count
// or per-pixel line tests. Cells in the same depth row are evaluated together.
inline void castGridShadows( GridShadowVolume& grid )
{
    grid.visible.assign( grid.opaque.size( ), 0 );
    grid.cells = grid.spans = 0;
    grid.blockers = std::count( grid.opaque.begin( ), grid.opaque.end( ), uint8_t( 1 ) );
    const int sx = int( std::floor( grid.sourceX ) );
    const int sy = int( std::floor( grid.sourceY ) );
    constexpr int transform[8][4] = { { 1, 0, 0, 1 },   { 0, 1, 1, 0 },   { 0, -1, 1, 0 }, { -1, 0, 0, 1 },
                                      { -1, 0, 0, -1 }, { 0, -1, -1, 0 }, { 0, 1, -1, 0 }, { 1, 0, 0, -1 } };
    for ( int z = grid.z0; z < grid.z0 + grid.layers; ++z )
    {
        const int origin = grid.index( sx, sy, z );
        if ( origin >= 0 )
        {
            grid.visible[origin] = 1;
        }
        for ( const auto& octant : transform )
        {
            std::vector<std::pair<double, double>> covered;
            for ( int depth = 1; depth <= grid.radius; ++depth )
            {
                if ( covered.size( ) == 1 && covered[0].first == 0 && covered[0].second == 1 )
                {
                    break;
                }
                std::vector<std::pair<double, double>> pending;
                for ( int column = 0; column <= depth; ++column )
                {
                    if ( depth * depth + column * column > grid.radius * grid.radius )
                    {
                        continue;
                    }
                    const int x = sx + octant[0] * depth + octant[1] * column;
                    const int y = sy + octant[2] * depth + octant[3] * column;
                    const int index = grid.index( x, y, z );
                    if ( index < 0 )
                    {
                        continue;
                    }
                    ++grid.cells;
                    const double lo = (std::max)( 0.0, (column-0.5) / (depth+0.5) );
                    const double hi = (std::min)( 1.0, (column+0.5) / (depth-0.5) );
                    double occluded = 0;
                    for ( const auto& span : covered )
                    {
                        if ( span.first >= hi )
                        {
                            break;
                        }
                        occluded += (std::max)( 0.0, (std::min)( hi, span.second ) -
                                                           (std::max)( lo, span.first ) );
                    }
                    const float visible = float( std::clamp( 1 - occluded / (hi-lo), 0.0, 1.0 ) );
                    grid.visible[index] = (std::max)( grid.visible[index], visible );
                    if ( grid.opaque[index] )
                    {
                        pending.push_back( { lo, hi } );
                    }
                }
                covered.insert( covered.end( ), pending.begin( ), pending.end( ) );
                grid.spans += pending.size( );
                std::sort( covered.begin( ), covered.end( ) );
                size_t used = 0;
                for ( const auto span : covered )
                {
                    if ( used && span.first <= covered[used - 1].second )
                    {
                        covered[used - 1].second = (std::max)( covered[used - 1].second, span.second );
                    }
                    else
                    {
                        covered[used++] = span;
                    }
                }
                covered.resize( used );
            }
        }
    }
}

// Space mode: 0 = overhead-cover heuristic, 1 = force outdoors, 2 = indoors.
// maxZ is the map layer count. Include its upper surface as receiver plane.
template <class Blocked, class Covered>
GridShadowVolume makeGridShadows( double sourceX, double sourceY, int sourceZ, int radius, int maxZ, int mode,
                                  Blocked blocked, Covered covered )
{
    GridShadowVolume grid;
    grid.sourceX = sourceX;
    grid.sourceY = sourceY;
    grid.sourceZ = sourceZ;
    grid.radius = radius;
    grid.sourceFootZ = sourceZ;
    grid.sourceEyeZ = sourceZ + 0.5;
    const int sx = int( std::floor( sourceX ) );
    const int sy = int( std::floor( sourceY ) );
    bool overhead = false;
    for ( int z = sourceZ + 1; z < maxZ && !overhead; ++z )
    {
        overhead = covered( sx, sy, z );
    }
    grid.indoor = mode == 2 || (mode == 0 && overhead);
    grid.x0 = sx - radius;
    grid.y0 = sy - radius;
    grid.size = 2 * radius + 1;
    grid.z0 = grid.indoor ? sourceZ : 0;
    grid.layers = grid.indoor ? 1 : maxZ + 1;
    grid.opaque.resize( size_t( grid.size ) * grid.size * grid.layers );
    for ( int z = grid.z0; z < grid.z0 + grid.layers; ++z )
    {
        for ( int y = grid.y0; y < grid.y0 + grid.size; ++y )
        {
            for ( int x = grid.x0; x < grid.x0 + grid.size; ++x )
            {
                grid.opaque[grid.index( x, y, z )] = z < maxZ && blocked( x, y, z );
            }
        }
    }
    castGridShadows( grid );
    return grid;
}

// Sample the receiver height, including stair slope.
inline double gridReceiverHeight( const GridShadowVolume& grid, int x, int y, int z, double u = 0.5,
                                  double v = 0.5 )
{
    const int index = grid.index( x, y, z );
    if ( index >= 0 && !grid.geometry.empty( ) && shadowStair( grid.geometry[index] ) )
    {
        return z + shadowStairHeight( grid.geometry[index], u, v );
    }
    return z;
}

struct GridPoint3
{
    double x;
    double y;
    double z;
};

// Locate one corner of the receiver in world space.
inline GridPoint3 lightReceiverCorner( const FlatLightReceiver& r, int corner )
{
    const double u = corner & 1;
    const double v = (corner >> 1) & 1;
    if ( r.surface == ReceiverSurface::SideX )
    {
        return { r.x + 1.001, r.y + u, r.z + v };
    }
    if ( r.surface == ReceiverSurface::SideY )
    {
        return { r.x + u, r.y + 1.001, r.z + v };
    }
    return { r.x + u, r.y + v, double( r.z ) };
}

// Locate a sample on the requested tile surface.
inline GridPoint3 gridSurfacePoint( const GridShadowVolume& grid, int x, int y, int z,
                                    ReceiverSurface surface, double u = 0.5, double v = 0.5 )
{
    if ( surface == ReceiverSurface::SideX )
    {
        return { x + 1.001, y + u, z + v };
    }
    if ( surface == ReceiverSurface::SideY )
    {
        return { x + u, y + 1.001, z + v };
    }
    return { x + u, y + v, gridReceiverHeight( grid, x, y, z, u, v ) + 0.015 };
}

// Measure the distance from the source to the receiving surface.
inline double gridSurfaceDistance( const GridShadowVolume& grid, int x, int y, int z,
                                   ReceiverSurface surface )
{
    if ( surface == ReceiverSurface::Plane )
    {
        const bool origin = x == int( std::floor( grid.sourceX ) ) && y == int( std::floor( grid.sourceY ) );
        const double xy = origin ? 0 : std::hypot( x + 0.5 - grid.sourceX, y + 0.5 - grid.sourceY );
        return std::hypot( xy, (gridReceiverHeight( grid, x, y, z ) - grid.sourceFootZ) * 0.5 );
    }
    const auto p = gridSurfacePoint( grid, x, y, z, surface );
    return std::hypot( std::hypot( p.x - grid.sourceX, p.y - grid.sourceY ),
                       (p.z-grid.sourceFootZ) * 0.5 );
}

// Test whether a shadow ray segment intersects the given box.
inline bool gridSegmentBox( GridPoint3 a, GridPoint3 b, GridPoint3 lo, GridPoint3 hi )
{
    double first = 0;
    double last = 1;
    auto clip = [&]( double p, double q, double lower, double upper )
    {
        const double delta = q - p;
        if ( std::abs( delta ) < 1e-12 )
        {
            return p >= lower && p <= upper;
        }
        double t0 = (lower-p) / delta;
        double t1 = (upper-p) / delta;
        if ( t0 > t1 )
        {
            std::swap( t0, t1 );
        }
        first = (std::max)( first, t0 );
        last = (std::min)( last, t1 );
        return first <= last;
    };
    return clip( a.x, b.x, lo.x, hi.x ) && clip( a.y, b.y, lo.y, hi.y ) && clip( a.z, b.z, lo.z, hi.z );
}

// Test a ray segment against the tile's shadow geometry.
inline bool gridSegmentShape( TileShadowKind kind, GridPoint3 a, GridPoint3 b )
{
    // Test geometry only inside the visited voxel. Constants are local
    // presentation approximations, not measured Syndicate geometry.
    if ( kind == TileShadowKind::Box )
    {
        return true;
    }
    if ( kind == TileShadowKind::None )
    {
        return false;
    }
    if ( shadowStair( kind ) )
    {
        return (std::min)( a.z - shadowStairHeight( kind, a.x, a.y ),
                             b.z - shadowStairHeight( kind, b.x, b.y ) ) < -1e-7;
    }
    if ( gridSegmentBox( a, b, { 0, 0, 0.94 }, { 1, 1, 1 } ) )
    {
        return true;
    } // floor/roof/support plate
    if ( kind != TileShadowKind::Rail )
    {
        return false;
    }
    // Low coarse rim on four sides, with an opaque supporting plate.
    return gridSegmentBox( a, b, { 0, 0, 0.55 }, { 0.12, 1, 1 } ) ||
           gridSegmentBox( a, b, { 0.88, 0, 0.55 }, { 1, 1, 1 } ) ||
           gridSegmentBox( a, b, { 0, 0, 0.55 }, { 1, 0.12, 1 } ) ||
           gridSegmentBox( a, b, { 0, 0.88, 0.55 }, { 1, 1, 1 } );
}

// One coarse sample per target subcell, traversing 3D voxel boundaries.
// No render-pixel rays, meshes or triangle intersections. Slabs are tested
// analytically so a thin floor cannot be skipped by a large fixed step.
struct GridShadowHit
{
    int x = -1;
    int y = -1;
    int z = -1;
    TileShadowKind kind = TileShadowKind::None;
    bool outside = false;
};

// Trace visibility from the light source to a receiver sample.
inline bool gridVolumeTrace( const GridShadowVolume& grid, GridPoint3 target, int targetX, int targetY,
                             int targetPlane, size_t& voxelSteps, size_t& verticalBlocks,
                             GridShadowHit* hit = nullptr )
{
    const GridPoint3 source{ grid.sourceX, grid.sourceY, grid.sourceEyeZ };
    const GridPoint3 direction{ target.x - source.x, target.y - source.y, target.z - source.z };
    int x = int( std::floor( source.x ) );
    int y = int( std::floor( source.y ) );
    int z = int( std::floor( source.z ) );
    const int sourceX = x;
    const int sourceY = y;
    const int sourceZ = z;
    constexpr double inf = 1e30;
    auto delta = [&]( double d )
    {
        return d == 0 ? inf : std::abs( 1 / d );
    };
    const double dx = delta( direction.x );
    const double dy = delta( direction.y );
    const double dz = delta( direction.z );
    const int sx = direction.x >= 0 ? 1 : -1;
    const int sy = direction.y >= 0 ? 1 : -1;
    const int sz = direction.z >= 0 ? 1 : -1;
    double tx = direction.x == 0 ? inf : (sx > 0 ? x + 1 - source.x : source.x - x) * dx;
    double ty = direction.y == 0 ? inf : (sy > 0 ? y + 1 - source.y : source.y - y) * dy;
    double tz = direction.z == 0 ? inf : (sz > 0 ? z + 1 - source.z : source.z - z) * dz;
    double enter = 0;
    for ( int step = 0; step < 2 * (grid.size * 2 + grid.layers + 8); ++step )
    {
        const int index = grid.index( x, y, z );
        if ( index < 0 )
        {
            if ( hit )
            {
                *hit = { x, y, z, TileShadowKind::None, true };
            }
            return false;
        }
        ++voxelSteps;
        const double exit = (std::min)( { tx, ty, tz, 1.0 } );
        const auto kind = grid.geometry[index];
        const bool ownSource = x == sourceX && y == sourceY && z == sourceZ && kind == TileShadowKind::Box;
        if ( !ownSource && exit - enter > 1e-9 )
        {
            auto at = [&]( double t )
            {
                return GridPoint3{ source.x + t * direction.x - x, source.y + t * direction.y - y,
                                   source.z + t * direction.z - z };
            };
            if ( gridSegmentShape( kind, at( enter ), at( exit ) ) )
            {
                // The first visible face of the target solid cell receives
                // light. Never skip a support slab below its top surface.
                if ( kind == TileShadowKind::Box && x == targetX && y == targetY && z == targetPlane )
                {
                    return true;
                }
                if ( kind != TileShadowKind::Box )
                {
                    ++verticalBlocks;
                }
                if ( hit )
                {
                    *hit = { x, y, z, kind, false };
                }
                return false;
            }
        }
        if ( exit >= 1 - 1e-9 )
        {
            return true;
        }
        if ( tx <= exit + 1e-10 )
        {
            x += sx;
            tx += dx;
        }
        if ( ty <= exit + 1e-10 )
        {
            y += sy;
            ty += dy;
        }
        if ( tz <= exit + 1e-10 )
        {
            z += sz;
            tz += dz;
        }
        enter = exit;
    }
    return false;
}

// Sample visibility in the volume at the target.
inline bool gridVolumeSample( GridShadowVolume& grid, GridPoint3 target, int targetX, int targetY,
                              int targetPlane )
{
    return gridVolumeTrace( grid, target, targetX, targetY, targetPlane, grid.voxelSteps,
                            grid.verticalBlocks );
}

// Evaluate shadow visibility for one receiver cell.
inline void castGridVolumeCell( GridShadowVolume& grid, int x, int y, int z )
{
    if ( grid.restrictedPlane >= 0 && z != grid.restrictedPlane )
    {
        return;
    }
    constexpr double samples[] = { 0.2, 0.5, 0.8 };
    const int index = grid.index( x, y, z );
    bool visited = false;
    for ( auto surface : { ReceiverSurface::Plane, ReceiverSurface::SideX, ReceiverSurface::SideY } )
    {
        if ( surface != ReceiverSurface::Plane )
        {
            if ( grid.geometry[index] == TileShadowKind::None || shadowStair( grid.geometry[index] ) )
            {
                continue;
            }
            // Direct light reaches only the outside of the facing side.
            if ( surface == ReceiverSurface::SideX && grid.sourceX <= x + 1.001 )
            {
                continue;
            }
            if ( surface == ReceiverSurface::SideY && grid.sourceY <= y + 1.001 )
            {
                continue;
            }
        }
        if ( gridSurfaceDistance( grid, x, y, z, surface ) >= grid.radius )
        {
            continue;
        }
        visited = true;
        int clear = 0;
        for ( double v : samples )
        {
            for ( double u : samples )
            {
                const auto target = gridSurfacePoint( grid, x, y, z, surface, u, v );
                ++grid.tests;
                clear += gridVolumeSample( grid, target, x, y, z );
            }
        }
        if ( surface == ReceiverSurface::Plane )
        {
            grid.visible[index] = clear / 9.0f;
        }
        else
        {
            grid.sideVisible[index][int( surface ) - 1] = clear / 9.0f;
        }
    }
    grid.cells += visited;
}

// Evaluate shadow visibility across the receiver cells.
inline void castGridVolume( GridShadowVolume& grid )
{
    grid.visible.assign( grid.geometry.size( ), 0 );
    grid.sideVisible.assign( grid.geometry.size( ), { 0, 0 } );
    grid.cells = grid.tests = grid.voxelSteps = grid.verticalBlocks = 0;
    grid.blockers = std::count_if( grid.geometry.begin( ), grid.geometry.end( ),
                                   []( auto kind )
                                   {
                                       return kind != TileShadowKind::None;
                                   } );
    for ( int z = grid.z0; z < grid.z0 + grid.layers; ++z )
    {
        for ( int y = grid.y0; y < grid.y0 + grid.size; ++y )
        {
            for ( int x = grid.x0; x < grid.x0 + grid.size; ++x )
            {
                castGridVolumeCell( grid, x, y, z );
            }
        }
    }
}

// Construct a shadow volume for the requested height layers.
template <class Shape>
GridShadowVolume makeLayeredGridShadows( double sourceX, double sourceY, double sourceFootZ, int radius,
                                         int maxZ, int mode, Shape shape, bool cast = true )
{
    GridShadowVolume grid;
    grid.sourceX = sourceX;
    grid.sourceY = sourceY;
    grid.sourceFootZ = sourceFootZ;
    grid.sourceZ = int( std::floor( sourceFootZ ) );
    grid.sourceEyeZ = sourceFootZ + 0.5;
    grid.radius = radius;
    grid.volume3D = true;
    const int sx = int( std::floor( sourceX ) );
    const int sy = int( std::floor( sourceY ) );
    grid.x0 = sx - radius;
    grid.y0 = sy - radius;
    grid.size = 2 * radius + 1;
    grid.z0 = 0;
    grid.layers = maxZ + 1;
    grid.restrictedPlane = mode == 2 ? grid.sourceZ : -1;
    grid.geometry.resize( size_t( grid.size ) * grid.size * grid.layers, TileShadowKind::None );
    grid.opaque.resize( grid.geometry.size( ) );
    for ( int z = 0; z < grid.layers; ++z )
    {
        for ( int y = grid.y0; y < grid.y0 + grid.size; ++y )
        {
            for ( int x = grid.x0; x < grid.x0 + grid.size; ++x )
            {
                const int index = grid.index( x, y, z );
                grid.geometry[index] = z < maxZ ? shape( x, y, z ) : TileShadowKind::None;
                grid.opaque[index] = grid.geometry[index] != TileShadowKind::None;
            }
        }
    }
    bool overhead = false;
    const int eyeCell = int( std::floor( grid.sourceEyeZ ) );
    for ( int z = eyeCell; z < maxZ && !overhead; ++z )
    {
        const auto kind = grid.geometry[grid.index( sx, sy, z )];
        if ( z == eyeCell && kind == TileShadowKind::Box )
        {
            continue;
        } // source escape
        const double u = sourceX - sx;
        const double v = sourceY - sy;
        overhead = gridSegmentShape( kind, { u, v, (std::max)( 0.0, grid.sourceEyeZ - z ) }, { u, v, 1 } );
    }
    grid.indoor = overhead; // diagnostic cover, not an automatic floor cutoff
    if ( cast )
    {
        castGridVolume( grid );
    }
    else
    {
        grid.visible.assign( grid.geometry.size( ), 0 );
        grid.sideVisible.assign( grid.geometry.size( ), { 0, 0 } );
        grid.blockers = std::count( grid.opaque.begin( ), grid.opaque.end( ), uint8_t( 1 ) );
    }
    return grid;
}

// Quantize the visible fraction to the requested number of shadow steps.
inline double gridShadowVisibility( double visible, int steps )
{
    return std::round( std::clamp( visible, 0.0, 1.0 ) * (steps-1) ) / (steps-1);
}
}
