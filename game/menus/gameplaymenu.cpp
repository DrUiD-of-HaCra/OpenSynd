/*
 *  FreeSynd - a remake of the classic Bullfrog game "Syndicate".
 *
 *   Copyright (C) 2005  Stuart Binge  <skbinge@gmail.com>
 *   Copyright (C) 2005  Joost Peters  <joostp@users.sourceforge.net>
 *   Copyright (C) 2006  Trent Waddington <qg@biodome.org>
 *   Copyright (C) 2006  Tarjei Knapstad <tarjei.knapstad@gmail.com>
 *   Copyright (C) 2007  Davor Ocelic <docelic@mail.inet.hr>
 *   Copyright (C) 2010, 2024-2025  Benoit Blancard <benblan@users.sourceforge.net>
 *   Copyright (C) 2010  Bohdan Stelmakh <chamel@users.sourceforge.net>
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

#include "fs-utils/debug/debug.h"
#include "gameplaymenu.h"
#include "version.h"
#include "mapviewbounds.h"
#include "fs-engine/events/default_events.h"
#include "missionkeys.h"

#include <cassert>
#include <cmath>

#include "fs-engine/gfx/animationmanager.h"
#include "fs-engine/appcontext.h"
#include "fs-engine/sound/musicmanager.h"
#include "fs-engine/sound/soundmanager.h"
#include "menus/gamemenuid.h"
#include "fs-engine/menus/fliplayer.h"
#include "fs-kernel/model/vehicle.h"
#include "fs-kernel/mgr/missionmanager.h"
#include "fs-kernel/model/shot.h"
#include "core/gamecontroller.h"
#include "core/gamesession.h"
#include "core/regionweather.h"
#include "core/sessionconfig.h"
#include "core/sessionstate.h"
#include <random>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

// The number of pixel of a scroll
const int SCROLL_STEP = 16;

const Point2D GameplayMenu::kMiniMapScreenPos = {0, 46 + 44 + 10 + 46 + 44 + 15 + 2 * 32 + 2};

//#define ANIM_PLUS_FRAME_VIEW

GameplayMenu::GameplayMenu(fs_eng::MenuManager *m) :
Menu(m, fs_game_menus::kMenuIdGameplay, fs_game_menus::kMenuIdDebrief),
tick_count_(0), last_animate_tick_(0),
last_motion_x_(320), last_motion_y_(240), drawHintYellowRect_(false),
hintTimer_(1200, false), hintColorTimer_(200, false), hintSpaceTimer_(500, false),
mission_(nullptr), selection_(), target_(nullptr),
mm_renderer_(kMiniMapScreenPos), warningTimer_(20000)
{
    cursorOnShow_ = kGameplayCursor;
    displayOriginPt_.x = 0;
    displayOriginPt_.y = 0;
    scroll_x_ = 0;
    scroll_y_ = 0;
    ipa_chng_.ipa_chng = -1;
    canPlayPoliceWarnSound_ = true;
}

/*!
 * Scroll the map horizontally.
 * Each map has a min and max value for the world origin coords and this
 * method moves that point between those limits. If scrolling hits the
 * map border, the scrolling is made along that border.
 * \return True is a scroll is made
 */
bool GameplayMenu::scrollOnX() {
    const auto previous = displayOriginPt_;
    displayOriginPt_ =
        clampMapCamera( displayOriginPt_.add( scroll_x_, 0 ), cameraZoom_.width( ), cameraZoom_.height( ),
                        mission_->get_map( )->width( ), mission_->get_map( )->height( ) );
    return previous.x != displayOriginPt_.x || previous.y != displayOriginPt_.y;
}

bool GameplayMenu::scrollOnY() {
    const auto previous = displayOriginPt_;
    displayOriginPt_ =
        clampMapCamera( displayOriginPt_.add( 0, scroll_y_ ), cameraZoom_.width( ), cameraZoom_.height( ),
                        mission_->get_map( )->width( ), mission_->get_map( )->height( ) );
    return previous.x != displayOriginPt_.x || previous.y != displayOriginPt_.y;
}

/*!
 * Initialize the screen position centered on the squad leader.
 */
void GameplayMenu::initWorldCoords()
{
    // get the leader position on the map
    fs_knl::PedInstance *p_leader = selection_.leader();
    fs_knl::TilePoint leaderPos(p_leader->tileX(),
                                p_leader->tileY(),
                                mission_->mmax_z_ + 1,
                                0, 0);
    Point2D start;
    mission_->get_map()->tileToScreenPoint(leaderPos, &start);
    start.x -= (fs_eng::kScreenWidth - 129) / 2;
    start.y -= fs_eng::kScreenHeight / 2;

    if (start.x < 0)
        start.x = 0;

    if (start.y < 0)
        start.y = 0;

    // Check if the position is within map borders
    fs_knl::TilePoint mpt = mission_->get_map()->screenToTilePoint(start.x, start.y);

    if (mpt.tx < mission_->minX())
        mpt.tx = mission_->minX();

    if (mpt.ty < mission_->minY())
        mpt.ty = mission_->minY();

    if (mpt.tx > mission_->maxX())
        mpt.tx = mission_->maxX();

    if (mpt.ty > mission_->maxY())
        mpt.ty = mission_->maxY();

    // recalculating new screen coords
    fs_knl::TilePoint newPoint(mpt.tx,
                                mpt.ty,
                                mission_->mmax_z_ + 1, 
                                0, 0);
    Point2D msp;
    mission_->get_map()->tileToScreenPoint(newPoint, &msp);
    displayOriginPt_.x = msp.x;
    displayOriginPt_.y = msp.y;
}

/*!
 * Called before the menu is first shown.
 * Place to do some initializing.
 */
bool GameplayMenu::handleBeforeShow() {
    mission_ = g_missionCtrl.mission();
    auto& tape = fs_utl::SessionTape::instance( );
    if ( mission_->isTestLevel( ) )
    {
        tape.finish( );
        tape.active = false;
    }
    registerSessionCommands( );
    if ( !mission_->isTestLevel( ) )
    {
        // Presentation randomness must not consume the campaign simulation RNG.
        static std::mt19937 weatherRandom( std::random_device{ }( ) );
        auto time = g_Session.currentTime( );
        auto& env = fs_utl::DebugConsole::instance( ).environment;
        env.weatherEffects = g_Ctx.weatherEnabled( );
        if ( g_Ctx.weatherEnabled( ) )
        {
            env.enabled = 1;
        }
        env.weather =
            region_weather::forMission( mission_->sourceMissionId( ), time.currentDay( ),
                                        std::uniform_int_distribution<uint32_t>( 0, 9 )( weatherRandom ) )
                .value_or( fs_utl::Weather::Original );
    }
    regionalWeather_ = fs_utl::DebugConsole::instance( ).environment.weather;
    mission_->start(g_gameCtrl.weaponManager());
    // init selection to the first selectable agent
    selection_.setSquad(mission_->getSquad());

    // init menu internal state
    panicGesture_ = { };
    selectionBoxPending_ = selectionBoxActive_ = false;
    stopShootingAfterTick_ = false;
    isButtonSelectAllPressed_ = false;
    initWorldCoords();

    // set graphic palette
    missionPalette_ = mission_->get_map()->getTileManager()->getPalette();
    g_SpriteMgr.setPalette(missionPalette_);

    highlightLeaderMarker();
    updateMarkersPosition();

    cameraZoom_ = { };
    // Init renderers
    map_renderer_.init(mission_, &selection_);
    mm_renderer_.init(mission_, mission_->getSquad()->hasScanner(), missionPalette_);
    centerMinimapOnLeader();
    isPlayerShooting_ = false;
    aimCursorLatched_ = false;

    // Register event handlers
    handleAgentDied_ = EventManager::listen<fs_knl::AgentDiedEvent>(this, &GameplayMenu::onAgentDiedEvent);
    handleWeaponSelected_ = EventManager::listen<fs_knl::ShootingWeaponSelectedEvent>(this, &GameplayMenu::onShootingWeaponSelectedEvent);
    handleAgentWarned_ = EventManager::listen<fs_knl::PoliceWarningEmittedEvent>(this, &GameplayMenu::onPoliceWarningEmittedEvent);
    handleMissionEnded_ = EventManager::listen<fs_knl::MissionEndedEvent>(this, &GameplayMenu::onMissionEndedEvent);

    // play game track
    g_MusicMgr.playSong(fs_eng::MusicManager::kMusicSongAssassinate, true);
    
    menu_manager_->resetSinceMouseDown();
    fs_utl::SimulationTime::instance( ).resetFraction( );
    tick_count_ = last_animate_tick_ = 0;
    warningTimer_.reset( );
    canPlayPoliceWarnSound_ = true;
    if ( tape.active && !tape.playing )
    {
        tape.append( "initial",
                     { mission_->sourceMissionId( ), mission_->sourcePaletteId( ),
                       int64_t( sessionStateHash( mission_ ) ), int64_t( sessionMapHash( mission_ ) ) } );
        std::ofstream manifest( tape.directory / "manifest.txt" );
        manifest << "OpenSynd command session schema 1\nVersion " << FS_VERSION_STRING << "\nBuild " << __DATE__ << " "
                 << __TIME__ << "\nMission " << mission_->sourceMissionId( ) << " palette "
                 << mission_->sourcePaletteId( )
                 << "\nRequires the same game data and compatible simulation code.\n"
                 << fs_utl::DebugConsole::instance( ).configurationSnapshot( );
    }

    return true;
}

#ifdef ANIM_PLUS_FRAME_VIEW
int qanim = 1959, qframe = 0;
#endif

