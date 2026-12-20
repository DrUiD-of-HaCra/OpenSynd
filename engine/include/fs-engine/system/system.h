/*
 *  FreeSynd - a remake of the classic Bullfrog game "Syndicate".
 *
 *   Copyright (C) 2005  Stuart Binge  <skbinge@gmail.com>
 *   Copyright (C) 2005  Joost Peters  <joostp@users.sourceforge.net>
 *   Copyright (C) 2006  Trent Waddington <qg@biodome.org>
 *   Copyright (C) 2006  Tarjei Knapstad <tarjei.knapstad@gmail.com>
 *   Copyright (C) 2010, 2024-2025  Benoit Blancard <benblan@users.sourceforge.net>
 *
 *   This program is free software: you can redistribute it and/or
 *  modify it under the terms of the GNU General Public License as 
 *  published by the Free Software Foundation, either version 3 of the
 *  License, or (at your option) any later version.
 *
 *   This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of 
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 *  See the GNU General Public License for more details.
 *
 *   You should have received a copy of the GNU General Public License
 *  along with this program. If not, see <https://www.gnu.org/licenses/>. 
 * 
 */

#ifndef SYSTEM_H
#define SYSTEM_H

#include <memory>
#include "fs-utils/environment.h"

#include "fs-utils/common.h"
#include "fs-utils/misc/singleton.h"
#include "fs-engine/enginecommon.h"
#include "fs-engine/io/keys.h"
#include "fs-engine/sound/audio.h"
#include "fs-engine/gfx/fstexture.h"
#include "fs-engine/gfx/flatlight.h"

class Sprite;

namespace fs_eng {

enum FS_EventType {
    EVT_NONE = 0,        // No event in the queue
    EVT_QUIT = 1,        // Quit event
    EVT_MSE_MOTION = 2,    // Mouse motion
    EVT_MSE_UP = 3,
    EVT_MSE_DOWN = 4,
    EVT_MSE_WHEEL = 6,
    EVT_KEY_DOWN = 5
};

/** The "quit requested" event */
struct FS_QuitEvent {
    FS_EventType type;
};

struct FS_MouseMotionEvent {
    FS_EventType type;    /**< SDL_MOUSEMOTION */
    uint32_t state;    /**< The current button state */
    int32_t x, y;    /**< The X/Y coordinates of the mouse */
    int keyMods;
};

struct FS_MouseButtonEvent {
    FS_EventType type;    /**< SDL_MOUSEMOTION */
    uint8 button;    /**< The current button state */
    int32_t x, y;    /**< The X/Y coordinates of the mouse */
    int keyMods;
};

struct FS_MouseWheelEvent
{
    FS_EventType type;
    int x;
    int y;
    int steps;
};

struct FS_KeyEvent {
    FS_EventType type;    /**< EVT_KEY_DOWN */
    FS_Key key;
    int keyMods;
};

/** General event structure */
union FS_Event {
    FS_EventType type;

    FS_QuitEvent quit;
    FS_MouseMotionEvent motion;
    FS_MouseButtonEvent button;
    FS_KeyEvent key;
    FS_MouseWheelEvent wheel;
};

/*!
 * Abstract interface that all systems/ports should implement.
 */
class System : public Singleton<System> {
public:
    static std::unique_ptr<System> createSystem();

    virtual ~System() {}

    // Initialize the platform display with the requested window settings.
    virtual void initialize( bool fullscreen, int windowScale = 1, bool freeScaling = false,
                             int windowWidth = kScreenWidth, int windowHeight = kScreenHeight ) = 0;

    // Apply display preferences without recreating the game or its renderer.
    virtual bool applyDisplaySettings( bool, int, bool, int, int )
    {
        return false;
    }

    // Display an error message in a visible way for the user
    virtual void showError(const char *errorMsg) = 0;

    // Prepare the map rendering target for this view.
    virtual bool beginMapView( int, int, double )
    {
        return true;
    }

    // Finish the map rendering pass.
    virtual void endMapView( )
    {
    }

    // Prepare the per-pixel lighting buffers for the frame.
    virtual bool beginFlatLighting( )
    {
        return false;
    }

    // Sample the environmental lighting for a map pixel.
    virtual fs_utl::EnvironmentView sampleEnvironment( )
    {
        return { };
    }

    // Supply the camera origin for map rendering.
    virtual void setMapOrigin( Point2D )
    {
    }

