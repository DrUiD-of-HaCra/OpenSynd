#pragma once

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

// Geometry is in world XY units, before the map's isometric projection.
namespace agent_debug
{
struct Point
{
    double x;
    double y;
};

// Split a projected line into short strokes, including both radial cone edges.
template <class Emit> inline void dashedLine( Point from, Point to, Emit emit )
{
    const double length = std::hypot( to.x - from.x, to.y - from.y );
    if ( length == 0 )
    {
        return;
    }
    auto at = [&]( double distance )
    {
        const double t = distance / length;
        return Point{ from.x + (to.x-from.x) * t, from.y + (to.y-from.y) * t };
    };
    for ( double offset = 0; offset < length; offset += 10 )
    {
        emit( at( offset ), at( std::min( offset + 6, length ) ) );
    }
}

// Draw the projected direction vector.
inline Point ray( Point origin, double direction, double length )
{
    const double angle = direction * 2.0 * std::numbers::pi / 256.0;
    return { origin.x + std::sin( angle ) * length, origin.y + std::cos( angle ) * length };
}

// Draw a range circle in map coordinates.
inline std::vector<Point> circle( Point origin, double radius )
{
    std::vector<Point> points;
    if ( radius <= 0 )
    {
        return points;
    }
    for ( int i = 0; i <= 96; ++i )
    {
        points.push_back( ray( origin, i * 256.0 / 96.0, radius ) );
    }
    return points;
}

// The nominal horizontal envelope, not an exact hit probability or a LOS test.
inline std::vector<Point> cone( Point origin, double direction, double radius, double degrees )
{
    if ( radius <= 0 )
    {
        return { };
    }
    const double width = std::clamp( degrees, 0.0, 360.0 ) * 256.0 / 360.0;
    std::vector<Point> points{ origin };
    for ( int i = 0; i <= 24; ++i )
    {
        points.push_back( ray( origin, direction - width / 2.0 + width * i / 24.0, radius ) );
    }
    points.push_back( origin );
    return points;
}
}