bool GameplayMenu::handleTick(uint32_t elapsed)
{
    if ( processSessionRequest( ) )
    {
        return true;
    }
    if ( g_gameCtrl.hasTestLevelReload( ) )
    {
        handleLeave( );
        g_gameCtrl.applyTestLevelReload( );
        return handleBeforeShow( );
    }
    g_gameCtrl.updateTestLevelResetZone( );
    const bool replay = fs_utl::SessionTape::instance( ).playing;
    if ( paused_ || !g_System.acceptsCameraInput( ) || fs_utl::DebugConsole::instance( ).open )
    {
        panicGesture_ = { };
        if ( !g_System.acceptsCameraInput( ) || fs_utl::DebugConsole::instance( ).open )
        {
            selectionBoxPending_ = selectionBoxActive_ = false;
        }
    }
    else if ( !replay && panicGesture_.tick( elapsed ) == PanicGesture::Click )
    {
        dispatchPendingClick( );
    }
    if ( !mission_->isRunning( ) )
    {
        selectionBoxPending_ = selectionBoxActive_ = false;
    }
    Point2D direction = g_System.cameraPanDirection( );
    Point2D mouse;
    g_System.getMousePos( mouse );
    // Presentation bars extend the edge zones; do not clamp shared mouse
    // coordinates, as clicks in the bars must stay outside the game.
    if ( g_System.acceptsCameraInput( ) && g_System.hasMouseFocus( ) &&
         !fs_utl::DebugConsole::instance( ).open )
    {
        if ( !direction.x )
        {
            direction.x = mouse.x < 5 ? -1 : (mouse.x > fs_eng::kScreenWidth - 5 ? 1 : 0);
        }
        if ( !direction.y )
        {
            direction.y = mouse.y < 5 ? -1 : (mouse.y > fs_eng::kScreenHeight - 5 ? 1 : 0);
        }
    }
    if ( fs_utl::DebugConsole::instance( ).open )
    {
        direction = { 0, 0 };
    }
    const Point2D movement = cameraPan_.step( direction, elapsed, g_Ctx.cameraSpeed( ) );
    scroll_x_ = movement.x;
    scroll_y_ = movement.y;
    if ( scroll_x_ )
    {
        scrollOnX( );
    }
    if ( scroll_y_ )
    {
        scrollOnY( );
    }
    scroll_x_ = scroll_y_ = 0;
    const auto refreshHover = [&]( )
    {
        if ( g_System.acceptsCameraInput( ) && !fs_utl::DebugConsole::instance( ).open )
        {
            handleMouseMotion( mouse, 0 );
        }
    };
    if ( replay )
    {
        if ( (!paused_ || replayStepRequested_) && !fs_utl::DebugConsole::instance( ).open )
        {
            replaySessionTick( elapsed );
        }
        refreshHover( );
        return true;
    }
    if ( paused_ )
    {
        refreshHover( );
        return true;
    }
    // Only mission updates use scaled time; input, presentation and audio keep real time.
    elapsed = fs_utl::SimulationTime::instance( ).advance( elapsed );
    if ( elapsed == 0 )
    {
        refreshHover( );
        return true;
    }
    auto& tape = fs_utl::SessionTape::instance( );
    tape.append( "tick", { elapsed } );
    tape.inTick = true;
    advanceSessionSimulation( elapsed );
    tape.inTick = false;
    if ( tape.active && tape.error.empty( ) )
    {
        tape.append( "check", { int64_t( sessionStateHash( mission_ ) ) } );
    }
    refreshHover( );
    return true;
}

// Advance one simulation tick with the recorded timing.
void GameplayMenu::advanceSessionSimulation( uint32_t elapsed )
{
    tick_count_ += elapsed;
    map_renderer_.advanceTime( elapsed );

    if (mission_->isRunning()) {
        // Update stats
        mission_->stats()->incrMissionDuration(elapsed);
        mission_->checkObjectives();
    }

    if (!canPlayPoliceWarnSound_ && warningTimer_.update(elapsed)) {
        // wait an amount of time before allowing another warning
        canPlayPoliceWarnSound_ = true;
    }

    if (tick_count_ - last_animate_tick_ > 33) {
        uint32_t diff = tick_count_ - last_animate_tick_;
        last_animate_tick_ = tick_count_;

        mission_->handleTick(elapsed, diff);
        if ( stopShootingAfterTick_ )
        {
            stopShootingEvent( );
            stopShootingAfterTick_ = false;
        }

        updateMarkersPosition();
    }

    centerMinimapOnLeader( );
    mm_renderer_.handleTick(elapsed);

    updateIPALevelMeters(elapsed);

    updateMissionHint(elapsed);
}

void GameplayMenu::handleRender() {
    fs_utl::Telemetry::instance( ).renderScene(
        mission_->sourceMissionId( ), mission_->mapId( ), mission_->sourcePaletteId( ), displayOriginPt_.x,
        displayOriginPt_.y, 129 + cameraZoom_.width( ), cameraZoom_.height( ), cameraZoom_.scale( ) );
    if ( fs_utl::DebugConsole::instance( ).world )
    {
        auto world = mission_->debugWorldSnapshot( );
        world.name = "Unnamed map";
        for ( int i = 0; i < 50; ++i )
        {
            const auto& block = g_Session.getBlock( i );
            if ( block.mis_id == world.missionId )
            {
                world.name = getMessage( std::string( block.name ).substr( 1 ) );
                break;
            }
        }
        fs_utl::Telemetry::instance( ).world( std::move( world ) );
    }

    fs_utl::Telemetry::instance( ).mission( mission_->numPeds( ), mission_->numVehicles( ),
                                            mission_->numProjectiles( ) );
    {
        fs_utl::DebugScope scope( fs_utl::Metric::MapDraw );
        Point2D mapMouse;
        g_System.getMousePos( mapMouse );
        if ( g_System.beginMapView( 129 + cameraZoom_.width( ), cameraZoom_.height( ),
                                    cameraZoom_.scale( ) ) )
        {
            map_renderer_.render( displayOriginPt_, cameraZoom_, mapMouse );
            g_System.endMapView( );
            drawVehicleOccupancy( );
        }
    }
    if ( selectionBoxActive_ )
    {
        const int left = (std::min)( selectionBoxStart_.x, selectionBoxEnd_.x );
        const int top = (std::min)( selectionBoxStart_.y, selectionBoxEnd_.y );
        g_System.drawRect( { left, top }, std::abs( selectionBoxEnd_.x - selectionBoxStart_.x ) + 1,
                           std::abs( selectionBoxEnd_.y - selectionBoxStart_.y ) + 1,
                           menu_manager_->kMenuColorYellow );
    }
    fs_utl::DebugScope hud( fs_utl::Metric::HudDraw );
    g_System.drawRect({0,0}, 129, fs_eng::kScreenHeight, menu_manager_->kMenuColorBlack);
    agt_sel_renderer_.render(selection_, mission_->getSquad(), missionPalette_);
    drawSelectAllButton();
    drawMissionHint();
    drawWeaponSelectors();
    mm_renderer_.render(missionPalette_);
    if ( fs_utl::DebugConsole::instance( ).environment.clock )
    {
        auto label = map_renderer_.campaignTime( ).hudText( );
        if ( previewTime_ )
        {
            const auto hour = int( fs_utl::DebugConsole::instance( ).environment.hour );
            label = std::format( "{:02}:00", hour );
        }
        if ( previewTime_ || previewWeather_ )
        {
            label += " PREVIEW";
        }
        auto* font = getMenuFont( fs_eng::FontManager::SIZE_2 );
        const int width = font->textWidth( label.c_str( ) );
        const int height = font->textHeight( );
        g_System.drawFillRect( { 640 - width - 12, 4 }, width + 8, height + 6,
                               menu_manager_->kMenuColorBlack );
        font->drawText( 640 - width - 8, 7, label.c_str( ), true );
    }

    if ( paused_ && showPausePanel_ )
    {
        drawPausePanel();
    }

#ifdef _DEBUG
    // drawing of different sprites
//    g_SpriteMgr.sprite(9 * 40 + 1)->draw(0, 0, 0, false, true);
#if 0
    // 1601 == start of weapons icons for sidebar
    // 1621 == start of selected weapons icons for sidebar
    // 1748 == start of agent selectors for sidebar
    // 1772 == start of selected agent selectors for sidebar
    g_Screen.clear(1);
    int x = 0, y = 0, my = 0;
    for (int i = 1756; i < g_SpriteMgr.spriteCount(); i++) {
        Sprite *s = g_SpriteMgr.sprite(i);

        if (y + s->height() > GAME_SCREEN_HEIGHT) {
            printf("last sprite %i\n", i - 1);
            break;
        }

        if (x + s->width() > GAME_SCREEN_WIDTH) {
            x = 0;
            y += my;
            my = 0;
        }

        s->draw(x, y, 0);
        x += s->width();
        if (s->height() > my)
            my = s->height();
    }
#endif
    // this is used in combination with keys
#ifdef ANIM_PLUS_FRAME_VIEW
    g_SpriteMgr.drawFrame(qanim, qframe, 320, 200);
#endif
#endif

#ifdef FS_TRACK_FPS
    std::stringstream fpsText;
    static uint32_t current_time = 0;
    static uint32_t last_time = 0;
    static float fps = 0;
    static int frame = 0;

    current_time = g_System.getTicks();

    uint32_t elapsed = current_time - last_time;
    frame++;

    if (elapsed > 1000) {
        fps = (float) frame / ((float) elapsed / 1000.0f);
        frame = 0;
        last_time = current_time;
    }

    fpsText << "FPS: " << fps; 
    gameFont()->drawText(10, fs_eng::kScreenHeight - 15, fpsText.str().c_str(), menu_manager_->kMenuColorYellow);
#endif
}

