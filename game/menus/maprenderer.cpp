#include "fs-utils/io/file.h"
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
#include "menus/agentdebuggeometry.h"

#include "fs-engine/gfx/tilemanager.h"
#include "fs-engine/gfx/emissive.h"
#include "fs-engine/gfx/lightdebug.h"
#include "fs-engine/gfx/lightcapture.h"
#include "fs-engine/gfx/foreground.h"
#include "fs-engine/appcontext.h"
#include <optional>
#include "fs-engine/system/system.h"
#include "fs-kernel/model/mission.h"
#include "fs-kernel/model/vehicle.h"
#include "fs-kernel/model/squad.h"
#include "fs-kernel/mgr/agentmanager.h"

#include "menus/squadselection.h"
#include "fs-utils/debug/debug.h"
#include "fs-utils/log/log.h"
#include <sstream>
#include <format>
#include <algorithm>
#include "fs-engine/config.h"

const int MapRenderer::kGameplayPanelWidth = 129;

void MapRenderer::init(fs_knl::Mission *pMission, SquadSelection *pSelection) {
    shadowCache_.clear( );
    shadowNeeded_.clear( );
    pMission_ = pMission;
    pMap_ = pMission->get_map();
    pSelection_ = pSelection;
    visibilityContour_.clear( );
    visibilityPed_ = nullptr;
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
void MapRenderer::render( const Point2D& requestedViewport, const fs_eng::CameraZoom& zoom, Point2D mouse )
{
    viewWidth_ = 129 + zoom.width( );
    viewHeight_ = zoom.height( );
    auto& console = fs_utl::DebugConsole::instance( );
    fs_eng::LightCapture capture;
    capture.directory = console.takeCaptureRequest( );
    fs_eng::LightCaptureScope captureScope( capture.directory.empty( ) ? nullptr : &capture );
    const auto viewport = console.zoomStable ? zoom.renderOrigin( requestedViewport ) : requestedViewport;
    g_System.setMapOrigin( viewport );
    lightSampling_.step = console.lights.screenSpace && zoom.scale( ) == 0.5 ? 2 : 1;
    lightWidth_ = lightSampling_.width( viewWidth_ );
    lightHeight_ = lightSampling_.height( viewHeight_ );
    Point2D tileMouse{ -1, -1 };
    Point2D inspectedPosition{ };
    Point2D inspectedScreen{ };
    fs_eng::Tile* inspectedTile = nullptr;
    int inspectedZ = 0;
    const bool inspectLighting = console.tileTypes || console.lightInspect || console.lightGouraud;
    fs_eng::LightInspection probe;
    if ( inspectLighting && !console.open )
    {
        tileMouse = mouse;
        if ( tileMouse.x >= 129 && tileMouse.x < 640 && tileMouse.y >= 0 && tileMouse.y < 400 )
        {
            tileMouse = zoom.mapPoint( tileMouse );
        }
        else
        {
            tileMouse = { -1, -1 };
        }
    }
    if ( tileMouse.x >= 129 )
    {
        probe.x = lightSampling_.targetX( tileMouse.x );
        probe.y = lightSampling_.targetY( tileMouse.y );
    }
    fs_eng::LightInspectionScope probeScope( inspectLighting && tileMouse.x >= 129 ? &probe : nullptr );
    const auto lightStart = std::chrono::steady_clock::now( );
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
    if ( !capture.directory.empty( ) )
    {
        try
        {
            std::ostringstream out;
            out << "OpenSynd (based on FreeSynd 0.9) / capture schema 1\nmission "
                << pMission_->sourceMissionId( ) << "\nmap " << pMap_->id( ) << "\npalette "
                << pMission_->sourcePaletteId( ) << "\nmap_size " << pMap_->maxX( ) << ' ' << pMap_->maxY( )
                << ' ' << pMap_->maxZ( ) << "\ncamera_requested " << requestedViewport.x << ' '
                << requestedViewport.y << "\ncamera_rendered " << viewport.x << ' ' << viewport.y << "\nzoom "
                << zoom.scale( ) << "\nmouse " << mouse.x << ' ' << mouse.y << "\nvisual_ms " << visualMs_
                << "\nrender_frame " << fs_utl::Telemetry::instance( ).renderFrame( ) + 1
                << "\ncampaign_hour " << campaignTime( ).fractionalHour( ) << "\nFOV_pending_before "
                << shadowCache_.pending << "\nCONFIGURATION (read-only snapshot, not an executable script):\n"
                << console.configurationSnapshot( );
            out << "\nOBJECTS kind id tx ty tz ox oy oz\n";
            auto record = [&]( const char* kind, auto* object )
            {
                const auto p = object->position( );
                out << kind << ' ' << object->id( ) << ' ' << p.tx << ' ' << p.ty << ' ' << p.tz << ' '
                    << p.ox << ' ' << p.oy << ' ' << p.oz << '\n';
            };
            for ( size_t i = 0; i < pMission_->numPeds( ); ++i )
            {
                record( "ped", pMission_->ped( i ) );
            }
            for ( size_t i = 0; i < pMission_->numVehicles( ); ++i )
            {
                record( "vehicle", pMission_->vehicle( i ) );
            }
            for ( size_t i = 0; i < pMission_->numStatics( ); ++i )
            {
                record( "static", pMission_->statics( i ) );
            }
            for ( size_t i = 0; i < pMission_->numWeaponsOnGround( ); ++i )
            {
                record( "weapon", pMission_->weaponOnGround( i ) );
            }
            for ( int slot = 0; slot < 4; ++slot )
            {
                if ( auto* p = pMission_->getSquad( )->member( slot ) )
                {
                    out << "slot " << slot + 1 << ' ' << p->id( ) << '\n';
                }
            }
            capture.metadata = out.str( );
            capture.zoom = zoom.scale( );
            // Rules are small project-authored text files, never original data.
            for ( const auto* name : { "tile-shadows.defaults.conf", "tile-shadows.conf",
                                       "emissive-lights.defaults.conf", "emissive-lights.conf" } )
            {
                const auto source = std::filesystem::path( fs_utl::File::getFreesyndDataFullPath( "ref" ) ) / name;
                if ( std::filesystem::is_regular_file( source ) )
                {
                    std::filesystem::copy_file( source, capture.directory / name );
                }
            }
        }
        catch ( const std::exception& e )
        {
            fs_eng::LightCapture::active = nullptr;
            Log::write( "ERROR", "DebugCapture", e.what( ) );
            std::ofstream( capture.directory / "status.txt" )
                << "ERROR preparing scene metadata: " << e.what( ) << '\n';
        }
    }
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
         (console.lights.shadows || emissions || console.environment.enabled || inspectLighting) )
    {
        receivers.resize( size_t( lightWidth_ ) * lightHeight_ );
    }

    // TODO: list of bugs to fix in rendering
    //  - Some advert panels lack a corner
    const auto bounds = MapViewBounds::visible( viewport, zoom.width( ), viewHeight_, pMap_->maxX( ),
                                                pMap_->maxY( ), pMap_->maxZ( ) );

    DEBUG_SPEED_INIT
    {
        fs_utl::DebugScope profile( fs_utl::Metric::MapSetup );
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
        fs_utl::DebugScope traversalProfile( fs_utl::Metric::MapTraversal );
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
                                if ( console.tileCache && lighting )
                                {
                                    tileScope.emplace( pTile, receivers.empty( ) ? nullptr : &receivers,
                                                       lightWidth_, lightHeight_, tile_x, tile_y, tile_z,
                                                       pMap_->getTileManager( )->shadowKind( pTile ),
                                                       lightSampling_ );
                                }
                                {
                                    fs_utl::DebugScope profile( fs_utl::Metric::TileDraw );
                                    pMap_->getTileManager( )->drawTile( pTile, screen_w - cmx,
                                                                        coord_h - viewport.y );
                                }
                                if ( !receivers.empty( ) && !tileScope )
                                {
                                    fs_utl::DebugScope profile( fs_utl::Metric::TileReceivers );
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

                                // Follow painter order and ignore transparent pixels. Objects
                                // do not participate: this inspector identifies the map tile.
                                if ( tileMouse.x >= kGameplayPanelWidth && tileMouse.x < viewWidth_ &&
                                     tileMouse.y >= 0 && tileMouse.y < viewHeight_ &&
                                     pTile->opaqueAt( tileMouse.x - (screen_w-cmx),
                                                      tileMouse.y - (coord_h-viewport.y) ) &&
                                     (!foreground || !foreground->removes( tileMouse.x, tileMouse.y )) )
                                {
                                    inspectedTile = pTile;
                                    inspectedPosition = { tile_x, tile_y };
                                    inspectedZ = tile_z;
                                    inspectedScreen = { screen_w - cmx, coord_h - viewport.y };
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
                            fs_utl::DebugScope profile( fs_utl::Metric::ObjectDraw );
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
    double shadowGridMs = 0;
    std::array<std::optional<fs_eng::ShadowSourceCell>, 4> shadowSources;
    const bool cached = console.lights.shadowCache && console.lights.shadowVolume;
    std::vector<int> lightSlots;
    if ( lighting )
    {
        {
            fs_utl::DebugScope profile( fs_utl::Metric::ShadowFov );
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
                    const auto gridStart = std::chrono::steady_clock::now( );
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
                    shadowGridMs += std::chrono::duration<double, std::milli>(
                                        std::chrono::steady_clock::now( ) - gridStart )
                                        .count( );
                }
            }
            if ( console.lights.shadows && cached && !lights.empty( ) )
            {
                const auto start = std::chrono::steady_clock::now( );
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
                shadowGridMs +=
                    std::chrono::duration<double, std::milli>( std::chrono::steady_clock::now( ) - start )
                        .count( );
            }
            else
            {
                shadowCache_.clear( );
            }
        }
        const auto shadeStart = std::chrono::steady_clock::now( );
        if ( fs_eng::LightCapture::active )
        {
            std::ostringstream out;
            out << "\nFOV_pending " << shadowCache_.pending << "\nFOV_updated " << shadowCache_.updated
                << '\n';
            for ( size_t i = 0; i < lightSlots.size( ); ++i )
            {
                out << "agent_light " << i << " slot " << lightSlots[i] + 1 << '\n';
            }
            capture.metadata += out.str( );
            if ( !console.lights.shadows )
            {
                for ( size_t i = 0; i < lights.size( ); ++i )
                {
                    const auto p = pMission_->getSquad( )->member( lightSlots[i] )->position( );
                    auto& grid = lights[i].grid;
                    grid.sourceX = p.tx + p.ox / 256.0;
                    grid.sourceY = p.ty + p.oy / 256.0;
                    grid.sourceFootZ = p.tz + p.oz / 128.0;
                }
            }
        }
        const bool ok = g_System.endFlatLighting( pMap_->getTileManager( )->getPalette( ), lights,
                                                  fs_eng::Tile::kTileWidth / (2*lightSampling_.step),
                                                  fs_eng::Tile::kTileHeight / (3*lightSampling_.step),
                                                  &shadowStats, receivers.empty( ) ? nullptr : &receivers );
        lightShadeMs_ =
            std::chrono::duration<double, std::milli>( std::chrono::steady_clock::now( ) - shadeStart )
                .count( );
        lightOk_ = ok;
    }
    else
    {
        lightShadeMs_ = 0;
        lightOk_ = !console.lights.enabled;
    }
    if ( console.lightStats )
    {
        const double total =
            std::chrono::duration<double, std::milli>( std::chrono::steady_clock::now( ) - lightStart )
                .count( );
        fs_utl::DebugScreenText( 136, 250,
                                 std::format( "AGENT LIGHTS {} / sources {} / slot {} / radius {} tiles",
                                              !console.lights.enabled ? "OFF"
                                              : !artificialLights     ? "DAY OFF"
                                              : lightOk_              ? "ON"
                                                                      : "SDL ERROR",
                                              lights.size( ), console.lights.slot, console.lights.radius ) );
        fs_utl::DebugScreenText(
            136, 262,
            std::format( "Ambient {}% peak {}% / falloff {} / dither {} / color {}", console.lights.ambient,
                         std::max( console.lights.ambient, console.lights.intensity ), console.lights.falloff,
                         console.lights.dither, console.lights.color ) );
        fs_utl::DebugScreenText( 136, 274,
                                 std::format( "Shade+readback {:.2f} ms / map total {:.2f} ms / Gouraud {}",
                                              lightShadeMs_, total, console.lights.gouraud ? "ON" : "OFF" ) );
        fs_utl::DebugScreenText( 136, 286,
                                 console.lights.shadows
                                     ? "GRID / palette / max blend / top + side receivers"
                                     : "FLAT XY / palette / max blend / no receiver depth or normals" );
    }
    if ( console.shadowStats )
    {
        fs_utl::DebugScreenText( 136, 304,
                                 std::format( "GRID {} / steps {} / covered {} open {} / planes {}",
                                              !console.lights.shadows ? "OFF"
                                              : !lighting             ? "INACTIVE"
                                              : !artificialLights     ? "DAY OFF"
                                              : lightOk_              ? "ON"
                                                                      : "SDL ERROR",
                                              console.lights.shadowSteps, shadowStats.indoor,
                                              shadowStats.outdoor, shadowStats.planes ) );
        fs_utl::DebugScreenText( 136, 316,
                                 std::format( "Blockers {} / cells {} / spans {} / shadow samples {}",
                                              shadowStats.boxes, shadowStats.cells, shadowStats.spans,
                                              shadowStats.blocked ) );
        fs_utl::DebugScreenText( 136, 328,
                                 std::format( "Grid+FOV {:.2f} ms / field {:.2f} ms / receiver pixels {}",
                                              shadowGridMs, shadowStats.milliseconds,
                                              shadowStats.receivers ) );
        fs_utl::DebugScreenText( 136, 352,
                                 std::format( "Cache {} / pending {} / updated {} / budget {}ms / Gouraud {}",
                                              cached ? "ON" : "OFF", shadowCache_.pending,
                                              shadowCache_.updated, console.lights.shadowBudget,
                                              console.lights.gouraud ? "ON" : "OFF" ) );
        fs_utl::DebugScreenText(
            136, 340,
            std::format( "3D sources {} / samples {} / voxel steps {} / slab+ramp blocks {}",
                         shadowStats.volumes, shadowStats.tests, shadowStats.voxelSteps,
                         shadowStats.surfaceBlocks ) );
    }
    if ( console.lightStats && emissions )
    {
        fs_utl::DebugScreenText( 136, 298,
                                 std::format( "Emission rules {} / local lights {} / masked pixels {}",
                                              fs_eng::EmissionRules::global( ).size( ),
                                              emissions->sources.size( ), emissions->emissivePixels ) );
    }
    if ( console.lights.shadowDebug && lighting && console.lights.shadows )
    {
        const auto green = fs_utl::DebugNamedColor( "green" );
        const auto orange = fs_utl::DebugNamedColor( "orange" );
        const auto red = fs_utl::DebugNamedColor( "red" );
        for ( const auto& light : lights )
        {
            const auto& grid = light.grid;
            for ( int z = grid.z0; z < grid.z0 + grid.layers; ++z )
            {
                for ( int y = grid.y0; y < grid.y0 + grid.size; ++y )
                {
                    for ( int x = grid.x0; x < grid.x0 + grid.size; ++x )
                    {
                        if ( (grid.restrictedPlane >= 0 && z != grid.restrictedPlane) || x < 0 || y < 0 ||
                             x >= pMap_->maxX( ) || y >= pMap_->maxY( ) )
                        {
                            continue;
                        }
                        const double visibility = fs_eng::gridShadowVisibility(
                            grid.visible[grid.index( x, y, z )], console.lights.shadowSteps );
                        const auto color = visibility == 0 ? red : visibility == 1 ? green : orange;
                        auto screen = [&]( int ox, int oy )
                        {
                            fs_knl::TilePoint tilePoint( x, y, z, ox, oy );
                            Point2D result;
                            pMap_->tileToScreenPoint( tilePoint, &result );
                            result.x += 129 - viewport.x;
                            result.y += -viewport.y - z * fs_eng::Tile::kTileHeight / 3 +
                                        fs_eng::Tile::kTileHeight / 3;
                            return result;
                        };
                        const Point2D polygon[] = { screen( 0, 0 ), screen( 256, 0 ), screen( 256, 256 ),
                                                    screen( 0, 256 ) };
                        for ( int i = 0; i < 4; ++i )
                        {
                            const auto a = polygon[i];
                            const auto b = polygon[(i+1) % 4];
                            if ( std::max( a.x, b.x ) < 129 || std::min( a.x, b.x ) >= viewWidth_ ||
                                 std::max( a.y, b.y ) < 0 || std::min( a.y, b.y ) >= viewHeight_ )
                            {
                                continue;
                            }
                            fs_utl::DebugWorldLineTo( a.x, a.y, b.x, b.y, color );
                        }
                    }
                }
            }
        }
    }
    renderDebug( viewport );
    renderLightDebug( viewport, tileMouse, probe, lights, lightSlots, emissions ? &*emissions : nullptr,
                      lighting, artificialLights );
    if ( console.tileTypes && !console.open )
    {
        if ( inspectedTile )
        {
            // Trace the opaque silhouette of this exact rendered tile instance.
            // Horizontal runs keep the outline compact, including holes and
            // disconnected parts. The debug overlay clips it to the map area.
            const auto outline = fs_utl::DebugNamedColor( "yellow" );
            for ( int y = 0; y < fs_eng::Tile::kTileHeight; ++y )
            {
                int start = -1;
                for ( int x = 0; x <= fs_eng::Tile::kTileWidth; ++x )
                {
                    const bool edge =
                        inspectedTile->opaqueAt( x, y ) &&
                        (!inspectedTile->opaqueAt( x - 1, y ) || !inspectedTile->opaqueAt( x + 1, y ) ||
                          !inspectedTile->opaqueAt( x, y - 1 ) || !inspectedTile->opaqueAt( x, y + 1 ));
                    if ( edge && start < 0 )
                    {
                        start = x;
                    }
                    if ( !edge && start >= 0 )
                    {
                        fs_utl::DebugWorldLineTo( inspectedScreen.x + start, inspectedScreen.y + y,
                                                  inspectedScreen.x + x - 1, inspectedScreen.y + y, outline );
                        start = -1;
                    }
                }
            }
            fs_utl::DebugScreenText( 136, 354,
                                     std::format( "Tile ID {} / XYZ {},{},{} / type {} (0x{:02X})",
                                                  inspectedTile->id( ), inspectedPosition.x,
                                                  inspectedPosition.y, inspectedZ, inspectedTile->typeName( ),
                                                  static_cast<int>( inspectedTile->type( ) ) ) );
            fs_utl::DebugScreenText(
                136, 366,
                std::format( "Shadow {} / receiver Z {} / {}",
                             fs_eng::tileShadowName( pMap_->getTileManager( )->shadowKind( inspectedTile ) ),
                             fs_eng::tileReceiverPlane(
                                 tileMouse.x - inspectedScreen.x, tileMouse.y - inspectedScreen.y, inspectedZ,
                                 pMap_->getTileManager( )->shadowKind( inspectedTile ) ),
                             fs_eng::receiverSurfaceName( fs_eng::tileReceiverSurface(
                                 tileMouse.x - inspectedScreen.x, tileMouse.y - inspectedScreen.y,
                                 pMap_->getTileManager( )->shadowKind( inspectedTile ) ) ) ) );
        }
        else
        {
            fs_utl::DebugScreenText( 136, 354, "Tile: point at a map tile (outside HUD and black bars)" );
        }
    }

#ifdef _DEBUG
    if (g_System.getKeyModState() & fs_eng::KMD_LALT) {
        fs_eng::FSColor yellow {227, 219, 40, 0xFF};
        for (SquadSelection::Iterator it = pSelection_->begin();
            it != pSelection_->end(); ++it) {
            (*it)->showPath(viewport.x, viewport.y, yellow);
        }
    }
#endif

    if ( fs_eng::LightCapture::active == &capture && !capture.rendered )
    {
        Log::write( "ERROR", "DebugCapture", "Lighting frame could not be captured; see status.txt" );
        std::ofstream( capture.directory / "status.txt" )
            << "ERROR: lighting pipeline inactive or render/readback failed\n";
    }
    DEBUG_SPEED_LOG("MapRenderer::render")
}

// Draw the lighting inspection overlay.
void MapRenderer::renderLightDebug( const Point2D& viewport, Point2D mouse,
                                    const fs_eng::LightInspection& probe,
                                    const std::vector<fs_eng::FlatLight>& lights,
                                    const std::vector<int>& slots, const fs_eng::EmissionFrame* emissions,
                                    bool lighting, bool artificialLights )
{
    auto& c = fs_utl::DebugConsole::instance( );
    if ( c.open || !(c.tileTypes || c.lightInspect || c.lightGouraud || c.lightSources) )
    {
        return;
    }
    const auto cyan = fs_utl::DebugNamedColor( "cyan" );
    const auto yellow = fs_utl::DebugNamedColor( "yellow" );
    const auto red = fs_utl::DebugNamedColor( "red" );
    const auto green = fs_utl::DebugNamedColor( "green" );
    auto screen = [&]( fs_eng::GridPoint3 p )
    {
        return Point2D{ int( std::lround( (pMap_->maxX( ) + p.x - p.y) * 32 + 32 + 129 - viewport.x ) ),
                        int( std::lround( (pMap_->maxZ( ) + 2 + p.x + p.y - p.z) * 16 - viewport.y ) ) };
    };
    auto line = [&]( Point2D a, Point2D b, fs_utl::DebugColor color )
    {
        fs_utl::DebugWorldLineTo( a.x, a.y, b.x, b.y, color );
    };
    auto marker = [&]( fs_eng::GridPoint3 p, double radius, double power, const std::string& name )
    {
        const auto a = screen( p );
        if ( a.x < 129 || a.x >= viewWidth_ || a.y < 0 || a.y >= viewHeight_ )
        {
            return;
        }
        line( { a.x - 4, a.y }, { a.x + 4, a.y }, cyan );
        line( { a.x, a.y - 4 }, { a.x, a.y + 4 }, cyan );
        fs_utl::DebugWorldText( a.x + 5, a.y - 10,
                                std::format( "{} {:.0f}% r{:.1f}", name, power * 100, radius ) );
        fs_utl::DebugWorldText( a.x + 5, a.y, std::format( "{:.2f},{:.2f},{:.2f}", p.x, p.y, p.z ) );
        Point2D last = screen( { p.x + radius, p.y, p.z } );
        for ( int i = 1; i <= 24; ++i )
        {
            const double angle = i * 6.283185307179586 / 24;
            auto next = screen( { p.x + std::cos( angle ) * radius, p.y + std::sin( angle ) * radius, p.z } );
            line( last, next, cyan );
            last = next;
        }
    };
    if ( c.lightSources )
    {
        const auto env = g_System.sampleEnvironment( );
        const double ambient = std::clamp( env.ambient, 0.0, 1.0 );
        const double peak = ambient + (std::max( ambient, c.lights.intensity / 100.0 ) - ambient) *
                                          env.artificialLightStrength( c.lights.dayAuto != 0 );
        for ( size_t i = 0; i < lights.size( ); ++i )
        {
            const auto p = pMission_->getSquad( )->member( slots[i] )->position( );
            marker( { p.tx + p.ox / 256.0, p.ty + p.oy / 256.0, p.tz + p.oz / 128.0 }, lights[i].radius, peak,
                    std::format( "A{}", slots[i] + 1 ) );
        }
        size_t shown = 0;
        if ( emissions )
        {
            for ( size_t i = 0; i < emissions->sources.size( ); ++i )
            {
                const auto& l = emissions->sources[i];
                const auto p = screen( { l.x, l.y, l.z } );
                if ( p.x < 129 || p.x >= viewWidth_ || p.y < 0 || p.y >= viewHeight_ )
                {
                    continue;
                }
                if ( shown++ < 48 )
                {
                    marker( { l.x, l.y, l.z }, l.radius, l.power,
                            std::format( "L{}{}", i, l.coneCos >= 0 ? " cone" : "" ) );
                }
            }
        }
        fs_utl::DebugScreenText( 136, 2,
                                 std::format( "LIGHT SOURCES A:{} L:{} / labels max 48 / {}", lights.size( ),
                                              emissions ? emissions->sources.size( ) : 0,
                                              !lighting          ? "INACTIVE"
                                              : artificialLights ? "NIGHT/MANUAL"
                                                                 : "DAY OFF" ) );
    }
    if ( !(c.tileTypes || c.lightInspect || c.lightGouraud) )
    {
        return;
    }
    if ( !probe.valid )
    {
        fs_utl::DebugScreenText( 136, 14,
                                 !lighting ? "LIGHT PROBE inactive: lights and environment OFF / no target"
                                 : mouse.x < 129 ? "LIGHT PROBE: point inside the map"
                                                 : "LIGHT PROBE: renderer sample unavailable" );
        return;
    }
    const auto r = probe.receiver;
    fs_utl::DebugScreenText( 136, 14,
                             std::format( "LIGHT sample {},{} / XYZ {},{},{} / {} {}", probe.x, probe.y, r.x,
                                          r.y, r.z, fs_eng::receiverSurfaceName( r.surface ),
                                          !probe.owner ? "NO RECEIVER"
                                          : r.object   ? "OBJECT"
                                                       : "TILE" ) );
    fs_utl::DebugScreenText( 136, 26,
                             std::format( "Ambient {:.1f}% / agent {:.1f}% / +local {:.1f}%",
                                          probe.ambient * 100, probe.agentLevel * 100,
                                          probe.localLevel * 100 ) );
    fs_utl::DebugScreenText( 136, 38,
                             std::format( "Emissive pixel {:.1f}% / final MAX {:.1f}% / shade {}/32",
                                          probe.emission * 100, probe.finalLevel * 100, probe.shade ) );
    fs_utl::DebugScreenText( 136, 50,
                             std::format( "RGB #{:06X} after palette/glow/weather / Gouraud {}",
                                          probe.rgb & 0xffffff,
                                          probe.gouraud ? "ON" : "OFF/NOT APPLICABLE" ) );
    fs_utl::DebugScreenText( 136, 62,
                             std::format( "Shadow {} / cache {} pending {} / A: MAX before interp",
                                          probe.shadowed ? "ON" : "OFF", c.lights.shadowCache ? "ON" : "OFF",
                                          shadowCache_.pending ) );
    if ( c.lightGouraud && probe.owner && r.smooth && !r.object )
    {
        std::array<Point2D, 4> p;
        for ( int i = 0; i < 4; ++i )
        {
            p[i] = screen( fs_eng::lightReceiverCorner( r, i ) );
            fs_utl::DebugWorldText( p[i].x + 2, p[i].y - 10,
                                    std::format( "C{} {:.0f}%", i, probe.corners[i] * 100 ) );
        }
        for ( auto [a, b] : { std::pair{ 0, 1 }, std::pair{ 1, 3 }, std::pair{ 3, 2 }, std::pair{ 2, 0 },
                              std::pair{ 0, 3 } } )
        {
            line( p[a], p[b], yellow );
        }
        fs_utl::DebugScreenText(
            136, 74,
            std::format( "C0..3 A {:.0f}/{:.0f}/{:.0f}/{:.0f} L {:.0f}/{:.0f}/{:.0f}/{:.0f}%",
                         probe.agentCorners[0] * 100, probe.agentCorners[1] * 100,
                         probe.agentCorners[2] * 100, probe.agentCorners[3] * 100,
                         probe.localCorners[0] * 100, probe.localCorners[1] * 100,
                         probe.localCorners[2] * 100, probe.localCorners[3] * 100 ) );
        fs_utl::DebugScreenText( 136, 86, "Diagonal C0-C3; interpolate A and L separately, then MAX" );
    }
    // A mismatch is useful evidence (e.g. P86's object/floor cache key).
    // Always keep the measured render stages above, rather than substituting
    // a fresh diagnostic evaluation for the value actually drawn.
    if ( probe.owner )
    {
        const bool smooth = c.lights.gouraud && r.smooth && !r.object;
        const float local = smooth ? fs_eng::gouraudLight( r, probe.localCorners ) : probe.localCorners[0];
        const float expected = std::max( probe.agentLevel, local );
        if ( std::abs( expected - probe.localLevel ) > 1e-6 )
        {
            fs_utl::DebugScreenText( 136, 86, "WARNING: local model != rendered cache value (see P86)" );
        }
    }
    std::vector<const fs_eng::LightSourceDebug*> sorted;
    for ( const auto& s : probe.sources )
    {
        if ( s.agent || s.level > probe.ambient + 1e-6 ||
             *std::max_element( s.corners.begin( ), s.corners.end( ) ) > probe.ambient + 1e-6 )
        {
            sorted.push_back( &s );
        }
    }
    std::stable_sort( sorted.begin( ), sorted.end( ),
                      []( auto* a, auto* b )
                      {
                          return a->level > b->level;
                      } );
    const size_t count = std::min( size_t( 5 ), sorted.size( ) );
    fs_utl::DebugScreenText(
        136, 98,
        std::format( "Top {}/{} relevant sources / rays: green clear, red blocked", count, sorted.size( ) ) );
    for ( size_t i = 0; i < count; ++i )
    {
        const auto& s = *sorted[i];
        const int y = 110 + int( i ) * 44;
        const std::string name =
            s.agent ? std::format( "A{}", slots[s.index] + 1 ) : std::format( "L{}", s.index );
        auto position = s.position;
        if ( s.agent && !s.shadowed )
        {
            const auto p = pMission_->getSquad( )->member( slots[s.index] )->position( );
            position = { p.tx + p.ox / 256.0, p.ty + p.oy / 256.0, p.tz + p.oz / 128.0 };
        }
        fs_utl::DebugScreenText( 136, y,
                                 std::format( "{} XYZ {:.2f},{:.2f},{:.2f} power {:.0f}% r{:.1f} -> {:.1f}%",
                                              name, position.x, position.y, position.z, s.power * 100,
                                              s.radius, s.level * 100 ) );
        fs_utl::DebugScreenText( 136, y + 10,
                                 std::format( "{} Vraw {:.2f} -> V {:.2f} / shadow {:.0f}% / d {:.2f}",
                                              s.agent && s.shadowed ? "Cached FOV" : "Unshadowed",
                                              s.rawVisibility, s.visibility, (1-s.visibility) * 100,
                                              s.distance ) );
        fs_utl::DebugScreenText( 136, y + 20, s.reason );
        if ( s.rays.empty( ) )
        {
            line( screen( position ), mouse, s.level > probe.ambient ? cyan : red );
        }
        for ( const auto& ray : s.rays )
        {
            line( screen( ray.from ), screen( ray.to ), ray.clear ? green : red );
        }
        auto hit = std::find_if( s.rays.begin( ), s.rays.end( ),
                                 []( const auto& ray )
                                 {
                                     return !ray.clear && ray.hit.x >= 0 && !ray.hit.outside;
                                 } );
        if ( hit != s.rays.end( ) )
        {
            const auto h = hit->hit;
            const auto p = screen( { h.x + 0.5, h.y + 0.5, h.z + 0.5 } );
            line( { p.x - 4, p.y - 4 }, { p.x + 4, p.y + 4 }, red );
            line( { p.x - 4, p.y + 4 }, { p.x + 4, p.y - 4 }, red );
            fs_utl::DebugScreenText( 136, y + 30,
                                     std::format( "First blocker {},{},{} {} (cached geometry)", h.x, h.y,
                                                  h.z, fs_eng::tileShadowName( h.kind ) ) );
        }
    }
}

// Draw the enabled map diagnostics.
void MapRenderer::renderDebug( const Point2D& viewport )
{
    auto& console = fs_utl::DebugConsole::instance( );
    if ( !console.visibility.enabled )
    {
        visibilityContour_.clear( );
        visibilityPed_ = nullptr;
    }
    if ( !pMission_->isTestLevel( ) && !console.ids && !console.pathfinding.enabled &&
         !console.agentStats.enabled && !console.agentDrawing.enabled && !console.visibility.enabled )
    {
        return;
    }
    using Movable = fs_knl::ShootableMovableMapObject;
    using Result = Movable::PathDebug::Result;
    auto project = [&]( const fs_knl::TilePoint& tile )
    {
        Point2D point;
        pMap_->tileToScreenPoint( tile, &point );
        point.x += kGameplayPanelWidth - viewport.x;
        point.y += -viewport.y - (tile.tz * 128 + tile.oz) * fs_eng::Tile::kTileHeight / (3*128) +
                   fs_eng::Tile::kTileHeight / 3;
        return point;
    };
    const auto cyan = fs_utl::DebugNamedColor( "cyan" );
    const auto yellow = fs_utl::DebugNamedColor( "yellow" );
    const auto red = fs_utl::DebugNamedColor( "red" );
    const auto orange = fs_utl::DebugNamedColor( "orange" );
    auto segment = [&]( Point2D a, Point2D b, fs_utl::DebugColor color )
    {
        if ( std::max( a.x, b.x ) < 129 || std::min( a.x, b.x ) >= viewWidth_ || std::max( a.y, b.y ) < 0 ||
             std::min( a.y, b.y ) >= viewHeight_ )
        {
            return;
        }
        fs_utl::DebugWorldLineTo( a.x, a.y, b.x, b.y, color );
    };
    auto cross = [&]( Point2D p, fs_utl::DebugColor color )
    {
        segment( { p.x - 3, p.y }, { p.x + 3, p.y }, color );
        segment( { p.x, p.y - 3 }, { p.x, p.y + 3 }, color );
    };
    if ( pMission_->isTestLevel( ) )
    {
        fs_utl::DebugScreenText( 136, 4, "TEST LEVEL / test.save / test.load / test.reset / test.ai on|off" );
        const auto green = fs_utl::DebugNamedColor( "lime" );
        if ( pMission_->testResetZone )
        {
            const fs_knl::TilePoint corners[] = {
                { 40, 40, 1, 0, 0 }, { 44, 40, 1, 0, 0 }, { 44, 44, 1, 0, 0 }, { 40, 44, 1, 0, 0 } };
            for ( int i = 0; i < 4; ++i )
            {
                segment( project( corners[i] ), project( corners[(i+1) % 4] ), green );
            }
            const auto label = project( { 40, 40, 1, 0, 0 } );
            fs_utl::DebugWorldText( label.x, label.y - 10, "RESET" );
        }
        for ( int id = 0; id < 256; ++id )
        {
            const int column = id % 16;
            const int row = (id%64) / 16;
            int x = 0;
            int y = 0;
            switch ( id / 64 )
            {
                case 0:
                    x = 4 + 3 * column;
                    y = 4 + 3 * row;
                    break;
                case 1:
                    x = 80 + 3 * row;
                    y = 4 + 3 * column;
                    break;
                case 2:
                    x = 32 + 3 * column;
                    y = 80 + 3 * row;
                    break;
                case 3:
                    x = 4 + 3 * row;
                    y = 32 + 3 * column;
                    break;
            }
            if ( x >= pMap_->maxX( ) || y >= pMap_->maxY( ) )
            {
                continue;
            }
            const auto label = project( { x, y, 1, 128, 128 } );
            if ( label.x >= 129 && label.x < viewWidth_ && label.y >= 0 && label.y < viewHeight_ )
            {
                fs_utl::DebugWorldText( label.x, label.y + 5,
                                        std::format( "T:{}", pMap_->tileAt( x, y, 1 ) ) );
            }
        }
    }
    auto selectedPed = [&]( const fs_utl::DebugConsole::AgentDebugFilter& filter ) -> fs_knl::PedInstance*
    {
        if ( filter.slot )
        {
            if ( auto* squad = pMission_->getSquad( ) )
            {
                return squad->member( filter.id - 1 );
            }
        }
        else
        {
            for ( size_t i = 0; i < pMission_->numPeds( ); ++i )
            {
                if ( pMission_->ped( i )->id( ) == filter.id )
                {
                    return pMission_->ped( i );
                }
            }
        }
        return nullptr;
    };
    if ( console.visibility.enabled )
    {
        auto* ped = selectedPed( console.visibility );
        if ( !ped )
        {
            visibilityContour_.clear( );
            visibilityPed_ = nullptr;
            fs_utl::DebugScreenText( 136, 326, "Visibility: tracked ped not in this mission" );
        }
        else
        {
            auto* weapon = ped->selectedWeapon( );
            const bool armed = weapon && weapon->canShoot( );
            const double range = armed ? weapon->range( ) : ped->perceptionRange( );
            const auto now = std::chrono::steady_clock::now( );
            if ( ped != visibilityPed_ || range != visibilityRange_ ||
                 now - visibilityRefresh_ >= std::chrono::milliseconds( 250 ) )
            {
                visibilityContour_ = pMission_->shootingVisibilityContour( ped, range );
                visibilityRefresh_ = now;
                visibilityPed_ = ped;
                visibilityRange_ = range;
            }
            auto screen = [&]( fs_knl::WorldPoint point )
            {
                fs_knl::TilePoint tile;
                point.convertToTilePoint( &tile );
                return project( tile );
            };
            for ( size_t i = 1; i < visibilityContour_.size( ); ++i )
            {
                segment( screen( visibilityContour_[i - 1] ), screen( visibilityContour_[i] ), cyan );
            }
            fs_utl::DebugScreenText( 136, 326,
                                     std::format( "LOS P:{} / {} range {:.0f} / 256 rays, 4 Hz, horizontal",
                                                  ped->id( ), armed ? "weapon" : "sight", range ) );
        }
    }
    auto agentPanel = [&]( const fs_utl::DebugConsole::AgentDebugFilter& filter, bool beside )
    {
        if ( !filter.enabled )
        {
            return;
        }
        auto* ped = selectedPed( filter );
        if ( !ped )
        {
            fs_utl::DebugScreenText(
                136, beside ? 120 : 12,
                std::format( "Agent {}:{}: not in this mission", filter.slot ? "slot" : "P", filter.id ) );
            return;
        }
        const auto point = project( ped->position( ) );
        if ( beside )
        {
            const auto green = fs_utl::DebugNamedColor( "lime" );
            const auto magenta = fs_utl::DebugNamedColor( "magenta" );
            const auto white = fs_utl::DebugNamedColor( "white" );
            const fs_knl::WorldPoint position( ped->position( ) );
            const agent_debug::Point center{ static_cast<double>( position.x ),
                                             static_cast<double>( position.y ) };
            auto screen = [&]( agent_debug::Point p )
            {
                fs_knl::WorldPoint world = position;
                world.x = static_cast<int>( std::lround( p.x ) );
                world.y = static_cast<int>( std::lround( p.y ) );
                fs_knl::TilePoint tile;
                world.convertToTilePoint( &tile );
                return project( tile );
            };
            auto outline = [&]( const std::vector<agent_debug::Point>& points, fs_utl::DebugColor color,
                                bool dashed = false )
            {
                for ( size_t i = 1; i < points.size( ); ++i )
                {
                    const auto from = screen( points[i - 1] );
                    const auto to = screen( points[i] );
                    if ( !dashed )
                    {
                        segment( from, to, color );
                    }
                    else
                    {
                        agent_debug::dashedLine(
                            { double( from.x ), double( from.y ) }, { double( to.x ), double( to.y ) },
                            [&]( agent_debug::Point a, agent_debug::Point b )
                            {
                                segment( { int( std::lround( a.x ) ), int( std::lround( a.y ) ) },
                                         { int( std::lround( b.x ) ), int( std::lround( b.y ) ) }, color );
                            } );
                    }
                }
            };
            outline( agent_debug::circle( center, ped->perceptionRange( ) ), green );
            outline( agent_debug::circle( center, ped->movementSpeedLimit( ) ), cyan, true );
            const auto tip = screen( agent_debug::ray( center, ped->direction( ), ped->speed( ) ) );
            segment( point, tip, cyan );
            cross( tip, cyan );
            cross( point, white );
            if ( auto* weapon = ped->selectedWeapon( ); weapon && weapon->canShoot( ) )
            {
                outline( agent_debug::circle( center, weapon->range( ) ), yellow );
                outline( agent_debug::cone( center, ped->direction( ), weapon->range( ),
                                            ped->shotSpreadAngle( weapon->getClass( ) ) ),
                         magenta );
                if ( weapon->getClass( )->impactsPerAmmo( ) > 1 )
                {
                    outline( agent_debug::cone( center, ped->direction( ), weapon->range( ),
                                                weapon->getClass( )->shotAngle( ) ),
                             orange, true );
                }
            }
            if ( ped->isEnergyShieldActivated( ) )
            {
                outline( agent_debug::circle( center, 48 ), cyan );
            }
            // Compact meters at the actor; complete numbers remain in stat agent.
            const int bx = std::clamp( point.x + 12, 148, 558 );
            const int by = std::clamp( point.y - 76, 4, 310 );
            auto bar = [&]( int row, const char* label, double fraction, fs_utl::DebugColor color )
            {
                const int y = by + row * 10;
                fs_utl::DebugWorldText( bx - 12, y - 4, label );
                segment( { bx, y }, { bx + 64, y }, white );
                const int width = static_cast<int>( 64 * std::clamp( fraction, 0.0, 1.0 ) );
                for ( int dy = -1; dy <= 1; ++dy )
                {
                    if ( width )
                    {
                        segment( { bx, y + dy }, { bx + width, y + dy }, color );
                    }
                }
            };
            bar( 0, "H",
                 ped->startHealth( ) > 0 ? static_cast<double>( ped->health( ) ) / ped->startHealth( ) : 0,
                 green );
            auto stimBar = [&]( int row, const char* label, IPAStim& stim, fs_utl::DebugColor color )
            {
                bar( row, label, stim.amount( ) / 100.0, color );
                const int y = by + row * 10;
                const int dependency = bx + 64 * stim.dependency( ) / 100;
                const int effect = bx + 64 * stim.effect( ) / 100;
                segment( { dependency, y - 3 }, { dependency, y + 3 }, white );
                segment( { effect, y + 2 }, { effect, y + 4 }, orange );
            };
            stimBar( 1, "I", ped->intelligence( ), magenta );
            stimBar( 2, "P", ped->perception( ), green );
            stimBar( 3, "A", ped->adrenaline( ), red );
            bar( 4, "R", ped->getShootReactionTime( ) / 800.0, orange );
            if ( auto* weapon = ped->selectedWeapon( ); weapon && ped->isEnergyShieldActivated( ) )
            {
                bar( 5, "S",
                     weapon->ammoCapacity( ) > 0
                         ? static_cast<double>( weapon->ammoRemaining( ) ) / weapon->ammoCapacity( )
                         : 0,
                     cyan );
            }
            fs_utl::DebugWorldText( bx - 12, by + 60,
                                    std::format( "P:{} {}{}", ped->id( ),
                                                 ped->autonomousDefenseEnabled( ) ? "AUTO" : "MAN",
                                                 ped->isAutonomousFiring( ) ? " FIRE" : "" ) );
            auto legend = [&]( int row, fs_utl::DebugColor color, const char* text )
            {
                segment( { 136, 344 + row * 11 }, { 146, 344 + row * 11 }, color );
                fs_utl::DebugWorldText( 152, 340 + row * 11, text );
            };
            legend( 0, green, "Sight radius (walls not tested)" );
            legend( 1, yellow, "Weapon range; magenta aim / orange pellets" );
            legend( 2, cyan, "Move: arrow current / dashed max in 1s" );
            legend( 3, white, "H HP / IPA dose+dep|effect / R 0-800ms / S shield" );
            return;
        }
        // Keep the complete readout on the map, even when the tracked ped is offscreen.
        const int x = beside ? std::clamp( point.x + 8, 136, 160 ) : 136;
        const int y = beside ? std::clamp( point.y - 100, 0, 280 ) : 12;
        int row = 0;
        auto line = [&]( std::string text )
        {
            if ( beside )
            {
                fs_utl::DebugWorldText( x, y + 10 * row++, std::move( text ) );
            }
            else
            {
                fs_utl::DebugScreenText( x, y + 10 * row++, std::move( text ) );
            }
        };
        line( std::format( "P:{} HP {}/{} {} model:{}", ped->id( ), ped->health( ), ped->startHealth( ),
                           ped->isDead( )       ? "dead"
                           : ped->isOurAgent( ) ? "ours"
                                                : "other",
                           ped->experimentalIPAEnabled( ) ? "IPA EXP" : "legacy" ) );
        line( std::format( "Speed {}/{} world-u/s; sight {} u", ped->speed( ), ped->movementSpeedLimit( ),
                           ped->perceptionRange( ) ) );
        auto ipa = [&]( const char* name, IPAStim& stim )
        {
            line( std::format( "{} dose:{} dep:{} eff:{} x{:.2f}", name, stim.amount( ), stim.dependency( ),
                               stim.effect( ), stim.getMultiplier( ) ) );
        };
        ipa( "I", ped->intelligence( ) );
        ipa( "P", ped->perception( ) );
        ipa( "A", ped->adrenaline( ) );
        line( std::format( "Reaction {} ms; aim spread x{:.2f}", ped->getShootReactionTime( ),
                           ped->getShotSpreadMultiplier( ) ) );
        line( std::format( "Chest {} armor:{}% regen:{}ms",
                           ped->experimentalChestEnabled( ) ? "EXP" : "legacy",
                           ped->chestProtectionPercent( ), ped->chestRegenerationPeriod( ) ) );
        line( std::format( "Defense:{} auto-fire:{} shield:{}", ped->autonomousDefenseEnabled( ),
                           ped->isAutonomousFiring( ), ped->isEnergyShieldActivated( ) ) );
        auto* weapon = ped->selectedWeapon( );
        if ( !weapon )
        {
            line( "Weapon: none" );
            return;
        }
        line( std::format( "{} ammo:{} range:{} u", weapon->name( ), weapon->ammoRemaining( ),
                           weapon->range( ) ) );
        if ( weapon->canShoot( ) )
        {
            auto* cls = weapon->getClass( );
            line( std::format( "Shot gap:{} reload:{} burst:{} ms", ped->getTimeBetweenShoots( weapon ),
                               cls->reloadTime( ), cls->fireRate( ) ) );
            const double aimAngle = ped->shotSpreadAngle( cls );
            line( std::format( "Aim cone:{:.2f} deg; pellet cone:{:.2f}", aimAngle,
                               cls->impactsPerAmmo( ) > 1 ? cls->shotAngle( ) : 0.0 ) );
        }
    };
    agentPanel( console.agentStats, false );
    agentPanel( console.agentDrawing, true );
    if ( console.pathfinding.enabled )
    {
        fs_utl::DebugScreenText( 136, 390, "Routes cyan / failed red / partial orange; target +yellow" );
    }
    bool tracked = false;
    auto draw = [&]( Movable* object, bool vehicle )
    {
        const auto point = project( object->position( ) );
        const bool visible = object->isDrawable( ) && point.x >= 129 && point.x < viewWidth_ &&
                             point.y >= 0 && point.y < viewHeight_ + 20;
        const auto id = std::format( "{}:{}", vehicle ? "V" : "P", object->id( ) );
        if ( console.ids && visible )
        {
            fs_utl::DebugWorldText( point.x, point.y - 24, id );
        }
        if ( !console.pathfinding.matches( vehicle, object->id( ) ) )
        {
            return;
        }
        tracked = true;
        const auto& info = object->pathDebug( );
        const char* result = "never";
        switch ( info.result )
        {
            case Result::Never:
                break;
            case Result::Searching:
                result = "searching";
                break;
            case Result::Found:
                result = "found";
                break;
            case Result::Partial:
                result = "partial";
                break;
            case Result::Failed:
                result = "failed";
                break;
            case Result::Direct:
                result = "direct";
                break;
        }
        const char* state = object->isDead( )            ? "dead"
                            : !object->hasDestination( ) ? "idle"
                            : object->isMoving( )        ? "following"
                                                         : "waiting";
        const auto color = info.result == Result::Failed    ? red
                           : info.result == Result::Partial ? orange
                                                            : cyan;
        auto previous = point;
        for ( const auto& tile : object->debugRoute( ) )
        {
            auto next = project( tile );
            segment( previous, next, color );
            previous = next;
        }
        if ( info.requests )
        {
            auto from = project( info.from );
            auto to = project( info.target );
            cross( from, cyan );
            cross( to, yellow );
            // A direct connection identifies the requested endpoints independently of the actual route.
            if ( object->debugRoute( ).empty( ) || info.result == Result::Failed )
            {
                segment( from, to, color );
            }
        }
        const auto status = std::format( "{} {} {} n={} {:.2f}ms", id, state, result,
                                         object->debugRoute( ).size( ), info.milliseconds );
        if ( visible )
        {
            const int x = std::clamp( point.x, 129, 632 );
            fs_utl::DebugWorldText( x, point.y - 14, status );
            if ( info.requests )
            {
                fs_utl::DebugWorldText( x, point.y - 4,
                                        std::format( "({},{},{}) -> ({},{},{}) #{}", info.from.tx,
                                                     info.from.ty, info.from.tz, info.target.tx,
                                                     info.target.ty, info.target.tz, info.requests ) );
            }
        }
        else if ( console.pathfinding.id >= 0 )
        {
            fs_utl::DebugScreenText( 136, 380, status + " [offscreen]" );
        }
    };
    for ( size_t i = 0; i < pMission_->numPeds( ); ++i )
    {
        draw( pMission_->ped( i ), false );
    }
    for ( size_t i = 0; i < pMission_->numVehicles( ); ++i )
    {
        draw( pMission_->vehicle( i ), true );
    }
    if ( console.pathfinding.enabled && console.pathfinding.id >= 0 && !tracked )
    {
        fs_utl::DebugScreenText( 136, 380,
                                 std::format( "Tracking {}:{}: not in this mission",
                                              console.pathfinding.vehicle ? "V" : "P",
                                              console.pathfinding.id ) );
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
                 fs_utl::DebugConsole::instance( ).lights.headlights &&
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
