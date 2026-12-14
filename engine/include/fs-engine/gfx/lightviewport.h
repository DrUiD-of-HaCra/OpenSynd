#pragma once
namespace fs_eng
{
// Shared sampling phase for color, ownership and emission. The 129px HUD
// offset belongs to the full and reduced buffers and must not be divided.
struct LightViewport
{
    int step = 1;

    // Calculate sampled width while preserving the HUD offset.
    int width( int full ) const
    {
        return 129 + (full-129) / step;
    }

    // Calculate sampled height for the current sampling step.
    int height( int full ) const
    {
        return full / step;
    }

    // Map the sampled column to its full-resolution pixel.
    int sourceX( int x ) const
    {
        return 129 + (x-129) * step + step / 2;
    }

    // Map the sampled row to its full-resolution pixel.
    int sourceY( int y ) const
    {
        return y * step + step / 2;
    }

    // Map a full-resolution column to its sampled column.
    int targetX( int x ) const
    {
        return 129 + (x-129) / step;
    }

    // Map a full-resolution row to its sampled row.
    int targetY( int y ) const
    {
        return y / step;
    }

    // Find the first column on the sampling lattice at or after x.
    int firstX( int x ) const
    {
        return x + (129 + step / 2 - x % step + step) % step;
    }

    // Find the first row on the sampling lattice at or after y.
    int firstY( int y ) const
    {
        return y + (step / 2 - y % step + step) % step;
    }
};
}
