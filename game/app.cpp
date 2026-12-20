/*
 *  FreeSynd - a remake of the classic Bullfrog game "Syndicate".
 *
 *   Copyright (C) 2005  Stuart Binge  <skbinge@gmail.com>
 *   Copyright (C) 2005  Joost Peters  <joostp@users.sourceforge.net>
 *   Copyright (C) 2006  Trent Waddington <qg@biodome.org>
 *   Copyright (C) 2010  Bohdan Stelmakh <chamel@users.sourceforge.net> 
 *   Copyright (C) 2011  Joey Parrish  <joey.parrish@gmail.com>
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

#include "app.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#include <sys/stat.h>
#endif

#include <iostream>
#include <fstream>
#include <set>

#ifdef __APPLE__
// Carbon includes an AIFF header which conflicts with fliplayer.h
// So we will redefine ChunkHeader temporarily to work around that.
#define ChunkHeader CarbonChunkHeader
#include <Carbon/Carbon.h>
#undef ChunkHeader
#endif

#include "fs-utils/log/log.h"
#include "fs-utils/debug/debug.h"
#include "fs-utils/io/configfile.h"
#include "fs-utils/io/portablefile.h"
#include "menus/gamemenufactory.h"
#include "menus/gamemenuid.h"

GameCliParam::GameCliParam():startMission_(-1), cheatCodes_("") {}

namespace
{
struct CheatCommand
{
    const char* command;
    const char* code;
    const char* effect;
};
constexpr CheatCommand cheatCommands[] = {
    { "cheats.funds", "ROB A BANK", "Set campaign funds to 100000000" },
    { "cheats.replay", "DO IT AGAIN", "Enable replay of completed missions" },
    { "cheats.missions", "NUK THEM", "Unlock missions (agent resurrection is not implemented)" },
    { "cheats.top", "TO THE TOP", "Set funds and unlock missions" },
    { "cheats.cooper", "COOPER TEAM",
      "Replace roster, equip agents, unlock equipment and missions, set funds" },
    { "cheats.clock", "WATCH THE CLOCK", "Accelerate campaign time" },
    { "cheats.own", "OWN THEM", "Unavailable: country ownership cheat is not implemented" } };
}

void GameCliParam::addOptions(CLI::App &app) {
    auto* test = app.add_flag( "--test-level", testLevel_,
                               "Start directly in the generated test level, without menus." );
    auto* testLoad = app.add_flag( "--test-level-load", testLevelLoad_,
                                   "Start directly from test-level.save beside the executable." );
    test->excludes( testLoad );
    app.add_option("-m,--mission", startMission_, "Jump directly to the specified mission.")
        ->option_text( "<id>" )
        ->check( CLI::Range( 1, 50 ) )
        ->excludes( test )
        ->excludes( testLoad );
    app.add_option("-c,--cheat", cheatCodes_, "Set the list of cheatcodes separated by colon.")->option_text("<codes>");
}

App::App()
    : BaseApp(new GameMenuFactory()),
      game_ctlr_(std::make_unique<GameController>())
{
#ifdef _DEBUG
    debug_breakpoint_trigger_ = 0;
#endif
}

App::~App() {
}

/*!
 * Initialize application.
 * \param iniPath The path to the config file.
 * \return True if initialization is ok.
 */
bool App::doInitialize() {
    if (!game_ctlr_->initialize()) {
        return false;
    }
    for ( const auto& cheat : cheatCommands )
    {
        fs_utl::DebugConsole::instance( ).registerCommand(
            cheat.command, cheat.effect,
            [this, cheat]( const fs_utl::DebugConsole::Arguments& args ) -> std::string
            {
                if ( !args.empty( ) )
                {
                    throw std::invalid_argument( "This cheat takes no arguments" );
                }
                if ( fs_knl::MissionManager::singleton( ).mission( ) )
                {
                    throw std::invalid_argument( "Use campaign cheats outside an active mission" );
                }
                if ( std::string( cheat.code ) == "OWN THEM" )
                {
                    throw std::invalid_argument( cheat.effect );
                }
                game_ctlr_->setCheatCode( cheat.code );
                return cheat.effect;
            } );
    }
    // setting the cheat codes
    if (cliParam_.hasCheatCodes()) {
        std::string cheatCodes(cliParam_.getCheatCodes());
        char* cheats = cheatCodes.data( );
        char *token = strtok(cheats, ":");
        while ( token != NULL ) {
            LOG(Log::k_FLG_INFO, "Main", "main", ("Cheat code activated : %s", token))
            game_ctlr_->setCheatCode(token);
            token = strtok(NULL, ":");
        }
    }

    for ( const auto* command : { "test.save", "test.load", "test.reset", "test.ai", "test.reset_zone",
                                  "test.move", "test.shoot" } )
    {
        const std::string name( command );
        fs_utl::DebugConsole::instance( ).registerCommand(
            name,
            name +
                (name == "test.ai" || name == "test.reset_zone" ? " on|off"
                  : name == "test.move"                          ? " ID tileX tileY"
                  : name == "test.shoot"                         ? " shooterID targetID"
                                                                 : "") +
                ": test-level scenario command",
            [this, name]( const fs_utl::DebugConsole::Arguments& args )
            {
                return game_ctlr_->testLevelCommand( name, args );
            } );
    }
    if ( cliParam_.testLevel( ) && !game_ctlr_->startTestLevel( cliParam_.testLevelLoad( ) ) )
    {
        return false;
    }
    return true;
}

/*!
 * Destroy the application.
 */
void App::doDestroy() {
    for ( const auto* name : { "test.save", "test.load", "test.reset", "test.ai", "test.reset_zone",
                               "test.move", "test.shoot" } )
    {
        fs_utl::DebugConsole::instance( ).unregisterCommand( name );
    }
    for ( const auto& cheat : cheatCommands )
    {
        fs_utl::DebugConsole::instance( ).unregisterCommand( cheat.command );
    }
     game_ctlr_->destroy();
}

/*!
 * This method defines the application loop.
 * \param start_mission Mission id used to start the application in debug mode
 * In standard mode start_mission is always -1.
 */
/*!
 * This method returns the menu Id used to start the app.
 */
int App::getStartMenuId() {
    if ( cliParam_.testLevel( ) )
    {
        return fs_game_menus::kMenuIdGameplay;
    }
    if (cliParam_.getStartingMission() == -1) {
        if (context_->isPlayIntro()) {
            // Update intro flag so intro won't be played next time
            context_->updateIntroFlag();
            return fs_game_menus::kMenuIdFliIntro;
        } else {
            // play title before going to main menu
            return fs_game_menus::kMenuIdFliTitle;
        }
    }
    else {
        // Debug scenario : start directly with the brief menu
        // in the given mission
        // First, we find the block associated with the given
        // mission number
        for (uint8_t i = 0; i < 50; i++) {
            if (g_Session.getBlock(i).mis_id == cliParam_.getStartingMission()) {
                g_Session.setSelectedBlockId(i);
                break;
            }
        }
        // Then we go to the brief menu
        return fs_game_menus::kMenuIdBrief;
    }
}
