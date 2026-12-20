#include "fs-engine/gfx/environmentpalette.h"
#include "fs-engine/gfx/weatherpalettes.h"
/*
 *  FreeSynd - a remake of the classic Bullfrog game "Syndicate".
 *
 *   Copyright (C) 2005  Stuart Binge  <skbinge@gmail.com>
 *   Copyright (C) 2005  Joost Peters  <joostp@users.sourceforge.net>
 *   Copyright (C) 2006  Trent Waddington <qg@biodome.org>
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

#ifndef SYSTEM_SDL_H
#define SYSTEM_SDL_H

#include <SDL.h>
#include <filesystem>
#include "cpumap.h"
#include "fs-utils/parallel_rows.h"
#include <unordered_map>
#include <filesystem>
#include "fs-utils/environment.h"

#include "fs-engine/system/system.h"
#include "fs-engine/io/keys.h"

namespace fs_eng {

/*! \brief Implementation of the System interface for SDL.
 *
 * This class implements the System interface based on the SDL2 library.
 *  - Display
 *    Every object in the game is drawn on a simple uint8 array in the Screen
 *    class. Then in SystemSDL::updateScreen(), we copy this array into a
 *    Uint32 array that matches the display format and this array is then copied
 *    to an SDL Texture. This texture is then copied on the back buffer before
 *    presenting the scree.
 *  - Mouse Cursor
 *    In order to display colorfull cursors, the SDL cursor display is disabled
 *    and is manually managed by this class with a SDL_Texture.
 *    A surface is loaded with a collection of sprites, and every time the
 *    mouse moves, the corresponding sprite is blit on screen at the
 *    mouse coordinates.\n
 *    If the SDLSystem fails to load the cursor surface, the default SDL cursor
 *    will be used, but not change will affect the cursor, except hide/show.
 */
class SystemSDL : public System {
public:
    SystemSDL();
    ~SystemSDL();

    //! Initialize the SDL resources
    void initialize( bool fullscreen, int windowScale = 1, bool freeScaling = false,
                     int windowWidth = kScreenWidth, int windowHeight = kScreenHeight ) override;
    // Apply display preferences to the existing SDL window.
    bool applyDisplaySettings( bool fullscreen, int windowScale, bool freeScaling,
                               int windowWidth, int windowHeight ) override;

    //! @copydoc System::showError()
    void showError(const char *errorMsg) override;
    bool clearScreen() override;

    // Prepare the map rendering target for this view.
    bool beginMapView( int width, int height, double zoom ) override;

    // Finish the map rendering pass.
    void endMapView( ) override;

    // Prepare the per-pixel lighting buffers for the frame.
    bool beginFlatLighting( ) override;

    // Sample the environmental lighting for a map pixel.
    fs_utl::EnvironmentView sampleEnvironment( ) override;

    // Supply the camera origin for map rendering.
    void setMapOrigin( Point2D origin ) override
    {
        lightMapOrigin_ = origin;
    }

    // Set the campaign time used by the lighting pass.
    void setCampaignHour( double hour ) override
    {
        campaignHour_ = hour;
    }

    // Supply the simulation time used by visual effects.
    void setPresentationTime( double time, double exposure ) override
    {
        presentationTime_ = time;
        presentationExposure_ = exposure;
    }

    // Apply the lighting accumulated for this frame.
    bool endFlatLighting( const Palette&, const std::vector<FlatLight>&, int, int, FlatShadowStats* = nullptr,
                          const std::vector<FlatLightReceiver>* = nullptr ) override;
    //! Render back buffer to the screen
    void updateScreen() override;
    //! @copydoc System::resetRenderTarget()
    bool resetRenderTarget() override;
    //! @copydoc System::setViewport()
    bool setViewport(int x, int y, int width, int height) override;
    //! @copydoc System::resetViewport()
    bool resetViewport() override;
    
    //! Pumps an event from the event queue
    bool pumpEvents(FS_Event &evtOut) override;

    void delay(uint32_t msec) override;
    uint32_t getTicks() override;

    void drawPoint (Point2D start, fs_eng::FSColor color) override;
    void drawVLine(Point2D start, int length, fs_eng::FSColor color) override;
    void drawHLine(Point2D start, int length, fs_eng::FSColor color) override;
    void drawDashedVLine(Point2D start, int length, int dashLength, int dashOffset, fs_eng::FSColor color) override;
    void drawDashedHLine(Point2D start, int length, int dashLength, int dashOffset, fs_eng::FSColor color) override;

    void drawLine(Point2D start, Point2D end, fs_eng::FSColor color) override;
    void drawRect(Point2D pos, int width, int height, fs_eng::FSColor color) override;
    void drawFillRect(Point2D pos, int width, int height, fs_eng::FSColor color) override;

    //! Returns the mouse pointer coordinates
    uint32_t getMousePos(Point2D &point) override;

    void hideCursor() override;
    void showCursor() override;
    void useMenuCursor() override;
    void usePointerCursor() override;
    void usePointerYellowCursor() override;
    void useTargetCursor() override;
    void useTargetRedCursor() override;

    // Update the shot cycle displayed at the cursor.
    void setTargetReadiness( double readiness ) override;
    void usePickupCursor() override;
    int getKeyModState() override {
        return keyModState_;
    }

    // Return the requested horizontal and vertical camera motion.
    Point2D cameraPanDirection( ) override;

