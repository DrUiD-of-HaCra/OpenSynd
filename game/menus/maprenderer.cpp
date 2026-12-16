/*
 *  FreeSynd - a remake of the classic Bullfrog game "Syndicate".
 *
 *   Copyright (C) 2005  Stuart Binge  <skbinge@gmail.com>
 *   Copyright (C) 2005  Joost Peters  <joostp@users.sourceforge.net>
 *   Copyright (C) 2006  Trent Waddington <qg@biodome.org>
 *   Copyright (C) 2006  Tarjei Knapstad <tarjei.knapstad@gmail.com>
 *   Copyright (C) 2010  Bohdan Stelmakh <chamel@users.sourceforge.net>
 *   Copyright (C) 2013, 2024-2025  Benoit Blancard <benblan@users.sourceforge.net>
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

#include "menus/maprenderer.h"
#include "menus/mapviewbounds.h"
#include "core/gamesession.h"

#include "fs-engine/gfx/tilemanager.h"
#include "fs-engine/gfx/emissive.h"
#include "fs-engine/gfx/lightdebug.h"

#include "fs-engine/gfx/foreground.h"
#include "fs-engine/appcontext.h"
#include <optional>
#include "fs-engine/system/system.h"
#include "fs-kernel/model/mission.h"
#include "fs-kernel/model/vehicle.h"
#include "fs-kernel/model/squad.h"
#include "fs-kernel/mgr/agentmanager.h"

#include "menus/squadselection.h"
#include "fs-engine/gfx/scenelighting.h"
#include "fs-utils/log/log.h"
#include <sstream>
#include <format>
#include <algorithm>
#include <cstdlib>
#include <cstdio>
#include "fs-engine/config.h"

const int MapRenderer::kGameplayPanelWidth = 129;

void MapRenderer::init(fs_knl::Mission *pMission, SquadSelection *pSelection) {
    shadowCache_.clear( );
    shadowNeeded_.clear( );
    pMission_ = pMission;
    pMap_ = pMission->get_map();
    pSelection_ = pSelection;
    campaignStart_ = g_Session.currentTime( );
    visualMs_ = lastVisualMs_ = 0;
    exposure_ = 1.0 / 30;
    foregroundStrength_.fill( 0 );
    foregroundOccluded_.fill( false );
    foregroundTime_ = std::chrono::steady_clock::now( );
}

/**
 * Draw tiles and map objects.
 */
fs_knl::GameTime MapRenderer::campaignTime( ) const
{
    return campaignStart_.projected( pMission_->stats( )->missionDuration( ) );
}

