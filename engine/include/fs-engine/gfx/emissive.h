#pragma once
#include "fs-engine/gfx/gridshadow.h"
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>

namespace fs_eng
{
struct EmissionRule
{
    uint16_t palette = 0;
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    float radius = 0;
    float hz = 0;
    int replacement = -1;

    // Match the palette bit and rectangle for this texel.
    bool contains( int px, int py, int color ) const
    {
        return color >= 0 && color < 16 && (palette & (1u << color)) && px >= x && py >= y &&
               px < x + width && py < y + height;
    }
};
class EmissionRules
{
public:

    // Return the shared emission rules used during rendering.
    static EmissionRules& global( )
    {
        static EmissionRules rules;
        return rules;
    }

    // Look up an emission rule by asset type and ID.
    const EmissionRule* find( const std::string& type, int id ) const
    {
        const auto it = rules_.find( { type, id } );
        return it == rules_.end( ) ? nullptr : &it->second;
    }

    // Return the number of registered emission rules.
    size_t size( ) const
    {
        return rules_.size( );
    }

    // Validate the input rules before replacing the active table.
    void read( std::istream& input )
    {
        auto next = rules_;
        std::map<std::pair<std::string, int>, bool> seen;
        std::string line;
        int lineNumber = 0;
        while ( std::getline( input, line ) )
        {
            ++lineNumber;
            line = line.substr( 0, line.find( '#' ) );
            std::istringstream row( line );
            std::string type;
            std::string mask;
            std::string extra;
            int id;
            EmissionRule rule;
            if ( !(row >> type) )
            {
                continue;
            }
            if ( !(row >> id >> mask >> rule.x >> rule.y >> rule.width >> rule.height >> rule.radius >>
                    rule.hz >> rule.replacement) ||
                 (row >> extra) )
            {
                throw std::invalid_argument( "emissive rule fields at line " + std::to_string( lineNumber ) );
            }
            size_t consumed = 0;
            const auto bits = std::stoul( mask, &consumed, 0 );
            if ( (type != "tile" && type != "sprite" && type != "anim") || id < 0 || id > 65535 ||
                 (type == "tile" && id > 255) || consumed != mask.size( ) || bits > 65535 ||
                 rule.width < 0 || rule.height < 0 || rule.width > 4096 || rule.height > 4096 ||
                 rule.x < -4096 || rule.x > 4096 || rule.y < -4096 || rule.y > 4096 ||
                 !std::isfinite( rule.radius ) || rule.radius < 0 || rule.radius > 8 ||
                 (rule.hz != 0 && rule.hz != 50 && rule.hz != 60) || rule.replacement < -1 ||
                 rule.replacement > 255 || (rule.replacement >= 0 && type != "tile") ||
                 !seen.emplace( std::make_pair( type, id ), true ).second )
            {
                throw std::invalid_argument( "invalid emissive rule at line " +
                                             std::to_string( lineNumber ) );
            }
            rule.palette = uint16_t( bits );
            next[{ type, id }] = rule;
        }
        if ( input.bad( ) )
        {
            throw std::runtime_error( "emissive rules read failed" );
        }
        rules_ = std::move( next );
    }

