/*
 *  FreeSynd - a remake of the classic Bullfrog game "Syndicate".
 *
 *   Copyright (C) 2023-2025  Benoit Blancard <benblan@users.sourceforge.net>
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

#include "fs-engine/base_app.h"

#include <algorithm>
#include <format>
#include "fs-utils/debug/debug.h"

#include "fs-utils/log/log.h"
#include "fs-utils/io/file.h"

#include "fs-engine/events/event.h"
#include "fs-engine/events/default_events.h"
#include "fs-engine/gfx/animationloader.h"

#ifdef HAVE_SDL_MIXER

#include "mixer/sdlmixeraudio.h"
#endif // HAVE_SDL_MIXER

namespace fs_eng {

CliParam::CliParam() {
    disableSound_ = false;
}

int CliParam::parseCommandLine(int argc, char *argv[]) {
    CLI::App app;

    app.add_flag("-n,--nosound",disableSound_, "Disable sound");
    app.add_option("-i,--ini", iniPath_, "Specify the directory where to find the freesynd.ini config file.")->option_text("<path>");

    std::string desc = "Specify the directory where to find the user.conf file.";
    #ifdef _WIN32
    desc.append( " (default: %USERPROFILE%/.freesynd/user.conf; legacy folder retained by OpenSynd)" );
#else
    desc.append( " (default: $HOME/.freesynd/user.conf; legacy folder retained by OpenSynd)" );
#endif
    app.add_option("-u,--user", userConfPath_, desc)->option_text("<path>");

    app.add_option("-l,--log", logMask_, "Apply the specified log flags separated by colon.")->option_text("<flag>");
    // Add options from subclasses
    addOptions(app);

    try
	{
		app.parse(argc, argv);
	}
	catch (const CLI::ParseError& e)
	{
        app.exit(e);
        if(e.get_name() == "CallForHelp") {
			return -1;
        }
		return 1;
	}

    return 0;
}

BaseApp::BaseApp(MenuFactory *pMenuFactory)
    : context_(std::make_unique<AppContext>()),
      system_(System::createSystem()),
      animationManager_(),
      soundManager_(),
      music_(),
      menus_(pMenuFactory) {
    running_ = false;
}

// Release resources owned by the application.
BaseApp::~BaseApp( )
{
    auto& console = fs_utl::DebugConsole::instance( );
    console.unregisterVariable( "audio.sound_volume" );
    console.unregisterVariable( "audio.music_volume" );
    console.unregisterVariable( "video.max_fps" );
    console.unregisterVariable( "gameplay.experimental_ipa" );
    console.unregisterVariable( "gameplay.agent_observation" );
    console.unregisterVariable( "gameplay.aim_cursor" );
    console.unregisterVariable( "gameplay.cooldown_ring" );
    console.unregisterVariable( "gameplay.npc_flee_speed" );
    console.unregisterVariable( "gameplay.flying_bullets" );
    g_Ctx.unregisterBulletConsole( );
    console.unregisterVariable( "gameplay.experimental_chest" );
}

int BaseApp::run(int argc, char *argv[]) {
    //fs_eng::CliParam param;

    Log::initializeOnce( );
    int res = getCliParam().parseCommandLine(argc, argv);
    if ( res == -1) { // help
        return 0;
    } else if (res == 1) {
        return 1;
    }

    // Initialize log
    Log::setMask( getCliParam( ).getLogMask( ) );

    LOG(Log::k_FLG_INFO, "Main", "main", ("----- Initializing application..."))
    if (initialize()) {
        LOG(Log::k_FLG_INFO, "Main", "main", ("----- Initializing application completed"))
        const auto startupResult = fs_utl::DebugConsole::instance( ).executeStartupScript( );
        if ( !startupResult.empty( ) )
        {
            Log::write( startupResult.starts_with( "ERROR:" ) ? "ERROR" : "INFO", "Console", startupResult );
        }
        LOG(Log::k_FLG_INFO, "Main", "main", ("----- Starting game loop"))
        res = run();
    } else {
        res = 1;
        LOG(Log::k_FLG_INFO, "Main", "main", ("----- Initializing application failed"))
    }

    return res;
}

bool BaseApp::initialize() {
    try {
        LOG(Log::k_FLG_INFO, "BaseApp", "initialize", ("App initialization started..."))
        const CliParam& param = getCliParam();
        context_->readConfiguration(param.getIniPath(), param.getUserConfDir());
        std::filesystem::path profile;
        fs_utl::File::getUserConfFullPath( profile );
        fs_utl::DebugConsole::instance( ).setStorageDirectory( profile.parent_path( ) / "console" );

        if (context_->isTestFiles()) {
            if (!fs_utl::File::testOriginalData()) {
                throw InitializationFailedException("Original files are not correct. Check logs for details");
            }
            // do not tests files from now
            context_->deactivateTestFlag();
        }

        system_->initialize( context_->isFullScreen( ), context_->getWindowScale( ),
                             context_->isFreeScaling( ), context_->getWindowWidth( ),
                             context_->getWindowHeight( ) );

        menus_.initialize(isLoadIntroResources());

        // TODO : add a parameter somewhere to load custom files
        OriginalFilesAnimationLoader loader;
        loader.loadAnimations(animationManager_);
        animationManager_.checkLoadIsOk();

        soundManager_.initialize(system_->getAudio(), param.isSoundDisabled(), isLoadIntroResources());

        music_.initialize(param.isSoundDisabled(), system_->getAudio());
        if ( system_->getAudio( )->isInitialized( ) )
        {
            music_.setVolume( context_->getMusicVolume( ) );
        }

        auto& console = fs_utl::DebugConsole::instance( );
        console.registerVariable(
            "gameplay.experimental_chest",
            "Provisional FreeSynd Chest protection/regeneration, 0/1 (session only)",
            []
            {
                return g_Ctx.experimentalChest( ) ? "1" : "0";
            },
            []( const std::string& value )
            {
                g_Ctx.setExperimentalChest( fs_utl::DebugInteger( value, 0, 1 ) != 0 );
            } );
        console.registerVariable(
            "gameplay.experimental_ipa", "Provisional FreeSynd IPA model, 0/1 (session only)",
            []
            {
                return g_Ctx.experimentalIPA( ) ? "1" : "0";
            },
            []( const std::string& value )
            {
                g_Ctx.setExperimentalIPA( fs_utl::DebugInteger( value, 0, 1 ) != 0 );
            } );
        console.registerVariable(
            "gameplay.agent_observation", "Idle agents watch visible priority targets, 0/1 (session only)",
            []
            {
                return g_Ctx.agentObservation( ) ? "1" : "0";
            },
            []( const std::string& value )
            {
                g_Ctx.setAgentObservation( fs_utl::DebugInteger( value, 0, 1 ) != 0 );
            } );
        console.registerVariable(
            "gameplay.aim_cursor", "Sticky aim cursor until next movement order, 0/1 (session only)",
            []
            {
                return g_Ctx.aimCursor( ) ? "1" : "0";
            },
            []( const std::string& value )
            {
                g_Ctx.setAimCursor( fs_utl::DebugInteger( value, 0, 1 ) != 0 );
            } );
        console.registerVariable(
            "gameplay.cooldown_ring", "Cooldown ring with fade when ready, 0/1 (session only)",
            []
            {
                return g_Ctx.cooldownRing( ) ? "1" : "0";
            },
            []( const std::string& value )
            {
                g_Ctx.setCooldownRing( fs_utl::DebugInteger( value, 0, 1 ) != 0 );
            } );
        console.registerVariable(
            "gameplay.npc_flee_speed", "NPC flee speed 100..500 percent (default 250, session only)",
            []
            {
                return std::to_string( g_Ctx.npcFleeSpeed( ) );
            },
            []( const std::string& value )
            {
                g_Ctx.setNpcFleeSpeed( fs_utl::DebugInteger( value, 100, 500 ) );
            } );
        console.registerVariable(
            "gameplay.flying_bullets", "Fast bullet flight with damage on contact, 0/1 (session only)",
            []
            {
                return g_Ctx.flyingBullets( ) ? "1" : "0";
            },
            []( const std::string& value )
            {
                g_Ctx.setFlyingBullets( fs_utl::DebugInteger( value, 0, 1 ) != 0 );
            } );
        g_Ctx.registerBulletConsole( );
        console.registerVariable(
            "video.max_fps", "Frame limit 1..240 FPS (default 30, session only)",
            [this]
            {
                return std::to_string( frameLimiter_.fps( ) );
            },
            [this]( const std::string& value )
            {
                frameLimiter_.setFps( fs_utl::DebugInteger( value, 1, 240 ) );
            } );
        console.registerVariable(
            "audio.sound_volume", "Sound volume 0..128",
            [this]
            {
                return std::to_string( soundManager_.getVolume( ) );
            },
            [this]( const std::string& value )
            {
                soundManager_.setVolume( fs_utl::DebugInteger( value, 0, 128 ) );
            } );
        console.registerVariable(
            "audio.music_volume", "Music volume 0..128",
            [this]
            {
                return std::to_string( music_.getVolume( ) );
            },
            [this]( const std::string& value )
            {
                music_.setVolume( fs_utl::DebugInteger( value, 0, 128 ) );
            } );
        bool resInit = doInitialize();
        if (resInit) {
            LOG(Log::k_FLG_INFO, "BaseApp", "initialize", ("App initialized with success"))
        }

        EventManager::listen<QuitEvent>(this, &BaseApp::onQuitHandler);

        return resInit;
    } catch (InitializationFailedException &e) {
        g_System.showError(e.what());
        return false;
    }
}

/*!
 * By default we load intro resources 
 * @return 
 */