// Draw the visible map and its mission objects.
void MapRenderer::render( const Point2D& requestedViewport, const fs_eng::CameraZoom& zoom )
{
    static const bool reportTime = std::getenv( "OPENSYND_MAP_TIMING" ) != nullptr;
    const auto started = reportTime ? std::chrono::steady_clock::now( ) : std::chrono::steady_clock::time_point{ };
    viewWidth_ = 129 + zoom.width( );
    viewHeight_ = zoom.height( );
    auto& console = fs_eng::SceneLighting::instance( );
    const auto viewport = zoom.renderOrigin( requestedViewport );
    g_System.setMapOrigin( viewport );
    lightSampling_.step = console.lights.screenSpace && zoom.scale( ) == 0.5 ? 2 : 1;
    lightWidth_ = lightSampling_.width( viewWidth_ );
    lightHeight_ = lightSampling_.height( viewHeight_ );
    const bool lighting =
        (console.lights.enabled || console.environment.enabled) && g_System.beginFlatLighting( );
    if ( visualMs_ != lastVisualMs_ )
    {
        exposure_ = std::clamp( (visualMs_-lastVisualMs_) / 1000.0, 0.001, 0.1 );
    }
    lastVisualMs_ = visualMs_;
    g_System.setPresentationTime( visualMs_ / 1000.0, exposure_ );
    g_System.setCampaignHour( campaignTime( ).fractionalHour( ) );
    const auto environment = g_System.sampleEnvironment( );
    const bool artificialLights = environment.artificialLights( console.lights.dayAuto != 0 );
    std::optional<fs_eng::EmissionFrame> emissions;
    if ( lighting && console.lights.enabled && console.lights.emissive )
    {
        emissions.emplace( lightWidth_, lightHeight_, visualMs_ / 1000.0, exposure_,
                           console.lights.flicker != 0, console.lights.local != 0, console.lights.glow != 0,
                           console.lights.baked != 0, lightSampling_ );
    }
    if ( emissions )
    {
        emissions->sceneryLights = artificialLights;
        emissions->sceneryStrength = environment.artificialLightStrength( console.lights.dayAuto != 0 );
    }
    std::vector<fs_eng::FlatLightReceiver> receivers;
    if ( lighting &&
         (console.lights.shadows || emissions || console.environment.enabled) )
    {
        receivers.resize( size_t( lightWidth_ ) * lightHeight_ );
    }

    // TODO: list of bugs to fix in rendering
    //  - Some advert panels lack a corner
    const auto bounds = MapViewBounds::visible( viewport, zoom.width( ), viewHeight_, pMap_->maxX( ),
                                                pMap_->maxY( ), pMap_->maxZ( ) );

    DEBUG_SPEED_INIT
    {

        listObjectsToDraw( viewport );
    }
    const int cmx = viewport.x - kGameplayPanelWidth;
    std::optional<fs_eng::ForegroundFrame> foreground;
    if ( g_Ctx.foregroundCutout( ) )
    {
        foreground.emplace( );
        foreground->originX = viewport.x - 129;
        foreground->originY = viewport.y;
        const auto now = std::chrono::steady_clock::now( );
        const double step =
            std::clamp( std::chrono::duration<double>( now - foregroundTime_ ).count( ), 0.0, 0.1 ) / 0.15;
        foregroundTime_ = now;
        for ( int slot = 0; slot < 4; ++slot )
        {
            auto* ped = pMission_->getSquad( )->member( slot );
            if ( !ped || ped->isDead( ) || ped->isInVehicle( ) || !ped->isDrawable( ) )
            {
                foregroundStrength_[slot] = 0;
                continue;
            }
            foregroundStrength_[slot] = std::clamp(
                foregroundStrength_[slot] + (foregroundOccluded_[slot] ? step : -step), 0.0, 1.0 );
            foreground->agents[slot].strength = foregroundStrength_[slot];
        }
    }
    // Same painter order as before: increasing x+y+z, descending z,
    // then increasing x along a diagonal. Bounds cover all four corners.
    {

        for ( int key = bounds.minX + bounds.minY; key <= bounds.maxX + bounds.maxY + pMap_->maxZ( ) + 1;
              ++key )
        {
            for ( int tile_z = pMap_->maxZ( ) + 1; tile_z >= 0; --tile_z )
            {
                const int sum = key - tile_z;
                const int firstX = std::max( bounds.minX, sum - bounds.maxY );
                const int lastX = std::min( bounds.maxX, sum - bounds.minY );
                for ( int tile_x = firstX; tile_x <= lastX; ++tile_x )
                {
                    const int tile_y = sum - tile_x;
                int screen_w = (pMap_->maxX() + (tile_x - tile_y)) * (fs_eng::Tile::kTileWidth / 2);
                int coord_h = ((pMap_->maxZ() + tile_x + tile_y) - (tile_z - 1)) * (fs_eng::Tile::kTileHeight / 3);
                    if ( screen_w + 128 >= viewport.x && screen_w - 128 < viewport.x + zoom.width( ) &&
                         coord_h + 128 >= viewport.y && coord_h - 128 < viewport.y + viewHeight_ )
                    {
#if 0
                    if (z > 2)
                        continue;
#endif
                    // draw a tile
                    if (tile_z < pMap_->maxZ()) {
                        fs_eng::Tile *pTile = pMap_->getTileAt(tile_x, tile_y, tile_z);
                        if (pTile->notTransparent()) {
                            int dx = 0, dy = 0;
                            if (screen_w - viewport.x < 0)
                                dx = -(screen_w - viewport.x);
                            if (coord_h - viewport.y < 0)
                                dy = -(coord_h - viewport.y);
                            if (dx < fs_eng::Tile::kTileWidth && dy < fs_eng::Tile::kTileHeight) {
                                if ( foreground )
                                {
                                    const auto kind = pMap_->getTileManager( )->shadowKind( pTile );
                                    foreground->scenery = true;
                                    foreground->sceneryZ = tile_z;
                                    foreground->flat = kind == fs_eng::TileShadowKind::Floor ||
                                                       kind == fs_eng::TileShadowKind::Roof ||
                                                       fs_eng::shadowStair( kind );
                                }
                                fs_eng::EmissionAnchorScope emitter(
                                    { tile_x + 0.5f, tile_y + 0.5f, tile_z + 0.5f, coord_h - viewport.y + 32,
                                      uint32_t( tile_x + 257 * tile_y + 65537 * tile_z ), true } );
                                std::optional<fs_eng::FlatTileReceiverScope> tileScope;
                                if ( lighting )
                                {
                                    tileScope.emplace( pTile, receivers.empty( ) ? nullptr : &receivers,
                                                       lightWidth_, lightHeight_, tile_x, tile_y, tile_z,
                                                       pMap_->getTileManager( )->shadowKind( pTile ),
                                                       lightSampling_ );
                                }
                                {

                                    pMap_->getTileManager( )->drawTile( pTile, screen_w - cmx,
                                                                        coord_h - viewport.y );
                                }
                                if ( !receivers.empty( ) && !tileScope )
                                {

                                    const int originX = screen_w - cmx;
                                    const int originY = coord_h - viewport.y;
                                    const auto kind = pMap_->getTileManager( )->shadowKind( pTile );
                                    for ( int py = lightSampling_.firstY( std::max( 0, originY ) ),
                                              ry = lightSampling_.targetY( py );
                                          py < std::min( viewHeight_, originY + fs_eng::Tile::kTileHeight );
                                          py += lightSampling_.step, ++ry )
                                    {
                                        auto* row = receivers.data( ) + size_t( ry ) * lightWidth_;
                                        for ( int px = lightSampling_.firstX(
                                                      std::max( kGameplayPanelWidth, originX ) ),
                                                  rx = lightSampling_.targetX( px );
                                              px < std::min( viewWidth_, originX + fs_eng::Tile::kTileWidth );
                                              px += lightSampling_.step, ++rx )
                                        {
                                            const int lx = px - originX;
                                            const int ly = py - originY;
                                            if ( pTile->opaqueAt( lx, ly ) &&
                                                 (!foreground || !foreground->removes( px, py )) )
                                            {
                                                row[rx] = fs_eng::tileLightReceiver( tile_x, tile_y, tile_z,
                                                                                     lx, ly, kind );
                                            }
                                        }
                                    }
                                }

                            }
                        }
                    }

                    // Draw facade overlays with their wall, before objects in front.
                    // The ordinary object pass is one Z step later; compensate its
                    // screen anchor here so the animation stays at the same pixels.
                    if ( !windowsByTile_.empty( ) && tile_z <= pMap_->maxZ( ) )
                    {
                        drawObjectsOnTile( fs_knl::TilePoint( tile_x, tile_y, tile_z ),
                                           { screen_w - cmx + fs_eng::Tile::kTileWidth / 2,
                                             coord_h - viewport.y + fs_eng::Tile::kTileHeight / 3 },
                                           receivers.empty( ) ? nullptr : &receivers, true );
                    }

                    // draw everything that's on the tile
                    if (tile_z - 1 >= 0) {
                        fs_knl::TilePoint currentTile(tile_x, tile_y, tile_z - 1);
                        Point2D screenPos = {screen_w - cmx + fs_eng::Tile::kTileWidth / 2,
                            coord_h - viewport.y + fs_eng::Tile::kTileHeight / 3 * 2};

                        {

                            drawObjectsOnTile( currentTile, screenPos,
                                               receivers.empty( ) ? nullptr : &receivers );
                        }
                    }
                }
            }
        }
    }

    }
    if ( foreground )
    {
        for ( int slot = 0; slot < 4; ++slot )
        {
            foregroundOccluded_[slot] = foreground->agents[slot].occluded;
        }
        foreground.reset( );
    }
    freeUnreleasedResources();
    std::vector<fs_eng::FlatLight> lights;
    fs_eng::FlatShadowStats shadowStats;

    std::array<std::optional<fs_eng::ShadowSourceCell>, 4> shadowSources;
    const bool cached = console.lights.shadowCache && console.lights.shadowVolume;
    std::vector<int> lightSlots;
    if ( lighting )
    {
        {

            for ( int slot = 0; slot < 4; ++slot )
            {
                if ( !console.lights.enabled || !artificialLights )
                {
                    break;
                }
                if ( console.lights.slot && slot + 1 != console.lights.slot )
                {
                    continue;
                }
                auto* ped = pMission_->getSquad( )->member( slot );
                if ( !ped || ped->isDead( ) )
                {
                    continue;
                }
                const double radius = console.lights.perception
                                          ? std::clamp( ped->perceptionRange( ) / 256.0, 0.0, 30.0 )
                                          : console.lights.radius;
                if ( radius <= 0 )
                {
                    continue;
                }
                const auto tile = ped->position( );
                Point2D point;
                pMap_->tileToScreenPoint( tile, &point );
                point.x += 129 - viewport.x;
                point.y += -viewport.y -
                           (tile.tz * 128 + tile.oz) * fs_eng::Tile::kTileHeight / (3*128) +
                           fs_eng::Tile::kTileHeight / 3;
                lights.push_back(
                    { 129 + (point.x - 129 - float( lightSampling_.step / 2 )) / lightSampling_.step,
                      (point.y - float( lightSampling_.step / 2 )) / lightSampling_.step } );
                lights.back( ).radius = radius;
                lightSlots.push_back( slot );
                if ( console.lights.shadows )
                {

                    auto inMap = [&]( int x, int y, int z )
                    {
                        return x >= 0 && y >= 0 && z >= 0 && x < pMap_->maxX( ) && y < pMap_->maxY( ) &&
                               z < pMap_->maxZ( );
                    };
                    auto shape = [&]( int x, int y, int z )
                    {
                        return inMap( x, y, z )
                                   ? pMap_->getTileManager( )->shadowKind( pMap_->getTileAt( x, y, z ) )
                                   : fs_eng::TileShadowKind::None;
                    };
                    auto blocked = [&]( int x, int y, int z )
                    {
                        const auto kind = shape( x, y, z );
                        return kind == fs_eng::TileShadowKind::Box || fs_eng::shadowStair( kind );
                    };
                    auto covered = [&]( int x, int y, int z )
                    {
                        return inMap( x, y, z ) && pMap_->getTileAt( x, y, z )->notTransparent( );
                    };
                    if ( cached )
                    {
                        shadowSources[slot] = fs_eng::ShadowSourceCell::at(
                            tile.tx + tile.ox / 256.0, tile.ty + tile.oy / 256.0, tile.tz + tile.oz / 128.0,
                            int( std::ceil( radius ) ), pMap_->maxZ( ), console.lights.shadowSpace );
                    }
                    else if ( console.lights.shadowVolume )
                    {
                        lights.back( ).grid = fs_eng::makeLayeredGridShadows(
                            tile.tx + tile.ox / 256.0, tile.ty + tile.oy / 256.0, tile.tz + tile.oz / 128.0,
                            int( std::ceil( radius ) ), pMap_->maxZ( ), console.lights.shadowSpace, shape );
                    }
                    else
                    {
                        lights.back( ).grid =
                            fs_eng::makeGridShadows( tile.tx + tile.ox / 256.0, tile.ty + tile.oy / 256.0,
                                                     tile.tz, int( std::ceil( radius ) ), pMap_->maxZ( ),
                                                     console.lights.shadowSpace, blocked, covered );
                    }
                }
            }
            if ( console.lights.shadows && cached && !lights.empty( ) )
            {

                const auto revision = pMap_->geometryRevision( );
                const auto rules = pMap_->getTileManager( )->shadowRevision( );
                if ( revision != shadowMapRevision_ || rules != shadowRulesRevision_ )
                {
                    shadowCache_.clear( );
                }
                shadowMapRevision_ = revision;
                shadowRulesRevision_ = rules;
                std::vector<fs_eng::FlatLightReceiver> needed;
                shadowNeeded_.assign( size_t( pMap_->maxX( ) ) * pMap_->maxY( ) * (pMap_->maxZ( ) + 1), 0 );
                for ( const auto r : receivers )
                {
                    if ( r.x < 0 || r.y < 0 || r.z < 0 || r.x >= pMap_->maxX( ) || r.y >= pMap_->maxY( ) ||
                         r.z > pMap_->maxZ( ) )
                    {
                        continue;
                    }
                    const size_t index = (size_t( r.z ) * pMap_->maxY( ) + r.y) * pMap_->maxX( ) + r.x;
                    if ( !shadowNeeded_[index] )
                    {
                        shadowNeeded_[index] = 1;
                        needed.push_back( r );
                    }
                }
                auto shape = [&]( int x, int y, int z )
                {
                    return x >= 0 && y >= 0 && z >= 0 && x < pMap_->maxX( ) && y < pMap_->maxY( ) &&
                                   z < pMap_->maxZ( )
                               ? pMap_->getTileManager( )->shadowKind( pMap_->getTileAt( x, y, z ) )
                               : fs_eng::TileShadowKind::None;
                };
                shadowCache_.update( shadowSources, needed, console.lights.shadowBudget, shape );
                for ( size_t i = 0; i < lights.size( ); ++i )
                {
                    if ( const auto* grid = shadowCache_.grid( lightSlots[i] ) )
                    {
                        lights[i].grid = *grid;
                    }
                    else
                    { // No completed field yet: ambient, never unoccluded light.
                        auto& empty = lights[i].grid;
                        empty.size = empty.layers = 1;
                        empty.visible = { 0 };
                        empty.opaque = { 0 };
                    }
                }
            }
            else
            {
                shadowCache_.clear( );
            }
        }
        g_System.endFlatLighting( pMap_->getTileManager( )->getPalette( ), lights,
                                  fs_eng::Tile::kTileWidth / (2*lightSampling_.step),
                                  fs_eng::Tile::kTileHeight / (3*lightSampling_.step),
                                  &shadowStats, receivers.empty( ) ? nullptr : &receivers );
    }
    if ( reportTime )
    {
        const auto elapsed = std::chrono::steady_clock::now( ) - started;
        std::fprintf( stderr, "map_render_ms,%d,%d,%.3f\n", pMission_->sourceMissionId, console.previewTime,
                      std::chrono::duration<double, std::milli>( elapsed ).count( ) );
    }
}

