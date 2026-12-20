// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <random>

namespace fs_utl
{
// Simulation has its own reproducible stream. Rendering/audio never consume it.
class SimulationRandom
{
public:

    // Return the shared simulation random instance.
    static SimulationRandom& instance( )
    {
        static SimulationRandom value;
        return value;
    }

    // Set the random state used for repeatable simulation.
    void seed( uint64_t value )
    {
        state_ = value;
    }

    // Return the current simulation RNG state.
    uint64_t state( ) const
    {
        return state_;
    }

    // Generate the next value from the simulation RNG.
    uint32_t next( )
    {
        uint64_t z = (state_ += UINT64_C( 0x9e3779b97f4a7c15 ));
        z = (z ^ (z >> 30)) * UINT64_C( 0xbf58476d1ce4e5b9 );
        z = (z ^ (z >> 27)) * UINT64_C( 0x94d049bb133111eb );
        return static_cast<uint32_t>( (z ^ (z >> 31)) >> 33 );
    }

private:
    uint64_t state_ = std::random_device{ }( );
};

// Draw the next integer from the simulation RNG.
inline int simulationRandom( )
{
    return static_cast<int>( SimulationRandom::instance( ).next( ) );
}
}