void GameplayMenu::handleLeave()
{
    auto& tape = fs_utl::SessionTape::instance( );
    if ( !tape.playing )
    {
        tape.finish( );
        tape.active = false;
    }
    for ( const auto* name : { "debug.record", "debug.replay", "debug.replay.speed" } )
    {
        fs_utl::DebugConsole::instance( ).unregisterCommand( name );
    }
    g_System.setTargetReadiness( -1 );
    g_MusicMgr.stopCurrentSong();

    // Remove handlers to prevent events coming after the end of mission
    EventManager::remove_listener(handleAgentDied_);
    EventManager::remove_listener(handleWeaponSelected_);
    EventManager::remove_listener(handleAgentWarned_);
    EventManager::remove_listener(handleMissionEnded_);

    selectionBoxPending_ = selectionBoxActive_ = false;
    panicGesture_ = { };
    selection_.clear();
    inspectedVehicles_.clear( );
    vehicleInspectionRefresh_ = { };
    fs_utl::Telemetry::instance( ).clearWorld( );
    auto& env = fs_utl::DebugConsole::instance( ).environment;
    if ( previewTime_ )
    {
        env.sync = beforePreview_.sync;
        env.cycle = beforePreview_.cycle;
        env.hour = beforePreview_.hour;
        ++env.clockRevision;
        previewTime_ = 0;
    }
    if ( previewWeather_ )
    {
        env.weather = regionalWeather_;
        previewWeather_ = 0;
    }
    // A queued capture belongs to this mission, never a later mission/menu.
    fs_utl::DebugConsole::instance( ).execute( "debug.capture cancel" );

    fs_utl::SimulationTime::instance( ).resetFraction( );
    tick_count_ = 0;
    last_animate_tick_ = 0;
    last_motion_x_ = 320;
    last_motion_y_ = 240;
    displayOriginPt_.x = 0;
    displayOriginPt_.y = 0;
    target_ = NULL;
    mission_ = NULL;
    scroll_x_ = 0;
    scroll_y_ = 0;
    paused_ = false;
    showPausePanel_ = false;
    ipa_chng_.ipa_chng = -1;
}

// Handle wheel input at the supplied pointer position.
void GameplayMenu::mouseWheelEvent( Point2D point, int steps )
{
    if ( point.x < 129 || point.x >= 640 || point.y < 0 || point.y >= 400 || ipa_chng_.ipa_chng != -1 )
    {
        return;
    }
    selectionBoxPending_ = selectionBoxActive_ = false;
    panicGesture_ = { };
    cameraZoom_.change( steps, point, displayOriginPt_ );
    handleMouseMotion( point, 0 );
}

void GameplayMenu::handleMouseMotion(Point2D point, [[maybe_unused]] uint32_t state) {
    updateSelectionBox( point );
    last_motion_x_ = point.x;
    last_motion_y_ = point.y;
    // locking mouse motion on ipa change until mouseup is recieved
    if (ipa_chng_.ipa_chng != -1 && menu_manager_->isMouseDragged()) {
        fs_knl::PedInstance* p = mission_->getSquad( )->member( ipa_chng_.agent_used );
        if ( p && p->isAlive( ) )
        {
            uint8_t percent = agt_sel_renderer_.getPercentageAnyX(
                ipa_chng_.agent_used, point.x);

            setIPAFromAgent( ipa_chng_.agent_used, ( IPAStim::IPAType )ipa_chng_.ipa_chng, percent );
            return;
        } else
            ipa_chng_.ipa_chng = -1;
    }

    if (last_motion_x_ < 5) {
        scroll_x_ = - SCROLL_STEP;
    } else if (last_motion_x_ > fs_eng::kScreenWidth - 5) {
        scroll_x_ = SCROLL_STEP;
    }

    if (last_motion_y_ < 5) {
        scroll_y_ = - SCROLL_STEP;
    } else if (last_motion_y_ > fs_eng::kScreenHeight - 5) {
        scroll_y_ = SCROLL_STEP;
    }

    const bool inMap = point.x >= 129 && point.x < 640 && point.y >= 0 && point.y < 400;
    const auto mapPoint =
        cameraZoom_.mapPoint( point, displayOriginPt_, fs_utl::DebugConsole::instance( ).zoomStable != 0 );
    bool inrange = false;
    target_ = NULL;

    if ( inMap )
    {
        for (size_t i = mission_->getSquad()->size(); mission_ && i < mission_->numPeds(); ++i) {
            fs_knl::PedInstance *p = mission_->ped(i);
            if (p->isAlive() && p->isDrawable()) {
                Point2D scPt;
                mission_->get_map()->tileToScreenPoint(p->position(), &scPt);
                int px = scPt.x - 10;
                int py = scPt.y - (1 + p->tileZ()) * fs_eng::Tile::kTileHeight/3
                    - (p->offZ() * fs_eng::Tile::kTileHeight/3) / 128;

                if ( mapPoint.x - 129 + displayOriginPt_.x >= px && mapPoint.y + displayOriginPt_.y >= py &&
                     mapPoint.x - 129 + displayOriginPt_.x < px + 21 &&
                     mapPoint.y + displayOriginPt_.y < py + 34 )
                {
                    // mouse pointer is on the object, so it's the new target
                    target_ = p;
                    inrange = selection_.isTargetInRange(mission_, target_);
                    break;
                }
            }
        }

        for (size_t i = 0; mission_ && i < mission_->numVehicles(); ++i) {
            fs_knl::Vehicle *v = mission_->vehicle(i);
            // TrainHead cannot be selected to prevent player from putting agents in it
            if (v->isAlive() && v->getType() != fs_knl::Vehicle::kVehicleTypeTrainHead) {
                Point2D scPt;
                mission_->get_map()->tileToScreenPoint(v->position(), &scPt);
                int px = scPt.x - 20;
                int py = scPt.y - 10 - v->tileZ() * fs_eng::Tile::kTileHeight/3;

                if ( mapPoint.x - 129 + displayOriginPt_.x >= px && mapPoint.y + displayOriginPt_.y >= py &&
                     mapPoint.x - 129 + displayOriginPt_.x < px + 40 &&
                     mapPoint.y + displayOriginPt_.y < py + 32 )
                {
                    target_ = v;
                    inrange = selection_.isTargetInRange(mission_, target_);
                    break;
                }
            }
        }

        for (size_t i = 0; mission_ && i < mission_->numWeaponsOnGround(); ++i) {
            fs_knl::WeaponInstance *w = mission_->weaponOnGround(i);

            if (w->isDrawable()) {
                Point2D scPt;
                mission_->get_map()->tileToScreenPoint(w->position(), &scPt);
                int px = scPt.x - 10;
                int py = scPt.y + 4 - w->tileZ() * fs_eng::Tile::kTileHeight/3
                    - (w->offZ() * fs_eng::Tile::kTileHeight/3) / 128;

                if ( mapPoint.x - 129 + displayOriginPt_.x >= px && mapPoint.y + displayOriginPt_.y >= py &&
                     mapPoint.x - 129 + displayOriginPt_.x < px + 20 &&
                     mapPoint.y + displayOriginPt_.y < py + 15 )
                {
                    target_ = w;
                    break;
                }
            }
        }
#if 0
#ifdef _DEBUG
        for (int i = 0; mission_ && i < mission_->numStatics(); ++i) {
            Static *s = mission_->statics(i);

            if (s->map() != -1) {
                Point2D scPt;
                mission_->get_map()->tileToScreenPoint(w->position(), &scPt);
                int px = scPt.x - 10;
                int py = scPt.y + 4 - s->tileZ() * Tile::kTileHeight/3
                    - (s->offZ() * Tile::kTileHeight/3) / 128;

                if (x - 129 + displayOriginPt_.x >= px && y + displayOriginPt_.y >= py &&
                    x - 129 + displayOriginPt_.x < px + 20 && y + displayOriginPt_.y < py + 15)
                {
                    target_ = s;
                    break;
                }
            }
        }
#endif
#endif
    }

    g_System.setTargetReadiness(
        g_Ctx.cooldownRing( ) && selection_.leader( ) ? selection_.leader( )->shotReadiness( ) : -1.0 );
    if ( !g_Ctx.aimCursor( ) )
    {
        aimCursorLatched_ = false;
    }
    if ( g_Ctx.aimCursor( ) && inMap && (aimCursorLatched_ || isPlayerShooting_) )
    {
        if ( inrange )
        {
            g_System.useTargetRedCursor( );
        }
        else
        {
            g_System.useTargetCursor( );
        }
    }
    else if ( target_ )
    {
        if ( !g_Ctx.aimCursor( ) && (target_->is( fs_knl::MapObject::kNaturePed ) ||
                                      target_->is( fs_knl::MapObject::kNatureVehicle )) )
        {
            if (inrange)
                g_System.useTargetRedCursor();
            else
                g_System.useTargetCursor();
        } else if (target_->is(fs_knl::MapObject::kNatureWeapon)) {
            g_System.usePickupCursor();
        }
        else
        {
            g_System.usePointerCursor( );
        }
    }
    else if ( inMap )
    {
            g_System.usePointerCursor();
    } else {
            g_System.usePointerYellowCursor();
    }

    if ( !inMap && isPlayerShooting_ && !fs_utl::SessionTape::instance( ).playing )
    {
        stopShootingEvent();
    }

    if ( isPlayerShooting_ && !fs_utl::SessionTape::instance( ).playing )
    {
        // update direction for each shooting player
        fs_knl::WorldPoint aimedAtLocW;
        if (getAimedAt(point.x, point.y, &aimedAtLocW)) {
            for (SquadSelection::Iterator it = selection_.begin(); it != selection_.end(); ++it) {
                fs_knl::PedInstance *pAgent = *it;
                if (pAgent->isUsingWeapon()) {
                    // If ped is currently shooting
                    // then update the action with new shooting target
                    auto sessionCommand = selection_.recordCommand(
                        "aim", { pAgent->id( ), aimedAtLocW.x, aimedAtLocW.y, aimedAtLocW.z } );
                    pAgent->updateShootingTarget(aimedAtLocW);
                }
            }
        }
    }
}