    // Set the campaign time used by the lighting pass.
    virtual void setCampaignHour( double )
    {
    }

    // Supply the simulation time used by visual effects.
    virtual void setPresentationTime( double, double )
    {
    }

    // Apply the lighting accumulated for this frame.
    virtual bool endFlatLighting( const Palette&, const std::vector<FlatLight>&, int, int,
                                  FlatShadowStats* = nullptr,
                                  const std::vector<FlatLightReceiver>* = nullptr )
    {
        return false;
    }
    virtual bool clearScreen() = 0;
    virtual void updateScreen() = 0;
    // Set the render target to be the default one
    virtual bool resetRenderTarget() = 0;
    //! Set the viewport for the drawing area
    virtual bool setViewport(int x, int y, int width, int height) = 0;
    // Reset to default viewport
    virtual bool resetViewport() = 0;

    //! Pumps an event from the event queue
    virtual bool pumpEvents(FS_Event &evtOut) = 0;
    virtual void delay(uint32_t msec) = 0;
    virtual uint32_t getTicks() = 0;

    //! Draw a point on the screen at given position and color
    virtual void drawPoint (Point2D start, fs_eng::FSColor color) = 0;
    /**
     * Draw a vertical line with the given color
     */
    virtual void drawVLine(Point2D start, int length, fs_eng::FSColor color) = 0;
    //! Draw a vertical dashed line with the given color
    virtual void drawDashedVLine(Point2D start, int length, int dashLength, int dashOffset, fs_eng::FSColor color) = 0;
    /**
     * Draw a horizontal line with the given color
     */
    virtual void drawHLine(Point2D start, int length, fs_eng::FSColor color) = 0;
    //! Draw a horizontal dashed line with the given color
    virtual void drawDashedHLine(Point2D start, int length, int dashLength, int dashOffset, fs_eng::FSColor color) = 0;
    /**
     * Draw a line with the given color
     */
    virtual void drawLine(Point2D start, Point2D end, fs_eng::FSColor color) = 0;
    /**
     * Draw a rectangle with the given color
     */
    virtual void drawRect(Point2D pos, int width, int height, fs_eng::FSColor color) = 0;
    /*!
     * @brief Draw a rect filled with the given color
     * @param pos Upper left corner position of the rect
     * @param width Width of the rectangle
     * @param height Height of the rectangle
     * @param color Color to fill the rectangle
     */
    virtual void drawFillRect(Point2D pos, int width, int height, fs_eng::FSColor color) = 0;

    //! Returns the mouse pointer coordinates
    virtual uint32_t getMousePos(Point2D &point) = 0;
    //! Hides the mouse cursor.
    virtual void hideCursor() = 0;
    //! Shows the mouse cursor.
    virtual void showCursor() = 0;
    //! Use this cursor for menu screens
    virtual void useMenuCursor() = 0;
    virtual void usePointerCursor() = 0;
    virtual void usePointerYellowCursor() = 0;
    virtual void useTargetCursor() = 0;
    virtual void useTargetRedCursor() = 0;

    //! Gameplay cooldown ring: 0..1 progress, negative hides it outside gameplay.
    virtual void setTargetReadiness( double )
    {
    }
    virtual void usePickupCursor() = 0;

    virtual int getKeyModState() = 0;

    virtual bool isKeyModStatePressed(const int keyMod) = 0;

    //! Held camera controls, independent of OS key repeat. Zero while editing text.
    virtual Point2D cameraPanDirection( )
    {
        return { 0, 0 };
    }

    // Check whether the current input state allows camera movement.
    virtual bool acceptsCameraInput( )
    {
        return true;
    }

    //! Pointer is inside this window, including presentation bars.
    virtual bool hasMouseFocus( )
    {
        return true;
    }

    //! Call this method to activate the text event
    virtual void startReceiveText() = 0;
    //! Call this method to deactivate the text event
    virtual void stopReceiveText() = 0;

    //! Return a pointer to the Audio system instance
    fs_eng::Audio* getAudio() {return audio_.get();}

    //! Create a FSTexture with the current system
    virtual std::unique_ptr<FSTexture> createTexture() = 0;

    /*!
     * Return the language based on the system preferences.
     * @return English is the default
     */
    virtual fs_eng::FS_Lang getLanguageFromSystem() = 0;

protected:
    std::unique_ptr<fs_eng::Audio> audio_;
};
}

#define g_System    fs_eng::System::singleton()

#endif