    // Load the default rules followed by the local overrides.
    void reload( const std::filesystem::path& directory )
    {
        EmissionRules next;
        for ( auto name : { "emissive-lights.defaults.conf", "emissive-lights.conf" } )
        {
            const auto path = directory / name;
            if ( !std::filesystem::exists( path ) )
            {
                continue;
            }
            std::ifstream input( path );
            if ( !input )
            {
                throw std::runtime_error( "Cannot read " + path.string( ) );
            }
            next.read( input );
        }
        rules_ = std::move( next.rules_ );
    }

private:
    std::map<std::pair<std::string, int>, EmissionRule> rules_;
};

// Mix the seed into a repeatable phase for a light source.
inline uint32_t emissionHash( uint32_t value )
{
    value ^= value >> 16;
    value *= 0x7feb352du;
    value ^= value >> 15;
    value *= 0x846ca68bu;
    return value ^ (value >> 16);
}

// Exposure-integrated ripple: 60 Hz at exactly 30 FPS stays steady rather than
// aliasing into a large artificial flash. Source phases do not depend on camera.
inline double emissionFlicker( double time, double exposure, double hz, uint32_t seed )
{
    if ( hz == 0 )
    {
        return 1;
    }
    constexpr double pi = 3.14159265358979323846;
    const double a = pi * hz * exposure;
    const double integrated = std::abs( a ) < 1e-9 ? 1 : std::sin( a ) / a;
    const double phase = (emissionHash( seed ) / 4294967296.0) * 2 * pi;
    return 0.96 + 0.04 * integrated * std::sin( 2 * pi * hz * (time - exposure * 0.5) + phase );
}
struct LocalLight
{
    float x = 0;
    float y = 0;
    float z = 0;
    float radius = 1;
    float power = 1;
    float directionX = 0;
    float directionY = 0;
    float coneCos = -1;
    bool fixture = false;
};
struct EmissionAnchor
{
    float x = 0;
    float y = 0;
    float z = 0;
    int screenFootY = 0;
    uint32_t seed = 0;
    bool tile = false;
    bool scenery = false;
};
struct EmissionFrame
{
    inline static thread_local EmissionFrame* active = nullptr;
    EmissionFrame* previous;
    int width;
    int height;
    LightViewport sampling;
    // Accumulated simulation time needs precision over long sessions.
    double time;
    double exposure;
    bool flicker;
    bool local;
    bool glow;
    bool baked;
    bool sceneryLights = true;
    bool spriteLights = true;
    float sceneryStrength = 1;
    EmissionAnchor anchor;
    std::vector<uint8_t> mask;
    std::vector<LocalLight> sources;

    // Place the headlight beam and its brighter core ahead of the vehicle.
    void addVehicleHeadlight( float x, float y, float z, float dx, float dy )
    {
        if ( !local || !sceneryLights )
        {
            return;
        }
        sources.push_back( { x + dx * 0.6f, y + dy * 0.6f, z + 0.25f, 2, sceneryStrength, dx, dy, 0.8f } );
        sources.push_back( { x + dx * 1.0f, y + dy * 1.0f, z + 0.1f, 0.9f, sceneryStrength, dx, dy, 0.3f } );
    }
    size_t emissivePixels = 0;

    // Make this frame the active destination for emission samples.
    EmissionFrame( int w, int h, double t, double dt, bool flickerOn, bool localOn, bool glowOn, bool bakedOn,
                   LightViewport sample = { } )
        : previous( active ), width( w ), height( h ), sampling( sample ), time( t ), exposure( dt ),
          flicker( flickerOn ), local( localOn ), glow( glowOn ), baked( bakedOn ), mask( size_t( w ) * h )
    {
        active = this;
    }

    // Restore the previous emission frame context.
    ~EmissionFrame( )
    {
        active = previous;
    }

    // Keep ownership of this scope with its original instance.
    EmissionFrame( const EmissionFrame& ) = delete;

    // Keep ownership of this scope with its original instance.
    EmissionFrame& operator=( const EmissionFrame& ) = delete;

    // Pack the receiver coordinates, surface and object flag into a cache key.
    static uint64_t key( const FlatLightReceiver& r )
    {
        return uint16_t( r.x ) | (uint64_t( uint16_t( r.y ) ) << 16) |
               (uint64_t( uint16_t( r.z ) ) << 32) | (uint64_t( r.surface ) << 48) |
               (uint64_t( r.object ) << 56);
    }

    // Sample local lights at the center of the receiver surface.
    float lightAt( const FlatLightReceiver& r, float ambient ) const
    {
        float x = r.x + 0.5f;
        float y = r.y + 0.5f;
        float z = r.z;
        if ( r.surface == ReceiverSurface::SideX )
        {
            x = r.x + 1.001f;
            z += 0.5f;
        }
        if ( r.surface == ReceiverSurface::SideY )
        {
            y = r.y + 1.001f;
            z += 0.5f;
        }
        return lightAtPoint( r, ambient, { x, y, z } );
    }