int MapRenderer::tileHashKey(fs_knl::MapObject * m) {
    return tileHashKey(m->position());
}

void MapRenderer::listObjectsToDraw(const Point2D &viewport) {
    /*if (tilex < 0)
        tilex = 0;
    if (tiley < 0)
        tiley = 0;
    if (maxtilex >= pMap_->maxX())
        maxtilex = pMap_->maxX();
    if (maxtiley >= pMap_->maxY())
        maxtiley = pMap_->maxY();*/


    // Include peds
    for (size_t i = 0; i < pMission_->numPeds(); i++) {
        fs_knl::PedInstance *pPed = pMission_->ped(i);
        if (pPed->isDrawable() && isObjectInsideDrawingArea(pPed, viewport)) {
            addObjectToDraw(pPed);
        }
    }

    // vehicles
    for (size_t i = 0; i < pMission_->numVehicles(); i++) {
        fs_knl::Vehicle *pVehicle = pMission_->vehicle(i);
        if (isObjectInsideDrawingArea(pVehicle, viewport)) {
            addObjectToDraw(pVehicle);
        }
    }

    // weapons
    for (size_t i = 0; i < pMission_->numWeaponsOnGround(); i++) {
        fs_knl::WeaponInstance *pWeapon = pMission_->weaponOnGround(i);
        if (pWeapon->isDrawable() && isObjectInsideDrawingArea(pWeapon, viewport)) {
            addObjectToDraw(pWeapon);
        }
    }

    // statics
    for (size_t i = 0; i < pMission_->numStatics(); i++) {
        fs_knl::Static *pStatic = pMission_->statics(i);
        if (isObjectInsideDrawingArea(pStatic, viewport)) {
            addObjectToDraw(pStatic);
        }
    }

    // sfx objects
    for (size_t i = 0; i < pMission_->numSfxObjects(); i++) {
        fs_knl::SFXObject *pSfx = pMission_->sfxObjects(i);
        // The four number markers follow the four selection arrows in the mission.
        // Car occupants already have a number in the seat grid.
        const size_t firstNumber = fs_knl::Squad::kMaxSlot;
        if ( i >= firstNumber && i < firstNumber + fs_knl::Squad::kMaxSlot )
        {
            auto* agent = pMission_->getSquad( )->member( i - firstNumber );
            if ( agent && agent->inVehicle( ) && agent->inVehicle( )->isCar( ) )
            {
                continue;
            }
        }
        if (pSfx->isDrawable() && isObjectInsideDrawingArea(pSfx, viewport)) {
            addObjectToDraw(pSfx);
        }
    }
}

