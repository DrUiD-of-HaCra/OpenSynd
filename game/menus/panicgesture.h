#pragma once

// Give the second button 100 ms to join the first before dispatching a click.
// The grace period is a FreeSynd input convention, not a measured DOS timing.
class PanicGesture
{
public:
    enum Result
    {
        None,
        Click,
        Panic
    };

    // Track a held button and detect a two-button panic gesture.
    Result press( int button )
    {
        if ( button != 1 && button != 3 )
        {
            return None;
        }
        const unsigned bit = button == 1 ? 1u : 2u;
        if ( held_ & bit )
        {
            return None;
        }
        held_ |= bit;
        if ( held_ == 3 && !latched_ )
        {
            pending_ = 0;
            latched_ = true;
            return Panic;
        }
        if ( !latched_ )
        {
            pending_ = button;
            elapsed_ = 0;
        }
        return None;
    }

    // Release a pending single click after the gesture interval.
    Result tick( unsigned elapsed )
    {
        if ( !pending_ )
        {
            return None;
        }
        elapsed_ += elapsed;
        return elapsed_ >= 100 ? Click : None;
    }

    // Resolve any pending click and clear the released button.
    Result release( int button )
    {
        const auto result = pending_ == button ? Click : None;
        if ( button == 1 )
        {
            held_ &= ~1u;
        }
        if ( button == 3 )
        {
            held_ &= ~2u;
        }
        if ( !held_ )
        {
            latched_ = false;
        }
        return result;
    }

    // Take the pending click when it is ready for dispatch.
    int takeClick( )
    {
        const int button = pending_;
        pending_ = 0;
        return button;
    }

    // Check whether the two-button gesture is latched.
    bool active( ) const
    {
        return latched_;
    }

private:
    unsigned held_ = 0;
    unsigned elapsed_ = 0;
    int pending_ = 0;
    bool latched_ = false;
};