    // Combine ambient light with the strongest local contribution at this point.
    float lightAtPoint( const FlatLightReceiver& r, float ambient, GridPoint3 point ) const
    {
        if ( r.x < 0 || r.y < 0 || r.z < 0 )
        {
            return ambient;
        }
        const float x = float( point.x );
        const float y = float( point.y );
        const float z = float( point.z );
        float level = ambient;
        for ( const auto& light : sources )
        {
            const float dx = x - light.x;
            const float dy = y - light.y;
            const float drop = light.z - z;
            const auto weightAt = [&]( float radius, float dz )
            {
                if ( std::abs( dx ) >= radius || std::abs( dy ) >= radius || std::abs( dz ) >= radius )
                {
                    return 0.0f;
                }
                const float distance = std::sqrt( dx * dx + dy * dy + dz * dz );
                return (std::max)( 0.0f, 1 - distance / radius );
            };
            float weight = weightAt( light.radius, drop * 0.5f );
            // Extra soft 3x3 pool below a fixture, without height attenuation
            // (e.g. lamp Z9, floor Z1). Object sprites use a plane receiver too:
            // vehicles and pedestrians under the fixture must share its pool.
            if ( light.fixture && light.coneCos < 0 && r.surface == ReceiverSurface::Plane && drop > 0 &&
                 r.x >= int( std::floor( light.x ) ) - 1 && r.x <= int( std::floor( light.x ) ) + 1 &&
                 r.y >= int( std::floor( light.y ) ) - 1 && r.y <= int( std::floor( light.y ) ) + 1 )
            {
                weight = (std::max)( weight, weightAt( 2.0f, 0 ) );
            }
            if ( weight <= 0 )
            {
                continue;
            }
            float cone = 1;
            if ( light.coneCos >= 0 )
            {
                const float horizontal = std::hypot( dx, dy );
                const float dot =
                    horizontal < 1e-9f ? 1 : (dx * light.directionX + dy * light.directionY) / horizontal;
                cone = std::clamp( (dot-light.coneCos) / (1-light.coneCos), 0.0f, 1.0f );
            }
            level = (std::max)( level, ambient + (1-ambient) * light.power * weight * weight * cone );
        }
        return level;
    }

    // Raise pixel light levels using the cached surface or corner samples.
    void illuminate( std::vector<float>& levels, const std::vector<FlatLightReceiver>* receivers,
                     float ambient, bool gouraud = false ) const
    {
        if ( !local || sources.empty( ) || !receivers || receivers->size( ) != levels.size( ) )
        {
            return;
        }
        std::unordered_map<uint64_t, float> cache;
        std::unordered_map<uint64_t, std::array<float, 4>> corners;
        uint64_t last = ~uint64_t( 0 );
        float value = ambient;
        uint64_t lastCorner = ~uint64_t( 0 );
        std::array<float, 4> currentCorners{ };
        for ( size_t i = 0; i < levels.size( ); ++i )
        {
            const auto r = (*receivers)[i];
            const auto k = key( r );
            float pixelValue;
            if ( gouraud && r.smooth && !r.object )
            {
                if ( k != lastCorner )
                {
                    auto [it, inserted] = corners.try_emplace( k, std::array<float, 4>{ } );
                    if ( inserted )
                    {
                        for ( int c = 0; c < 4; ++c )
                        {
                            it->second[c] = lightAtPoint( r, ambient, lightReceiverCorner( r, c ) );
                        }
                    }
                    currentCorners = it->second;
                    lastCorner = k;
                }
                pixelValue = gouraudLight( r, currentCorners );
            }
            else
            {
                if ( k != last )
                {
                    auto [it, inserted] = cache.try_emplace( k, ambient );
                    if ( inserted )
                    {
                        it->second = lightAt( r, ambient );
                    }
                    value = it->second;
                    last = k;
                }
                pixelValue = value;
            }
            levels[i] = (std::max)( levels[i], pixelValue );
        }
    }

