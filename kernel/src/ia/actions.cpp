#include "fs-utils/misc/simulationrandom.h"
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

#include "fs-kernel/ia/actions.h"
#include "fs-engine/appcontext.h"

#include "fs-engine/sound/soundmanager.h"
#include "fs-engine/events/event.h"
#include "fs-kernel/model/weapon.h"
#include "fs-kernel/model/ped.h"
#include "fs-kernel/model/vehicle.h"
#include "fs-kernel/model/train.h"
#include "fs-kernel/model/squad.h"
#include "fs-kernel/model/mission.h"
#include "fs-kernel/mgr/missionmanager.h"
#include <algorithm>
#include <vector>

namespace fs_knl {
//*************************************
// Constant definition
//*************************************
const int FollowAction::kFollowDistance = 192;
const int WalkBurnHitAction::kTimeToWalkBurning = 1000;
const uint8 ShootAction::kShootActionNotAdded = 0;
const uint8 ShootAction::kShootActionAutomaticShoot = 1;
const uint8 ShootAction::kShootActionSingleShoot = 2;

/*!
 * Default constructor.
 * \param aType What type of action.
 * \param origin Who has created this action.
 */
Action::Action(ActionType aType) {
    status_ = kActStatusNotStarted;
    type_ = aType;
    source_ = kActionNotScripted;
}

/*!
 * Reset the action.
 */
void Action::reset() {
    status_ = kActStatusNotStarted;
}

/*!
 * Default constructor.
 * \param aType What type of action.
 * \param exclusive Does action allow shooting
 * \param canExecVehicle Is action is allowed while ped is in vehicle
 */
MovementAction::MovementAction(ActionType aType, bool exclusive, bool canExecVehicle) :
Action(aType) {
    pNext_ = NULL;
    pPrevious_ = NULL;
    isExclusive_ = exclusive;
    canExecInVehicle_ = canExecVehicle;
    targetState_ = PedInstance::pa_smNone;
    warnBehaviour_ = false;
}

/*!
 * Action execution.
 * If action is not started :
 *   - if ped is in a vehicle and action cannot be executed inside, fail
 *   - else call doStart()
 * If action has failed, exit.
 * Else change Ped's state to targetState.
 * Calls doExecute() method.
 * If action is finished (failed or succeeded), quits state.
 * \return True to update screen.
 */
bool MovementAction::execute(uint32_t elapsed, Mission *pMission, PedInstance *pPed) {
    if (status_ == kActStatusNotStarted) {
        // Action is not started so start it
        status_ = kActStatusRunning;
        if (pPed->inVehicle() && !canExecInVehicle()) {
            // Ped is in a vehicle and action cannot be executed in a vehicle
            setFailed();
        } else {
            doStart(pMission, pPed);
        }
        if (status_ == kActStatusFailed) {
            // action failed so nothing changed
            return false;
        } else {
            // action has started correctly -> change state
            pPed->goToState(targetState_);
        }
    }

    bool update = false;
    if (!isFinished()) {
        update = doExecute(elapsed, pMission, pPed);
    }

    if (isFinished()) {
        pPed->leaveState(targetState_);
    }

    return update;
}

/*! \brief
 * Suspend the action if possible. Subclasses must call this method.
 * By default actions are suspendable but they are not suspended if they
 * are not started.
 * \param pPed PedInstance*
 * \return bool True if action has been suspended or if it was not started.
 *
 */
bool MovementAction::suspend(PedInstance *pPed) {
    if ( status_ != kActStatusNotStarted && !isSuspended( ) && !isFinished( ) )
    {
        pPed->leaveState(targetState_);
        savedStatus_ = status_;
        status_ = kActStatusSuspended;
    }

    return true;
}

void MovementAction::resume([[maybe_unused]] Mission *pMission, PedInstance *pPed) {
    if ( !isSuspended( ) )
    {
        return;
    }
    status_ = savedStatus_;
    pPed->goToState(targetState_);
}

/*!
 * Insert the action between this action and his current next
 * \param pAction MovementAction*
 * \return void
 *
 */
void MovementAction::insertNext(MovementAction *pAction) {
    if (pNext_ != NULL) {
        pAction->link(pNext_);
    }

    this->link(pAction);
}

/*!
 * Insert the action between this action and his current previous.
 * \param pAction MovementAction*
 * \return void
 *
 */
void MovementAction::insertPrevious(MovementAction *pAction) {
    if (pAction != NULL) {
        if (pPrevious_ != NULL) {
            pPrevious_->link(pAction);
        }

        pAction->link(this);
    }
}

void MovementAction::unlinkNext() {
    if (pNext_ != NULL) {
        pNext_->setPrevious(NULL);
        pNext_ = NULL;
    }
}

/*!
 * Remove this action from the chain of actions.
 * Link the previous to the next.
 * \return void
 *
 */
void MovementAction::removeAndJoinChain() {
    MovementAction *pPrev = previous();
    MovementAction *pNext = next();

    // remove link to next
    unlinkNext();
    // remove link to previous
    if (pPrev != NULL) {
        pPrev->unlinkNext();
        // link previous and next
        pPrev->link(pNext);
    }

    pPrevious_ = NULL;
    pNext_ = NULL;
}

// Prepare the search for equipment near the defeated target.
AgentLootAction::AgentLootAction( const WorldPoint& center )
    : MovementAction( kActTypeAgentLoot ), center_( center )
{
    targetState_ = PedInstance::pa_smNone;
}

// Suspend the attempt to collect equipment.
bool AgentLootAction::suspend( PedInstance* ped )
{
    ped->clearDestination( );
    return MovementAction::suspend( ped );
}

// Begin the timed looting action.
void AgentLootAction::doStart( Mission*, PedInstance* ped )
{
    ped->clearDestination( );
    ped->goToState( PedInstance::pa_smStanding );
}

// Finish the attempt to collect equipment.
void AgentLootAction::finish( PedInstance* ped )
{
    ped->clearDestination( );
    ped->goToState( PedInstance::pa_smStanding );
    setSucceeded( );
}

// Decide whether the candidate weapon is an eligible upgrade.
bool AgentLootAction::eligible( PedInstance* ped, WeaponInstance* candidate, WeaponInstance** replacement )
{
    *replacement = nullptr;
    if ( candidate->hasOwner( ) || candidate->isDead( ) || !candidate->canShoot( ) ||
         candidate->ammoRemaining( ) <= 0 )
    {
        return false;
    }
    WeaponInstance* bestLoaded = nullptr;
    WeaponInstance* bestEmpty = nullptr;
    WeaponInstance* same = nullptr;
    for ( size_t i = 0; i < ped->numWeapons( ); ++i )
    {
        auto* held = ped->weapon( i );
        if ( !held->canShoot( ) )
        {
            continue;
        }
        if ( held->getClass( )->getType( ) == candidate->getClass( )->getType( ) &&
             (!same || held->ammoRemaining( ) > same->ammoRemaining( )) )
        {
            same = held;
        }
        auto** best = held->ammoRemaining( ) > 0 ? &bestLoaded : &bestEmpty;
        if ( !*best || held->rank( ) > (*best)->rank( ) ||
             (held->rank( ) == (*best)->rank( ) && held->ammoRemaining( ) > (*best)->ammoRemaining( )) )
        {
            *best = held;
        }
    }
    if ( same )
    {
        if ( candidate->ammoRemaining( ) <= same->ammoRemaining( ) )
        {
            return false;
        }
        *replacement = same;
    }
    else if ( bestLoaded )
    {
        if ( candidate->rank( ) <= bestLoaded->rank( ) )
        {
            return false;
        }
        *replacement = bestLoaded;
    }
    else
    {
        *replacement = bestEmpty;
    }
    const int weight = ped->getInventoryWeight( ) - (*replacement ? (*replacement)->getWeight( ) : 0) +
                       candidate->getWeight( );
    return weight <= ped->getMaxWeight( ) &&
           (*replacement || ped->numWeapons( ) < WeaponHolder::kMaxHoldedWeapons);
}

// Advance the search, approach and equipment exchange.
bool AgentLootAction::doExecute( uint32_t elapsed, Mission* mission, PedInstance* ped )
{
    if ( !g_Ctx.agentLoot( ) || ped->isDead( ) || ped->type( ) != PedInstance::kPedTypeAgent ||
         ped->isOurAgent( ) || ped->isPersuaded( ) || ped->inVehicle( ) )
    {
        finish( ped );
        return true;
    }
    if ( !travelling_ )
    {
        pauseMs_ -= std::min( pauseMs_, elapsed );
        if ( pauseMs_ )
        {
            return true;
        }
        std::vector<WeaponInstance*> candidates;
        for ( size_t i = 0; i < mission->numWeaponsOnGround( ); ++i )
        {
            auto* gun = mission->weaponOnGround( i );
            const WorldPoint pos( gun->position( ) );
            const int64_t dx = static_cast<int64_t>( pos.x ) - center_.x;
            const int64_t dy = static_cast<int64_t>( pos.y ) - center_.y;
            const int64_t dz = static_cast<int64_t>( pos.z ) - center_.z;
            WeaponInstance* replacement = nullptr;
            if ( gun->tileZ( ) == center_.z / 128 && dx * dx + dy * dy + dz * dz <= 512 * 512 &&
                 eligible( ped, gun, &replacement ) )
            {
                candidates.push_back( gun );
            }
        }
        std::stable_sort( candidates.begin( ), candidates.end( ),
                          []( auto* a, auto* b )
                          {
                              return a->rank( ) != b->rank( ) ? a->rank( ) > b->rank( )
                                                              : a->ammoRemaining( ) > b->ammoRemaining( );
                          } );
        for ( auto* gun : candidates )
        {
            if ( ped->distanceToPosition( WorldPoint( gun->position( ) ) ) <= 64 ||
                 ped->initMovementToDestination( mission, gun->position( ) ) )
            {
                weaponId_ = gun->id( );
                travelling_ = true;
                ped->goToState( PedInstance::pa_smWalking );
                return true;
            }
        }
        finish( ped );
        return true;
    }
    travelMs_ -= std::min( travelMs_, elapsed );
    WeaponInstance* gun = nullptr;
    for ( size_t i = 0; i < mission->numWeaponsOnGround( ); ++i )
    {
        if ( mission->weaponOnGround( i )->id( ) == weaponId_ )
        {
            gun = mission->weaponOnGround( i );
            break;
        }
    }
    WeaponInstance* replacement = nullptr;
    if ( !travelMs_ || !gun || !eligible( ped, gun, &replacement ) )
    {
        finish( ped );
        return true;
    }
    const auto destination = WorldPoint( gun->position( ) );
    if ( ped->distanceToPosition( destination ) > 64 )
    {
        if ( !ped->hasDestination( ) )
        {
            finish( ped );
            return true;
        }
        ped->doMove( elapsed, mission );
        return true;
    }
    if ( ped->isUsingWeapon( ) )
    {
        return true;
    }
    auto endpoint = destination;
    // The reach check includes 64 units. The visibility test uses an exclusive limit.
    if ( mission->checkBlockedByTile( WorldPoint( ped->position( ) ), &endpoint, false, 65 ) != 1 )
    {
        finish( ped );
        return true;
    }
    // Revalidate before removing anything: another NPC may have reached the item first.
    mission->removeWeaponOnGround( gun );
    if ( replacement )
    {
        ped->removeWeapon( replacement );
        replacement->setDrawable( true );
        replacement->setPosition( ped->position( ) );
        mission->addWeaponToGround( replacement );
    }
    gun->setOwner( ped );
    gun->deactivate( );
    ped->addWeapon( gun );
    WeaponInstance* best = nullptr;
    for ( size_t i = 0; i < ped->numWeapons( ); ++i )
    {
        auto* held = ped->weapon( i );
        if ( held->canShoot( ) && held->ammoRemaining( ) > 0 &&
             (!best || held->rank( ) > best->rank( ) ||
               (held->rank( ) == best->rank( ) && held->ammoRemaining( ) > best->ammoRemaining( ))) )
        {
            best = held;
        }
    }
    ped->selectWeapon( best );
    finish( ped );
    return true;
}

// Initialize the walking order.
WalkAction::WalkAction( const TilePoint& locT, bool formation ) :
    MovementAction(kActTypeWalk) {
    destLocT_ = locT;
    formation_ = formation;
    targetState_ = PedInstance::pa_smWalking;
}

/*! \brief
 *
 * \param smo ShootableMapObject*
 * \param speed int
 *
 */
WalkAction::WalkAction(ShootableMapObject *smo) : MovementAction(kActTypeWalk) {
    targetState_ = PedInstance::pa_smWalking;
    setDestination(smo);
}

void WalkAction::setDestination(ShootableMapObject *smo) {
    // Set destination point
    destLocT_ = smo->position();
}

bool WalkAction::suspend(PedInstance *pPed) {
    pPed->stop();
    return MovementAction::suspend(pPed);
}

/*!
 * Resume action by reinitializing the path to destination.
 * @param pMission 
 * @param pPed 
 */
void WalkAction::resume(Mission *pMission, PedInstance *pPed) {
    if ( !isSuspended( ) )
    {
        return;
    }
    // Preserve failure when the route can no longer be rebuilt after a hit.
    doStart(pMission, pPed);
    if ( isFinished( ) )
    {
        pPed->leaveState( targetState_ );
    }
    else
    {
        MovementAction::resume( pMission, pPed );
    }
}

void WalkAction::doStart(Mission *pMission, PedInstance *pPed) {
    // Go to given location at given speed
    if (!pPed->initMovementToDestination(pMission, destLocT_)) {
        setFailed();
        return;
    }
    if ( formation_ && g_Ctx.squadFormation( ) )
    {
        pPed->applyFormationToPath( pMission, destLocT_ );
    }
    if ( formation_ && !motionStarted_ )
    {
        pPed->delayGroupWalk( );
    }
    motionStarted_ = true;
}

/*!
 * This method first updates movement for the ped.
 * Then if the ped has no more destination point, it means that
 * he has arrived.
 * Else action continue.
 * \param elapsed Time elapsed since last frame
 * \param pMission Mission data
 * \param pPed The ped executing the action.
 */
bool WalkAction::doExecute(uint32_t elapsed, Mission *pMission, PedInstance *pPed) {
    bool updated = pPed->doMove(elapsed, pMission);
    if (!pPed->hasDestination()) {
        // Ped has arrived at destination
        if ( (facingX_ || facingY_) && !pPed->isUsingWeapon( ) && pPed->position( ).equals( destLocT_ ) )
        {
            pPed->setDirection( facingX_, facingY_ );
        }
        setSucceeded();
    }
    return updated;
}

WalkToDirectionAction::WalkToDirectionAction(const WorldPoint &destLocW) :
MovementAction(kActTypeWalk) {
    maxDistanceToWalk_ = 0;
    destLocW_ = destLocW;
    targetState_ = PedInstance::pa_smWalking;
}

WalkToDirectionAction::WalkToDirectionAction() :
MovementAction(kActTypeWalk) {
    maxDistanceToWalk_ = 0;
    destLocW_.x = -1;
    destLocW_.y = -1;
    destLocW_.z = -1;
    targetState_ = PedInstance::pa_smWalking;
}

bool WalkToDirectionAction::suspend(PedInstance *pPed) {
    pPed->stop();
    return MovementAction::suspend(pPed);
}

void WalkToDirectionAction::doStart([[maybe_unused]] Mission *pMission, PedInstance *pPed) {
    moveDirdesc_.clear();
    moveDirdesc_.bounce = true;
    pPed->setSpeedToMax();
    distWalked_ = 0;
}

/*!
 * Ped moves until he reaches destination.
 * \param elapsed Time elapsed since last frame
 * \param pMission Mission data
 * \param pPed The ped executing the action.
 */
bool WalkToDirectionAction::doExecute(uint32_t elapsed, Mission *pMission, PedInstance *pPed) {
    bool endAction = false;
    int distanceToWalk = 0;
    if (destLocW_.x != -1) {
        int diffx = destLocW_.x - pPed->tileX() * 256 - pPed->offX();
        int diffy = destLocW_.y - pPed->tileY() * 256 - pPed->offY();

        // In this case, distance is the distance between ped and destination location
        distanceToWalk = (int)sqrt((double)(diffx * diffx + diffy * diffy));

        if (distanceToWalk > 0) {
            pPed->moveToDir(pMission,
                            elapsed,
                            moveDirdesc_,
                            -1,
                            destLocW_.x, destLocW_.y,
                            &distanceToWalk);

            if (pPed->tileX() * 256 - pPed->offX() == destLocW_.x
                && pPed->tileY() * 256 - pPed->offY() == destLocW_.y)
                // TODO: add correct z or ignore it?
            {
                endAction = true;
            }
        } else {
            endAction = true;
        }
    } else if (maxDistanceToWalk_ != 0) {
        distanceToWalk = maxDistanceToWalk_ - distWalked_;
        pPed->moveToDir(pMission,
                        elapsed,
                        moveDirdesc_,
                        -1,
                        -1, -1,
                        &distanceToWalk, true);

        distWalked_ += distanceToWalk;
        endAction = distWalked_ >= maxDistanceToWalk_;
    } else {
        // just keep moving
        pPed->moveToDir(pMission,
                        elapsed,
                        moveDirdesc_);
    }

    if (endAction) {
        setSucceeded();
        pPed->clearDestination();
    }

    return true;
}

/*!
 * Constructor.
 * \param range Radius of the trigger zone
 * \param loc Center of the trigger zone
 */
TriggerAction::TriggerAction(int32_t range, const WorldPoint &loc) :
        MovementAction(kActTypeUndefined, false, true) {
    range_ = range;
    centerLoc_ = loc;
}

/*!
 * Check that at least one agent enters the zone.
 * \param elapsed Time elapsed since last frame
 * \param pMission Mission data
 * \param pPed The ped executing the action.
 */
bool TriggerAction::doExecute([[maybe_unused]] uint32_t elapsed, Mission *pMission, [[maybe_unused]] PedInstance *pPed) {
    for (auto it = pMission->getSquad()->alive_begin(); it != pMission->getSquad()->alive_end(); ++it) {
        fs_knl::PedInstance *pAgent = *it;
        if(pAgent->isCloseTo(centerLoc_, range_)) {
            setSucceeded();
            return true;
        }
    }
    return false;
}

/*!
 * This action only sets the ped's state to "Escaped".
 * \param elapsed Time elapsed since last frame
 * \param pMission Mission data
 * \param pPed The ped executing the action.
 */
bool EscapeAction::doExecute([[maybe_unused]] uint32_t elapsed, [[maybe_unused]] Mission *pMission, PedInstance *pPed) {
    setSucceeded();
    pPed->escape();
    return true;
}

// Check whether the script's position trigger has fired.
bool ScriptGridTriggerAction::doExecute( uint32_t elapsed, Mission* mission,
                                         [[maybe_unused]] PedInstance* ped )
{
    if ( !elapsed )
    {
        return false;
    }
    row_ = row_ < 6 ? row_ + 1 : 0;
    for ( size_t i = 0; i < mission->numPeds( ); ++i )
    {
        auto* candidate = mission->ped( i );
        if ( !candidate->isAlive( ) || candidate->type( ) != PedInstance::kPedTypeAgent ||
             candidate->inVehicle( ) || !candidate->isDrawable( ) )
        {
            continue;
        }
        const WorldPoint point( candidate->position( ) );
        if ( point.z == z_ && point.x / 256 >= x_ && point.x / 256 < x_ + 5 && point.y / 256 == y_ + row_ )
        {
            setSucceeded( );
            return true;
        }
    }
    return false;
}

// Advance the scripted exit from the vehicle.
bool ScriptLeaveVehicleAction::doExecute( uint32_t elapsed, [[maybe_unused]] Mission* mission,
                                          PedInstance* ped )
{
    if ( !elapsed )
    {
        return false;
    }
    if ( auto* vehicle = ped->inVehicle( ) )
    {
        vehicle->dropPassenger( ped );
    }
    setSucceeded( );
    return true;
}

// Apply the scripted mission ending.
bool ScriptMissionEndAction::doExecute( uint32_t elapsed, Mission* mission,
                                        [[maybe_unused]] PedInstance* ped )
{
    if ( !elapsed )
    {
        return false;
    }
    setSucceeded( );
    if ( mission->isRunning( ) )
    {
        mission->endWithStatus( success_ ? Mission::kMissionStatusCompleted : Mission::kMissionStatusFailed );
    }
    return true;
}

/*!
 * Class constructor.
 * \param pTarget The ped to follow.
 */
FollowAction::FollowAction(PedInstance *pTarget) :
MovementAction(kActTypeFollow) {
    pTarget_ = pTarget;
    targetState_ = PedInstance::pa_smWalking;
}

/*!
 * Saves the target current position in the targetLastPos_ field.
 */
void FollowAction::updateLastTargetPos() {
    targetLastPos_ = pTarget_->position();
}

void FollowAction::doStart(Mission *pMission, PedInstance *pPed) {
    updateLastTargetPos();
    // If target is not too close, then initiate movement.
    if (!pPed->isCloseTo(pTarget_, kFollowDistance)) {
        if (!pPed->initMovementToDestination(pMission, targetLastPos_)) {
            setFailed();
        }
    } else {
        // Else, Ped must stay standing. But the method Action::execute() will do a goToState()
        // right after doStart() has been called. So we'll have a walking
        // animation without the ped moving. See doExecute() for more
        targetState_ = PedInstance::pa_smStanding;
    }
}

bool FollowAction::doExecute(uint32_t elapsed, Mission *pMission, PedInstance *pPed) {
    bool updated = false;

    if (pTarget_->isDead()) {
        // target is dead so stop moving and terminate action
        pPed->clearDestination();
        setFailed();
    } else {
        if (pPed->speed() != 0) {
            if (pPed->isCloseTo(pTarget_, kFollowDistance)) {
                // We reached the target so stop moving temporarily
                pPed->clearDestination();
                pPed->leaveState(targetState_);
            } else {
                updated = pPed->doMove(elapsed, pMission);
            }
        }

        // target has moved: we use checkCurrPosTileOnly() to give time to ped
        // to walk away else animation is buggy
        if (!pTarget_->sameTile(targetLastPos_)) {
            // resetting target position
            updateLastTargetPos();
            if (pPed->initMovementToDestination(pMission, targetLastPos_)) {
                targetState_ = PedInstance::pa_smWalking;
                pPed->goToState(targetState_);
            } else {
                setFailed();
            }
        }
    }
    return updated;
}

/*!
 * Class constructor.
 * \param pTarget The ped to follow.
 */
FollowToShootAction::FollowToShootAction(PedInstance *pTarget) :
MovementAction(kActTypeFollowToShoot) {
    pTarget_ = pTarget;
    targetState_ = PedInstance::pa_smWalking;
    followDistance_ = 0;
}

/*!
 * If the ped's has no weapon, don't follow.
 * \param pMission Mission data
 * \param pPed The ped executing the action.
 */
void FollowToShootAction::doStart([[maybe_unused]] Mission *pMission, PedInstance *pPed) {
    if (pPed->selectedWeapon() == NULL) {
        setFailed();
        return;
    } else {
        followDistance_ = (pPed->selectedWeapon()->range() / 3 ) *2;
    }

    targetLastPosW_.reset();
}

bool FollowToShootAction::doExecute(uint32_t elapsed, Mission *pMission, PedInstance *pPed) {
    bool updated = false;

    if (pTarget_->isDead()) {
        // target is dead so stop moving and terminate action
        pPed->clearDestination();
        setFailed();
    } else {
        // target has moved: we check if target is not too far to give time to ped
        // to walk away else animation is buggy
        if (!pTarget_->isCloseTo(targetLastPosW_, 128)) {
            // resetting target position
            targetLastPosW_.convertFromTilePoint(pTarget_->position());
            if (!pPed->initMovementToDestination(pMission, pTarget_->position())) {
                setFailed();
                return true;
            }
        }

        WorldPoint pedPosW(pPed->position());
        // Ped stops walking if the target is in range of fire (ie close enough and not
        // hiding behing something)
        if (pPed->isCloseTo(pTarget_, followDistance_) &&
            pMission->checkBlockedByTile(pedPosW, &targetLastPosW_, true, followDistance_) == 1) {
            // We reached the target so stop moving
            setSucceeded();
            pPed->clearDestination();
        } else {
            updated = pPed->doMove(elapsed, pMission);
        }

    }
    return updated;
}

PutdownWeaponAction::PutdownWeaponAction(uint8 weaponIdx) : MovementAction(kActTypeDrop, true) {
    weaponIdx_ = weaponIdx;
    targetState_ = PedInstance::pa_smPutDown;
}

void PutdownWeaponAction::doStart([[maybe_unused]] Mission *pMission, [[maybe_unused]] PedInstance *pPed) {
    status_ = kActStatusWaitForAnim;
}

/*!
 * Action can be executed only when the animation of dropping a weapon is done.
 */
bool PutdownWeaponAction::doExecute([[maybe_unused]] uint32_t elapsed, [[maybe_unused]] Mission *pMission, PedInstance *pPed) {
    if (status_ != kActStatusWaitForAnim) {
        WeaponInstance *pWeapon = pPed->dropWeapon(weaponIdx_);
        // Dropping a timebomb means activate it to explode
        if (pWeapon->isInstanceOf(Weapon::TimeBomb)) {
            pWeapon->activate();
        }

        setSucceeded();
    }

    return true;
}

PickupWeaponAction::PickupWeaponAction(WeaponInstance *pWeapon) :
    MovementAction(kActTypePickUp, true) {
    pWeapon_ = pWeapon;
    targetState_ = PedInstance::pa_smPickUp;
}

void PickupWeaponAction::doStart([[maybe_unused]] Mission *pMission, PedInstance *pPed) {
    // recheck here in case weapon was pickup between the time the action
    // was added and now
    if (pWeapon_->hasOwner() || pWeapon_->isDead() ||
        pPed->numWeapons() == WeaponHolder::kMaxHoldedWeapons ||
        !pPed->samePosition(pWeapon_)) {
        setFailed();
    } else {
        // the animation must run first then the object will be picked up
        status_ = kActStatusWaitForAnim;
    }
}

bool PickupWeaponAction::doExecute([[maybe_unused]] uint32_t elapsed, Mission *pMission, PedInstance *pPed) {
    if (status_ != kActStatusWaitForAnim) {
        pWeapon_->setOwner(pPed);
        pWeapon_->deactivate();
        pPed->addWeapon(pWeapon_);
        pMission->removeWeaponOnGround(pWeapon_);

        setSucceeded();
    }
    return true;
}

EnterVehicleAction::EnterVehicleAction(Vehicle *pVehicle) :
        MovementAction(kActTypeUndefined, true) {
    pVehicle_ = pVehicle;
}

void EnterVehicleAction::doStart([[maybe_unused]] Mission *pMission, [[maybe_unused]] PedInstance *pPed) {
    if ( pVehicle_->isDead( ) ||
         (pVehicle_->isCar( ) && !pVehicle_->containsPed( pPed ) && !pVehicle_->hasFreeSeat( )) )
    {
        setFailed();
    }
}

bool EnterVehicleAction::doExecute([[maybe_unused]] uint32_t elapsed, [[maybe_unused]] Mission *pMission, PedInstance *pPed) {
    // Ped needs to be near vehicle to get in
    if (pPed->samePosition(pVehicle_)) {
        // state of ped is set in addPassenger
        pVehicle_->addPassenger(pPed);
        if ( !pVehicle_->containsPed( pPed ) )
        {
            setFailed( );
            return true;
        }
    }
    // Finish action anyway
    setSucceeded();
    return true;
}

// Prepare the order to approach and take over the vehicle.
HijackVehicleAction::HijackVehicleAction( GenericCar* car )
    : MovementAction( kActTypeWalk, true ), car_( car )
{
    targetState_ = PedInstance::pa_smWalking;
}

// Find a reachable position beside the vehicle door.
bool HijackVehicleAction::planApproach( Mission* mission, PedInstance* ped )
{
    if ( !mission || !mission->mdpoints_ || !car_->canBeHijacked( mission ) )
    {
        return false;
    }
    carPosition_ = WorldPoint( car_->position( ) );
    const double angle = car_->getDiscreteDirection( 4 ) * 1.5707963267948966;
    const double dx = std::cos( angle );
    const double dy = -std::sin( angle );
    std::vector<TilePoint> choices;
    for ( int side : { -1, 1 } )
    {
        WorldPoint point = carPosition_;
        point.x += int( dx * side * 352 );
        point.y += int( dy * side * 352 );
        if ( point.x < 0 || point.y < 0 || point.x >= mission->mmax_x_ * 256 ||
             point.y >= mission->mmax_y_ * 256 )
        {
            continue;
        }
        TilePoint tile;
        point.convertToTilePoint( &tile );
        if ( !(mission->mdpoints_[tile.tx + tile.ty * mission->mmax_x_ + tile.tz * mission->mmax_m_xy]
                    .bfNodeDesc &
                m_fdWalkable) )
        {
            continue;
        }
        choices.push_back( tile );
    }
    std::sort( choices.begin( ), choices.end( ),
               [&]( const TilePoint& a, const TilePoint& b )
               {
                   return ped->distanceToPosition( WorldPoint( a ) ) <
                          ped->distanceToPosition( WorldPoint( b ) );
               } );
    for ( const auto& point : choices )
    {
        if ( ped->initMovementToDestination( mission, point ) )
        {
            door_ = point;
            replanMs_ = 0;
            return true;
        }
    }
    return false;
}

// Begin approaching the vehicle door.
void HijackVehicleAction::doStart( Mission* mission, PedInstance* ped )
{
    elapsedMs_ = replanMs_ = 0;
    if ( !ped->isOurAgent( ) || ped->inVehicle( ) ||
         (ped->selectedWeapon( ) && ped->selectedWeapon( )->canShoot( )) || !planApproach( mission, ped ) )
    {
        setFailed( );
    }
}

// Advance the approach and transfer of the driver's seat.
bool HijackVehicleAction::doExecute( uint32_t elapsed, Mission* mission, PedInstance* ped )
{
    if ( !elapsed )
    {
        return false;
    }
    elapsedMs_ += std::min( elapsed, uint32_t{ 30001 } );
    replanMs_ += std::min( elapsed, uint32_t{ 1000 } );
    if ( elapsedMs_ > 30000 || !car_->canBeHijacked( mission ) ||
         (ped->selectedWeapon( ) && ped->selectedWeapon( )->canShoot( )) )
    {
        ped->clearDestination( );
        setFailed( );
        return true;
    }
    if ( car_->distanceToPosition( carPosition_ ) > 32 )
    {
        if ( replanMs_ < 200 )
        {
            return false;
        }
        if ( !planApproach( mission, ped ) )
        {
            ped->clearDestination( );
            setFailed( );
            return true;
        }
    }
    if ( ped->distanceToPosition( WorldPoint( door_ ) ) > 48 )
    {
        if ( !ped->hasDestination( ) )
        {
            setFailed( );
            return true;
        }
        ped->doMove( elapsed, mission );
        return true;
    }
    WorldPoint centre( car_->position( ) );
    WorldPoint source( ped->position( ) );
    const double dx = centre.x - source.x;
    const double dy = centre.y - source.y;
    const double length = std::hypot( dx, dy );
    if ( length < 1 )
    {
        setFailed( );
        return true;
    }
    WorldPoint exit = centre;
    exit.x += int( dx / length * 384 );
    exit.y += int( dy / length * 384 );
    if ( exit.x < 0 || exit.y < 0 || exit.x >= mission->mmax_x_ * 256 || exit.y >= mission->mmax_y_ * 256 )
    {
        ped->clearDestination( );
        setFailed( );
        return true;
    }
    auto origin = centre;
    auto endpoint = exit;
    origin.z += 96;
    endpoint.z += 96;
    double range = 384;
    if ( mission->checkBlockedByTile( origin, &endpoint, false, 512 ) != 1 ||
         mission->checkBlockedByObject( &origin, &endpoint, &range, car_->getDriver( ) ) )
    {
        ped->clearDestination( );
        setFailed( );
        return true;
    }
    auto* driver = car_->getDriver( );
    TilePoint exitTile;
    exit.convertToTilePoint( &exitTile );
    if ( !(mission
                ->mdpoints_[exitTile.tx + exitTile.ty * mission->mmax_x_ + exitTile.tz * mission->mmax_m_xy]
                .bfNodeDesc &
            m_fdWalkable) )
    {
        ped->clearDestination( );
        setFailed( );
        return true;
    }
    ped->clearDestination( );
    car_->dropPassenger( driver );
    driver->destroyUseWeaponAction( );
    driver->destroyAllActions( true );
    driver->addToDefaultActions( new WalkToDirectionAction( ) );
    int direction = 0;
    driver->setDirection( int( dx ), int( dy ), &direction );
    auto* reaction = new EjectedDriverAction( ped, direction );
    driver->addMovementAction( reaction, false );
    reaction->link( driver->defaultAction( ) );
    // Taking this wheel is explicit; normal boarding still preserves NPCs.
    car_->setDriver( ped, true );
    ped->setPosition( car_->position( ) );
    setSucceeded( );
    return true;
}

// Prepare the displaced driver's recovery and response.
EjectedDriverAction::EjectedDriverAction( PedInstance* source, int direction )
    : MovementAction( kActTypeHit, true ), source_( source ), direction_( direction )
{
    targetState_ = PedInstance::pa_smNone;
}

// Play the driver's animation for the current ejection phase.
void EjectedDriverAction::playPhase( PedInstance* ped )
{
    isExclusive_ = phase_ < 4;
    if ( phase_ == 0 )
    {
        ped->playHitAnimation( );
    }
    else if ( phase_ == 1 )
    {
        ped->playDyingAnimation( );
        setWaitingForAnimation( );
    }
    else if ( phase_ == 2 )
    {
        ped->playDeadAnimation( );
    }
    else if ( phase_ == 3 )
    {
        ped->playGetUpAnimation( );
        setWaitingForAnimation( );
    }
    else
    {
        ped->goToState( PedInstance::pa_smStanding );
    }
}

// Start the driver's ejection reaction.
void EjectedDriverAction::doStart( [[maybe_unused]] Mission* mission, PedInstance* ped )
{
    ped->clearDestination( );
    ped->leaveState( PedInstance::pa_smWalking );
    movement_.clear( );
    movement_.safe_walk = false;
    ped->setDirectionTowardObject( *source_ );
    phase_ = 0;
    elapsedMs_ = 0;
    moveCredit_ = 0;
    playPhase( ped );
}

// Suspend the displaced driver's response.
bool EjectedDriverAction::suspend( PedInstance* ped )
{
    ped->cancelAutonomousFire( );
    ped->setInPanic( false );
    return MovementAction::suspend( ped );
}

// Resume the displaced driver's response.
void EjectedDriverAction::resume( Mission* mission, PedInstance* ped )
{
    MovementAction::resume( mission, ped );
    if ( ped->isAlive( ) )
    {
        playPhase( ped );
    }
}

// Advance the driver's fall, recovery and subsequent response.
bool EjectedDriverAction::doExecute( uint32_t elapsed, Mission* mission, PedInstance* ped )
{
    if ( !elapsed )
    {
        return false;
    }
    if ( ped->isDead( ) )
    {
        setFailed( );
        return true;
    }
    const uint32_t before = elapsedMs_;
    elapsedMs_ += std::min( elapsed, uint32_t{ 10001 } );
    if ( phase_ == 0 )
    {
        moveCredit_ +=
            384.0 * (std::min( elapsedMs_, uint32_t{ 300 } ) - std::min( before, uint32_t{ 300 } )) / 300.0;
        const int distance = int( moveCredit_ );
        if ( distance > 0 )
        {
            ped->moveForRecoil( mission, movement_, direction_, distance );
            moveCredit_ -= distance;
        }
        if ( elapsedMs_ >= 300 )
        {
            phase_ = 1;
            elapsedMs_ = 0;
            playPhase( ped );
        }
    }
    else if ( phase_ == 1 && isRunning( ) )
    {
        phase_ = 2;
        elapsedMs_ = 0;
        playPhase( ped );
    }
    else if ( phase_ == 2 && elapsedMs_ >= 300 )
    {
        phase_ = 3;
        elapsedMs_ = 0;
        playPhase( ped );
    }
    else if ( phase_ == 3 && isRunning( ) )
    {
        phase_ = 4;
        elapsedMs_ = 0;
        playPhase( ped );
        ped->selectShootingWeaponWithAmmo( );
    }
    else if ( phase_ == 4 )
    {
        if ( !source_->isAlive( ) || source_->isPlayerTeam( ) == ped->isPlayerTeam( ) || elapsedMs_ >= 10000 )
        {
            ped->cancelAutonomousFire( );
            ped->setInPanic( false );
            ped->leaveState( PedInstance::pa_smWalking );
            setSucceeded( );
            return true;
        }
        auto* gun = ped->selectedWeapon( );
        if ( gun && gun->canShoot( ) && gun->ammoRemaining( ) > 0 )
        {
            WorldPoint origin( ped->position( ) );
            WorldPoint aim( source_->position( ) );
            origin.z += ped->sizeZ( ) / 2;
            aim.z += source_->sizeZ( ) / 2;
            double range = ped->distanceToPosition( aim );
            auto endpoint = aim;
            auto* blocker = mission->checkBlockedByObject( &origin, &endpoint, &range, ped );
            if ( range <= gun->range( ) &&
                 mission->checkBlockedByTile( origin, &aim, false, gun->range( ) ) == 1 &&
                 (!blocker || blocker == source_ || blocker == source_->inVehicle( )) )
            {
                if ( !ped->isUsingWeapon( ) )
                {
                    ped->addActionShootAt( aim, true );
                }
            }
            else
            {
                ped->cancelAutonomousFire( );
            }
        }
        else
        {
            ped->cancelAutonomousFire( );
            ped->setInPanic( true );
            ped->setSpeedToMax( );
            ped->goToState( PedInstance::pa_smWalking );
            ped->moveToDir( mission, elapsed, movement_, direction_ );
        }
    }
    return true;
}

DriveVehicleAction::DriveVehicleAction(GenericCar *pVehicle, const TilePoint &dest) :
    MovementAction(kActTypeUndefined, false, true) {
    pVehicle_ = pVehicle;
    dest_ = dest;
    requestedDest_ = dest;
}

void DriveVehicleAction::doStart(Mission *pMission, PedInstance *pPed) {
    routeStarted_ = false;
    blockagePhase_ = BlockagePhase::Driving;
    blockageRetryMs_ = 0;
    if (pVehicle_->isDead() || !pVehicle_->containsPed(pPed)) {
        setFailed();
        return;
    }

    if ( pVehicle_->isDriver( pPed ) )
    {
        startRoute( pMission );
    }
}

// Start the driver's route to the requested destination.
bool DriveVehicleAction::startRoute( Mission* pMission )
{
    // Scenario type 2 may only reassert use of an already occupied car.
    // Do not align that already reached position to a lane waypoint: the
    // short diagonal move can reverse its heading and strand the next order.
    if ( source( ) != Action::kActionNotScripted && pVehicle_->position( ).equals( requestedDest_ ) )
    {
        pVehicle_->clearDestination( );
        dest_ = requestedDest_;
        setSucceeded();
        return true;
    }
    if ( !pVehicle_->initMovementToDestination( pMission, requestedDest_ ) )
    {
        setFailed( );
        return false;
    }
    else
    {
        dest_ = pVehicle_->driveDestination( );
        routeStarted_ = true;
    }
    return true;
}

// Suspend the current driving order.
bool DriveVehicleAction::suspend( PedInstance* ped )
{
    if ( blockagePhase_ != BlockagePhase::Driving )
    {
        ped->cancelAutonomousFire( );
    }
    return MovementAction::suspend( ped );
}

namespace
{

// Conservative chain check: any live car in blast range can relay the explosion.
bool safeBlockageBlast( Mission* mission, Vehicle* target, GenericCar* ownCar, PedInstance* ped, int radius )
{
    std::vector<Vehicle*> chain{ target };
    for ( size_t head = 0; head < chain.size( ); ++head )
    {
        auto* source = chain[head];
        const WorldPoint centre( source->position( ) );
        const int blast = head == 0 ? radius : 512;
        if ( ownCar->distanceToPosition( centre ) <= blast + 128 ||
             (ped && ped->distanceToPosition( centre ) <= blast + 128) )
        {
            return false;
        }
        for ( size_t i = 0; i < mission->numVehicles( ); ++i )
        {
            auto* car = mission->vehicle( i );
            if ( car->isAlive( ) && car->distanceToPosition( centre ) <= blast + 64 &&
                 std::find( chain.begin( ), chain.end( ), car ) == chain.end( ) )
            {
                chain.push_back( car );
            }
        }
    }
    return true;
}

// Check the driver's line of fire to the blockage.
bool blockageShotClear( Mission* mission, PedInstance* ped, Vehicle* target, WorldPoint origin,
                        WeaponInstance* gun )
{
    WorldPoint aim( target->position( ) );
    origin.z += ped->sizeZ( ) / 2;
    aim.z += target->sizeZ( ) / 2;
    const double distance = std::hypot( aim.x - origin.x, aim.y - origin.y );
    if ( distance > gun->range( ) - 64 ||
         mission->checkBlockedByTile( origin, &aim, false, gun->range( ) ) != 1 )
    {
        return false;
    }
    double length = distance;
    auto* blocker = mission->checkBlockedByObject( &origin, &aim, &length, ped );
    return !blocker || blocker == target;
}
}

// Check whether the driver can safely clear the blocking vehicle.
bool DriveVehicleAction::tryClearBlockage( Mission* mission, PedInstance* ped )
{
    auto* target = pVehicle_->trafficBlocker( );
    if ( !target || target->isDead( ) || target->speed( ) != 0 || pVehicle_->trafficWaitMs( ) < 4000 ||
         !pVehicle_->scriptedDrive( mission ) || !mission->mdpoints_ )
    {
        return false;
    }
    // Find a loaded weapon capable of reaching beyond the vehicle explosion.
    WeaponInstance* gun = nullptr;
    for ( size_t i = 0; i < ped->numWeapons( ); ++i )
    {
        auto* candidate = ped->weapon( i );
        if ( candidate->canShoot( ) && candidate->ammoRemaining( ) > 0 && candidate->range( ) >= 768 &&
             (!gun || candidate->rank( ) > gun->rank( )) )
        {
            gun = candidate;
        }
    }
    if ( !gun || !safeBlockageBlast( mission, target, pVehicle_, nullptr,
                                     std::max( 512, gun->getClass( )->rangeDmg( ) ) ) )
    {
        return false;
    }
    const WorldPoint centre( target->position( ) );
    const int radius = std::max( 512, gun->getClass( )->rangeDmg( ) ) + 128;
    // Search actual reachable positions around the obstacle, keeping both driver and car safe.
    std::vector<TilePoint> candidates;
    for ( int i = 0; i < 16; ++i )
    {
        const double angle = i * 3.141592653589793 / 8;
        WorldPoint point = centre;
        point.x += static_cast<int>( std::cos( angle ) * (radius+96) );
        point.y += static_cast<int>( std::sin( angle ) * (radius+96) );
        point.z = WorldPoint( ped->position( ) ).z;
        if ( point.x < 0 || point.y < 0 || point.x >= mission->mmax_x_ * 256 ||
             point.y >= mission->mmax_y_ * 256 )
        {
            continue;
        }
        TilePoint tile;
        point.convertToTilePoint( &tile );
        const auto& surface =
            mission->mdpoints_[tile.tx + tile.ty * mission->mmax_x_ + tile.tz * mission->mmax_m_xy];
        if ( !(surface.bfNodeDesc & m_fdWalkable) || pVehicle_->distanceToPosition( point ) < 384 ||
             !blockageShotClear( mission, ped, target, point, gun ) )
        {
            continue;
        }
        candidates.push_back( tile );
    }
    std::sort( candidates.begin( ), candidates.end( ),
               [&]( const TilePoint& a, const TilePoint& b )
               {
                   return ped->distanceToPosition( WorldPoint( a ) ) <
                          ped->distanceToPosition( WorldPoint( b ) );
               } );
    for ( const auto& tile : candidates )
    {
        if ( !ped->initMovementToDestination( mission, tile ) )
        {
            continue;
        }
        pVehicle_->leaveForTraffic( ped, this );
        routeStarted_ = false;
        ped->selectWeapon( gun );
        ped->goToState( PedInstance::pa_smWalking );
        blockageTarget_ = target;
        blockageTimeMs_ = 0;
        blockagePhase_ = BlockagePhase::WalkingOut;
        return true;
    }
    ped->clearDestination( );
    return false;
}

// Advance the driver's response to a blocked route.
bool DriveVehicleAction::clearBlockage( uint32_t elapsed, Mission* mission, PedInstance* ped )
{
    blockageTimeMs_ += std::min( elapsed, uint32_t{ 1000 } );
    if ( pVehicle_->isDead( ) || ped->isPlayerTeam( ) || ped->inVehicle( ) ||
         (pVehicle_->getDriver( ) && pVehicle_->getDriver( ) != ped) )
    {
        ped->cancelAutonomousFire( );
        ped->clearDestination( );
        ped->leaveState( PedInstance::pa_smWalking );
        pVehicle_->releaseTrafficDriver( );
        setFailed( );
        return true;
    }
    auto returnToCar = [&]( )
    {
        ped->cancelAutonomousFire( );
        ped->clearDestination( );
        blockagePhase_ = BlockagePhase::Returning;
        blockageTimeMs_ = 0;
        if ( !ped->initMovementToDestination( mission, pVehicle_->position( ) ) )
        {
            pVehicle_->releaseTrafficDriver( );
            ped->leaveState( PedInstance::pa_smWalking );
            setFailed( );
        }
        else
        {
            ped->goToState( PedInstance::pa_smWalking );
        }
    };
    if ( blockagePhase_ != BlockagePhase::Returning &&
         (blockageTarget_->isDead( ) || blockageTarget_->speed( ) > 0 || blockageTimeMs_ > 30000) )
    {
        returnToCar( );
    }
    if ( isFinished( ) )
    {
        return true;
    }
    if ( blockagePhase_ == BlockagePhase::WalkingOut || blockagePhase_ == BlockagePhase::Returning )
    {
        if ( ped->hasDestination( ) )
        {
            ped->goToState( PedInstance::pa_smWalking );
            ped->doMove( elapsed, mission );
        }
        if ( !ped->hasDestination( ) )
        {
            ped->leaveState( PedInstance::pa_smWalking );
            if ( blockagePhase_ == BlockagePhase::Returning )
            {
                if ( ped->distanceToPosition( WorldPoint( pVehicle_->position( ) ) ) > 192 )
                {
                    pVehicle_->releaseTrafficDriver( );
                    setFailed( );
                    return true;
                }
                pVehicle_->addPassenger( ped );
                pVehicle_->releaseTrafficDriver( );
                blockagePhase_ = BlockagePhase::Driving;
                blockageRetryMs_ = 5000;
                startRoute( mission );
            }
            else
            {
                blockagePhase_ = BlockagePhase::Shooting;
            }
        }
        else if ( blockageTimeMs_ > 30000 )
        {
            pVehicle_->releaseTrafficDriver( );
            ped->clearDestination( );
            ped->leaveState( PedInstance::pa_smWalking );
            setFailed( );
        }
        return true;
    }
    auto* gun = ped->selectedWeapon( );
    if ( !gun || !gun->canShoot( ) || gun->ammoRemaining( ) <= 0 ||
         !safeBlockageBlast( mission, blockageTarget_, pVehicle_, ped,
                             std::max( 512, gun->getClass( )->rangeDmg( ) ) ) ||
         !blockageShotClear( mission, ped, blockageTarget_, WorldPoint( ped->position( ) ), gun ) )
    {
        returnToCar( );
        return true;
    }
    if ( !ped->isUsingWeapon( ) )
    {
        WorldPoint aim( blockageTarget_->position( ) );
        aim.z += blockageTarget_->sizeZ( ) / 2;
        ped->addActionShootAt( aim, true );
    }
    return true;
}

// Advance the drive and handle route blockages.
bool DriveVehicleAction::doExecute( uint32_t elapsed, Mission* pMission, PedInstance* pPed )
{
    if ( elapsed == 0 )
    {
        return false;
    }
    if ( blockagePhase_ != BlockagePhase::Driving )
    {
        return clearBlockage( elapsed, pMission, pPed );
    }
    if ( pVehicle_->isDead( ) || !pVehicle_->containsPed( pPed ) )
    {
        setFailed( );
        return false;
    }
    if ( !pVehicle_->isDriver( pPed ) )
    {
        routeStarted_ = false;
        return false;
    }
    if ( !routeStarted_ && !startRoute( pMission ) )
    {
        return false;
    }
    blockageRetryMs_ -= std::min( blockageRetryMs_, elapsed );
    if ( !blockageRetryMs_ && pVehicle_->trafficWaitMs( ) >= 4000 )
    {
        blockageRetryMs_ = 2000;
        if ( tryClearBlockage( pMission, pPed ) )
        {
            return true;
        }
    }
    if ( !pVehicle_->hasDestination( ) )
    {
        if ( pPed->sameTile( dest_ ) )
        {
            setSucceeded( );
        }
        else
        {
            setFailed( );
        }
    }
    return true;
}

DriveTrainAction::DriveTrainAction(TrainHead *pTrain, const TilePoint &dest) :
    MovementAction(kActTypeUndefined, false, true) {
    pTrain_ = pTrain;
    dest_ = dest;
}

void DriveTrainAction::doStart(Mission *pMission, PedInstance *pPed) {
    if (!pTrain_->containsPed(pPed)) {
        setFailed();
    }

    if (!pTrain_->initMovementToDestination(pMission, dest_)) {
        setFailed();
    }
}

bool DriveTrainAction::doExecute([[maybe_unused]] uint32_t elapsed, Mission *pMission, [[maybe_unused]] PedInstance *pPed) {
    if (!pTrain_->hasDestination()) {
        setSucceeded();

        dropAgents(*pMission);
    }

    return true;
}

void DriveTrainAction::dropAgents(const Mission &mission) {
    // find center of train
    // Train are always five elements long
    TrainBody *pBody = pTrain_->getNext()->getNext();
    TilePoint dropPos = pBody->position();

    // There should be passengers only in train body
    pBody = pTrain_->getNext();
    while (pBody->getType() != Vehicle::kVehicleTypeTrainHead) {
        pBody->dropAllPassengers(mission, dropPos);
        pBody = pBody->getNext();
    }
}

WaitAction::WaitAction(WaitEnum waitFor, uint32_t duration) :
MovementAction(kActTypeWait, true, true), waitTimer_(duration) {
    waitType_ = waitFor;
}

WaitAction::WaitAction(WaitEnum waitFor) :
MovementAction(kActTypeWait, true, true), waitTimer_(0) {
    waitType_ = waitFor;
}

void WaitAction::doStart([[maybe_unused]] Mission *pMission, [[maybe_unused]] PedInstance *pPed) {
    waitTimer_.reset();
}

bool WaitAction::doExecute(uint32_t elapsed, [[maybe_unused]] Mission *pMission, PedInstance *pPed) {
    if (waitType_ == kWaitTime) {
        if (waitTimer_.update(elapsed)) {
            setSucceeded();
            return true;
        }
    } else if (waitType_ == kWaitWeapon) {
        if (!pPed->isUsingWeapon()) {
            setSucceeded();
            return true;
        }
    }
    return false;
}

WaitBeforeShootingAction::WaitBeforeShootingAction(PedInstance *pPed) :
MovementAction(kActTypeWaitShoot, true), waitTimer_(2000) {
    pTarget_ = pPed;
}

void WaitBeforeShootingAction::doStart([[maybe_unused]] Mission *pMission, PedInstance *pPed) {
    if (pTarget_->isDead()) {
        setFailed();
    } else {
        waitTimer_.reset( static_cast<uint32_t>( 10 * pPed->getShootReactionTime( ) ) );
        pPed->clearDestination();
        pPed->selectShootingWeaponWithAmmo();
        if ( immediate_ )
        {
            setSucceeded( );
        }
    }
}

bool WaitBeforeShootingAction::doExecute(uint32_t elapsed, [[maybe_unused]] Mission *pMission, PedInstance *pPed) {
    // point toward target
    pPed->setDirectionTowardObject(*pTarget_);

    if (waitTimer_.update(elapsed)) {
        if (pPed->type() == PedInstance::kPedTypeAgent && pTarget_->isOurAgent()) {
            // Warn only for player agents
            EventManager::fire<PoliceWarningEmittedEvent>(0);
        }
        setSucceeded();
        return true;
    }

    return false;
}

FireWeaponAction::FireWeaponAction(PedInstance *pPed) :
MovementAction(kActTypeFire) {
    pTarget_ = pPed;
}

void FireWeaponAction::doStart([[maybe_unused]] Mission *pMission, PedInstance *pPed) {
    if (pTarget_->isDead()) {
        setFailed();
    } else if (pPed->type() == PedInstance::kPedTypePolice && pTarget_->selectedWeapon() == NULL) {
        // Police man don't shoot on peds that don't have gun out
        setFailed();
    } else if (pTarget_->isEnergyShieldActivated()) {
        // Don't shoot if target has an energy shield
        setFailed();
    } else {
        WorldPoint targetLocW(pTarget_->position());

        shootType_ = pPed->addActionShootAt(targetLocW);
        if (shootType_ == ShootAction::kShootActionNotAdded) {
            // failed to shoot because weapon has no ammo
            setFailed();
        } else if (shootType_ == ShootAction::kShootActionAutomaticShoot) {
            // todo :set a timer to controle time shooting
        }
    }
}

bool FireWeaponAction::doExecute([[maybe_unused]] uint32_t elapsed, [[maybe_unused]] Mission *pMission, PedInstance *pPed) {
    if (!pPed->isUsingWeapon()) {
        setSucceeded();
    }

    return true;
}

HitAction::HitAction(DamageToInflict &d) :
        MovementAction(kActTypeHit) {
    damage_.aimedLocW = d.aimedLocW;
    damage_.dtype = d.dtype;
    damage_.dvalue = d.dvalue;
    damage_.d_owner = d.d_owner;
    damage_.originLocW = d.originLocW;
    damage_.pWeapon = d.pWeapon;
    damage_.playerOrigin = d.playerOrigin;

    targetState_ = PedInstance::pa_smNone;
}

bool HitAction::execute(uint32_t elapsed, Mission *pMission, PedInstance *pPed) {
    if (status_ == kActStatusNotStarted) {
        setRunning();
        doStart(pMission, pPed);
        if (!isRunning()) {
            // not running means failed or waiting for next run
            return true;
        }
    }

    doExecute(elapsed, pMission, pPed);

    return true;
}

FallDeadHitAction::FallDeadHitAction(DamageToInflict &d) : HitAction(d) {}

/*!
 *
 * \param elapsed Time elapsed since last frame
 * \param pMission Mission data
 * \param pPed The ped executing the action.
 */
bool FallDeadHitAction::doExecute([[maybe_unused]] uint32_t elapsed, [[maybe_unused]] Mission *pMission, PedInstance *pPed) {
    if (status_ == kActStatusRunning) {
        pPed->takeDamage(damage_);
        pPed->playDyingAnimation();
        pPed->handleDeath(damage_);
        setSucceeded();
    }
    return true;
}

RecoilHitAction::RecoilHitAction(DamageToInflict &d) : HitAction(d) {}

/*!
 *
 * \param pMission Mission data
 * \param pPed The ped executing the action.
 */
void RecoilHitAction::doStart([[maybe_unused]] Mission *pMission, PedInstance *pPed) {
    // Change direction due to impact
    pPed->setDirectionTowardPosition(damage_.originLocW);
    recoilDirection_ = (pPed->direction( ) + 128) & 255;
    recoilMove_.clear( );
    recoilMove_.safe_walk = false;
    recoilMs_ = 0;
    recoilDistance_ = 0;
    pPed->playHitAnimation();
    pPed->goToState(PedInstance::pa_smHit);
    setWaitingForAnimation();
}

/*!
 *
 * \param elapsed Time elapsed since last frame
 * \param pMission Mission data
 * \param pPed The ped executing the action.
 */
bool RecoilHitAction::doExecute( uint32_t elapsed, Mission* pMission, PedInstance* pPed )
{
    if ( pMission && pMission->mdpoints_ && !pPed->inVehicle( ) && pPed->isState( PedInstance::pa_smHit ) &&
         recoilMs_ < 240 )
    {
        const uint32_t step = std::min( elapsed, 240 - recoilMs_ );
        recoilMs_ += step;
        // Local distances pending DOS measurement: ordinary hit 48, vehicle hit 128.
        recoilDistance_ += (damage_.dtype == kDmgTypeCollision ? 128.0 : 48.0) * step / 240;
        const int distance = static_cast<int>( recoilDistance_ );
        if ( distance > 0 )
        {
            const int travelled = pPed->moveForRecoil( pMission, recoilMove_, recoilDirection_, distance );
            recoilDistance_ -= distance;
            if ( travelled < distance )
            {
                recoilMs_ = 240;
            }
        }
    }
    if (isRunning()) {
        if (pPed->isState(PedInstance::pa_smHit)) {
            if (pPed->takeDamage(damage_)) {
                pPed->playDyingAnimation();
                pPed->goToState(PedInstance::pa_smDying);
                setWaitingForAnimation();
            } else {
                pPed->leaveState(PedInstance::pa_smHit);
                setSucceeded();
            }
        } else if (pPed->isState(PedInstance::pa_smDying)) {
            pPed->handleDeath(damage_);
            pPed->playDeadAnimation();
            setSucceeded();
        }
    }
    return true;
}

LaserHitAction::LaserHitAction(DamageToInflict &d) : HitAction(d) {}

/*!
 *
 * \param pMission Mission data
 * \param pPed The ped executing the action.
 */
void LaserHitAction::doStart([[maybe_unused]] Mission *pMission, PedInstance *pPed) {
    // Change direction due to impact
    pPed->setDirectionTowardPosition(damage_.originLocW);
    pPed->playVaporizeAnimation();
    pPed->goToState(PedInstance::pa_smHitByLaser);
    setWaitingForAnimation();
}

/*!
 *
 * \param elapsed Time elapsed since last frame
 * \param pMission Mission data
 * \param pPed The ped executing the action.
 */
bool LaserHitAction::doExecute([[maybe_unused]] uint32_t elapsed, [[maybe_unused]] Mission *pMission, PedInstance *pPed) {
    if (isRunning()) {
        if (pPed->takeDamage(damage_)) {
            pPed->handleDeath(damage_);
            if (pPed->isOurAgent()) {
                pPed->playDeadAgentAnimation();
            } else {
                pPed->setDrawable(false);
            }
        }
        setSucceeded();
    }
    return true;
}

WalkBurnHitAction::WalkBurnHitAction(DamageToInflict &d) :
    HitAction(d), burnTimer_(kTimeToWalkBurning) {
}

/*!
 *
 * \param pMission Mission data
 * \param pPed The ped executing the action.
 */
void WalkBurnHitAction::doStart([[maybe_unused]] Mission *pMission, PedInstance *pPed) {
    moveDirdesc_.clear();
    walkedDist_ = 0;
    moveDirection_ = fs_utl::simulationRandom( ) % 256;
    pPed->setSpeedToMax();
    pPed->playWalkBurnAnimation();
    pPed->goToState(PedInstance::pa_smWalkingBurning);
    phase_ = kBurnPhaseWalk;
}

/*!
 *
 * \param elapsed Time elapsed since last frame
 * \param pMission Mission data
 * \param pPed The ped executing the action.
 */
bool WalkBurnHitAction::doExecute(uint32_t elapsed, Mission *pMission, PedInstance *pPed) {
    switch (phase_) {
    case kBurnPhaseWalk:
    {
        int walkDistDiff = 0;
        pPed->moveToDir(pMission, elapsed, moveDirdesc_, moveDirection_, -1, -1, &walkDistDiff, true);
        walkedDist_ += walkDistDiff;

        if (burnTimer_.update(elapsed)) {
            pPed->takeDamage(damage_);
            phase_ = kBurnPhaseDying;
            pPed->playDyingBurnAnimation();
            setWaitingForAnimation();
        }
    }
        break;
    case kBurnPhaseDying:
        phase_ = kBurnPhaseDead;
        pPed->playSmokeBurnAnimation();
        setWaitingForAnimation();
        break;
    case kBurnPhaseDead:
        pPed->handleDeath(damage_);
        pPed->playDeadBurnAnimation();
        setSucceeded();
        break;
    } 

    return true;
}

PersuadedHitAction::PersuadedHitAction(DamageToInflict &d) :
HitAction(d) {
    warnBehaviour_ = true;
}

/*!
 *
 * \param pMission Mission data
 * \param pPed The ped executing the action.
 */
void PersuadedHitAction::doStart([[maybe_unused]] Mission *pMission, [[maybe_unused]] PedInstance *pPed) {
    pPed->goToState(PedInstance::pa_smHitByPersuadotron);
    pPed->playPersuadedAnimation();
    g_SoundMgr.play(fs_eng::PERSUADE);
    setWaitingForAnimation();
}

/*!
 *
 * \param elapsed Time elapsed since last frame
 * \param pMission Mission data
 * \param pPed The ped executing the action.
 */
bool PersuadedHitAction::doExecute([[maybe_unused]] uint32_t elapsed, [[maybe_unused]] Mission *pMission, PedInstance *pPed) {
    if (status_ == kActStatusRunning) {
        PedInstance *pAgent = static_cast<PedInstance *>(damage_.d_owner);
        pPed->handlePersuadedBy(pAgent);
        pPed->leaveState(PedInstance::pa_smHitByPersuadotron);
        setSucceeded();
    }
    return true;
}

// Initialize the attack on the requested target.
ShootAction::ShootAction( const WorldPoint& aimedAt, WeaponInstance* pWeapon, bool keepMoving )
    :
    UseWeaponAction(kActTypeShoot, pWeapon) {
        aimedAt_ = aimedAt;
    keepMoving_ = keepMoving;
}

void ShootAction::setAimedAt(const WorldPoint &aimedAt) {
    aimedAt_ = aimedAt;
}

/*!
 * Execute the shoot action.
 * When action starts, it sets the firing state (and animation), fires
 * the weapon and then waits for the end of animation.
 * When animation is over, wait for weapon
 * to reload before finishing.
 * \param elapsed Time since last frame.
 * \param pMission Mission data
 * \param pPed The ped executing the action.
 * \return true to redraw
 */
double ShootAction::readiness( ) const
{
    if ( status_ == kActStatusSucceeded || status_ == kActStatusFailed || cooldownDuration_ == 0 )
    {
        return 1.0;
    }
    return (std::min)( 0.99, double( cooldownElapsed_ ) / cooldownDuration_ );
}

bool ShootAction::execute(uint32_t elapsed, Mission *pMission, PedInstance *pPed) {
    if ( status_ != kActStatusNotStarted )
    {
        cooldownElapsed_ += elapsed;
    }
    if (status_ == kActStatusNotStarted) {
        // TODO : stop moving only if shooting in different direction of movement
        if ( pPed->isMoving( ) && !keepMoving_ )
        {
            pPed->currentAction()->suspend(pPed);
        }
        const int movementDirection = pPed->direction( );
        // Turn to target
        pPed->setDirectionTowardPosition(aimedAt_);
        // Shoot
        DamageToInflict dmg;
        fillDamageDesc(pPed, pWeapon_, dmg);
        pWeapon_->playSound();
        pWeapon_->fire(pMission, dmg, elapsed);
        if ( keepMoving_ )
        {
            pPed->setDirection( movementDirection );
        }
        // change state to firing
        pPed->goToState(PedInstance::pa_smFiring);
        cooldownElapsed_ = 0;
        cooldownDuration_ = pPed->shootAnimationDuration( pWeapon_ ) + pPed->getTimeBetweenShoots( pWeapon_ );
        // waiting for animation to complete
        status_ = kActStatusWaitForAnim;
    } else if (status_ == kActStatusRunning) {
        // Shooting animation is finished
        pPed->leaveState(PedInstance::pa_smFiring);
        if ( !keepMoving_ && pPed->isCurrentActionOfType( Action::kActTypeWalk ) )
        {
            pPed->currentAction()->resume(pMission, pPed);
        }

        // The action is complete only after a certain laps of time to
        // simulate the fact that the weapon needs to be reloaded
        // and the shooter's reactivity to that
        timeToWait_ = pPed->getTimeBetweenShoots(pWeapon_);
        cooldownDuration_ = cooldownElapsed_ + (std::max)( 0, timeToWait_ );
        setWaitingForTime();
    } else if (status_ == kActStatusWaitForTime) {
        timeToWait_ -= elapsed;
        if (timeToWait_ <= 0) {
            // time is reached so action can finish
            setSucceeded();
        }
    }

    return true;
}

/*!
 * Fills the ShotAttributes structure with needed information.
 * \param targetLoc Where to shoot
 * \param dmg Structure to fill
 */
void ShootAction::fillDamageDesc(PedInstance *pShooter,
                                    WeaponInstance *pWeapon,
                                    DamageToInflict &dmg) {
    dmg.pWeapon = pWeapon;
    dmg.dtype = pWeapon->getClass()->dmgType();
    dmg.dvalue =  pWeapon->getClass()->damagePerShot();
    dmg.range = pWeapon->getClass()->range();
    dmg.d_owner = pShooter;
    dmg.aimedLocW = aimedAt_;
    dmg.originLocW.convertFromTilePoint(pShooter->position());
    // A feet-level ray with downward dispersion collides with the floor below us.
    dmg.originLocW.z += pShooter->sizeZ( ) >> 1;

    if (pWeapon->isInstanceOf(Weapon::Flamer)) {
        switch(pShooter->getDiscreteDirection()) {
        case 0:
            dmg.originLocW.y += 200;
            break;
        case 1:
            dmg.originLocW.x += 100;
            dmg.originLocW.y += 100;
            break;
        case 2:
            dmg.originLocW.x += 200;
            break;
        case 3:
            dmg.originLocW.x += 130;
            dmg.originLocW.y -= 120;
            break;
        case 4:
            dmg.originLocW.y -= 200;
            break;
        case 5:
            dmg.originLocW.x -= 100;
            dmg.originLocW.y -= 100;
            break;
        case 6:
            dmg.originLocW.x -= 200;
            break;
        case 7:
            dmg.originLocW.x -= 130;
            dmg.originLocW.y += 120;
            break;
        }
    }
}

AutomaticShootAction::AutomaticShootAction(const WorldPoint &aimedAt, WeaponInstance *pWeapon) :
        ShootAction(aimedAt, pWeapon),
        fireRateTimer_(pWeapon->getClass()->fireRate())
{
}

bool AutomaticShootAction::execute(uint32_t elapsed, Mission *pMission, PedInstance *pPed) {
    if ( status_ != kActStatusNotStarted )
    {
        cooldownElapsed_ += elapsed;
    }
    bool firstTime = false;
    if (status_ == kActStatusNotStarted) {
        setRunning();
        // change state to firing
        pPed->goToState(PedInstance::pa_smFiring);
        // If ped was moving, stop during shooting
        // TODO : stop moving only if shooting in different direction of movement
        if (pPed->isMoving()) {
            pPed->currentAction()->suspend(pPed);
        }
        pWeapon_->setDirection(0);
        firstTime = true;
    }

    if (status_ == kActStatusRunning) {
        if (pPed->isDead() || pWeapon_->ammoRemaining() == 0) {
            stop();
        } else if (firstTime || fireRateTimer_.update(elapsed)) {
            pPed->setDirectionTowardPosition(aimedAt_);
            DamageToInflict dmg;
            fillDamageDesc(pPed, pWeapon_, dmg);
            pWeapon_->playSound();
            pWeapon_->fire(pMission, dmg, elapsed);
            cooldownElapsed_ = 0;
            cooldownDuration_ = pWeapon_->getClass( )->fireRate( ) + 1;
        }
    } else if (status_ == kActStatusWaitForTime) {
        timeToWait_ -= elapsed;
        if (timeToWait_ <= 0) {
            // time is reached so action can finish
            setSucceeded();
        }
    }

    return true;
}

void AutomaticShootAction::stop() {
    if (status_ == kActStatusRunning) {
        PedInstance *pPed = pWeapon_->owner();
        // Shooting animation is finished
        pPed->leaveState(PedInstance::pa_smFiring);
        // If ped was moving before starting shooting, then resume walking
        if (pPed->isCurrentActionOfType(Action::kActTypeWalk)) {
            pPed->currentAction()->resume(g_missionCtrl.mission(), pPed);
        }
        // The action is complete only after a certain laps of time to
        // simulate the fact that the weapon needs to be reloaded
        // and the shooter's reactivity to that
        timeToWait_ = pPed->getTimeBetweenShoots(pWeapon_);
        cooldownElapsed_ = 0;
        cooldownDuration_ = (std::max)( 0, timeToWait_ );
        setWaitingForTime();
    }
}

/*!
 * Execute the Use medikit action.
 * \param elapsed Time since last frame.
 * \param pMission Mission data
 * \param pPed The ped executing the action.
 * \return true to redraw
 */
bool UseMedikitAction::execute(uint32_t elapsed, Mission *pMission, PedInstance *pPed) {
    bool update = false;
    if (status_ == kActStatusNotStarted) {
        // set time before completing action
        status_ = kActStatusWaitForTime;
        timeToWait_ = pPed->getTimeBetweenShoots(pWeapon_);

        if (!pWeapon_->isInstanceOf(Weapon::MediKit)) {
            setFailed();
        } else {
            pWeapon_->playSound();
            DamageToInflict dmg;
            dmg.d_owner = pPed;
            pWeapon_->fire(pMission, dmg, elapsed);
            update = true;
        }
    } else if (status_ == kActStatusWaitForTime) {
        timeToWait_ -= elapsed;
        if (timeToWait_ <= 0) {
            // time is reached so action can finish
            setSucceeded();
            update = true;
        }
    }

    return update;
}

/*!
 * Execute the Use medikit action.
 * \param elapsed Time since last frame.
 * \param pMission Mission data
 * \param pPed The ped executing the action.
 * \return true to redraw
 */
bool UseEnergyShieldAction::execute(uint32_t elapsed, Mission *pMission, PedInstance *pPed) {
    if (status_ == kActStatusNotStarted) {
        status_ = kActStatusRunning;

        if (!pWeapon_->isInstanceOf(Weapon::EnergyShield)) {
            setFailed();
            return false;
        } else {
            //pWeapon_->playSound();
            DamageToInflict dmg;
            pWeapon_->fire(pMission, dmg, elapsed);
        }
    }
    if ( status_ == kActStatusRunning )
    {
        if (pWeapon_->consumeAmmoForEnergyShield(elapsed)) {
            // no more ammo
            pPed->setEnergyActivated(false);
            setSucceeded();
        }
    }

    return true;
}

void UseEnergyShieldAction::stop() {
    if ( !isFinished( ) )
    {
        PedInstance *pPed = pWeapon_->owner();
        pPed->setEnergyActivated(false);
        setSucceeded();
    }
}

}