bool GameplayMenu::handleMouseDown(Point2D point, int button)
{
    if ( fs_utl::SessionTape::instance( ).playing )
    {
        return true;
    }
    if ( button == kMouseLeftButton && g_Ctx.rtsSelection( ) && mission_->isRunning( ) && point.x >= 129 &&
         point.x < 640 && point.y >= 0 && point.y < 400 && !isPlayerShooting_ && !panicGesture_.active( ) )
    {
        selectionBoxPending_ = true;
        selectionBoxActive_ = false;
        selectionBoxAdd_ = g_System.isKeyModStatePressed( fs_eng::KMD_CTRL );
        selectionBoxStart_ = selectionBoxEnd_ = point;
        pendingClickPoint_ = point;
    }
    if ( paused_ )
    {
        return true;
    }
    if ( button == kMouseRightButton )
    {
        if ( stopShootingAfterTick_ )
        {
            auto sessionCommand = selection_.recordCommand( "release_cancel" );
        }
        stopShootingAfterTick_ = false;
    }

    if ( button == kMouseLeftButton || button == kMouseRightButton )
    {
        const auto result = panicGesture_.press( button );
        if ( result == PanicGesture::Panic )
        {
            selectionBoxPending_ = selectionBoxActive_ = false;
            enterPanicMode( point );
            ipa_chng_.ipa_chng = -1;
        }
        else if ( !panicGesture_.active( ) )
        {
            pendingClickPoint_ = point;
        }
        return true;
    }
    return dispatchMouseDown( point, button );
}

// Apply the panic gesture to the selected agents.
void GameplayMenu::enterPanicMode( Point2D point )
{
    if ( !mission_->isRunning( ) )
    {
        return;
    }
    stopShootingEvent( );
    selection_.preparePanicWeapons( );
    LOG( Log::k_FLG_GAME, "GameplayMenu", "enterPanicMode",
         ("Panic: selected=%zu, aim=(%d,%d)", selection_.size( ), point.x, point.y) )
    fs_knl::WorldPoint aim;
    if ( point.x >= 129 && getAimedAt( point.x, point.y, &aim ) )
    {
        for ( auto it = selection_.begin( ); it != selection_.end( ); ++it )
        {
            auto* ped = *it;
            auto* weapon = ped->selectedWeapon( );
            if ( ped->isAlive( ) && weapon && weapon->canShoot( ) )
            {
                auto sessionCommand =
                    selection_.recordCommand( "panic_shoot", { ped->id( ), aim.x, aim.y, aim.z } );
                ped->addActionShootAt( aim );
            }
        }
        isPlayerShooting_ = true;
        aimCursorLatched_ = g_Ctx.aimCursor( );
    }
}

// Translate a mouse press into a mission command.
bool GameplayMenu::dispatchMouseDown( Point2D point, int button )
{
    if ( paused_ || !mission_->isRunning( ) )
    {
        return true;
    }

    if (point.x < 129) {
        // Is control button pressed
        bool ctrl = g_System.isKeyModStatePressed(fs_eng::KMD_CTRL);

        // First check if player has clicked on agent selectors
        SelectorEvent selEvt;
        if (agt_sel_renderer_.hasClickedOnAgentSelector(point.x, point.y, selEvt)) {
            switch (selEvt.eventType) {
            case SelectorEvent::kSelectAgent:
                // Handle agent selection. Click on an agent changes selection
                // to it. If control key is pressed, add or removes agent from
                // current selection.
                selectAgent(selEvt.agentSlot, ctrl);
                break;
            case SelectorEvent::kSelectIpa:
                ipa_chng_.ipa_chng = static_cast<int8_t>( selEvt.IpaType );
                ipa_chng_.agent_used = selEvt.agentSlot;
                setIPAFromAgent( selEvt.agentSlot, selEvt.IpaType, selEvt.percentage );
                break;
            case SelectorEvent::kNone:
                break;
            }
        } else if (point.y >= 42 + 48 && point.y < 42 + 48 + 10) {
            // User clicked on the select all button
            selectAllAgents();
        }
        else if (point.y >= 2 + 46 + 44 + 10 + 46 + 44 + 15
                 && point.y < 2 + 46 + 44 + 10 + 46 + 44 + 15 + 64)
        {
            // user clicked on the weapon selector
            handleClickOnWeaponSelector(point, button);
        } else if ( point.y > kMiniMapScreenPos.y && button == kMouseLeftButton) {
            handleClickOnMinimap(point);
        }
    } else {
        // User clicked on the map
        handleClickOnMap(point, button);
    }

    return true;
}

/*!
 * The user has clicked on the weapon selector.
 * \param point Mouse coord
 * \param button Mouse button that was clicked
 */
void GameplayMenu::handleClickOnWeaponSelector(Point2D point, int button) {
    uint8_t w_num = static_cast<uint8_t>(((point.y - (2 + 46 + 44 + 10 + 46 + 44 + 15)) / 32) * 4
            + point.x / 32);
    fs_knl::PedInstance *pLeader = selection_.leader();
    if (pLeader->isAlive()) {
        bool is_ctrl = g_System.isKeyModStatePressed(fs_eng::KMD_CTRL);
        if (w_num < pLeader->numWeapons()) {
            if (button == kMouseLeftButton) {
                // Button 1 : selection/deselection of weapon for all selection
                handleWeaponSelection(w_num, is_ctrl);
            } else {
                // Button 3 : drop weapon from selected agent inventory
                auto sessionCommand = selection_.recordCommand( "drop", { w_num, is_ctrl } );
                pLeader->addActionPutdown(w_num, is_ctrl);
            }
        }
    }
}

// Apply the requested IPA percentage to the specified squad slot or its selected group.
void GameplayMenu::setIPAFromAgent( size_t slot, IPAStim::IPAType ipa_type, uint8_t percentage )
{
    selection_.setIPAFromAgent( slot, ipa_type, percentage );
}

void GameplayMenu::updateIPALevelMeters(uint32_t elapsed) {
    for (auto it = mission_->getSquad()->alive_begin(); it != mission_->getSquad()->alive_end(); ++it) {
        (*it)->updateAllIPA(elapsed);
    }
}

/*!
 * React to a click on the map
 * @param point Where the player clicked in screen coordinates
 * @param button The mouse button he clicked
 */
void GameplayMenu::handleClickOnMap(Point2D point, int button) {
    const auto mapPoint =
        cameraZoom_.mapPoint( point, displayOriginPt_, fs_utl::DebugConsole::instance( ).zoomStable != 0 );
    fs_knl::TilePoint mapPt = mission_->get_map( )->screenToTilePoint( displayOriginPt_.x + mapPoint.x - 129,
                                                                       displayOriginPt_.y + mapPoint.y );
#ifdef _DEBUG
    if (g_System.isKeyModStatePressed(fs_eng::KMD_ALT)) {
        printf("Tile x:%d, y:%d, z:%d, ox:%d, oy:%d\n",
            mapPt.tx, mapPt.ty, mapPt.tz, mapPt.ox, mapPt.oy);

        if (target_) {
            printf("   > target(%i) : %s\n",
                target_->id(), target_->natureName());
        }

        int tileid = mission_->get_map()->tileAt(mapPt.tx, mapPt.ty, mapPt.tz);
        printf("Tile id %d\n", tileid);
        return;
    }
#endif //_DEBUG

    bool ctrl = g_System.isKeyModStatePressed(fs_eng::KMD_CTRL);
    if (button == kMouseLeftButton) {
        if (target_) {
            aimCursorLatched_ = false;
            switch (target_->nature()) {
            case fs_knl::MapObject::kNatureWeapon:
                selection_.pickupWeapon(dynamic_cast<fs_knl::WeaponInstance *>(target_), ctrl);
                break;
            case fs_knl::MapObject::kNaturePed:
                selection_.followPed(dynamic_cast<fs_knl::PedInstance *>(target_));
                break;
            case fs_knl::MapObject::kNatureVehicle:
                selection_.enterOrLeaveVehicle(dynamic_cast<fs_knl::Vehicle *>(target_), ctrl);
                break;
            default:
                break;
            }
        }
        else
        {
            const auto requested = mapPt;
            if ( mission_->getWalkable( mapPt ) )
            {
                aimCursorLatched_ = false;
                selection_.moveTo( mapPt, ctrl );
            }
            else if ( selection_.moveVehiclesTo( requested, ctrl ) )
            {
                aimCursorLatched_ = false;
            }
        }
    } else if (button == kMouseRightButton) {
        auto* leader = selection_.leader( );
        if ( auto* car = dynamic_cast<fs_knl::GenericCar*>( target_ );
             car && leader && (!leader->selectedWeapon( ) || !leader->selectedWeapon( )->canShoot( )) )
        {
            selection_.hijackVehicle( car );
            return;
        }
        fs_knl::WorldPoint aimedAtLocW;
        if (getAimedAt(point.x, point.y, &aimedAtLocW)) {
            isPlayerShooting_ = true;
            aimCursorLatched_ = g_Ctx.aimCursor( );
            selection_.shootAt(aimedAtLocW);
        }
    }
}

/*!
 * User has clicked on the minimap. All selected agent go to destination.
 * Clicking on the minimap does not allow to shoot or to use objects.
 * \param point minimap coordinate
 */
void GameplayMenu::handleClickOnMinimap(Point2D point) {
    // convert minimap coordinate in map coordinate
    fs_knl::TilePoint pt = mm_renderer_.minimapToMapPoint(point.add(-kMiniMapScreenPos.x, -kMiniMapScreenPos.y));
    // The last visible pixel can extend past the last tile at a map edge.
    if ( pt.tx < 0 || pt.ty < 0 || pt.tx >= mission_->mmax_x_ || pt.ty >= mission_->mmax_y_ )
    {
        return;
    }
    // As minimap is flat, we can't see the height. So take the Z coordinate
    // of the leader as a reference
    pt.tz = selection_.leader()->tileZ();
    const auto requested = pt;
    if (mission_->getWalkableClosestByZ(pt))
    {
        // Destination is walkable so go
        aimCursorLatched_ = false;
        selection_.moveTo( pt, false, true );
    }
    else if ( selection_.moveVehiclesTo( requested, false, true ) )
    {
        aimCursorLatched_ = false;
    }
}

