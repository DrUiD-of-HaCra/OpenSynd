#pragma once
#include <SDL.h>

namespace fs_eng
{

// Route SDL input to the debug console and overlay.
bool HandleDebugEvent( const SDL_Event& event, bool& previousTextInput );

// Draw the enabled debug panels over the game view.
void RenderDebugOverlay( SDL_Renderer* renderer, SDL_Texture*& font, double mapZoom = 1 );
}