    // Spread the masked pixel colors into the glow buffer.
    void buildGlow( std::vector<uint32_t>& output, const std::vector<uint32_t>& pixels,
                    const std::vector<FlatLightReceiver>* receivers = nullptr ) const
    {
        output.assign( mask.size( ), 0 );
        if ( !glow )
        {
            return;
        }
        const bool ownership = receivers && receivers->size( ) == mask.size( );
        const int radius = (3 + sampling.step - 1) / sampling.step;
        for ( int y = 0; y < height; ++y )
        {
            for ( int x = 129; x < width; ++x )
            {
                const size_t index = size_t( y ) * width + x;
                if ( !mask[index] )
                {
                    continue;
                }
                const float strength = ownership && (*receivers)[index].projectile
                                           ? std::clamp( sceneryStrength, 0.0f, 1.0f )
                                           : 1.0f;
                if ( strength == 0 )
                {
                    continue;
                }
                const auto color = pixels[index];
                for ( int yy = (std::max)( 0, y - radius ); yy <= (std::min)( height - 1, y + radius );
                      ++yy )
                {
                    for ( int xx = (std::max)( 129, x - radius );
                          xx <= (std::min)( width - 1, x + radius ); ++xx )
                    {
                        const float distance = std::hypot( float( xx - x ), float( yy - y ) ) * sampling.step;
                        if ( distance > 3 )
                        {
                            continue;
                        }
                        const float factor = 0.32f * (1 - distance / 4) * mask[index] / 255.0f * strength;
                        auto& target = output[size_t( yy ) * width + xx];
                        uint32_t result = 0;
                        for ( int shift : { 0, 8, 16 } )
                        {
                            result |= uint32_t( (std::max)( int( (target >> shift) & 255 ),
                                                              int( ((color >> shift) & 255) * factor ) ) )
                                      << shift;
                        }
                        target = result;
                    }
                }
            }
        }
    }
};

// Fire follows simulation time and a stable object phase, independent of camera.
// Unlike fixtures it remains active during the day; local/emission toggles still apply.
inline void collectFireLight( float x, float y, float z, uint32_t seed, float radius, float power )
{
    auto* frame = EmissionFrame::active;
    if ( !frame || !frame->local )
    {
        return;
    }
    const double phase = emissionHash( seed ) / 4294967296.0 * 6.283185307179586;
    const double t = frame->time;
    // Reduce in double before narrowing: long sessions retain sub-frame phase
    // precision while the bounded sine arguments and brightness use float.
    const auto wave = []( double angle )
    {
        return std::sin( static_cast<float>( std::fmod( angle, 6.283185307179586 ) ) );
    };
    const float flicker = frame->flicker
                              ? 0.82f + 0.10f * wave( t * 17 + phase ) +
                                    0.05f * wave( t * 29 + phase * 1.7 ) + 0.03f * wave( t * 7 + phase * 2.3 )
                              : 1.0f;
    frame->sources.push_back( { x, y, z, radius, power * flicker } );
}

// Raster primitives normally bypass texture masks. Bullet traces use this
// scope to stamp exactly the pixels they draw; later opaque textures clear
// them by the usual painter-order path in FSTextureSDL.
struct EmissivePrimitiveScope
{
    inline static thread_local EmissivePrimitiveScope* active = nullptr;
    EmissivePrimitiveScope* previous = active;

    // Enable emission stamping for raster primitives in this scope.
    EmissivePrimitiveScope( )
    {
        active = this;
    }

    // Restore the previous emissive primitive context.
    ~EmissivePrimitiveScope( )
    {
        active = previous;
    }

