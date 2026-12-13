#pragma once
#include <algorithm>
#include <cmath>
#include "fs-engine/enginecommon.h"

// Bounds in the tile atlas projection, including offscreen sprite overhang.
struct MapViewBounds
{
    int minX;
    int maxX;
    int minY;
    int maxY;

    // Determine which tile coordinates can contribute to the viewport.
    static MapViewBounds visible( Point2D origin, int width, int height, int mapX, int mapY, int mapZ )
    {
        MapViewBounds bounds{ mapX - 1, 0, mapY - 1, 0 };
        for ( int x : { origin.x - 128, origin.x + width + 128 } )
        {
            for ( int y : { origin.y - 128, origin.y + height + 128 } )
            {
                for ( int z : { 0, mapZ + 1 } )
                {
                    const double difference = x / 32.0 - mapX;
                    const double sum = y / 16.0 - mapZ + z - 1;
                    const double tx = (sum+difference) / 2;
                    const double ty = (sum-difference) / 2;
                    bounds.minX = std::min( bounds.minX, int( std::floor( tx ) ) );
                    bounds.maxX = std::max( bounds.maxX, int( std::ceil( tx ) ) );
                    bounds.minY = std::min( bounds.minY, int( std::floor( ty ) ) );
                    bounds.maxY = std::max( bounds.maxY, int( std::ceil( ty ) ) );
                }
            }
        }
        bounds.minX = std::clamp( bounds.minX, 0, mapX - 1 );
        bounds.maxX = std::clamp( bounds.maxX, 0, mapX - 1 );
        bounds.minY = std::clamp( bounds.minY, 0, mapY - 1 );
        bounds.maxY = std::clamp( bounds.maxY, 0, mapY - 1 );
        return bounds;
    }
};

// Camera bounds describe the full presentation rectangle, not the playable
// mission diamond. Both axes must remain independent at diagonal map edges.
inline Point2D clampMapCamera( Point2D origin, int width, int height, int mapWidth, int mapHeight )
{
    const int halfWidth = width / 2;
    const int halfHeight = height / 2;
    return { std::clamp( origin.x, -halfWidth, mapWidth - halfWidth ),
             std::clamp( origin.y, -halfHeight, mapHeight - halfHeight ) };
}