/*!
 * Set the point on the map the player is aiming at.
 * It depends on whether the player has clicked on a shootable target
 * or a point on the ground.
 * \param x mouse X coord on screen
 * \param y mouse Y coord on screen
 * \param pLocWToSet Finale location
 * \return True if location has been set.
 */
bool GameplayMenu::getAimedAt(int x, int y, fs_knl::WorldPoint *pLocWToSet) {
    const auto mapPoint =
        cameraZoom_.mapPoint( { x, y }, displayOriginPt_, fs_utl::DebugConsole::instance( ).zoomStable != 0 );
    bool locationSet = false;

    if (target_) {
        //  Player has aimed an object
        pLocWToSet->convertFromTilePoint(target_->position());
        // z is set to half the size of the object
        pLocWToSet->z += target_->sizeZ() >> 1;
        locationSet = true;
    } else {
        // Player is shooting on the ground
        fs_knl::TilePoint mapLocT = mission_->get_map( )->screenToTilePoint(
            displayOriginPt_.x + mapPoint.x - 129, displayOriginPt_.y + mapPoint.y );
        mapLocT.tz = 0;
        if (mission_->getShootableTile(&mapLocT)) {
            locationSet = true;
            pLocWToSet->convertFromTilePoint(mapLocT);
        }
    }

    return locationSet;
}

/*!
 *
 */
void GameplayMenu::stopShootingEvent()
{
    auto sessionCommand = selection_.recordCommand( "stop" );
    isPlayerShooting_ = false;
    for (SquadSelection::Iterator it = selection_.begin(); it != selection_.end(); ++it) {
        fs_knl::PedInstance *pAgent = *it;

        pAgent->stopShooting();
    }
}


void GameplayMenu::handleMouseUp([[maybe_unused]] Point2D point, int button)
{
    if ( fs_utl::SessionTape::instance( ).playing )
    {
        return;
    }
    updateSelectionBox( point );
    const auto result = panicGesture_.release( button );
    if ( button == kMouseLeftButton && selectionBoxPending_ )
    {
        if ( selectionBoxActive_ )
        {
            selectAgentsInBox( );
        }
        else if ( !paused_ && point.x >= 129 && point.x < 640 && point.y >= 0 && point.y < 400 )
        {
            dispatchMouseDown( pendingClickPoint_, button );
        }
        selectionBoxPending_ = selectionBoxActive_ = false;
        panicGesture_.takeClick( );
    }
    else if ( result == PanicGesture::Click && !paused_ )
    {
        dispatchPendingClick( );
    }
    ipa_chng_.ipa_chng = -1;

    if (button == kMouseRightButton && isPlayerShooting_) {
        stopShootingEvent();
        // A short click may release before AutomaticShootAction starts.
        stopShootingAfterTick_ = true;
        auto sessionCommand = selection_.recordCommand( "release" );
    }

}

// Deliver a deferred click once the gesture window closes.
void GameplayMenu::dispatchPendingClick( )
{
    const int button = panicGesture_.takeClick( );
    if ( button == kMouseLeftButton && selectionBoxPending_ )
    {
        return;
    }
    dispatchMouseDown( pendingClickPoint_, button );
}

// Update the rectangle used for drag selection.
void GameplayMenu::updateSelectionBox( Point2D point )
{
    if ( !selectionBoxPending_ )
    {
        return;
    }
    selectionBoxEnd_ = { std::clamp( point.x, 129, 639 ), std::clamp( point.y, 0, 399 ) };
    if ( std::abs( selectionBoxEnd_.x - selectionBoxStart_.x ) >= 5 ||
         std::abs( selectionBoxEnd_.y - selectionBoxStart_.y ) >= 5 )
    {
        selectionBoxActive_ = true;
    }
}

// Apply the drag rectangle to squad selection.
void GameplayMenu::selectAgentsInBox( )
{
    if ( !mission_->isRunning( ) )
    {
        return;
    }
    const auto shown = fs_utl::DebugConsole::instance( ).zoomStable
                           ? cameraZoom_.renderOrigin( displayOriginPt_ )
                           : displayOriginPt_;
    const int left = (std::min)( selectionBoxStart_.x, selectionBoxEnd_.x );
    const int right = (std::max)( selectionBoxStart_.x, selectionBoxEnd_.x );
    const int top = (std::min)( selectionBoxStart_.y, selectionBoxEnd_.y );
    const int bottom = (std::max)( selectionBoxStart_.y, selectionBoxEnd_.y );
    bool first = !selectionBoxAdd_;
    bool changed = false;
    for ( size_t i = 0; i < fs_knl::Squad::kMaxSlot; ++i )
    {
        auto* ped = mission_->getSquad( )->member( i );
        if ( !ped || !ped->isAlive( ) || !ped->isDrawable( ) || ped->inVehicle( ) )
        {
            continue;
        }
        Point2D p;
        mission_->get_map( )->tileToScreenPoint( ped->position( ), &p );
        // Centre of the same 21x34 hit area used by map hover, with height/oz.
        p.y -= (1 + ped->tileZ( )) * fs_eng::Tile::kTileHeight / 3 +
               (ped->offZ( ) * fs_eng::Tile::kTileHeight / 3) / 128;
        const double x = 129 + (p.x-shown.x) * cameraZoom_.scale( );
        const double y = (p.y + 16 - shown.y) * cameraZoom_.scale( );
        if ( x < left || x > right || y < top || y > bottom )
        {
            continue;
        }
        if ( first )
        {
            stopShootingEvent( );
            changed |= selection_.selectAgent( i, false );
            first = false;
        }
        else if ( !selection_.isAgentSelected( i ) )
        {
            changed |= selection_.selectAgent( i, true );
        }
    }
    if ( changed )
    {
        updateSelectAll( );
        centerMinimapOnLeader( );
        if ( mission_->numSfxObjects( ) >= 8 )
        {
            highlightLeaderMarker( );
        }
        g_SoundMgr.play( fs_eng::SPEECH_SELECTED );
    }
}

