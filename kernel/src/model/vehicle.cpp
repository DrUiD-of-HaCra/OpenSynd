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

#include "fs-utils/debug/debug.h"
#include "fs-kernel/model/vehicle.h"

#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>

#include "fs-engine/gfx/animationmanager.h"
#include "fs-kernel/model/mission.h"
#include "fs-kernel/model/shot.h"
#include "fs-kernel/mgr/missionmanager.h"

namespace fs_knl {

const uint8_t Vehicle::kVehicleTypeLargeArmored = 0x01;
const uint8_t Vehicle::kVehicleTypeLargeArmoredDamaged = 0x04;
const uint8_t Vehicle::kVehicleTypeTrainHead = 0x05;
const uint8_t Vehicle::kVehicleTypeTrainBody = 0x09;
const uint8_t Vehicle::kVehicleTypeRegularCar = 0x0D;
const uint8_t Vehicle::kVehicleTypeFireFighter = 0x11;
const uint8_t Vehicle::kVehicleTypeSmallArmored = 0x1C;
const uint8_t Vehicle::kVehicleTypePolice = 0x24;
const uint8_t Vehicle::kVehicleTypeMedics = 0x28;

void Vehicle::draw(const Point2D &screenPos)
{
    Point2D posWithOffs = screenPos;
    posWithOffs.y += fs_eng::Tile::kTileHeight / 3;
    posWithOffs = addOffs(posWithOffs);

    // ensure on map
    if (posWithOffs.x < 90 || posWithOffs.y < -20)
        return;

    //offset anim depends on direction
    // for regular animation there is an empty animation between
    // each animation so we skip one out of 2
    uint16_t offsetAnim = getDiscreteDirection(4);
    if (animationPlayer_->isCurrentAnimation(regularAnimation_)) {
        offsetAnim *= 2;
    }
    animationPlayer_->draw(posWithOffs, offsetAnim);
}

void Vehicle::doUpdateState(uint32_t elapsed) {
    if (health_ > 0) {
        doMove(elapsed, NULL);
    }
}

/**
 * Adds given ped to the list of passengers.
 * \param pPed PedInstance*
 * \return void
 *
 */
void Vehicle::addPassenger(PedInstance *pPed) {
    if ( !containsPed( pPed ) && (!isCar( ) || hasFreeSeat( )) )
    {
        passengers_.push_back(pPed);
        pPed->putInVehicle(this);
    }
}

/*!
 * Removes given passenger from vehicle.
 * \param pPed Ped to remove
 */
void Vehicle::dropPassenger(PedInstance *pPed) {
    for (std::list<PedInstance *>::iterator it = passengers_.begin();
        it != passengers_.end(); it++)
        {
            if ((*it)->id() == pPed->id()) {
                pPed->leaveVehicle();
                passengers_.erase(it);
                return;
            }
        }
}

/*!
 * Returns true if at least one of our agent is inside the vehicle.
 */
bool Vehicle::containsOurAgents() {
    for (std::list<PedInstance *>::iterator it = passengers_.begin();
        it != passengers_.end(); it++)
    {
        if ((*it)->isOurAgent()) {
            return true;
        }
    }
    return false;
}

// Calculate how far the observer can inspect a vehicle's occupants.
int Vehicle::occupancyInspectionRange( PedInstance* observer )
{
    if ( !observer )
    {
        return 0;
    }
    auto* eyes = observer->slot( Mod::MOD_EYES );
    const int level = eyes ? static_cast<int>( eyes->getVersion( ) ) + 1 : 0;
    return std::max( 0, observer->perceptionRange( ) ) * (4+level) / 8;
}

// Check the observer's range and line of sight to the vehicle.
bool Vehicle::canInspectOccupants( Mission* mission, PedInstance* observer )
{
    if ( !mission || !observer || !observer->isOurAgent( ) || !observer->isAlive( ) || !isAlive( ) )
    {
        return false;
    }
    if ( observer->inVehicle( ) == this )
    {
        return true;
    }
    const int range = occupancyInspectionRange( observer );
    WorldPoint origin( observer->position( ) );
    WorldPoint endpoint( position( ) );
    origin.z += observer->sizeZ( ) / 2;
    endpoint.z += sizeZ( ) / 2;
    const double distance = std::hypot( double( endpoint.x - origin.x ), double( endpoint.y - origin.y ),
                                        double( endpoint.z - origin.z ) );
    if ( range <= 0 || distance > range )
    {
        return false;
    }
    ShootableMapObject* blocker = nullptr;
    const ShootableMapObject* originObject =
        observer->inVehicle( ) ? static_cast<ShootableMapObject*>( observer->inVehicle( ) ) : observer;
    return mission->checkIfBlockersInShootingLine( origin, &blocker, &endpoint, true, false, range, nullptr,
                                                   originObject ) == 1 ||
           blocker == this;
}

/*!
 * Returns true if the vehicle contains peds considered hostile by the given ped.
 * \param pPed The ped evaluating the hostility of the vehicle
 * \param hostile_desc_alt Parameter for evaluating the hostility
 * \return True if at least one hostile ped is found.
 */
bool Vehicle::containsHostilesForPed(PedInstance* p,
                                          unsigned int hostile_desc_alt)
{
    for (std::list<PedInstance *>::iterator it = passengers_.begin();
        it != passengers_.end(); it++)
    {
        if (p->isHostileTo((ShootableMapObject *)(*it), hostile_desc_alt))
            return true;
    }
    return false;
}

/*!
 * Initialize the animations to use for this vehicle
 * @param baseSpriteAnimationId the base animation id to use
 */
void Vehicle::setAnimations(uint16_t baseSpriteAnimationId) {
    regularAnimation_ = animationPlayer_->addAnimation(baseSpriteAnimationId);

    burningAnimation_ = 
        animationPlayer_->addAnimation(baseSpriteAnimationId + 8,
                                       fs_eng::kAnimationModeLoop, 8, 10000);

    burntAnimation_ = animationPlayer_->addAnimation(baseSpriteAnimationId + 12);
}

void Vehicle::handleAnimationEnded() {
    if (animationPlayer_->isCurrentAnimation(burningAnimation_)) {
        // At the end of burning animation, there is the burnt animation
        animationPlayer_->play(burntAnimation_);
    }
}

GenericCar::GenericCar(uint16_t anId, uint8_t aType, Map *pMap, int maxSpeed):
    Vehicle(anId, aType, pMap, maxSpeed) {
    pDriver_ = NULL;
    hold_on_.wayFree = 0;
}

uint16_t GenericCar::tileDir(int x, int y, int z) {
    uint16_t dir = 0x0;
    int near_tile;

    switch(pMap_->tileAt(x, y, z)){
        case 80:
            if(pMap_->tileAt(x + 1, y, z) == 80)
                dir = (0)|(0xFFF0);
            if(pMap_->tileAt(x - 1, y, z) == 80)
                dir = (4<<8)|(0xF0FF);
            break;
        case 81:
            if(pMap_->tileAt(x, y - 1, z) == 81)
                dir = (2<<4)|(0xFF0F);
            if(pMap_->tileAt(x, y + 1, z) == 81)
                dir = (6<<12)|(0x0FFF);
            break;
        case 106:
            dir = (0)|(2<<4)|(6<<12)|(0x0F00);

            if(pMap_->tileAt(x + 1, y - 1, z) != 118)
                dir |= 0x0FF0;
            if(pMap_->tileAt(x + 1, y + 1, z) != 118)
                dir |= 0xFF00;
            near_tile = pMap_->tileAt(x + 1, y, z);
            if (near_tile == 108 || near_tile == 109)
                dir = (dir & 0x0FFF) | 0x6000;

            break;
        case 107:
            dir = (2<<4)|(4<<8)|(6<<12)|(0x000F);

            if(pMap_->tileAt(x - 1, y - 1, z) != 118)
                dir |= 0x00FF;
            if(pMap_->tileAt(x - 1, y + 1, z) != 118)
                dir |= 0xF00F;
            near_tile = pMap_->tileAt(x - 1, y, z);
            if (near_tile == 108 || near_tile == 109)
                dir = (dir & 0xFF0F) | 0x0020;

            break;
        case 108:
            dir = (0)|(2<<4)|(4<<8)|(0xF000);

            if(pMap_->tileAt(x + 1, y - 1, z) != 118)
                dir |= 0xF00F;
            if(pMap_->tileAt(x - 1, y - 1, z) != 118)
                dir |= 0xFF00;
            near_tile = pMap_->tileAt(x, y - 1, z);
            if (near_tile == 106 || near_tile == 107)
                dir = dir & 0xFFF0;

            break;
        case 109:
            dir = (0)|(4<<8)|(6<<12)|(0x00F0);

            if(pMap_->tileAt(x + 1, y + 1, z) != 118)
                dir |= 0x00FF;
            if(pMap_->tileAt(x - 1, y + 1, z) != 118)
                dir |= 0x0FF0;
            near_tile = pMap_->tileAt(x, y + 1, z);
            if (near_tile == 106 || near_tile == 107)
                dir = (dir & 0xF0FF) | 0x0400;

            break;
        case 110:
            dir = (0) | (2<<4)|(0xFF00);
            break;
        case 111:
            dir = (0) | (6<<12)|(0x0FF0);
            break;
        case 112:
            dir = (2<<4)|(4<<8)|(0xF00F);
            break;
        case 113:
            dir = (4<<8)|(6<<12)|(0x00FF);
            break;
        /*case 119:
            // TODO: Greenland map needs fixing
            dir = 0xFFFF;
            near_tile = pMap_->tileAt(x, y + 1, z);
            if (near_tile == 107 || near_tile == 225 || near_tile == 226)
                dir = (dir & 0xF0FF) | 0x0400;
            near_tile = pMap_->tileAt(x, y + 1, z);
            if (near_tile == 106 || near_tile == 225 || near_tile == 226)
               dir &= 0xFFF0;
            near_tile = pMap_->tileAt(x + 1, y, z);
            if (near_tile == 109 || near_tile == 225 || near_tile == 226)
                dir = (dir & 0xFF0F) | 0x0020;
            near_tile = pMap_->tileAt(x - 1, y, z);
            if (near_tile == 108 || near_tile == 225 || near_tile == 226)
                dir = (dir & 0x0FFF) | 0x6000;
            if (dir ==0xFFFF)
                dir = 0x0;
            break;*/
        case 120:
            dir = (0)|(2<<4)|(0xFF00);
            break;
        case 121:
            dir = (0)|(6<<12)|(0x0FF0);
            break;
        case 122:
            dir = (4<<8)|(6<<12)|(0x00FF);
            break;
        case 123:
            dir = (2<<4)|(4<<8)|(0xF00F);
            break;
        case 225:/*
            if(pMap_->getTileAt(x + 1, y, z)->type() == Tile::kRoadPedCross)
                dir = (0)|(0xFFF0);
            else if(pMap_->getTileAt(x - 1, y, z)->type() == Tile::kRoadPedCross)
                dir = (4<<8)|(0xF0FF);
            else {*/
                dir = 0xFFFF;
                near_tile = pMap_->tileAt(x, y + 1, z);
                if (/*near_tile == 119 || */near_tile == 106
                    || near_tile == 107 || near_tile == 80 || near_tile == 225)
                    dir = (dir & 0xF0FF) | 0x0400;
                near_tile = pMap_->tileAt(x, y - 1, z);
                if (/*near_tile == 119 || */near_tile == 106
                    || near_tile == 107 || near_tile == 80 || near_tile == 225)
                    dir &= 0xFFF0;
                near_tile = pMap_->tileAt(x + 1, y, z);
                if (/*near_tile == 119 || */near_tile == 108 || near_tile == 81)
                    dir = (dir & 0xFF0F) | 0x0020;
                near_tile = pMap_->tileAt(x - 1, y, z);
                if (/*near_tile == 119 || */near_tile == 109 || near_tile == 81)
                    dir = (dir & 0x0FFF) | 0x6000;
                if (dir == 0xFFFF)
                    dir = 0x0;
            //}
            break;
        case 226:/*
            if(pMap_->getTileAt(x, y - 1, z)->type() == Tile::kRoadPedCross)
                dir = (2<<4)|(0xFF0F);
            else if(pMap_->getTileAt(x, y + 1, z)->type() == Tile::kRoadPedCross)
                dir = (6<<12)|(0x0FFF);
            else {*/
                dir = 0xFFFF;
                near_tile = pMap_->tileAt(x, y + 1, z);
                if (/*near_tile == 119 || */near_tile == 106 || near_tile == 80)
                    dir = (dir & 0xF0FF) | 0x0400;
                near_tile = pMap_->tileAt(x, y - 1, z);
                if (/*near_tile == 119 || */near_tile == 107 || near_tile == 80)
                    dir &= 0xFFF0;
                near_tile = pMap_->tileAt(x + 1, y, z);
                if (/*near_tile == 119 || */near_tile == 108 || near_tile == 109
                    || near_tile == 81 || near_tile == 226)
                    dir = (dir & 0xFF0F) | 0x0020;
                near_tile = pMap_->tileAt(x - 1, y, z);
                if (/*near_tile == 119 || */near_tile == 108 || near_tile == 109
                    || near_tile == 81 || near_tile == 226)
                    dir = (dir & 0x0FFF) | 0x6000;
                if (dir == 0xFFFF)
                    dir = 0;
            //}
            break;
        default:
            dir = 0xFFFF;
    }

    return dir;
}

bool GenericCar::dirWalkable(TilePoint *p, int x, int y, int z) {
    if(!(pMap_->isTileWalkableByCar(x,y,z)))
        return false;

    uint16_t dirStart = tileDir(p->tx,p->ty,p->tz);
    uint16_t dirEnd = tileDir(x,y,z);
    if (dirStart == 0x0 || dirEnd == 0x0)
        return false;
    if (dirStart == 0xFFFF || dirEnd == 0xFFFF)
        return true;

    if (((dirStart & 0xF000) != 0xF000)
        || ((dirEnd & 0xF000) != 0xF000))
        if ((dirStart & 0xF000) == (dirEnd & 0xF000))
                return true;
    if (((dirStart & 0x0F00) != 0x0F00)
        || ((dirEnd & 0x0F00) != 0x0F00))
        if ((dirStart & 0x0F00) == (dirEnd & 0x0F00))
                return true;
    if (((dirStart & 0x00F0) != 0x00F0)
        || ((dirEnd & 0x00F0) != 0x00F0))
        if ((dirStart & 0x00F0) == (dirEnd & 0x00F0))
                return true;
    if (((dirStart & 0x000F) != 0x000F)
        || ((dirEnd & 0x000F) != 0x000F))
        if ((dirStart & 0x000F) == (dirEnd & 0x000F))
                return true;

    return false;
}

/*!
 * Sets a destination point for the vehicle to reach at given speed.
 * \param pMission
 * \param destinationPt destination point
 * \return true if destination has been set correctly.
 */
bool GenericCar::initMovementToDestination( [[maybe_unused]] Mission* pMission,
                                            const TilePoint& destinationPt )
{
    fs_utl::DebugScope scope( fs_utl::Metric::Pathfinding );
    PathDebugProbe debug( *this, destinationPt );
    const double retainedSpeed = hasDestination( ) && speed( ) > 0 ? driveSpeed_ : 0;
    clearDestination( );
    driveSpeed_ = 0;
    driveRemainderX_ = driveRemainderY_ = 0;
    driveTimeRemainder_ = 0;
    if ( !pMap_ || !isDrawable( ) || isDead( ) || movementSpeedLimit( ) <= 0 )
    {
        return debug.finish( false );
    }
    const int z = pos_.tz - 1;
    if ( z < 0 || z >= pMap_->maxZ( ) )
    {
        return debug.finish( false );
    }

    int x = destinationPt.tx;
    int y = destinationPt.ty;
    int targetZ = destinationPt.tz;
    pMap_->adjXYZ( x, y, targetZ );
    int basex = pos_.tx, basey = pos_.ty;
    std::vector<TilePoint> path2add;
    if ( !pMap_->isTileWalkableByCar( basex, basey, z ) )
    {
        TilePoint currentPos( basex, basey, z, pos_.ox, pos_.oy );
        if ( !findPathToNearestWalkableTile( currentPos, &basex, &basey, &path2add ) )
        {
            return debug.finish( false );
        }
    }

    // Include arrival direction in the visited state: a one-way junction may
    // need to be approached from another side. Each state is expanded once.
    constexpr int dx[] = { -1, 1, 0, 0 };
    constexpr int dy[] = { 0, 0, -1, 1 };
    constexpr uint16_t reverse[] = { 0x0020, 0x6000, 0x0000, 0x0400 };
    constexpr uint16_t forbidden[] = { 0x6000, 0x0020, 0x0400, 0x0000 };
    constexpr uint16_t masks[] = { 0xF000, 0x00F0, 0x0F00, 0x000F };
    constexpr uint16_t lanes[] = { 0x6000, 0x0020, 0x0400, 0x0000 };
    constexpr uint16_t initialReverse[] = { 0x0400, 0x6000, 0x0000, 0x0020 };
    const int width = pMap_->maxX( );
    const int height = pMap_->maxY( );
    const auto state = [width]( int tx, int ty, int heading )
    {
        return (ty * width + tx) * 4 + heading;
    };
    int initialHeading = 0;
    while ( reverse[initialHeading] != initialReverse[getDiscreteDirection( 4 )] )
    {
        ++initialHeading;
    }
    const int start = state( basex, basey, initialHeading );
    std::vector<int> parent( static_cast<size_t>( width ) * height * 4, -2 );
    std::queue<int> open;
    parent[start] = -1;
    open.push( start );
    int best = start;
    int64_t bestDistance = std::numeric_limits<int64_t>::max( );
    const int64_t requestedX = static_cast<int64_t>( x ) * 256 + std::clamp( destinationPt.ox, 0, 255 );
    const int64_t requestedY = static_cast<int64_t>( y ) * 256 + std::clamp( destinationPt.oy, 0, 255 );
    while ( !open.empty( ) )
    {
        const int current = open.front( );
        open.pop( );
        TilePoint point( (current/4) % width, (current/4) / width, z );
        // Geometric nearest reachable street tile; equal distances keep the
        // first (shortest) BFS route. No watchdog returns a temporary detour.
        const int64_t distanceX = point.tx * 256 + 128 - requestedX;
        const int64_t distanceY = point.ty * 256 + 128 - requestedY;
        const int64_t distance = distanceX * distanceX + distanceY * distanceY;
        if ( distance < bestDistance )
        {
            best = current;
            bestDistance = distance;
        }
        if ( point.tx == x && point.ty == y )
        {
            best = current;
            break;
        }
        const uint16_t goodDir = tileDir( point.tx, point.ty, z );
        for ( int direction = 0; direction < 4; ++direction )
        {
            const int nx = point.tx + dx[direction];
            const int ny = point.ty + dy[direction];
            if ( nx < 0 || ny < 0 || nx >= width || ny >= height ||
                 reverse[current % 4] == forbidden[direction] ||
                 (goodDir != 0xFFFF && (goodDir & masks[direction]) != lanes[direction]) ||
                 !dirWalkable( &point, nx, ny, z ) )
            {
                continue;
            }
            const int next = state( nx, ny, direction );
            if ( parent[next] != -2 )
            {
                continue;
            }
            parent[next] = current;
            open.push( next );
        }
    }
    debug.partial = (best/4) % width != x || (best/4) / width != y;
    for ( int current = best; current != start; current = parent[current] )
    {
        dest_path_.push_front( TilePoint( (current/4) % width, (current/4) / width, z ) );
    }
    if ( dest_path_.empty( ) )
    {
        dest_path_.push_back( TilePoint( basex, basey, z ) );
    }

    if(!dest_path_.empty()) {
        // Adjusting offsets for correct positioning
        int curox = pos_.ox;
        int curoy = pos_.oy;
        for(std::list < TilePoint >::iterator it = dest_path_.begin();
            it != dest_path_.end(); it++)
        {
            // TODO : adjust offsets respecting direction relative to
            // close next tiles
            switch(tileDir(it->tx, it->ty, it->tz)) {
                case 0xFFF0:
                case 0xFF20:
                    it->ox = 200;
                    it->oy = 32;
                    curox = 200;
                    curoy = 32;
                    break;
                case 0xF4FF:
                    it->ox = 32;
                    it->oy = 200;
                    curox = 32;
                    curoy = 200;
                    break;
                case 0xFF2F:
                case 0xF42F:
                    it->ox = 32;
                    it->oy = 32;
                    curox = 32;
                    curoy = 32;
                    break;
                case 0x6FFF:
                case 0x64FF:
                    it->ox = 32;
                    it->oy = 200;
                    curox = 32;
                    curoy = 200;
                    break;
                case 0x6FF0:
                    it->ox = 200;
                    it->oy = 200;
                    curox = 200;
                    curoy = 200;
                    break;
                default:
#if 0
#if _DEBUG
                    printf("hmm tileDir %X at %i, %i, %i\n",
                        (unsigned int)tileDir(it->tileX(), it->tileY(),
                        it->tileZ()), it->tileX(), it->tileY(), it->tileZ());
                    printf("tileAt %i\n",
                        (unsigned int)pMap_->tileAt(
                        it->tileX(), it->tileY(), it->tileZ()));
#endif
#endif
                    it->ox = curox;
                    it->oy = curoy;
                    break;
            }
            it->tz = pos_.tz;
        }
    }
    if((!path2add.empty()) && (!dest_path_.empty())) {
        for (std::vector < TilePoint >::reverse_iterator it = path2add.rbegin();
            it != path2add.rend(); it++)
        {
            it->tz = pos_.tz;
            dest_path_.push_front(*it);
        }
    }

    driveDestination_ = dest_path_.back( );
    driveSpeed_ = retainedSpeed;
    setMovementSpeed( static_cast<int>( std::lround( driveSpeed_ ) ) );
    return debug.finish( true );
}

bool GenericCar::findPathToNearestWalkableTile(const TilePoint &startPt, int *basex, int *basey, std::vector < TilePoint > *path2add) {
    int dBest = 100000, dCur;
    std::vector < TilePoint > path2wtile;
    path2wtile.reserve(16);
    // we got somewhere we shouldn't, we need to find somewhere that is walkable
    TilePoint pntile = startPt;
    for (int i = 1; i < 16; i++) {
        if (pos_.tx + i >= pMap_->maxX())
            break;
        pntile.tx = pos_.tx + i;
        path2wtile.push_back(pntile);
        if (pMap_->isTileWalkableByCar(pos_.tx + i, pos_.ty, startPt.tz)) {
            dCur = i * i;
            if(dCur < dBest) {
                dBest = dCur;
                //path2add = path2wtile;
                path2add->assign(path2wtile.begin(), path2wtile.end());
                *basex = pos_.tx + i;
                *basey = pos_.ty;
                break;
            }
        }
    }

    path2wtile.clear();
    pntile = startPt;
    for (int i = -1; i > -16; --i) {
        if (pos_.tx + i < 0)
            break;
        pntile.tx = (pos_.tx + i);
        path2wtile.push_back(pntile);
        if (pMap_->isTileWalkableByCar(pos_.tx + i, pos_.ty, startPt.tz)) {
            dCur = i * i;
            if(dCur < dBest) {
                dBest = dCur;
                //path2add = path2wtile;
                path2add->assign(path2wtile.begin(), path2wtile.end());
                *basex = pos_.tx + i;
                *basey = pos_.ty;
                break;
            }
        }
    }

    path2wtile.clear();
    pntile = startPt;
    for (int i = -1; i > -16; --i) {
        if (pos_.ty + i < 0)
            break;
        pntile.ty = (pos_.ty + i);
        path2wtile.push_back(pntile);
        if (pMap_->isTileWalkableByCar(pos_.tx, pos_.ty + i, startPt.tz)) {
            dCur = i * i;
            if(dCur < dBest) {
                dBest = dCur;
                //path2add = path2wtile;
                path2add->assign(path2wtile.begin(), path2wtile.end());
                *basex = pos_.tx;
                *basey = pos_.ty + i;
                break;
            }
        }
    }

    path2wtile.clear();
    pntile = startPt;
    for (int i = 1; i < 16; i++) {
        if (pos_.ty + i >= pMap_->maxY())
            break;
        pntile.ty = pos_.ty + i;
        path2wtile.push_back(pntile);
        if (pMap_->isTileWalkableByCar(pos_.tx, pos_.ty + i, startPt.tz)) {
            dCur = i * i;
            if(dCur < dBest) {
                dBest = dCur;
                //path2add = path2wtile;
                path2add->assign(path2wtile.begin(), path2wtile.end());
                *basex = pos_.tx;
                *basey = pos_.ty + i;
                break;
            }
        }
    }
    return (dBest != 100000);
}

/*!
 * Moves a vehicle on the map.
 * \param elapsed Elapsed time sine last frame.
 */

// Local driving model: 150% on long straights, 50% at turns. Braking
// looks ahead along the actual lane waypoints, including the final stop.
double GenericCar::driveSpeedLimit( )
{
    const double base = movementSpeedLimit( );
    const double braking = base / 0.65;
    double limit = base * 1.5;
    double distance = 0;
    double fromX = pos_.tx * 256 + pos_.ox + driveRemainderX_;
    double fromY = pos_.ty * 256 + pos_.oy + driveRemainderY_;
    for ( auto it = dest_path_.begin( ); it != dest_path_.end( ); ++it )
    {
        const double toX = it->tx * 256 + it->ox;
        const double toY = it->ty * 256 + it->oy;
        const double dx = toX - fromX;
        const double dy = toY - fromY;
        const double length = std::hypot( dx, dy );
        distance += length;
        const auto next = std::next( it );
        if ( next == dest_path_.end( ) )
        {
            limit = std::min( limit, std::sqrt( 2 * braking * distance ) );
            break;
        }
        const double nextX = next->tx * 256 + next->ox - toX;
        const double nextY = next->ty * 256 + next->oy - toY;
        const double nextLength = std::hypot( nextX, nextY );
        if ( length > 0.001 && nextLength > 0.001 &&
             (dx * nextX + dy * nextY) / (length*nextLength) < 0.8660254 )
        {
            const double cornerSpeed = base * 0.5;
            limit = std::min( limit, std::sqrt( cornerSpeed * cornerSpeed + 2 * braking * distance ) );
        }
        // Farther points cannot constrain the current maximum speed.
        if ( distance > base * base * 2.25 / (2*braking) )
        {
            break;
        }
        fromX = toX;
        fromY = toY;
    }
    return limit;
}

// Check whether the current driving order comes from a script.
bool GenericCar::scriptedDrive( Mission* mission )
{
    if ( !mission || !pDriver_ || !pDriver_->isAlive( ) || pDriver_->isPlayerTeam( ) )
    {
        return false;
    }
    auto* action = pDriver_->currentAction( );
    if ( !dynamic_cast<DriveVehicleAction*>( action ) || action->source( ) == Action::kActionNotScripted )
    {
        return false;
    }
    if ( mission->isObjectiveTarget( this ) )
    {
        return true;
    }
    for ( auto* passenger : passengers_ )
    {
        if ( passenger->isAlive( ) && mission->isObjectiveTarget( passenger ) )
        {
            return true;
        }
    }
    return false;
}

// Check whether this vehicle and its occupants allow a takeover.
bool GenericCar::canBeHijacked( Mission* mission )
{
    if ( !mission || isDead( ) || !pDriver_ || !pDriver_->isAlive( ) || pDriver_->isPlayerTeam( ) ||
         mission->isObjectiveTarget( this ) )
    {
        return false;
    }
    for ( auto* ped : passengers_ )
    {
        if ( mission->isObjectiveTarget( ped ) )
        {
            return false;
        }
        // Preserve critical mission scripts; ordinary repeating street routes
        // can be interrupted by this explicit player command.
        for ( auto* first : { ped->defaultAction( ), ped->altAction( ) } )
        {
            unsigned checked = 0;
            for ( auto* action = first; action && checked++ < 4096; action = action->next( ) )
            {
                if ( dynamic_cast<ScriptMissionEndAction*>( action ) ||
                     dynamic_cast<ScriptGridTriggerAction*>( action ) ||
                     dynamic_cast<EscapeAction*>( action ) )
                {
                    return false;
                }
            }
        }
    }
    return true;
}

// Check the route ahead for traffic restrictions.
double GenericCar::trafficClearance( Mission* mission )
{
    trafficBlocker_ = nullptr;
    if ( !mission )
    {
        return std::numeric_limits<double>::infinity( );
    }
    const bool scripted = scriptedDrive( mission );
    bool armedScript = false;
    if ( scripted )
    {
        for ( size_t i = 0; i < pDriver_->numWeapons( ); ++i )
        {
            auto* gun = pDriver_->weapon( i );
            if ( gun->canShoot( ) && gun->ammoRemaining( ) > 0 && gun->range( ) >= 768 )
            {
                armedScript = true;
            }
        }
    }
    double nearest = std::numeric_limits<double>::infinity( );
    double travelled = 0;
    WorldPoint from( pos_ );
    for ( const auto& waypoint : dest_path_ )
    {
        const WorldPoint to( waypoint );
        const double dx = to.x - from.x;
        const double dy = to.y - from.y;
        const double length = std::hypot( dx, dy );
        if ( length < 0.001 )
        {
            continue;
        }
        const double ux = dx / length;
        const double uy = dy / length;
        auto clearance = [&]( double x, double y, double width, double gap )
        {
            const double along = (x-from.x) * ux + (y-from.y) * uy;
            const double across = std::abs( (x-from.x) * uy - (y-from.y) * ux );
            if ( along <= 0 || along > length + gap || across > width )
            {
                return std::numeric_limits<double>::infinity( );
            }
            return std::max( 0.0, travelled + along - gap );
        };
        for ( size_t i = 0; i < mission->numVehicles( ); ++i )
        {
            auto* other = mission->vehicle( i );
            if ( other == this || other->isDead( ) || other->tileZ( ) != pos_.tz )
            {
                continue;
            }
            const WorldPoint point( other->position( ) );
            // Lane footprint is narrower than the old 512-unit shooting box.
            // An armed scripted driver reserves blast clearance before leaving his car.
            const double gap = armedScript && other->speed( ) == 0 ? 704 : 352;
            const double distance = clearance( point.x, point.y, 128, gap );
            if ( distance < nearest )
            {
                nearest = distance;
                trafficBlocker_ = other;
            }
        }
        if ( !scripted )
        {
            for ( size_t i = 0; i < mission->numPeds( ); ++i )
            {
                auto* ped = mission->ped( i );
                if ( ped->isDead( ) || ped->inVehicle( ) || ped->tileZ( ) != pos_.tz )
                {
                    continue;
                }
                const WorldPoint point( ped->position( ) );
                double distance = clearance( point.x, point.y, 96, 208 );
                if ( ped->isState( PedInstance::pa_smWalking ) )
                {
                    const double angle = ped->direction( ) * 3.141592653589793 / 128;
                    // Anticipate people entering the lane over the next half second.
                    for ( double seconds : { 0.25, 0.5 } )
                    {
                        distance = std::min( distance,
                                             clearance( point.x + std::sin( angle ) * ped->speed( ) * seconds,
                                                        point.y + std::cos( angle ) * ped->speed( ) * seconds,
                                                        96, 208 ) );
                    }
                }
                if ( distance < nearest )
                {
                    nearest = distance;
                    trafficBlocker_ = nullptr;
                }
            }
            for ( size_t i = 0; i < mission->numStatics( ); ++i )
            {
                auto* signal = dynamic_cast<Semaphore*>( mission->statics( i ) );
                if ( !signal || signal->isDead( ) || std::abs( signal->tileZ( ) - pos_.tz ) > 1 ||
                     signal->allowsTraffic( std::abs( dx ) >= std::abs( dy ) ) )
                {
                    continue;
                }
                const WorldPoint point( signal->position( ) );
                // Once inside the intersection, finish crossing even if the phase changes.
                const WorldPoint current( pos_ );
                if ( (point.x-current.x) * ux + (point.y-current.y) * uy < 256 )
                {
                    continue;
                }
                const double distance = clearance( point.x, point.y, 160, 256 );
                if ( distance < nearest )
                {
                    nearest = distance;
                    trafficBlocker_ = nullptr;
                }
            }
        }
        travelled += length;
        if ( travelled > 1536 || travelled > nearest + 352 )
        {
            break;
        }
        from = to;
    }
    return nearest;
}

// Apply vehicle contacts to pedestrians in the car's path.
void GenericCar::hitPedestrians( Mission* mission, const WorldPoint& from )
{
    if ( !mission || !scriptedDrive( mission ) || driveSpeed_ < 1 )
    {
        return;
    }
    const WorldPoint to( pos_ );
    const double dx = to.x - from.x;
    const double dy = to.y - from.y;
    const double lengthSquared = dx * dx + dy * dy;
    if ( lengthSquared < 0.001 )
    {
        return;
    }
    for ( size_t i = 0; i < mission->numPeds( ); ++i )
    {
        auto* ped = mission->ped( i );
        if ( ped->isDead( ) || ped->inVehicle( ) || ped->tileZ( ) != pos_.tz ||
             collisionCooldown_.count( ped->id( ) ) || !ped->canTakeAction( Action::kActTypeHit ) )
        {
            continue;
        }
        const WorldPoint point( ped->position( ) );
        const double t =
            std::clamp( ((point.x-from.x) * dx + (point.y-from.y) * dy) / lengthSquared, 0.0, 1.0 );
        if ( std::hypot( point.x - from.x - t * dx, point.y - from.y - t * dy ) > 112 )
        {
            continue;
        }
        int impact = 4;
        if ( getType( ) == kVehicleTypeLargeArmored || getType( ) == kVehicleTypeLargeArmoredDamaged )
        {
            impact = 12;
        }
        else if ( getType( ) == kVehicleTypeSmallArmored )
        {
            impact = 8;
        }
        else if ( getType( ) == kVehicleTypeFireFighter || getType( ) == kVehicleTypeMedics )
        {
            impact = 6;
        }
        DamageToInflict damage{ };
        damage.dtype = kDmgTypeCollision;
        damage.dvalue = std::max(
            1, static_cast<int>( std::lround(
                   impact * std::clamp( driveSpeed_ / std::max( 1, movementSpeedLimit( ) ), 0.25, 1.5 ) ) ) );
        damage.d_owner = this;
        damage.originLocW = from;
        // Contact on the front must push along the vehicle's motion.
        damage.originLocW.x = point.x - static_cast<int>( dx / std::sqrt( lengthSquared ) * 128 );
        damage.originLocW.y = point.y - static_cast<int>( dy / std::sqrt( lengthSquared ) * 128 );
        damage.aimedLocW = point;
        collisionCooldown_[ped->id( )] = 1000;
        ped->handleHit( damage );
    }
}

// Advance the car along its planned lane.
bool GenericCar::advanceDrive( double distance, Mission* mission )
{
    bool updated = false;
    while ( !dest_path_.empty( ) )
    {
        const auto target = dest_path_.front( );
        const double fromX = pos_.tx * 256 + pos_.ox + driveRemainderX_;
        const double fromY = pos_.ty * 256 + pos_.oy + driveRemainderY_;
        const WorldPoint before( pos_ );
        const double dx = target.tx * 256 + target.ox - fromX;
        const double dy = target.ty * 256 + target.oy - fromY;
        const double length = std::hypot( dx, dy );
        if ( length <= distance + 0.000001 )
        {
            setPosition( target );
            driveRemainderX_ = driveRemainderY_ = 0;
            dest_path_.pop_front( );
            distance = std::max( 0.0, distance - length );
            updated = true;
            hitPedestrians( mission, before );
        }
        else
        {
            if ( distance <= 0 )
            {
                break;
            }
            if ( length > 1 )
            {
                setDirection( static_cast<int>( std::lround( dx ) ), static_cast<int>( std::lround( dy ) ),
                              &dir_ );
            }
            const double toX = fromX + dx * distance / length;
            const double toY = fromY + dy * distance / length;
            const int newX = static_cast<int>( std::lround( toX ) );
            const int newY = static_cast<int>( std::lround( toY ) );
            addOffsetToPosition( newX - (pos_.tx * 256 + pos_.ox), newY - (pos_.ty * 256 + pos_.oy) );
            driveRemainderX_ = toX - newX;
            driveRemainderY_ = toY - newY;
            updated = true;
            hitPedestrians( mission, before );
            break;
        }
    }
    return updated;
}

// Advance the car using the elapsed movement budget.
bool GenericCar::doMove( uint32_t elapsed, Mission* m )
{
    if ( elapsed == 0 )
    {
        return false;
    }
    if ( trafficDriver_ )
    {
        bool stillClearing = false;
        for ( auto* action = trafficDriver_->currentAction( ); action; action = action->next( ) )
        {
            if ( action == trafficAction_ )
            {
                stillClearing = true;
                break;
            }
        }
        if ( !stillClearing || !trafficDriver_->isAlive( ) || trafficDriver_->isPlayerTeam( ) )
        {
            releaseTrafficDriver( );
        }
    }
    // Standalone route tests have no mission controller. Live animation passes
    // null too, so use its mission only when the controller actually exists.
    if ( !m )
    {
        auto* controller = MissionManager::singletonPtr( );
        if ( controller && controller->mission( ) && controller->mission( )->get_map( ) == pMap_ )
        {
            m = controller->mission( );
        }
    }
    for ( auto it = collisionCooldown_.begin( ); it != collisionCooldown_.end( ); )
    {
        if ( it->second <= elapsed )
        {
            it = collisionCooldown_.erase( it );
        }
        else
        {
            it->second -= elapsed;
            ++it;
        }
    }
    if ( hold_on_.wayFree == 2 )
    {
        clearDestination( );
    }
    if ( dest_path_.empty( ) || hold_on_.wayFree == 1 )
    {
        trafficBlocker_ = nullptr;
        trafficWaitMs_ = 0;
        driveSpeed_ = 0;
        driveTimeRemainder_ = 0;
        stop( );
        return false;
    }
    if ( speed( ) == 0 )
    {
        driveSpeed_ = 0;
    } // Also respect an external stop/clear.
    bool updated = advanceDrive( 0 );
    const double base = movementSpeedLimit( );
    if ( base <= 0 )
    {
        stop( );
        driveSpeed_ = 0;
        return updated;
    }
    Vehicle* previousBlocker = trafficBlocker_;
    double clearance = trafficClearance( m );
    if ( trafficBlocker_ && trafficBlocker_ == previousBlocker && clearance <= 32 &&
         trafficBlocker_->speed( ) == 0 )
    {
        trafficWaitMs_ += std::min( elapsed, uint32_t{ 1000 } );
    }
    else
    {
        trafficWaitMs_ = 0;
    }
    // Fixed simulation steps preserve the same acceleration/braking trajectory
    // regardless of how frames partition the elapsed time. Keep substep time.
    uint64_t remaining = uint64_t{ elapsed } + driveTimeRemainder_;
    while ( remaining >= 8 && !dest_path_.empty( ) )
    {
        constexpr double seconds = 0.008;
        const double limit = std::min( driveSpeedLimit( ), std::sqrt( 2 * base / 0.65 * clearance ) );
        const double previous = driveSpeed_;
        if ( driveSpeed_ < limit )
        {
            driveSpeed_ = std::min( limit, driveSpeed_ + base / 1.2 * seconds );
        }
        else
        {
            driveSpeed_ = std::max( limit, driveSpeed_ - base / 0.65 * seconds );
        }
        const double distance = std::min( clearance, (previous+driveSpeed_) * 0.5 * seconds );
        updated |= advanceDrive( distance, m );
        clearance = std::max( 0.0, clearance - distance );
        if ( clearance <= 0 )
        {
            driveSpeed_ = 0;
        }
        remaining -= 8;
    }
    driveTimeRemainder_ = static_cast<uint32_t>( remaining % 8 );
    if ( dest_path_.empty( ) )
    {
        driveSpeed_ = 0;
        driveRemainderX_ = driveRemainderY_ = 0;
        driveTimeRemainder_ = 0;
        stop( );
    }
    else
    {
        setMovementSpeed( driveSpeed_ > 0 ? std::max( 1, static_cast<int>( std::lround( driveSpeed_ ) ) )
                                          : 0 );
    }
    for ( auto* passenger : passengers_ )
    {
        passenger->setPosition( pos_ );
    }
    return updated;
}


/*!
 * Method called when object is hit by a weapon shot.
 * \param d Damage description
 */
void GenericCar::handleHit(DamageToInflict &d) {
    if (health_ <= 0)
        return;

    decreaseHealth(d.dvalue);
    if (health_ == 0) {
        clearDestination();
        switch (d.dtype) {
            case kDmgTypeBullet:
            case kDmgTypeLaser:
            case kDmgTypeBurn:
            case kDmgTypeExplosion:
                animationPlayer_->play(burningAnimation_);
                break;
            default:
                break;
        }
        pDriver_ = NULL;
        while (passengers_.size() != 0)
        {
            PedInstance *p = *(passengers_.begin());
            dropPassenger(p);
        }

        Explosion::createExplosion( g_missionCtrl.mission( ), this, 512.0, 16, d.isFromPlayerTeam( ) );
    } else if (pDriver_ != NULL && !pDriver_->isOurAgent()) {
        // in case the car is drived by someone else than our agents
        // and one of our agent shot the car then
        // the driver is ejected from the car
        // Usually he is alone in the car so don't bother with any passengers
        PedInstance *pShooter = dynamic_cast<PedInstance *>(d.d_owner);
        if ( pShooter && pShooter->isPlayerTeam( ) && !pDriver_->isPlayerTeam( ) )
        {
            PedInstance *pPed = pDriver_;
            dropPassenger(pPed);
            // Remove scripted actions for driving car
            pPed->destroyAllActions(true);
            // Make the ped start walking
            pPed->addToDefaultActions(new WalkToDirectionAction());
            pPed->behaviour( ).handleBehaviourEvent( Behaviour::kBehvEvtEjectedFromVehicle, pShooter );
            Behaviour::ProjectileImpact impact{ pShooter, WorldPoint( pPed->position( ) ) };
            pPed->behaviour( ).handleBehaviourEvent( Behaviour::kBehvEvtProjectileImpact, &impact );
        }
    }
}

/*!
 * Adds the given ped to the passenger but if the vehicle
 * has no driver, ped becomes the driver.
 * \param p The ped
 */
void GenericCar::addPassenger(PedInstance *p) {
    Vehicle::addPassenger(p);
    if ( !containsPed( p ) )
    {
        return;
    }
    if ( pDriver_ == NULL && !p->isPersuaded( ) &&
         (!trafficDriver_ || trafficDriver_ == p || p->isOurAgent( )) )
    {
        // Ped becomes the driver
        pDriver_ = p;
    }
}

// Let the driver leave to deal with a road blockage.
void GenericCar::leaveForTraffic( PedInstance* ped, MovementAction* action )
{
    if ( !isDriver( ped ) )
    {
        return;
    }
    trafficDriver_ = ped;
    trafficAction_ = action;
    clearDestination( );
    pDriver_ = nullptr;
    Vehicle::dropPassenger( ped );
}

// Release the driver reserved for clearing a road blockage.
void GenericCar::releaseTrafficDriver( )
{
    trafficDriver_ = nullptr;
    trafficAction_ = nullptr;
    if ( pDriver_ || isDead( ) )
    {
        return;
    }
    for ( auto* passenger : passengers_ )
    {
        if ( passenger->isAlive( ) && passenger->isOurAgent( ) )
        {
            pDriver_ = passenger;
            return;
        }
    }
    for ( auto* passenger : passengers_ )
    {
        if ( passenger->isAlive( ) && !passenger->isPersuaded( ) )
        {
            pDriver_ = passenger;
            return;
        }
    }
}

/*!
 * Overload initial method to manage driver.
 * \param pPed The ped to remove.
 */
void GenericCar::dropPassenger(PedInstance *pPed) {
    Vehicle::dropPassenger(pPed);
    if (pDriver_ == pPed) {
        pDriver_ = NULL;
        clearDestination();

        for ( auto* passenger : passengers_ )
        {
            if ( passenger->isAlive( ) && passenger->isOurAgent( ) )
            {
                pDriver_ = passenger;
                return;
            }
        }

        // find another driver in the remaining passengers
        for (std::list<PedInstance *>::iterator it = passengers_.begin();
            it != passengers_.end(); it++) {
            // take the first non persuaded
            if ( (*it)->isAlive( ) && !(*it)->isPersuaded( ) )
            {
                pDriver_ = *it;
                break;
            }
        }
    }
}

/**
 * Set this ped as the driver of the vehicle and add him as a passenger
 * if he's not already in the vehicle.
 * \param pPed PedInstance*
 * \param forceDriver bool if true, set the driver even if there is already
 * another driver
 * \return void
 *
 */
void GenericCar::setDriver(PedInstance *pPed, bool forceDriver) {
    if (pPed != NULL) {
        if ( !containsPed( pPed ) && !hasFreeSeat( ) )
        {
            return;
        }
        if (pDriver_ == NULL || forceDriver) {
            pDriver_ = pPed;
        }

        if (!containsPed(pPed)) {
            Vehicle::addPassenger(pPed);
        }
    }
}

}