    // Check whether the current input state allows camera movement.
    bool acceptsCameraInput( ) override;

    // Check whether this window receives pointer events.
    bool hasMouseFocus( ) override;

    bool isKeyModStatePressed(const int keyMod) override {
        return (keyModState_ & keyMod) != 0;
    }

    //! Call this method to activate the text event
    void startReceiveText() override;
    //! Call this method to deactivate the text event
    void stopReceiveText() override;

    std::unique_ptr<FSTexture> createTexture() override;

    //! @copydoc System::getLanguageFromSystem()
    fs_eng::FS_Lang getLanguageFromSystem() override;

protected:
    //! Creates a SDL window either for fullscreen or not
    SDL_Window* createWindow( bool fullscreen, int windowScale = 1, bool freeScaling = false,
                              int windowWidth = kScreenWidth, int windowHeight = kScreenHeight );

    // Return the maximum usable window dimensions.
    Point2D getMaxWindowSize( SDL_Window* window );

    // Choose the largest integer scale that fits the available space.
    int fitWindowScale( SDL_Window* window, int requestedScale );

    // Adjust the window to an integer multiple of the logical resolution.
    void snapWindowSize( int width, int height );

    // Configure SDL rendering for the current display settings.
    void configureRenderer( );

    // Capture the mapping between window pixels and logical coordinates.
    void captureWindowInputTransform( );
    //! Loads the graphic file that contains the cursor sprites.
    bool loadCursorSprites();

    // Draw the cooldown ring for the current shot cycle.
    void drawTargetReadiness( );

    //! Sets the key arguments with some key codes
    void fillKeyEvent(SDL_Keysym sym, FS_Event &evtOut);

protected:
    /*! A constant that holds the cursor icon width and height.*/
    static const int kCursorWidth;
    /*! Cursor visibility.*/
    bool cursor_visible_;
    double targetReadiness_ = -1.0; // Negative disables the gameplay-only ring.
    double readinessFadeStart_ = -1.0;
    /*! Cursor screen coordinates. */
    int32_t cursor_x_;
    /*! Cursor screen coordinates. */
    int32_t cursor_y_;
    /*! Current cursor hotspot.*/
    int cursor_hs_x_;
    /*! Current cursor hotspot.*/
    int cursor_hs_y_;

    //! The main window
    SDL_Window *pWindow_;
    //! The renderer is necessary to manipulate SDL_Texture and use graphic acceleration
    SDL_Renderer *pRenderer_;
    SDL_Texture* debugFont_ = nullptr;
    SDL_Texture* mapTarget_ = nullptr;
    int mapWidth_ = 640;
    int mapHeight_ = 400;
    int lightWidth_ = 0;
    int lightHeight_ = 0;
    double mapZoom_ = 1;
    // Window input always uses the presentation transform, never a map/light target.
    double inputScaleX_ = 1;
    double inputScaleY_ = 1;
    double inputPixelRatioX_ = 1;
    double inputPixelRatioY_ = 1;
    SDL_Rect inputViewport_{ };
    SDL_Texture* lightTarget_ = nullptr;
    std::shared_ptr<CpuMapFrame> cpuMap_;
    bool cpuCompared_ = false;
    int cpuMode_ = -1;
    fs_utl::ParallelRows colorRows_;
    SDL_Texture* lightOutput_ = nullptr;
    SDL_Texture* lightPreviousTarget_ = nullptr;
    std::vector<uint32_t> lightPixels_;
    std::vector<uint32_t> lightSourcePixels_;
    int lightSourceWidth_ = 0;
    int lightSourceHeight_ = 0;
    LightViewport lightSampling_;
    Point2D lightMapOrigin_{ };
    std::vector<float> lightLevels_;
    std::filesystem::path captureScreenshot_;
    std::vector<uint32_t> emissionGlow_;
    fs_utl::EnvironmentState environmentState_;
    EnvironmentPalette environmentPalette_;
    WeatherPaletteBank weatherPalettes_;
    WeatherPaletteLighting weatherPaletteLighting_;
    std::array<std::array<uint8_t, 33>, 256> lightShadeIndices_{ };
    double campaignHour_ = -1;
    double presentationTime_ = 0;
    double presentationExposure_ = 1.0 / 30;
    FlatLightKernel lightKernel_;
    FlatShadowKernel shadowKernel_;
    Palette lightPalette_{ };
    bool lightPaletteValid_ = false;
    int lightTint_ = -2;
    std::array<uint8_t, 32768> lightNearest_{ };
    std::unordered_map<uint32_t, uint8_t> lightRgb_;
    std::array<std::array<uint32_t, 33>, 256> lightShades_{ };
    bool debugPreviousTextInput_ = false;
    SDL_Rect viewportBeforeClip_{ };
    bool viewportActive_;
    int windowScale_ = 1;
    bool freeScaling_ = false;

    /*!
     * A texture that holds all cursors images.
     */
    SDL_Texture *pCursorTexture_;
    /*! A rect that identify the part of
     * the cursor surface for the current cursor.*/
    SDL_Rect cursor_rect_;
    /*! A flag that tells that cursor must be updated because
     the mouse has moved or the cursor has changed.*/
    bool update_cursor_;
    /*!
     * This field is a bit buffer storing the state of modifier buttons.
     * When a bit is set, that means a button is pressed.
     * See KeyMod enumeration to know all modifier buttons.
     */
    int keyModState_;
};

}

#endif