/**
 * Return true if the object appears on the screen and so should be drawn.
 * \param pObject MapObject*
 * \param viewport const Point2D&
 * \return bool
 *
 */
bool MapRenderer::isObjectInsideDrawingArea(fs_knl::MapObject *pObject, const Point2D &viewport) {
    Point2D objectViewport;
    pMission_->get_map()->tileToScreenPoint(pObject->position(), &objectViewport);

    // Limits are larger than screen size in order to have a smooth display
    // of appearance/disappearance of objects on screen. Otherwise they popup when
    // entering the display screen.
    return  objectViewport.x > (viewport.x - fs_eng::Tile::kTileWidth / 2) && objectViewport.y > viewport.y &&
           objectViewport.x <= (viewport.x + viewWidth_ - kGameplayPanelWidth + 10) &&
           objectViewport.y <= (viewport.y + viewHeight_ + pObject->position( ).tz * 48);
}

/**
 * Draw all objects on the given tile.
 * \param tilePos const TilePoint& tile coordinates
 * \param screenPos const Point2D& position of tile on the screen
 * \return int number of objects for debug
 *
 */
int MapRenderer::drawObjectsOnTile( const fs_knl::TilePoint& tilePos, const Point2D& screenPos,
                                    std::vector<fs_eng::FlatLightReceiver>* receivers, bool windows )
{
    int tileKey = tileHashKey(tilePos);
    int nbDrawnObjects = 0;
    auto& objects = windows ? windowsByTile_ : objectsByTile_;

    std::map<int, ObjectToDraw*>::iterator it = objects.find( tileKey );
    if ( it != objects.end( ) )
    {
        ObjectToDraw *pObj = it->second;
        objects.erase( it );
        while(pObj != NULL) {
            const auto position = pObj->getObject( )->position( );
            auto* foreground = fs_eng::ForegroundFrame::active;
            if ( foreground )
            {
                foreground->scenery = pObj->getObject( )->is( fs_knl::MapObject::kNatureStatic );
                foreground->sceneryZ = position.tz;
                foreground->flat = false;
            }
            // Breakable windows use an earlier sorting layer. Their world
            // position and projected animation anchor must stay unchanged.
            const Point2D objectScreen{
                screenPos.x,
                screenPos.y -
                    (windows ? (position.tz-tilePos.tz) * fs_eng::Tile::kTileHeight / 3 : 0) };
            const int footY =
                objectScreen.y + ((position.ox+position.oy) * 16) / 256 - (position.oz*16) / 128;
            const float worldX = position.tx + position.ox / 256.0f;
            const float worldY = position.ty + position.oy / 256.0f;
            const float worldZ = position.tz + position.oz / 128.0f;
            fs_eng::EmissionAnchorScope emitter(
                { worldX, worldY, worldZ, footY, uint32_t( pObj->getObject( )->id( ) ), false,
                  pObj->getObject( )->is( fs_knl::MapObject::kNatureStatic ) ||
                      (pObj->getObject( )->is( fs_knl::MapObject::kNatureVehicle ) &&
                        !static_cast<fs_knl::Vehicle*>( pObj->getObject( ) )->isDead( )) } );
            fs_eng::FlatObjectReceiverScope receiverScope( receivers, lightWidth_, lightHeight_,
                                                           { int16_t( position.tx ), int16_t( position.ty ),
                                                             int16_t( position.tz ),
                                                             fs_eng::ReceiverSurface::Plane, true },
                                                           lightSampling_ );
            pObj->getObject( )->draw( objectScreen );
            if ( foreground )
            {
                for ( int slot = 0; slot < 4; ++slot )
                {
                    auto* ped = pMission_->getSquad( )->member( slot );
                    if ( ped != pObj->getObject( ) || ped->isDead( ) || ped->isInVehicle( ) ||
                         !ped->isDrawable( ) )
                    {
                        continue;
                    }
                    auto& a = foreground->agents[slot];
                    a.x = objectScreen.x + ((position.ox-position.oy) * 32) / 256;
                    a.y = footY - 16;
                    a.z = position.tz;
                    a.drawn = true;
                }
            }
            if ( auto* frame = fs_eng::EmissionFrame::active;
                 frame && frame->local && frame->sceneryLights &&
                 pObj->getObject( )->is( fs_knl::MapObject::kNatureVehicle ) )
            {
                auto* car = static_cast<fs_knl::Vehicle*>( pObj->getObject( ) );
                if ( !car->isDead( ) &&
                     (car->isCar( ) || car->getType( ) == fs_knl::Vehicle::kVehicleTypeTrainHead) )
                {
                    const double angle = car->getDiscreteDirection( 4 ) * 1.5707963267948966;
                    const float dx = float( std::sin( angle ) );
                    const float dy = float( std::cos( angle ) );
                    frame->addVehicleHeadlight( worldX, worldY, worldZ, dx, dy );
                }
            }
            ObjectToDraw *pNext = pObj->getNext();
            pool_.releaseResource(pObj);
            pObj = pNext;
            nbDrawnObjects++;
        }
    }

    return nbDrawnObjects;
}


