#pragma once

#include <chrono>
#include <cstdint>
#include <stdexcept>

namespace fs_eng
{

// Monotonic deadlines preserve fractional milliseconds across frames.
class FrameLimiter
{
public:
    using Clock = std::chrono::steady_clock;

    // Start the frame schedule at the supplied clock time.
    explicit FrameLimiter( Clock::time_point now = Clock::now( ) )
    {
        reset( now );
    }

    // Return the target number of frames per second.
    int fps( ) const
    {
        return fps_;
    }

    // Validate the frame cap and restart its deadline.
    void setFps( int fps, Clock::time_point now = Clock::now( ) )
    {
        if ( fps < 1 || fps > 240 )
        {
            throw std::invalid_argument( "FPS must be in range 1..240" );
        }
        fps_ = fps;
        reset( now );
    }

    // Schedule the next frame one period from now.
    void reset( Clock::time_point now = Clock::now( ) )
    {
        next_ = now + period( );
    }

    // Round the time remaining until the next deadline up to milliseconds.
    uint32_t delayMilliseconds( Clock::time_point now = Clock::now( ) ) const
    {
        if ( now >= next_ )
        {
            return 0;
        }
        return static_cast<uint32_t>( std::chrono::ceil<std::chrono::milliseconds>( next_ - now ).count( ) );
    }

    // Advance the presentation deadline after starting a frame.
    void beginFrame( Clock::time_point now = Clock::now( ) )
    {
        next_ += period( );
        // A stalled frame must not cause a burst of catch-up frames.
        if ( next_ <= now )
        {
            next_ = now + period( );
        }
    }

private:

    // Convert the frame cap to a monotonic clock interval.
    Clock::duration period( ) const
    {
        return std::chrono::duration_cast<Clock::duration>( std::chrono::duration<double>( 1.0 / fps_ ) );
    }
    int fps_ = 30;
    Clock::time_point next_;
};

}
