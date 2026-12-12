#pragma once

#include <string>
#include "fs-engine/menus/menu.h"
#include "fs-engine/menus/menumanager.h"
#include "fs-engine/appcontext.h"
#include "fs-engine/system/system.h"
#include "fs-engine/sound/audio.h"
#include "menus/gamemenuid.h"

class SettingsMenu : public fs_eng::Menu
{
public:

    // Expose the settings available in the campaign review build.
    explicit SettingsMenu( fs_eng::MenuManager* manager )
        : Menu( manager, fs_game_menus::kMenuIdSettings, fs_game_menus::kMenuIdMain, true )
    {
        cursorOnShow_ = kMenuCursor;
        addStatic( 0, 40, 640, "SETTINGS", fs_eng::FontManager::SIZE_4, false );
        fullscreenButton_ = addOption( 170, 110, 340, 25, "", fs_eng::FontManager::SIZE_2 );
        scaleButton_ = addOption( 170, 150, 340, 25, "", fs_eng::FontManager::SIZE_2 );
        soundButton_ = addOption( 170, 190, 340, 25, "", fs_eng::FontManager::SIZE_2 );
        musicButton_ = addOption( 170, 230, 340, 25, "", fs_eng::FontManager::SIZE_2 );
        addStatic( 120, 280, 440, "DISPLAY: RESTART TO APPLY", fs_eng::FontManager::SIZE_1, false );
        addOption( 201, 330, 300, 25, "BACK", fs_eng::FontManager::SIZE_3, fs_game_menus::kMenuIdMain, true, false );
        refreshLabels( );
    }

    // Re-read the current preferences when returning to the screen.
    bool handleBeforeShow( ) override
    {
        refreshLabels( );
        return true;
    }

    // Save first, then apply audio so a failed save leaves the previous setting intact.
    void handleAction( const ActionDesc& action ) override
    {
        bool fullscreen = g_Ctx.isFullScreen( );
        int scale = g_Ctx.getWindowScale( );
        int sound = g_Ctx.getSoundVolume( );
        int music = g_Ctx.getMusicVolume( );
        if ( action.id == fullscreenButton_ )
        {
            fullscreen = !fullscreen;
        }
        else if ( action.id == scaleButton_ )
        {
            scale = scale >= 4 ? 1 : scale + 1;
        }
        else if ( action.id == soundButton_ )
        {
            sound = ((sound / 32 + 1) % 5) * 32;
        }
        else if ( action.id == musicButton_ )
        {
            music = ((music / 32 + 1) % 5) * 32;
        }
        else
        {
            return;
        }
        try
        {
            g_Ctx.updatePreferences( fullscreen, scale, sound, music );
            auto* audio = g_System.getAudio( );
            if ( audio && audio->isInitialized( ) )
            {
                audio->setSoundVolume( sound );
                audio->setMusicVolume( music );
            }
            error_.clear( );
        }
        catch ( const std::exception& )
        {
            error_ = "COULD NOT SAVE SETTING";
        }
        refreshLabels( );
    }

    // Keep write failures visible without leaving the settings screen.
    void handleRender( ) override
    {
        if ( !error_.empty( ) )
        {
            gameFont( )->drawText( 170, 370, error_.c_str( ), menu_manager_->kMenuColorYellow );
        }
    }

private:

    // Show persisted values instead of uncommitted selections.
    void refreshLabels( )
    {
        getOption( fullscreenButton_ )->setText( g_Ctx.isFullScreen( ) ? "FULLSCREEN: ON" : "FULLSCREEN: OFF", false );
        const auto scale = "WINDOW SCALE: " + std::to_string( g_Ctx.getWindowScale( ) ) + "X";
        const auto sound = "SOUND: " + std::to_string( g_Ctx.getSoundVolume( ) * 100 / 128 ) + "%";
        const auto music = "MUSIC: " + std::to_string( g_Ctx.getMusicVolume( ) * 100 / 128 ) + "%";
        getOption( scaleButton_ )->setText( scale.c_str( ), false );
        getOption( soundButton_ )->setText( sound.c_str( ), false );
        getOption( musicButton_ )->setText( music.c_str( ), false );
    }

    int fullscreenButton_;
    int scaleButton_;
    int soundButton_;
    int musicButton_;
    std::string error_;
};
