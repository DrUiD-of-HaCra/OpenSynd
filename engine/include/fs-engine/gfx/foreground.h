#pragma once
#include <array>
#include <algorithm>
#include <cmath>

namespace fs_eng
{
// Presentation only. Coordinates and dithering are in unzoomed map pixels.
struct ForegroundAgent
{
    int x = 0;
    int y = 0;
    int z = 0;
    bool drawn = false;
    bool occluded = false;
    float strength = 0;
};

class ForegroundFrame
{
public:
    inline static thread_local ForegroundFrame* active = nullptr;
    std::array<ForegroundAgent, 4> agents{ };
    int originX = 0;
    int originY = 0;
    int sceneryZ = 0;
    bool scenery = false;
    bool flat = false;

    // Track foreground occlusion for the agents in this frame.
    ForegroundFrame( ) : previous_( active )
    {
        active = this;
    }

    // Restore the previous foreground frame context.
    ~ForegroundFrame( )
    {
        active = previous_;
    }

    // Keep ownership of this scope with its original instance.
    ForegroundFrame( const ForegroundFrame& ) = delete;

    // Keep ownership of this scope with its original instance.
    ForegroundFrame& operator=( const ForegroundFrame& ) = delete;

    // Check whether the current scenery may obscure this agent.
    bool eligible( const ForegroundAgent& a ) const
    {
        return scenery && a.drawn && (sceneryZ > a.z || (sceneryZ == a.z && !flat));
    }

    // Mark agents covered by foreground pixels near their center.
    void observe( int x, int y )
    {
        for ( auto& a : agents )
        {
            if ( eligible( a ) && std::abs( x - a.x ) <= 5 && std::abs( y - a.y ) <= 10 )
            {
                a.occluded = true;
            }
        }
    }

    // Test whether the cutout mask should discard this foreground pixel.
    bool removes( int x, int y ) const
    {
        if ( x < 129 || y < 0 )
        {
            return false;
        }
        // World-anchored ordered dithering; no random per-frame noise.
        constexpr int bayer[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };
        const float threshold = (bayer[(y+originY) & 3][(x+originX) & 3] + 0.5f) / 16.0f;
        for ( const auto& a : agents )
        {
            if ( !eligible( a ) || a.strength <= 0 )
            {
                continue;
            }
            if ( std::abs( x - a.x ) >= 48 || std::abs( y - a.y ) >= 32 )
            {
                continue;
            }
            const float dx = (x-a.x) / 48.0f;
            const float dy = (y-a.y) / 32.0f;
            const float r = std::sqrt( dx * dx + dy * dy );
            const float coverage = std::clamp( (1.0f-r) / 0.3f, 0.0f, 1.0f ) * a.strength;
            if ( coverage > threshold )
            {
                return true;
            }
        }
        return false;
    }

private:
    ForegroundFrame* previous_;
};
}
