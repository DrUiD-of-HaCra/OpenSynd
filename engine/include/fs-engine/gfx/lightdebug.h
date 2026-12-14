#pragma once
#include "fs-engine/gfx/flatlight.h"
#include "fs-engine/gfx/emissive.h"
#include <string>

namespace fs_eng
{
// A single requested render sample. Installed only by an enabled inspector;
// it does not retain a frame, change lighting, or recompute cached visibility.
struct LightSourceDebug
{
    bool agent = false;
    bool shadowed = false;
    bool gouraud = false;
    int index = 0;
    GridPoint3 position{ };
    float radius = 0;
    float power = 0;
    float distance = 0;
    float rawVisibility = 1;
    float visibility = 1;
    float level = 0;
    std::array<float, 4> corners{ };
    std::string reason;
    struct Ray
    {
        GridPoint3 from;
        GridPoint3 to;
        bool clear;
        GridShadowHit hit;
    };
    std::vector<Ray> rays;
};
struct LightInspection
{
    inline static thread_local LightInspection* active = nullptr;
    int x = -1;
    int y = -1;
    bool valid = false;
    bool owner = false;
    bool ownerBuffer = false;
    bool gouraud = false;
    bool shadowed = false;
    FlatLightReceiver receiver;
    float ambient = 0;
    float intensity = 0;
    float agentLevel = 0;
    float localLevel = 0;
    float emission = 0;
    float finalLevel = 0;
    int shade = 0;
    uint32_t rgb = 0;
    std::array<float, 4> agentCorners{ };
    std::array<float, 4> localCorners{ };
    std::array<float, 4> corners{ };
    std::vector<LightSourceDebug> sources;
};
struct LightInspectionScope
{
    LightInspection* previous = LightInspection::active;

    // Set the active light inspection for this scope.
    explicit LightInspectionScope( LightInspection* probe )
    {
        LightInspection::active = probe;
    }