    // Mark the emitted pixel and its projectile receiver at the sampled resolution.
    void stamp( int x, int y ) const
    {
        auto* emission = EmissionFrame::active;
        if ( !emission || x < 129 || y < 0 )
        {
            return;
        }
        const auto sampling = emission->sampling;
        const int rx = sampling.targetX( x );
        const int ry = sampling.targetY( y );
        if ( rx < 129 || ry < 0 || rx >= emission->width || ry >= emission->height ||
             sampling.sourceX( rx ) != x || sampling.sourceY( ry ) != y )
        {
            return;
        }
        const size_t index = size_t( ry ) * emission->width + rx;
        emission->mask[index] = 255; // RGB is already scaled by the weapon profile.
        if ( auto* owner = FlatObjectReceiverScope::active;
             owner && owner->pixels && owner->width == emission->width && owner->height == emission->height &&
             index < owner->pixels->size( ) )
        {
            auto receiver = owner->receiver;
            receiver.projectile = true;
            (*owner->pixels)[index] = receiver;
        }
    }
};

struct EmissionAnchorScope
{
    EmissionFrame* frame = EmissionFrame::active;
    EmissionAnchor previous;

    // Use this object's position and seed for subsequent emission samples.
    explicit EmissionAnchorScope( EmissionAnchor anchor )
    {
        if ( frame )
        {
            previous = frame->anchor;
            frame->anchor = anchor;
        }
    }

    // Restore the previous emission anchor context.
    ~EmissionAnchorScope( )
    {
        if ( frame )
        {
            frame->anchor = previous;
        }
    }
};
// A projectile with an explicit moving light must not also acquire a light
// from its sprite's palette mask. Self-emission and glow remain enabled.
struct EmissionSpriteLightScope
{
    EmissionFrame* frame = EmissionFrame::active;
    bool previous = true;

    // Control whether sprite masks can add local light sources.
    explicit EmissionSpriteLightScope( bool enabled )
    {
        if ( frame )
        {
            previous = frame->spriteLights;
            frame->spriteLights = enabled;
        }
    }

    // Restore the previous emission sprite light context.
    ~EmissionSpriteLightScope( )
    {
        if ( frame )
        {
            frame->spriteLights = previous;
        }
    }
};

struct EmissionDrawScope
{
    inline static thread_local EmissionDrawScope* active = nullptr;
    EmissionDrawScope* previous;
    const EmissionRule* rule;
    int originX;
    int originY;
    bool spriteSpace;
    float strength = 1;
    int64_t sumX = 0;
    int64_t sumY = 0;
    size_t pixels = 0;

    // Collect emissive texels for the current tile or sprite.
    EmissionDrawScope( const EmissionRule* r, int x, int y, uint32_t salt = 0, bool sourceCoordinates = true )
        : previous( active ), rule( r ), originX( x ), originY( y ), spriteSpace( sourceCoordinates )
    {
        active = this;
        const auto* frame = EmissionFrame::active;
        if ( frame && !frame->sceneryLights && (frame->anchor.tile || frame->anchor.scenery) )
        {
            rule = nullptr;
        }
        if ( frame && rule && frame->flicker )
        {
            strength =
                float( emissionFlicker( frame->time, frame->exposure, rule->hz, frame->anchor.seed ^ salt ) );
        }
        if ( frame && (frame->anchor.tile || frame->anchor.scenery) )
        {
            strength *= frame->sceneryStrength;
        }
    }

    // Emit the collected light source and restore the previous draw scope.
    ~EmissionDrawScope( )
    {
        auto* frame = EmissionFrame::active;
        if ( frame && frame->local && frame->spriteLights && rule && rule->radius > 0 &&
             (pixels || (rule->replacement >= 0 && frame->baked)) )
        {
            const auto a = frame->anchor;
            const float height =
                a.tile || !pixels
                    ? 0
                    : std::clamp( (a.screenFootY - float( sumY ) / float( pixels )) / 16.0f, 0.0f, 4.0f );
            frame->sources.push_back( { a.x, a.y, a.z + height, rule->radius, strength, 0, 0, -1,
                                        rule->replacement < 0 && (a.tile || a.scenery) } );
        }
        active = previous;
    }

    // Accumulate matching texel positions and return their emission intensity.
    uint8_t stamp( int x, int y, int color, int localX, int localY )
    {
        if ( !rule || !rule->contains( spriteSpace ? localX : x - originX, spriteSpace ? localY : y - originY,
                                       color ) )
        {
            return 0;
        }
        ++pixels;
        sumX += x;
        sumY += y;
        return static_cast<uint8_t>( std::lround( 255 * strength ) );
    }
};
}
