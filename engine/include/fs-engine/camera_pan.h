#pragma once
#include <algorithm>
#include <cmath>
#include "fs-utils/common.h"

namespace fs_eng
{
class CameraPan
{
public:

    // Integrate camera movement over the elapsed frame time.
    Point2D step( Point2D direction, uint32_t elapsed, int speed )
    {
        const double distance = speed * (std::min( elapsed, 250u ) / 1000.0) /
                                (direction.x && direction.y ? std::sqrt( 2.0 ) : 1.0);
        x_ = direction.x ? x_ + direction.x * distance : 0;
        y_ = direction.y ? y_ + direction.y * distance : 0;
        Point2D movement{ static_cast<int>( x_ ), static_cast<int>( y_ ) };
        x_ -= movement.x;
        y_ -= movement.y;
        return movement;
    }

private:
    double x_ = 0;
    double y_ = 0;
};
}