bool GameplayMenu::handleUnMappedKey(const fs_eng::FS_Key key) {
    if ( selectionBoxPending_ &&
         (key.keyCode == fs_eng::kKeyCode_Escape || key.keyCode == fs_eng::kKeyCode_Home) )
    {
        selectionBoxPending_ = selectionBoxActive_ = false;
        panicGesture_ = { };
        if ( key.keyCode == fs_eng::kKeyCode_Escape )
        {
            return true;
        }
    }
    if ( key.keyCode == fs_eng::kKeyCode_Home )
    {
        Point2D anchor;
        g_System.getMousePos( anchor );
        if ( anchor.x < 129 || anchor.x >= 640 || anchor.y < 0 || anchor.y >= 400 )
        {
            anchor = { 384, 200 };
        }
        cameraZoom_.change( 0, anchor, displayOriginPt_, true );
        cameraPan_ = { };
        handleMouseMotion( { last_motion_x_, last_motion_y_ }, 0 );
        return true;
    }
    bool consumed = true;
    if ( mission_->isTestLevel( ) && key.keyCode == fs_eng::kKeyCode_Escape )
    {
        EventManager::fire<QuitEvent>( );
        return true;
    }
    if ( mission_->isTestLevel( ) && !mission_->isRunning( ) && key.keyCode == fs_eng::kKeyCode_Space )
    {
        g_gameCtrl.testLevelCommand( "test.reset", { } );
        return true;
    }

    const bool shift = g_System.isKeyModStatePressed( fs_eng::KMD_SHIFT );
    if ( !shift && key.keyCode == fs_eng::kKeyCode_F1 )
    {
        g_SoundMgr.toggleSound( );
        return true;
    }
    if ( !shift && key.keyCode == fs_eng::kKeyCode_F2 )
    {
        g_MusicMgr.toggleMusic( );
        return true;
    }

    // Space toggles pause while running; after the result it still opens debrief.
    if ( key.keyCode == fs_eng::kKeyCode_P ||
         (key.keyCode == fs_eng::kKeyCode_Space && mission_->isRunning( )) )
    {
        paused_ = !paused_;
        showPausePanel_ = paused_ && key.keyCode == fs_eng::kKeyCode_P;
        Log::write( "INFO", "Game", paused_ ? "Game paused" : "Game resumed" );
        if (paused_) {
            if ( !fs_utl::SessionTape::instance( ).playing )
            {
                stopShootingEvent( );
            }
            g_MusicMgr.pause();
        } else {
            g_MusicMgr.resume();
        }
        return true;
    }

    if ( key.keyCode == fs_eng::kKeyCode_F )
    {
        centerCameraOnSelection( );
        return true;
    }

    if ( key.keyCode == fs_eng::kKeyCode_Home )
    {
        Point2D anchor{last_motion_x_, last_motion_y_};
        if ( anchor.x < 129 || anchor.x >= 640 || anchor.y < 0 || anchor.y >= 400 )
            anchor = {384, 200};
        panicGesture_ = { };
        cameraZoom_.change( 0, anchor, displayOriginPt_, true );
        selectionBoxActive_ = selectionBoxPending_ = false;
        handleMouseMotion( anchor, 0 );
        return true;
    }
    if ( key.keyCode == fs_eng::kKeyCode_T )
    {
        auto& env = fs_utl::DebugConsole::instance( ).environment;
        if ( !previewTime_ )
        {
            beforePreview_ = env;
        }
        constexpr double hours[]{ 0, 12, 19, 0 };
        previewTime_ = (previewTime_ + 1) % 4;
        env.sync = previewTime_ ? 0 : beforePreview_.sync;
        env.cycle = previewTime_ ? 0 : beforePreview_.cycle;
        env.hour = previewTime_ ? hours[previewTime_] : beforePreview_.hour;
        ++env.clockRevision;
        return true;
    }
    if ( key.keyCode == fs_eng::kKeyCode_W && g_Ctx.weatherEnabled( ) )
    {
        auto& env = fs_utl::DebugConsole::instance( ).environment;
        if ( !previewWeather_ )
        {
            regionalWeather_ = env.weather;
        }
        previewWeather_ = (previewWeather_ + 1) % 3;
        const fs_utl::Weather choices[]{ regionalWeather_, fs_utl::Weather::Clear, fs_utl::Weather::Rainy };
        env.weather = choices[previewWeather_];
        return true;
    }
    if ( fs_utl::SessionTape::instance( ).playing )
    {
        if ( key.keyCode == fs_eng::kKeyCode_Escape )
        {
            stopReplayRequested_ = true;
        }
        return true;
    }
    if (paused_)
        return true;

    bool ctrl = g_System.isKeyModStatePressed(fs_eng::KMD_CTRL);

    // SPACE is pressed when the mission failed or succeeded to return
    // to debrief menu
    if (key.keyCode == fs_eng::kKeyCode_Space) {
        if (mission_->completed() || mission_->failed()) {
            if (mission_->completed()) {
                // Display success animation
                menu_manager_->gotoMenu(fs_game_menus::kMenuIdFliSuccess);
            }
            else if (mission_->failed()) {
                menu_manager_->gotoMenu(fs_game_menus::kMenuIdFliFailedMission);
            }

            return true;
        }
    } else if (key.keyCode == fs_eng::kKeyCode_Escape) {
        if (mission_->isRunning()) {
            // Abort mission
            mission_->endWithStatus(fs_knl::Mission::kMissionStatusAborted);
        }
        // Display only the menu up animation
        menu_manager_->gotoMenu(fs_game_menus::kMenuIdFliMissionAborted);
        return true;
    }

    // Handle agent selection by numeric keys. Key 0 cycles between one agent
    // selection and all 4 agents.
    // Individual keys select the specified agent unless ctrl is pressed -
    // then they add/remove agent from current selection.
    if (key.keyCode == fs_eng::kKeyCode_0) {
        // This code is exactly the same as for clicking on "group-button"
        // as you can see above.
        selectAllAgents();
    }
    else if (key.keyCode == fs_eng::kKeyCode_1) {
        selectAgent(0, ctrl);
    }
    else if (key.keyCode == fs_eng::kKeyCode_2) {
        selectAgent(1, ctrl);
    }
    else if (key.keyCode == fs_eng::kKeyCode_3) {
        selectAgent(2, ctrl);
    }
    else if (key.keyCode == fs_eng::kKeyCode_4) {
        selectAgent(3, ctrl);
    } else if (key.keyCode == fs_eng::kKeyCode_Left) { // Scroll the map to the left
        scroll_x_ = -SCROLL_STEP;
    } else if (key.keyCode == fs_eng::kKeyCode_Right) { // Scroll the map to the right
        scroll_x_ = SCROLL_STEP;
    } else if (key.keyCode == fs_eng::kKeyCode_Up) { // Scroll the map to the top
        scroll_y_ = -SCROLL_STEP;
    } else if (key.keyCode == fs_eng::kKeyCode_Down) { // Scroll the map to the bottom
        scroll_y_ = SCROLL_STEP;
    }

#ifdef _DEBUG
    else if (key.keyCode == fs_eng::kKeyCode_F11) {
        auto sessionCommand =
            selection_.recordCommand( "end", { int( fs_knl::Mission::kMissionStatusCompleted ) } );
        mission_->endWithStatus(fs_knl::Mission::kMissionStatusCompleted);
        return true;
    } else if (key.keyCode == fs_eng::kKeyCode_F12) {
        auto sessionCommand =
            selection_.recordCommand( "end", { int( fs_knl::Mission::kMissionStatusFailed ) } );
        mission_->endWithStatus(fs_knl::Mission::kMissionStatusFailed);
        return true;
    }
#endif
    else if ( missionInventorySlot( key.keyCode, shift ) >= 0 )
    {
        // Those keys are direct access to inventory
        uint8_t weapon_idx = static_cast<uint8_t>( missionInventorySlot( key.keyCode, shift ) );
        handleWeaponSelection(weapon_idx, ctrl);
        return true;
    }
    else if ( (key.keyCode == fs_eng::kKeyCode_D) && ctrl && mission_->isRunning( ) )
    {
        selection_.selfDestructActive( mission_ );
    } else {
        consumed = false;
    }

#ifdef _DEBUG
#if 0
    static int sound_num = 20;
    if (key.unicode == 'i') {
     g_SoundMgr.play((snd::InGameSample)sound_num);
     printf("sn %i\n", sound_num);
     sound_num++;
     if (sound_num == 33)
         sound_num = 20;
    }
#endif

#if 0
    if (key == KEY_i)
        mission_->ped(0)->setTileY(mission_->ped(0)->tileY() - 1);

    if (key == KEY_k)
        mission_->ped(0)->setTileY(mission_->ped(0)->tileY() + 1);

    if (key == KEY_j)
        mission_->ped(0)->setTileX(mission_->ped(0)->tileX() - 1);

    if (key == KEY_l)
        mission_->ped(0)->setTileX(mission_->ped(0)->tileX() + 1);

    if (key == KEY_PAGEUP) {
        if (mission_->ped(0)->tileZ() < mission_->mmax_z_)
            mission_->ped(0)->setTileZ(mission_->ped(0)->tileZ() + 1);
    }

    if (key == KEY_PAGEDOWN) {
        if (mission_->ped(0)->tileZ() > 0)
            mission_->ped(0)->setTileZ(mission_->ped(0)->tileZ() - 1);
    }

    if (key == KEY_o) {
        mission_->ped(0)->setOffZ(mission_->ped(0)->offZ() + 8);
        if (mission_->ped(0)->tileZ() >= mission_->mmax_z_) {
            mission_->ped(0)->setTileZ(mission_->mmax_z_ - 1);
            mission_->ped(0)->setOffZ(127);
        }
    }

    if (key == KEY_p) {
        mission_->ped(0)->setOffZ(mission_->ped(0)->offZ() - 8);
        if (mission_->ped(0)->tileZ() < 0) {
            mission_->ped(0)->setTileZ(0);
            mission_->ped(0)->setOffZ(0);
        }
    }
    if (mission_->ped(0)->offZ() != 0)
        mission_->ped(0)->setVisZ(mission_->ped(0)->tileZ() - 1);
    else
        mission_->ped(0)->setVisZ(mission_->ped(0)->tileZ());

    printf("%i %i %i\n", mission_->ped(0)->tileX(), mission_->ped(0)->tileY(),
        mission_->ped(0)->tileZ());
#endif

#ifdef ANIM_PLUS_FRAME_VIEW
    // used to see animations by number + frame
    if (key.unicode == 'a') {
        qanim--;
        if (qanim < 0)
            qanim = 0;
    }

    if (key.unicode == 's') {
        qanim++;
        if (qanim > 1969)
            qanim = 1969;
    }

    if (key.unicode == 'q') {
        qanim -= 8;
        if (qanim < 0)
            qanim = 0;
    }

    if (key.unicode == 'w') {
        qanim += 8;
        if (qanim > 1969)
            qanim = 1969;
    }

    if (key.unicode == 'x') {
        qframe++;
        if (qframe > 30)
            qframe = 0;
    }

    if (key.unicode == 'z') {
        qframe--;
        if (qframe < 0)
            qframe = 0;
    }

    if (key.unicode == ' ')
        printf("qanim %i qframe %i\n", qanim, qframe);
#endif

#if 0
    // when directional pathfinding will be implemented this will be used
    // for tests
    if (key == KEY_t) {
        mission_->vehicle(0)->setDirection(
                mission_->vehicle(0)->direction() + 1);
    }

    if (key == KEY_y) {
        mission_->vehicle(0)->setDirection(
                mission_->vehicle(0)->direction() - 1);
    }
#endif

#endif //_DEBUG

    return consumed;
}


