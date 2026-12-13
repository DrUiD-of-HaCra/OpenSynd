#pragma once
#include <algorithm>
#include <cmath>
#include "fs-engine/enginecommon.h"

namespace fs_eng
{
// Map coordinates retain the historical 129-pixel panel offset.
class CameraZoom
{
public:

    // Return the active map zoom factor.
    double scale( ) const
    {
        return scales_[level_];
    }

    // Return the visible map width at this zoom.
    int width( ) const
    {
        return static_cast<int>( std::ceil( 511 / scale( ) ) );
    }

    // Return the visible map height at this zoom.
    int height( ) const
    {
        return static_cast<int>( std::ceil( 400 / scale( ) ) );
    }

    // Convert a screen pixel to a map pixel at the current zoom.
    Point2D mapPoint( Point2D screen ) const
    {
        return { 129 + static_cast<int>( std::floor( (screen.x-129) / scale( ) ) ),
                 static_cast<int>( std::floor( screen.y / scale( ) ) ) };
    }

    // Keep the 2x2 sampling lattice fixed in map space while preserving the
    // requested camera position (including accumulated subpixel movement).
    Point2D renderOrigin( Point2D origin ) const
    {
        if ( scale( ) != 0.5 )
        {
            return origin;
        }
        return { int( std::floor( origin.x / 2.0 ) ) * 2, int( std::floor( origin.y / 2.0 ) ) * 2 };
    }

    // Convert a screen pixel to a map pixel at the current zoom.
    Point2D mapPoint( Point2D screen, Point2D origin, bool stable = true ) const
    {
        auto point = mapPoint( screen );
        const auto shown = stable ? renderOrigin( origin ) : origin;
        point.x += shown.x - origin.x;
        point.y += shown.y - origin.y;
        return point;
    }

    // Change the zoom while keeping the map point under the anchor fixed.
    void change( int steps, Point2D anchor, Point2D& origin, bool reset = false )
    {
        const auto before = mapPoint( anchor );
        level_ = reset ? 2 : std::clamp( level_ + std::clamp( steps, -6, 6 ), 0, 6 );
        const auto after = mapPoint( anchor );
        origin.x += before.x - after.x;
        origin.y += before.y - after.y;
    }

private:
    inline static constexpr double scales_[]{ 0.5, 0.75, 1.0, 1.25, 1.5, 1.75, 2.0 };
    int level_ = 2;
};
}