/**
 * Adds an object to the list of objects to draw for the tile it's on.
 * For a given tile object are sorted from back to front so that
 * objects in the back are drawn first.
 * \param pObjectToAdd MapObject* Object to add
 * \return void
 *
 */
void MapRenderer::addObjectToDraw(fs_knl::MapObject *pObjectToAdd) {
    int tileKey;
    ObjectToDraw *pNewEntry = pool_.getResource();
    pNewEntry->setObject(pObjectToAdd);
    auto* scenery = pObjectToAdd->is( fs_knl::MapObject::kNatureStatic )
                        ? static_cast<fs_knl::Static*>( pObjectToAdd )
                        : nullptr;
    const bool breakableWindow = scenery && scenery->type( ) == fs_knl::Static::smt_Window;
    const bool window =
        breakableWindow || (scenery && scenery->type( ) == fs_knl::Static::smt_AnimatedWindow);
    auto& objects = window ? windowsByTile_ : objectsByTile_;

    if (pObjectToAdd->is(fs_knl::MapObject::kNatureVehicle)) {
        // vehicle are associated with the tile just above (z+1)
        // because it is bigger than a tile so all tiles below must be drawn first
        fs_knl::TilePoint vehiclePos( pObjectToAdd->position());
        vehiclePos.tz += 1;
        tileKey = tileHashKey(vehiclePos);
    }
    else if ( breakableWindow )
    {
        // These window anchors sit outside the facade and one level above
        // the pavement (e.g. MAP02, 38.3125,54.125,3). Sort with the facade
        // before the pedestrian layer below; drawObjectsOnTile keeps XYZ intact.
        auto facadePos = pObjectToAdd->position( );
        facadePos.tz = std::max( 0, facadePos.tz - 1 );
        tileKey = tileHashKey( facadePos );
    } else {
        tileKey = tileHashKey(pObjectToAdd);
    }

    std::map<int, ObjectToDraw*>::iterator element = objects.find( tileKey );
    if ( element == objects.end( ) )
    {
        // no element has been set with the tile so add the first element
        objects[tileKey] = pNewEntry;
    } else {
        // there is at leastone element already set with the tile
        ObjectToDraw *pObjectInList = element->second;
        if (pObjectToAdd->isBehindObjectOnSameTile(pObjectInList->getObject())) {
            // first case is when the new object should be first in the list
            pNewEntry->setNext(pObjectInList);
            objects[tileKey] = pNewEntry;
        } else {
            // second case is when new object is somewhere in the list
            while (pObjectInList != NULL) {
                if (pObjectInList->getNext() != NULL) {
                    if (pObjectToAdd->isBehindObjectOnSameTile(pObjectInList->getNext()->getObject())) {
                        pObjectInList->insertNext(pNewEntry);
                        break;
                    } else {
                        pObjectInList = pObjectInList->getNext();
                    }
                } else {
                    pObjectInList->setNext(pNewEntry);
                    break;
                }
            }
        }
    }
}

/**
 * Objects that were listed for drawing may be bigger than objects really drawn.
 * So remove those objects from the list.
 * \return void
 *
 */
void MapRenderer::freeUnreleasedResources() {
    for ( auto* objects : { &objectsByTile_, &windowsByTile_ } )
    {
        for ( const auto& [key, first] : *objects )
        {
            ObjectToDraw* object = first;
            while ( object )
            {
                ObjectToDraw* next = object->getNext( );
                pool_.releaseResource( object );
                object = next;
            }
        }
        objects->clear( );
    }
}