// Draw the inspected vehicle's occupants in seat order.
void GameplayMenu::drawVehicleOccupancy( )
{
    if ( !mission_ )
    {
        return;
    }
    auto* font = getMenuFont( fs_eng::FontManager::SIZE_1 );
    if ( !font )
    {
        return;
    }
    const auto now = std::chrono::steady_clock::now( );
    if ( inspectedVehicles_.size( ) != mission_->numVehicles( ) ||
         now - vehicleInspectionRefresh_ >= std::chrono::milliseconds( 200 ) )
    {
        inspectedVehicles_.assign( mission_->numVehicles( ), 0 );
        for ( size_t i = 0; i < mission_->numVehicles( ); ++i )
        {
            auto* car = dynamic_cast<fs_knl::GenericCar*>( mission_->vehicle( i ) );
            if ( !car || !car->isAlive( ) || !car->isDrawable( ) )
            {
                continue;
            }
            for ( size_t slot = 0; slot < fs_knl::Squad::kMaxSlot; ++slot )
            {
                if ( car->canInspectOccupants( mission_, mission_->getSquad( )->member( slot ) ) )
                {
                    inspectedVehicles_[i] = 1;
                    break;
                }
            }
        }
        vehicleInspectionRefresh_ = now;
    }
    const auto origin = fs_utl::DebugConsole::instance( ).zoomStable
                            ? cameraZoom_.renderOrigin( displayOriginPt_ )
                            : displayOriginPt_;
    const auto black = menu_manager_->kMenuColorBlack;
    const auto yellow = menu_manager_->kMenuColorYellow;
    const auto ourSlot = [&]( fs_knl::PedInstance* ped )
    {
        for ( size_t slot = 0; slot < fs_knl::Squad::kMaxSlot; ++slot )
        {
            if ( ped && mission_->getSquad( )->member( slot ) == ped )
            {
                return int( slot ) + 1;
            }
        }
        return 0;
    };
    const int cell = std::max( { 14, font->textWidth( "4", false ) + 6, font->textHeight( false ) + 4 } );
    const int side = cell * 2 + 1;
    for ( size_t i = 0; i < mission_->numVehicles( ); ++i )
    {
        auto* car = dynamic_cast<fs_knl::GenericCar*>( mission_->vehicle( i ) );
        if ( !car || !car->isAlive( ) || !car->isDrawable( ) ||
             (!inspectedVehicles_[i] && !car->containsOurAgents( )) )
        {
            continue;
        }
        Point2D projected;
        mission_->get_map( )->tileToScreenPoint( car->position( ), &projected );
        projected.x = 129 + int( std::floor( (projected.x-origin.x) * cameraZoom_.scale( ) ) );
        projected.y = int(
            std::floor( (projected.y - origin.y -
                          (car->tileZ( ) * 128 + car->offZ( )) * fs_eng::Tile::kTileHeight / (3*128) +
                          fs_eng::Tile::kTileHeight / 3) *
                        cameraZoom_.scale( ) ) );
        if ( projected.x < 129 || projected.x >= 640 || projected.y < 0 || projected.y >= 400 )
        {
            continue;
        }
        std::vector<fs_knl::PedInstance*> occupants;
        if ( car->getDriver( ) )
        {
            occupants.push_back( car->getDriver( ) );
        }
        for ( auto* ped : car->passengers( ) )
        {
            if ( ped != car->getDriver( ) )
            {
                occupants.push_back( ped );
            }
        }
        const int left = std::clamp( projected.x - side / 2, 132, 638 - side );
        const int top = std::clamp( projected.y - side - 16, 3, 398 - side );
        g_System.drawFillRect( { left, top }, side, side, black );
        g_System.drawRect( { left, top }, side, side, menu_manager_->kMenuColorGrey );
        g_System.drawVLine( { left + cell, top }, side, menu_manager_->kMenuColorGrey );
        g_System.drawHLine( { left, top + cell }, side, menu_manager_->kMenuColorGrey );
        for ( size_t seat = 0; seat < std::min( occupants.size( ), size_t{ 4 } ); ++seat )
        {
            auto* ped = occupants[seat];
            const int x = left + int( seat % 2 ) * cell + 1;
            const int y = top + int( seat / 2 ) * cell + 1;
            if ( const int slot = ourSlot( ped ) )
            {
                g_System.drawRect( { x, y }, cell - 1, cell - 1, yellow );
                const auto number = std::to_string( slot );
                font->drawText( x + (cell - 1 - font->textWidth( number, false )) / 2,
                                y + (cell - 1 - font->textHeight( false )) / 2, number, true, false );
            }
            else
            {
                fs_eng::FSColor color{ 128, 128, 128, 255 };
                if ( ped->type( ) == fs_knl::PedInstance::kPedTypeCivilian )
                {
                    color = { 240, 240, 240, 255 };
                }
                else if ( ped->type( ) == fs_knl::PedInstance::kPedTypePolice )
                {
                    color = { 48, 96, 240, 255 };
                }
                else if ( ped->type( ) == fs_knl::PedInstance::kPedTypeAgent )
                {
                    color = { 224, 40, 40, 255 };
                }
                g_System.drawFillRect( { x, y }, cell - 1, cell - 1, color );
            }
        }
    }
}

void GameplayMenu::drawSelectAllButton() {
    // 64x10
    if(isButtonSelectAllPressed_) {
        g_SpriteMgr.drawSprite(1792, {0, 46 + 44});
        g_SpriteMgr.drawSprite(1793, {64, 46 + 44});
    } else {
        g_SpriteMgr.drawSprite(1796, {0, 46 + 44});
        g_SpriteMgr.drawSprite(1797, {64, 46 + 44});
    }
}

/*!
 * Manage the animation of the hint display.
 * We either display the current action of the squad leader or
 * the mission's objective if mission is ongoing or a status
 * if mission has failed.
 * For objective/status, the font is blinking and there is 
 * a yellow box to accentuate the display
 * @param elapsed 
 */
void GameplayMenu::updateMissionHint(uint32_t elapsed) {
    drawHintYellowRect_ = false;
    hintTimer_.update(elapsed);

    if (hintTimer_.state()) {
        fs_knl::PedInstance *pLeader = selection_.leader();
        if (pLeader->hasDestination()) {
            hint_ = getMessage("HINT_GOING");
        } else {
            hint_ = getMessage("HINT_OBSERVING");
        }
        if (pLeader->wePickupWeapon()) {
            hint_ = getMessage("HINT_PICKUP_WEAPON");
        }
        if (pLeader->isState(fs_knl::PedInstance::pa_smHit)) {
            hint_ = getMessage("HINT_HIT_BY_BULLET");
        }
        hintColor_ = 14;
    } else {
        hintColorTimer_.update(elapsed);
        hintColor_ = hintColorTimer_.state() ? 0 : 11;

        if (mission_->isRunning()) {
            if (target_ && 
                    target_->nature() == fs_knl::MapObject::kNatureWeapon && 
                    target_->isDrawable()) {
                // The player is pointing to a weapon on ground -> display the name of weapon
                hint_ = static_cast<fs_knl::WeaponInstance *>(target_)->name();
                hintColor_ = hintColorTimer_.state() ? 14 : 11;
            } else {
                mission_->objectiveMsg(hint_);
                drawHintYellowRect_ = hintColorTimer_.state();
            }
        } else {
            hintSpaceTimer_.update(elapsed);
            if (hintSpaceTimer_.state()) { // When true, we display the press space message
                hint_ = getMessage("HINT_PRESS_SPACE");
            } else {
                if (mission_->failed()) {
                    hint_ = getMessage("HINT_MISSION_FAILED");
                } else {
                    hint_ = getMessage("HINT_MISSION_COMPLETE");
                }
            }
        }
    }
}

/*!
 * @brief 
 */
void GameplayMenu::drawMissionHint() {
    g_SpriteMgr.drawSprite(1798, {0, 46 + 44 + 10 + 46 + 44 - 1});
    g_SpriteMgr.drawSprite(1799, {64, 46 + 44 + 10 + 46 + 44 - 1});

    if (drawHintYellowRect_) {
        g_System.drawFillRect({0, 46 + 44 + 10 + 46 + 44}, 128, 12, menu_manager_->kMenuColorYellow);
    }

    int width = gameFont()->textWidth(hint_, false);
    int x = 64 - width / 2;
    fs_eng::FSColor aColor;
    menu_manager_->getColorFromMenuPalette(hintColor_, aColor);
    gameFont()->drawText(x, 46 + 44 + 10 + 46 + 44 + 2 - 1, hint_, aColor);
}

void GameplayMenu::drawPausePanel() {
    std::string str_paused = getMessage("GAME_PAUSED");
    fs_eng::MenuFont *font_used = getMenuFont(fs_eng::FontManager::SIZE_1);
    int txt_width = font_used->textWidth(str_paused);
    int txt_posx = fs_eng::kScreenWidth / 2 - txt_width / 2;
    int txt_height = font_used->textHeight(false);
    int txt_posy = fs_eng::kScreenHeight / 2 - txt_height / 2;

    g_System.drawFillRect({txt_posx - 10, txt_posy - 5},
        txt_width + 20, txt_height + 10, menu_manager_->kMenuColorBlack);
    fs_eng::FSColor aColor;
    menu_manager_->getColorFromMenuPalette(11, aColor);
    gameFont()->drawText(txt_posx, txt_posy, str_paused, aColor);
}

void GameplayMenu::drawWeaponSelectors() {
    fs_knl::PedInstance *p = NULL;

    p = selection_.leader();

    if (p) {
        bool draw_pw = true;
        for (uint8_t j = 0; j < 2; j++) {
            for (uint8_t i = 0; i < 4; i++) {
                fs_knl::WeaponInstance *wi = NULL;
                int s = 1601;
                // NOTE: weapon selectors can be drawn by drawFrame instead
                // of using current draw(), animations are folowing:
                // 285,286 empty selector :: 287 persuadatron 289
                // 291 pistol 293 :: 295 gauss gun 297 :: 299 shotgun 301
                // 303 uzi 305 :: 307 minigun 309 :: 311 laser gun 313
                // 315 flamer 317 :: 319 long range 321 :: 323 scanner 325
                // 327 medikit 329 :: 331 time bomb 333 :: 343 access card 345
                // 351 energy shield 353

                if (i + j * 4u < p->numWeapons()) {
                    wi = p->weapon(i + j * 4u);
                    s = wi->getClass()->selector();
                    if (p->selectedWeapon() && p->selectedWeapon() == wi)
                        s += 40;
                } else if (draw_pw) {
                    if (target_ && target_->nature() == fs_knl::MapObject::kNatureWeapon
                        && target_->isDrawable())
                    {
                        // player is pointing a weapon on the ground and there's space
                        // in the inventory to display its icon
                        wi = (fs_knl::WeaponInstance *)target_;
                        draw_pw = false;
                        s = wi->getClass()->selector() + 40;
                    }
                }

                g_SpriteMgr.drawSprite(s, {32 * i, 2 + 46 + 44 + 10 + 46 + 44 + 15 + j * 32});

                // draw ammo bars
                if (wi) {
                    int n;

                    if (!wi->usesAmmo())
                        continue;
                    if (wi->ammoCapacity() == 0)
                        n = 25;
                    else
                        n = 25 * wi->ammoRemaining() / wi->ammoCapacity();

                    g_System.drawFillRect({32 * i + 3, 46 + 44 + 10 + 46 + 44 + 15 + j * 32 + 23 + 2},
                        n, 5, menu_manager_->kMenuColorWhiteBlue);
                }
            }
        }
    } else {
        for (int j = 0; j < 2; j++)
            for (int i = 0; i < 4; i++) {
                int s = 1601;

                g_SpriteMgr.drawSprite(s, {32 * i, 2 + 46 + 44 + 10 + 46 + 44 + 15 + j * 32});
            }

    }
}

