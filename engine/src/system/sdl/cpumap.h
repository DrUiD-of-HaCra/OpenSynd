#pragma once
#include <SDL.h>
#include <memory>

namespace fs_eng
{
// Experimental ARGB software composition. No GPU readback in mode 1.
struct CpuMapFrame
{
    inline static thread_local std::shared_ptr<CpuMapFrame> active;
    SDL_Surface* surface = nullptr;
    SDL_Renderer* renderer = nullptr;
    bool verify = false;

    // Restore the previous cpu map frame context.
    ~CpuMapFrame( )
    {
        if ( renderer )
        {
            SDL_DestroyRenderer( renderer );
        }
        if ( surface )
        {
            SDL_FreeSurface( surface );
        }
    }
};
}