    // Restore the previous light inspection context.
    ~LightInspectionScope( )
    {
        LightInspection::active = previous;
    }
};

// Collect diagnostic values for one agent light.
inline LightSourceDebug inspectAgentLight( const FlatLight& light, int index, const FlatLightReceiver& r,
                                           int px, int py, float radius, float hw, float hh, float ambient,
                                           float intensity, int falloff, int steps, bool shadows,
                                           bool gouraud, bool owners, bool volumePath )
{
    LightSourceDebug s;
    s.agent = true;
    s.index = index;
    s.radius = light.radius > 0 ? light.radius : radius;
    s.power = intensity;
    s.shadowed = shadows;
    s.level = ambient;
    s.corners.fill( ambient );
    const auto& g = light.grid;
    s.position = { g.sourceX, g.sourceY, g.sourceFootZ };
    if ( !shadows || g.size <= 0 || g.visible.size( ) != g.opaque.size( ) )
    {
        const float a = (px-light.x) / hw;
        const float b = (py-light.y) / hh;
        s.distance = std::hypot( (a+b) * 0.5f, (b-a) * 0.5f );
        s.level = ambient + (intensity-ambient) *
                                std::pow( (std::max)( 0.0f, 1 - s.distance / s.radius ), float( falloff ) );
        s.corners.fill( s.level );
        s.shadowed = false;
        s.reason = "flat XY / no shadow";
        return s;
    }
    auto target = r;
    if ( !owners )
    {
        const float a = (px-light.x) / hw;
        const float b = (py-light.y) / hh;
        target.x = int16_t( std::floor( g.sourceX + (a+b) * 0.5f ) );
        target.y = int16_t( std::floor( g.sourceY + (b-a) * 0.5f ) );
        target.z = int16_t( g.sourceZ );
        target.surface = ReceiverSurface::Plane;
    }
    const int local = g.index( target.x, target.y, target.z );
    if ( local < 0 )
    {
        s.visibility = s.rawVisibility = 0;
        s.reason = "outside cached field / pending";
        return s;
    }
    const bool side = g.volume3D && target.surface != ReceiverSurface::Plane;
    if ( side && g.sideVisible.empty( ) )
    {
        s.visibility = s.rawVisibility = 0;
        s.reason = "missing side visibility";
        return s;
    }
    s.rawVisibility = side ? g.sideVisible[local][int( target.surface ) - 1] : g.visible[local];
    s.visibility = float( gridShadowVisibility( s.rawVisibility, steps ) );
    s.distance =
        g.volume3D ? float( gridSurfaceDistance( g, target.x, target.y, target.z, target.surface ) )
        : (target.x == int( std::floor( g.sourceX ) ) && target.y == int( std::floor( g.sourceY ) ))
            ? 0
            : std::hypot( float( target.x + 0.5 - g.sourceX ), float( target.y + 0.5 - g.sourceY ) );
    s.level = ambient + (intensity-ambient) *
                            std::pow( (std::max)( 0.0f, 1 - s.distance / s.radius ), float( falloff ) ) *
                            s.visibility;
    s.gouraud = gouraud && volumePath && r.smooth && !r.object;
    for ( int c = 0; c < 4; ++c )
    {
        const auto p = lightReceiverCorner( r, c );
        const float dx = float( p.x - g.sourceX );
        const float dy = float( p.y - g.sourceY );
        const float dz = float( p.z - g.sourceFootZ ) * 0.5f;
        const float distance = std::hypot( std::hypot( dx, dy ), dz );
        s.corners[c] = s.gouraud ? ambient + (intensity-ambient) *
                                                 std::pow( (std::max)( 0.0f, 1 - distance / s.radius ),
                                                           float( falloff ) ) *
                                                 s.visibility
                                 : s.level;
    }
    if ( s.gouraud )
    {
        s.level = gouraudLight( r, s.corners );
    }
    s.reason = s.distance >= s.radius ? "outside radius"
               : s.visibility <= 0    ? "occluded / unready / back face"
               : s.visibility < 1     ? "partial shadow"
                                      : "visible";
    // Reuse the exact nine FOV ray tests against the retained geometry. This
    // diagnoses the cached field, never current geometry or a different source.
    if ( g.volume3D && s.distance < g.radius && !(g.restrictedPlane >= 0 && r.z != g.restrictedPlane) &&
         !g.geometry.empty( ) && !(r.surface == ReceiverSurface::SideX && g.sourceX <= r.x + 1.001) &&
         !(r.surface == ReceiverSurface::SideY && g.sourceY <= r.y + 1.001) )
    {
        for ( double v : { 0.2, 0.5, 0.8 } )
        {
            for ( double u : { 0.2, 0.5, 0.8 } )
            {
                const auto p = gridSurfacePoint( g, r.x, r.y, r.z, r.surface, u, v );
                GridShadowHit hit;
                size_t voxels = 0;
                size_t blocks = 0;
                const bool clear = gridVolumeTrace( g, p, r.x, r.y, r.z, voxels, blocks, &hit );
                s.rays.push_back( { { g.sourceX, g.sourceY, g.sourceEyeZ }, p, clear, hit } );
            }
        }
        const auto clear = std::count_if( s.rays.begin( ), s.rays.end( ),
                                          []( const auto& ray )
                                          {
                                              return ray.clear;
                                          } );
        if ( std::abs( clear / 9.0f - s.rawVisibility ) > 1e-6f )
        {
            s.reason = "cache sample not ready (trace differs)";
        }
    }
    else if ( g.restrictedPlane >= 0 && r.z != g.restrictedPlane )
    {
        s.reason = "restricted receiver plane";
    }
    else if ( side && ((r.surface == ReceiverSurface::SideX && g.sourceX <= r.x + 1.001) ||
                        (r.surface == ReceiverSurface::SideY && g.sourceY <= r.y + 1.001)) )
    {
        s.reason = "back face";
    }
    return s;
}

// Report the individual light contributions at the inspected sample.
inline void inspectLightContributions( LightInspection& probe, const std::vector<FlatLight>& lights,
                                       const EmissionFrame* emission, float radius, float hw, float hh,
                                       int falloff, int steps, bool shadows, bool gouraud )
{
    probe.sources.clear( );
    probe.agentCorners.fill( probe.ambient );
    probe.localCorners.fill( probe.ambient );
    const bool owners = probe.ownerBuffer || probe.owner;
    const bool volume = owners && std::all_of( lights.begin( ), lights.end( ),
                                               []( const auto& l )
                                               {
                                                   return l.grid.size > 0 && l.grid.volume3D;
                                               } );
    for ( size_t i = 0; i < lights.size( ); ++i )
    {
        auto s = inspectAgentLight( lights[i], int( i ), probe.receiver, probe.x, probe.y, radius, hw, hh,
                                    probe.ambient, probe.intensity, falloff, steps, shadows, gouraud, owners,
                                    volume );
        for ( int c = 0; c < 4; ++c )
        {
            probe.agentCorners[c] = (std::max)( probe.agentCorners[c], s.corners[c] );
        }
        probe.sources.push_back( std::move( s ) );
    }
    if ( emission && emission->local && probe.owner )
    {
        // Each local source is evaluated by the same implementation as drawing.
        EmissionFrame single( 0, 0, 0, 0, false, true, false, false );
        for ( size_t i = 0; i < emission->sources.size( ); ++i )
        {
            const auto& l = emission->sources[i];
            single.sources = { l };
            LightSourceDebug s;
            s.index = int( i );
            s.position = { l.x, l.y, l.z };
            s.radius = l.radius;
            s.power = l.power;
            s.gouraud = gouraud && probe.receiver.smooth && !probe.receiver.object;
            for ( int c = 0; c < 4; ++c )
            {
                s.corners[c] = s.gouraud ? single.lightAtPoint( probe.receiver, probe.ambient,
                                                                lightReceiverCorner( probe.receiver, c ) )
                                         : single.lightAt( probe.receiver, probe.ambient );
                probe.localCorners[c] = (std::max)( probe.localCorners[c], s.corners[c] );
            }
            s.level = s.gouraud ? gouraudLight( probe.receiver, s.corners ) : s.corners[0];
            const float dx = probe.receiver.x + 0.5f - l.x;
            const float dy = probe.receiver.y + 0.5f - l.y;
            const float dz = (probe.receiver.z-l.z) * 0.5f;
            s.distance = std::sqrt( dx * dx + dy * dy + dz * dz );
            s.reason = l.coneCos >= 0 ? "headlight cone / no shadow"
                       : l.fixture    ? "fixture + floor pool / no shadow"
                                      : "emission / no shadow";
            probe.sources.push_back( std::move( s ) );
        }
    }
    for ( int c = 0; c < 4; ++c )
    {
        probe.corners[c] = (std::max)( probe.agentCorners[c], probe.localCorners[c] );
    }
    probe.gouraud = gouraud && probe.owner && probe.receiver.smooth && !probe.receiver.object &&
                    ((shadows && volume && !lights.empty( )) ||
                      (emission && emission->local && !emission->sources.empty( )));
}
}