bool BaseApp::isLoadIntroResources() {
    return context_->isPlayIntro();
}

void BaseApp::destroy() {
    menus_.destroy();

    doDestroy();

    // Logger stays alive through resource destructors; the entry point closes it.
}

void BaseApp::doDestroy() {}

/*!
 * This method defines the application loop.
 * \param start_mission Mission id used to start the application in debug mode
 * In standard mode start_mission is always -1.
 */
int BaseApp::run() {

#if 0
    system_->updateScreen();
    int nx = 0, ny = 0, my = 0;
    for (int i = 0; i < tabSize / 6; i++) {
        Sprite *s = menu_sprites_.sprite(i);
        if (nx + s->width() >= Screen::kScreenWidth) {
            nx = 0;
            ny += my;
            my = 0;
        }
        if (ny + s->height() > Screen::kScreenHeight)
            break;
        s->draw(nx, ny, 0);
        system_->updateScreen();
        nx += s->width();
        if (s->height() > my)
            my = s->height();
    }

    waitForKeyPress();
    exit(1);
#endif

    // Let the concrete app decide what menu to start with
    menus_.gotoMenu(getStartMenuId());

    running_ = true;
    uint32_t lasttick = system_->getTicks();
    frameLimiter_.reset( );
    auto& telemetry = fs_utl::Telemetry::instance( );
    telemetry.start( );
    while (running_) {
        uint32_t curtick = system_->getTicks();
        uint32_t diff_ticks = curtick - lasttick;
        {
            fs_utl::DebugScope logic( fs_utl::Metric::Logic );
            fs_utl::DebugScope input( fs_utl::Metric::Input );
            menus_.updtSinceMouseDown( diff_ticks );
            FS_Event fsEvt;
            while ( system_->pumpEvents( fsEvt ) )
            {
                menus_.handleEvent( fsEvt );
            }
        }
        if ( !running_ )
        {
            break;
        }
        const auto delay = frameLimiter_.delayMilliseconds( );
        if ( delay > 0 )
        {
            fs_utl::DebugScope idle( fs_utl::Metric::Idle );
            // Keep input responsive even with a low console-selected FPS limit.
            system_->delay( std::min( delay, uint32_t{ 30 } ) );
            continue;
        }
        frameLimiter_.beginFrame( );
        {
            fs_utl::DebugScope render( fs_utl::Metric::Render );
            system_->clearScreen( );
        }
        {
            fs_utl::DebugScope logic( fs_utl::Metric::Logic );
            menus_.handleTick( diff_ticks );
        }
        {
            fs_utl::DebugScope render( fs_utl::Metric::Render );
            menus_.renderMenu( );
        }
        lasttick = curtick;
        system_->updateScreen();
        telemetry.endFrame( );
    }

    return 0;
}

void BaseApp::waitForKeyPress() {

    while (isRunning()) {
        // small pause while waiting for key, also mouse event
        system_->delay(20);
        FS_Event fsEvt;
        while(system_->pumpEvents(fsEvt)) {
            menus_.handleEvent(fsEvt);
        }
    }
}

void BaseApp::onQuitHandler([[maybe_unused]] QuitEvent *evt) {
    LOG(Log::k_FLG_INFO, "BaseApp", "onQuitHandler", ("Received Quit Evt : quitting"))
    context_->updateSoundVolume(soundManager_.getVolume());
    running_ = false;
}

}