/*!
 * Select the given agent.
 * \param agentNo Agent id
 * \param addToGroup If true, agent is added to the current selection.
 * If not, the selection is emptied and filled with the new agent.
 */
void GameplayMenu::selectAgent(size_t agentNo, bool addToGroup) {
    // TODO: when agent deselected and he was shooting, he should stop
    if (selection_.selectAgent(agentNo, addToGroup)) {
        updateSelectAll();
        centerMinimapOnLeader();
        highlightLeaderMarker();
        g_SoundMgr.play(fs_eng::SPEECH_SELECTED);
    }
}

/*!
 * Selects all agents.
 * \param invert If true, selects only the agents that were not already
 * selected.
 */
void GameplayMenu::selectAllAgents() {
    bool prv_state = isButtonSelectAllPressed_;
    isButtonSelectAllPressed_ = !isButtonSelectAllPressed_;
    selection_.selectAllAgents(isButtonSelectAllPressed_);
    updateSelectAll();
    if (isButtonSelectAllPressed_ != prv_state) {
        g_SoundMgr.play(fs_eng::SPEECH_SELECTED);
    }
}

/*!
 * Make the current leader marker blinks.
 * All other agents not.
 */
void GameplayMenu::highlightLeaderMarker()
{
    for (size_t i = fs_knl::Squad::kSlot1; i < fs_knl::Squad::kMaxSlot; i++) {
        // draw animation only for leader
        //mission_->sfxObjects(4 + i)->setDrawAllFrames(selection_.getLeaderSlot() == i);
        //mission_->sfxObjects(4 + i)->playMainAnimation();
        if (selection_.getLeaderSlot() == i) {
            mission_->sfxObjects(4 + i)->playMainAnimation();
        } else {
            mission_->sfxObjects(4 + i)->resetAnimation();
        }
    }
}

/**
 * Updating position for visual markers for all agents.
 * \return void
 *
 */
void GameplayMenu::updateMarkersPosition() {
    for (size_t i = 0; i < fs_knl::Squad::kMaxSlot; i++) {
        if (mission_->sfxObjects(i + 4)->isDrawable()) {
            fs_knl::PedInstance *pAgent = mission_->getSquad()->member(i);
            if (pAgent != NULL && pAgent->isAlive()) {
                fs_knl::TilePoint agentPos = pAgent->position();
                agentPos.ox -= 16;
                agentPos.oz += 256;

                mission_->sfxObjects(i + 4)->setPosition(agentPos);
            }
        }
    }
}

/*!
 * This method checks among the squad to see if an agent died and deselects him.
 */
void GameplayMenu::updateSelectionForDeadAgent(fs_knl::PedInstance *pPed) {
    // Deselects dead agent
    selection_.deselectAgent(pPed);
    // hide dead agent's marker
    mission_->sfxObjects(pPed->id() + 4)->setDrawable(false);

    // if selection is empty after agent's death
    // selects the first selectable agent
    if (selection_.size() == 0) {
        for (size_t i = fs_knl::Squad::kSlot1; i < fs_knl::Squad::kMaxSlot; i++) {
            if (selection_.selectAgent(i, false)) {
                // Agent has been selected -> quit
                break;
            }
        }
    }

    // anyway updates markers
    highlightLeaderMarker();
    updateSelectAll();
}

/*!
 * Center the viewport on the selected living agents, including vehicle positions.
 */
void GameplayMenu::centerCameraOnSelection( )
{
    bool found = false;
    Point2D minimum{ };
    Point2D maximum{ };
    for ( auto it = selection_.begin( ); it != selection_.end( ); ++it )
    {
        auto* ped = *it;
        if ( !ped || !ped->isAlive( ) )
        {
            continue;
        }
        const auto& position = ped->inVehicle( ) ? ped->inVehicle( )->position( ) : ped->position( );
        Point2D point;
        mission_->get_map( )->tileToScreenPoint( position, &point );
        point.y -= (position.tz * 128 + position.oz) * fs_eng::Tile::kTileHeight / (3*128);
        point.y += fs_eng::Tile::kTileHeight / 3;
        if ( !found )
        {
            minimum = maximum = point;
            found = true;
        }
        else
        {
            minimum.x = (std::min)( minimum.x, point.x );
            minimum.y = (std::min)( minimum.y, point.y );
            maximum.x = (std::max)( maximum.x, point.x );
            maximum.y = (std::max)( maximum.y, point.y );
        }
    }
    if ( !found )
    {
        return;
    }
    displayOriginPt_.x = (std::max)( 0, (minimum.x+maximum.x) / 2 - cameraZoom_.width( ) / 2 );
    displayOriginPt_.y = (std::max)( 0, (minimum.y+maximum.y) / 2 - cameraZoom_.height( ) / 2 );
    cameraPan_ = { };
    scroll_x_ = scroll_y_ = 0;
}

// Update the minimap independently of the main camera.
void GameplayMenu::centerMinimapOnLeader() {
    if ( auto* agent = selection_.minimapAgent( ) )
    {
        mm_renderer_.centerOn( agent );
    }
}

/*!
 * Update the select all button's state
 */
void GameplayMenu::updateSelectAll() {
    uint8_t nbAgentAlive = 0;
    // count the number of remaining agents
    for (size_t indx = 0; indx < fs_knl::Squad::kMaxSlot; indx++) {
        fs_knl::PedInstance *pAgent = mission_->getSquad()->member(indx);
        if (pAgent && pAgent->isAlive()) {
            nbAgentAlive++;
        }
    }

    // if number of agents alive is the same as number of selected agents
    // then button is pressed.
    isButtonSelectAllPressed_ = ((nbAgentAlive == selection_.size()
        && nbAgentAlive != 0) || nbAgentAlive == 1);
}

/*!
 *
 */
void GameplayMenu::handleWeaponSelection(uint8_t selectorIndex, bool ctrl) {
    fs_knl::PedInstance *pLeader = selection_.leader();

    if (selectorIndex < pLeader->numWeapons()) {
        fs_knl::WeaponInstance *wi = pLeader->weapon(selectorIndex);
        if (pLeader->selectedWeapon() == wi) {
            // Player clicked on an already selected weapon -> deselect
            selection_.deselectWeaponOfSameCategory(wi->getClass());
        } else {
            selection_.selectWeaponFromLeader(selectorIndex, ctrl);
        }
    }
    g_SoundMgr.play(fs_eng::SPEECH_SELECTED);
}

/**
 * Method to intercept game events.
 */
void GameplayMenu::onPoliceWarningEmittedEvent([[maybe_unused]] fs_knl::PoliceWarningEmittedEvent *pEvt) {
    if (canPlayPoliceWarnSound_) {
        // warn
        g_SoundMgr.play(fs_eng::PUTDOWN_WEAPON);
        canPlayPoliceWarnSound_ = false;
    }
}

void GameplayMenu::onAgentDiedEvent(fs_knl::AgentDiedEvent *pEvt) {
    LOG(Log::k_FLG_GAME, "GameplayMenu", "onAgentDiedEvent", ("AgentDiedEvent received"))
    // checking agents, if all are dead -> mission failed
    if (mission_->getSquad()->isAllDead()) {
        mission_->endWithStatus(fs_knl::Mission::kMissionStatusFailed);
    }

    // Anyway update selection
    updateSelectionForDeadAgent(pEvt->pPed);
}

void GameplayMenu::onShootingWeaponSelectedEvent(fs_knl::ShootingWeaponSelectedEvent *pEvt) {
    if (pEvt->isSelected) {
        LOG(Log::k_FLG_GAME, "GameplayMenu", "onShootingWeaponSelectedEvent", ("shooting weapon was selected"))
        fs_knl::PedInstance *pPedSource = pEvt->pPed;
        mission_->addArmedPed(pPedSource);
        for (size_t i = 0; i < mission_->numPeds(); i++) {
            fs_knl::PedInstance *pPed = mission_->ped(i);
            if (pPed != pPedSource) {
                pPed->behaviour().handleBehaviourEvent(fs_knl::Behaviour::kBehvEvtWeaponOut, pPedSource);
            }
        }
    } else {
        LOG(Log::k_FLG_GAME, "GameplayMenu", "onShootingWeaponSelectedEvent", ("shooting weapon was deselected"))
        fs_knl::PedInstance *pPedSource = pEvt->pPed;
        mission_->removeArmedPed(pPedSource);
        for (size_t i = 0; i < mission_->numPeds(); i++) {
            fs_knl::PedInstance *pPed = mission_->ped(i);
            if (pPed != pPedSource) {
                pPed->behaviour().handleBehaviourEvent(fs_knl::Behaviour::kBehvEvtWeaponCleared, pPedSource);
            }
        }
    }
}

/*!
 * Call when receiving the event that tells the mission has ended.
 * @param pEvt MissionEndedEvent
 */
void GameplayMenu::onMissionEndedEvent(fs_knl::MissionEndedEvent *pEvt) {
    if (pEvt->status == fs_knl::Mission::kMissionStatusCompleted) {
        LOG(Log::k_FLG_GAME, "Mission", "endWithStatus()", ("Mission succeeded"));
        g_SoundMgr.play(fs_eng::SPEECH_MISSION_COMPLETED);
        g_MusicMgr.playSong(fs_eng::MusicManager::kMusicSongMissionCompleted);
    } else if (pEvt->status == fs_knl::Mission::kMissionStatusFailed) {
        LOG(Log::k_FLG_GAME, "Mission", "endWithStatus()", ("Mission failed"));
        g_SoundMgr.play(fs_eng::SPEECH_MISSION_FAILED);
        g_MusicMgr.playSong(fs_eng::MusicManager::kMusicSongMissionFailed);
    }
}
