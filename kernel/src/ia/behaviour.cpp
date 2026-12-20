/*
 *  FreeSynd - a remake of the classic Bullfrog game "Syndicate".
 *
 *   Copyright (C) 2005  Stuart Binge  <skbinge@gmail.com>
 *   Copyright (C) 2005  Joost Peters  <joostp@users.sourceforge.net>
 *   Copyright (C) 2006  Trent Waddington <qg@biodome.org>
 *   Copyright (C) 2006  Tarjei Knapstad <tarjei.knapstad@gmail.com>
 *   Copyright (C) 2010  Bohdan Stelmakh <chamel@users.sourceforge.net>
 *   Copyright (C) 2014, 2024-2025  Benoit Blancard <benblan@users.sourceforge.net>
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
#include "fs-kernel/ia/behaviour.h"
#include "fs-engine/appcontext.h"

#include "fs-kernel/model/ped.h"
#include "fs-kernel/model/squad.h"
#include "fs-kernel/mgr/missionmanager.h"
#include "fs-kernel/mgr/weaponmanager.h"
#include <algorithm>
#include <cmath>

namespace fs_knl {
//*************************************
// Constant definition
//*************************************
const int CommonAgentBehaviourComponent::kRegeratesHealthStep = 1;
const int PanicComponent::kScoutDistance = 1500;
const int PanicComponent::kDistanceToRun = 500;
const double PersuadedBehaviourComponent::kMaxRangeForSearchingWeapon = 500.0;
const int PoliceBehaviourComponent::kPoliceScoutDistance = 1500;
const int PoliceBehaviourComponent::kPolicePendingTime = 1500;
const int PlayerHostileBehaviourComponent::kEnemyScoutDistance = 1500;

// Locate the source of a nearby shot for the NPC response.
static PedInstance* nearbyShotSource( const Behaviour::BehaviourEvent& event, WorldPoint& threat )
{
    if ( !event.pCtxt )
    {
        return nullptr;
    }
    PedInstance* source = nullptr;
    int radius = PanicComponent::kScoutDistance;
    if ( event.evtType == Behaviour::kBehvEvtProjectileImpact )
    {
        auto* impact = static_cast<Behaviour::ProjectileImpact*>( event.pCtxt );
        source = impact->source;
        threat = impact->position;
        radius = 512;
        // Limit vertical spread independently of the wider horizontal radius.
        if ( std::abs( WorldPoint( event.pPed->position( ) ).z - threat.z ) > 128 )
        {
            return nullptr;
        }
    }
    else
    {
        source = static_cast<PedInstance*>( event.pCtxt );
        threat = WorldPoint( source->position( ) );
    }
    return source && source != event.pPed && event.pPed->isCloseTo( threat, radius ) ? source : nullptr;
}

Behaviour::~Behaviour() {
    destroyComponents();
}

void Behaviour::destroyComponents() {
    while(compLst_.size() != 0) {
        BehaviourComponent *pComp = compLst_.front();
        compLst_.pop_front();
        delete pComp;
    }
}

void Behaviour::handleBehaviourEvent(BehaviourEventType evtType, void *pCtxt) {
    if ( !enabled_ )
    {
        return;
    }
    if ( dynamic_cast<EjectedDriverAction*>( pThisPed_->currentAction( ) ) )
    {
        return;
    }
    for (std::list < BehaviourComponent * >::iterator it = compLst_.begin();
            it != compLst_.end(); it++) {
        BehaviourEvent event {pThisPed_, evtType, pCtxt};
        (*it)->handleBehaviourEvent(event);
    }
}

void Behaviour::addComponent(BehaviourComponent *pComp) {
    compLst_.push_back(pComp);
}

/*!
 * Destroy existing components and set given one as new one
 */
void Behaviour::replaceAllcomponentsBy(BehaviourComponent *pComp) {
    destroyComponents();
    addComponent(pComp);
}

/*!
 * Run the execute method  of each component listed in the behaviour.
 * Component must be enabled.
 * \param elapsed Time elapsed since last frame
 * \param pMission Mission data
 */
void Behaviour::execute(uint32_t elapsed, Mission *pMission) {
    if ( !enabled_ )
    {
        return;
    }
    if ( dynamic_cast<EjectedDriverAction*>( pThisPed_->currentAction( ) ) )
    {
        return;
    }
    fs_utl::DebugScope scope( fs_utl::Metric::AI );
    if (pThisPed_->isDead()) {
        return;
    }

    for (std::list < BehaviourComponent * >::iterator it = compLst_.begin();
            it != compLst_.end(); it++) {
        BehaviourComponent *pComp = *it;
        if (pComp->isEnabled()) {
            Behaviour::BehaviourParam param {elapsed, pMission, pThisPed_};
            pComp->execute(param);
        }
    }
}

CommonAgentBehaviourComponent::CommonAgentBehaviourComponent(PedInstance *pPed):
        BehaviourComponent(), healthTimer_(pPed->getHealthRegenerationPeriod()) {
    doRegenerates_ = false;
}

/*!
 *
 * \param elapsed Time elapsed since last frame
 * \param pMission Mission data
 * \param pPed The owner of the behaviour
 */
void CommonAgentBehaviourComponent::execute(const Behaviour::BehaviourParam &param) {
    if ( param.pPed->isDead( ) || param.pPed->isSelfDestructing( ) )
    {
        return;
    }
    if ( PedInstance::experimentalChestEnabled( ) )
    {
        const auto period = param.pPed->chestRegenerationPeriod( );
        if ( period != regenerationPeriod_ || !period || param.pPed->health( ) >= param.pPed->startHealth( ) )
        {
            regenerationElapsed_ = 0;
        }
        regenerationPeriod_ = period;
        if ( !period || param.pPed->health( ) >= param.pPed->startHealth( ) )
        {
            return;
        }
        regenerationElapsed_ += param.elapsed;
        const auto steps =
            std::min<uint64_t>( regenerationElapsed_ / period,
                                static_cast<uint64_t>( param.pPed->startHealth( ) - param.pPed->health( ) ) );
        if ( steps )
        {
            regenerationElapsed_ -= steps * period;
            if ( param.pPed->increaseHealth( static_cast<int>( steps ) ) )
            {
                regenerationElapsed_ = 0;
            }
        }
        return;
    }
    regenerationElapsed_ = 0;
    regenerationPeriod_ = 0;
    // If Agent is equiped with right chest, his health periodically updates
    if (doRegenerates_ && healthTimer_.update(param.elapsed)) {
        if (param.pPed->increaseHealth(kRegeratesHealthStep)) {
            doRegenerates_ = false;
        }
    }
}

void CommonAgentBehaviourComponent::handleBehaviourEvent(const Behaviour::BehaviourEvent &event) {
    switch(event.evtType) {
    case Behaviour::kBehvEvtHit:
        regenerationElapsed_ = 0;
        if (event.pPed->hasMinimumVersionOfMod(Mod::MOD_CHEST, Mod::MOD_V2)) {
            doRegenerates_ = true;
        }
        break;
    default:
        break;
    }
}

// Update autonomous defense for the player agent.
void PlayerAgentDefenceComponent::execute( const Behaviour::BehaviourParam& param )
{
    auto* ped = param.pPed;
    retreatCooldown_ -= std::min( retreatCooldown_, param.elapsed );
    if ( !ped->autonomousDefenseEnabled( ) || !param.pMission || ped->isDead( ) || ped->inVehicle( ) ||
         ped->currentAction( ) )
    {
        ped->cancelAutonomousFire( );
        hasTarget_ = false;
        observedTime_ = 0;
        return;
    }
    // Do not interfere with a manually selected device or manual fire.
    if ( (ped->selectedWeapon( ) && !ped->selectedWeapon( )->canShoot( )) ||
         (ped->isUsingWeapon( ) && !ped->isAutonomousFiring( )) )
    {
        hasTarget_ = false;
        observedTime_ = 0;
        return;
    }
    if ( !ped->selectedWeapon( ) )
    {
        ped->selectShootingWeaponWithAmmo( );
    }
    auto* weapon = ped->selectedWeapon( );
    if ( !weapon || !weapon->canShoot( ) || weapon->ammoRemaining( ) <= 0 )
    {
        ped->cancelAutonomousFire( );
        hasTarget_ = false;
        observedTime_ = 0;
        return;
    }
    const int range = std::min( ped->perceptionRange( ), weapon->range( ) );
    PedInstance* target = nullptr;
    double nearest = static_cast<double>( range );
    for ( size_t i = 0; i < param.pMission->numPeds( ); ++i )
    {
        auto* candidate = param.pMission->ped( i );
        if ( candidate == ped || candidate->isDead( ) || candidate->isOurAgent( ) ||
             candidate->isPersuaded( ) || candidate->inVehicle( ) || !ped->isHostileTo( candidate ) ||
             candidate->isEnergyShieldActivated( ) )
        {
            continue;
        }
        auto* gun = candidate->selectedWeapon( );
        if ( !gun || !gun->canShoot( ) || gun->ammoRemaining( ) <= 0 )
        {
            continue;
        }
        WorldPoint destination( candidate->position( ) );
        const double distance = ped->distanceToPosition( destination );
        if ( distance < nearest && param.pMission->checkBlockedByTile( WorldPoint( ped->position( ) ),
                                                                       &destination, false, range ) == 1 )
        {
            WorldPoint origin( ped->position( ) );
            auto endpoint = destination;
            double blockerDistance = distance;
            auto* blocker = param.pMission->checkBlockedByObject( &origin, &endpoint, &blockerDistance, ped );
            if ( !blocker || blocker == candidate )
            {
                nearest = distance;
                target = candidate;
            }
        }
    }
    if ( !target )
    {
        ped->cancelAutonomousFire( );
        hasTarget_ = false;
        observedTime_ = 0;
        return;
    }
    if ( !hasTarget_ || target->id( ) != targetId_ )
    {
        ped->cancelAutonomousFire( );
        targetId_ = target->id( );
        hasTarget_ = true;
        observedTime_ = 0;
    }
    const auto reaction = static_cast<uint32_t>( ped->getShootReactionTime( ) );
    observedTime_ += std::min( param.elapsed, reaction - std::min( reaction, observedTime_ ) );
    if ( observedTime_ < reaction )
    {
        return;
    }
    // Only idle, badly wounded agents with boosted I and P may retreat.
    if ( !retreatCooldown_ && ped->health( ) * 3 <= ped->startHealth( ) &&
         ped->perception( ).getMultiplier( ) > 1.0 )
    {
        TilePoint destination( ped->position( ) );
        const auto& threat = target->position( );
        const int dx = destination.tx - threat.tx;
        const int dy = destination.ty - threat.ty;
        if ( dx || dy )
        {
            const double length = std::sqrt( static_cast<double>( dx * dx + dy * dy ) );
            destination.tx += static_cast<int>( std::round( 2.0 * dx / length ) );
            destination.ty += static_cast<int>( std::round( 2.0 * dy / length ) );
            destination.tx = std::clamp( destination.tx, 0, param.pMission->mmax_x_ - 1 );
            destination.ty = std::clamp( destination.ty, 0, param.pMission->mmax_y_ - 1 );
            ped->cancelAutonomousFire( );
            ped->addActionWalk( destination, false );
            retreatCooldown_ = 2000;
            hasTarget_ = false;
            observedTime_ = 0;
            return;
        }
    }
    if ( !ped->isUsingWeapon( ) )
    {
        ped->addActionShootAt( WorldPoint( target->position( ) ), true );
    }
}

PersuaderBehaviourComponent::PersuaderBehaviourComponent():
        BehaviourComponent() {
    doUsePersuadotron_ = false;
    persuadotronRange_ = g_weaponMgr.getWeapon(Weapon::Persuadatron)->range();
}

void PersuaderBehaviourComponent::execute(const Behaviour::BehaviourParam &param) {
    // Check if Agent has selected his Persuadotron
    if (doUsePersuadotron_) {
        // iterate through all peds except our agents
        for (size_t i = param.pMission->getSquad()->size(); i < param.pMission->numPeds(); i++) {
            PedInstance *pOtherPed = param.pMission->ped(i);
            if (param.pPed->canPersuade(pOtherPed, persuadotronRange_)) {
                DamageToInflict dmg;
                dmg.dtype = kDmgTypePersuasion;
                dmg.d_owner = param.pPed;
                pOtherPed->insertHitAction(dmg);
            }
        }
    }
}

void PersuaderBehaviourComponent::handleBehaviourEvent(const Behaviour::BehaviourEvent &event) {
    switch(event.evtType) {
    case Behaviour::kBehvEvtPersuadotronActivated:
        doUsePersuadotron_ = true;
        break;
    case Behaviour::kBehvEvtPersuadotronDeactivated:
        doUsePersuadotron_ = false;
        break;
    default:
        break;
    }
}

PersuadedBehaviourComponent::PersuadedBehaviourComponent():
        BehaviourComponent(), checkWeaponTimer_(1000) {
    status_ = kPersuadStatusWaitForHitAction;
}

void PersuadedBehaviourComponent::execute(const Behaviour::BehaviourParam &param) {
    if (status_ == kPersuadStatusInitializing) {
        param.pPed->destroyAllActions(true);
        // set follow owner as new default action
        FollowAction *pAction = new FollowAction(param.pPed->owner());
        param.pPed->addToDefaultActions(pAction);
        param.pPed->addToDefaultActions(new ResetScriptedAction(Action::kActionDefault));
        param.pPed->addMovementAction(pAction, false);
        status_ = kPersuadStatusFollow;
    } else if (status_ == kPersuadStatusLookForWeapon) {
        if (checkWeaponTimer_.update(param.elapsed)) {
            WeaponInstance *pWeapon = findWeaponWithAmmo(param.pMission, param.pPed);
            if (pWeapon) {
                // a weapon is found
                // initiate alternative actions : go to weapon and take it
                status_ = kPersuadStatusTakeWeapon;
                if (param.pPed->altAction() == NULL) {
                    MovementAction * pActions = param.pPed->createActionPickup(pWeapon);
                    // set a warning after picking up weapon so we know we can select it
                    pActions->next()->setWarnBehaviour(true);
                    // add a reset action to automatically go back to follow owner after picking up weapon
                    pActions->next()->link(
                        new ResetScriptedAction(Action::kActionDefault));
                    param.pPed->addToAltActions(pActions);
                } else {
                    // just update weapon
                    changeTargetWeaponInAltActions(pWeapon, param.pPed);
                }
                // execute alternative actions
                param.pPed->setCurrentActionWithSource(Action::kActionAlt);
            }
        }
    }
}

void PersuadedBehaviourComponent::handleBehaviourEvent(const Behaviour::BehaviourEvent &event) {
    if (event.evtType == Behaviour::kBehvEvtWeaponOut) {
        PedInstance *pPedSource = static_cast<PedInstance *> (event.pCtxt);
        if (pPedSource == event.pPed->owner()) {
            // the ped who is armed is our owner so select weapon or look for one
            if (event.pPed->numWeapons() > 0) {
                event.pPed->selectWeapon((size_t) 0);
            } else {
                // ped has no weapon -> start looking for some
                status_ = kPersuadStatusLookForWeapon;
            }
        }
    } else if (event.evtType == Behaviour::kBehvEvtWeaponCleared) {
        PedInstance *pPedSource = static_cast<PedInstance *> (event.pCtxt);
        if (pPedSource == event.pPed->owner()) {
            // the ped who cleared his weapon is our owner so deselect weapon or
            // stop searching for one
            if (event.pPed->deselectWeapon() == NULL && status_ == kPersuadStatusLookForWeapon) {
                status_ = kPersuadStatusFollow;
            }
        }
    } else if (event.evtType == Behaviour::kBehvEvtActionEnded) {
        if (status_ == kPersuadStatusWaitForHitAction) {
            status_ = kPersuadStatusInitializing;
        } else {
            Action::ActionType *pType = static_cast<Action::ActionType *> (event.pCtxt);
            if (*pType == Action::kActTypePickUp) {
                if (event.pPed->owner()->isArmed()) {
                    event.pPed->selectWeapon((size_t) 0);
                }
                // weapon found so back to normal
                status_ = kPersuadStatusFollow;
            } else if (*pType == Action::kActTypeDrop) {
                // weapon dropped so look for another
                status_ = kPersuadStatusLookForWeapon;
            }
        }
    } else if (event.evtType == Behaviour::kBehvEvtEnterVehicle) {
        Vehicle *pVehicle = static_cast<Vehicle *> (event.pCtxt);
        MovementAction *pAction =
                event.pPed->createActionEnterVehicle(pVehicle);
        event.pPed->addMovementAction(pAction, false);
        status_ = kPersuadStatusFollow;
    }
}

/*!
 * Look for weapon on the ground with ammo.
 * The closest weapon within the given range will be return.
 * \param pMission Mission data
 * \param pPed The ped searching for the weapon
 * \return NULL if no weapon is found.
 */
WeaponInstance * PersuadedBehaviourComponent::findWeaponWithAmmo(Mission *pMission, PedInstance *pPed) {
   WeaponInstance *pWeaponFound = nullptr;
   double currentDistance = kMaxRangeForSearchingWeapon;

    size_t numweapons = pMission->numWeaponsOnGround();
    for (size_t i = 0; i < numweapons; ++i) {
        WeaponInstance *w = pMission->weaponOnGround(i);
        if (!w->hasOwner() && w->canShoot() && w->ammoRemaining() > 0) {
            double length = 0;
            if (pMission->getPathLengthBetween(pPed, w, kMaxRangeForSearchingWeapon, &length) == 0) {
                if (currentDistance > length) {
                    pWeaponFound = w;
                    currentDistance = length;
                }
            }
        }
    }
    return pWeaponFound;
}

void PersuadedBehaviourComponent::changeTargetWeaponInAltActions(WeaponInstance *pWeapon, PedInstance *pPed) {
    MovementAction *pAction = pPed->altAction();
    while (pAction != NULL) {
        if (pAction->type() == Action::kActTypeWalk) {
            WalkAction *pWalk = static_cast<WalkAction *> (pAction);
            pWalk->setDestination(pWeapon);
        } else if (pAction->type() == Action::kActTypePickUp) {
            PickupWeaponAction *pWalk = static_cast<PickupWeaponAction *> (pAction);
            pWalk->setWeapon(pWeapon);
        }
        pAction = pAction->next();
    }
}

// Temporary FreeSynd model: ten simulation seconds, twice the walking speed.
// Store the shot origin, so a dead/moving shooter cannot change the remembered threat.
void CivilianStressComponent::faceAway( PedInstance* ped )
{
    const WorldPoint here( ped->position( ) );
    if ( here.x == threat_.x && here.y == threat_.y )
    {
        ped->setDirection( (ped->id( ) * 37) % 256 );
    }
    else
    {
        ped->setDirection( here.x - threat_.x, here.y - threat_.y );
    }
}

// Record events that trigger civilian stress.
void CivilianStressComponent::handleBehaviourEvent( const Behaviour::BehaviourEvent& event )
{
    auto* ped = event.pPed;
    if ( ped->isDead( ) || ped->isImmunedToPanic( ) )
    {
        return;
    }
    if ( event.evtType == Behaviour::kBehvEvtGunshot || event.evtType == Behaviour::kBehvEvtProjectileImpact )
    {
        WorldPoint threat;
        auto* source = nearbyShotSource( event, threat );
        if ( !source )
        {
            return;
        }
        if ( ped->type( ) == PedInstance::kPedTypeCriminal &&
             source->type( ) == PedInstance::kPedTypeCriminal )
        {
            return;
        }
        threat_ = threat;
        const bool starting = remainingMs_ == 0;
        remainingMs_ = 10000;
        ped->setInPanic( true );
        faceAway( ped );
        if ( starting )
        {
            if ( !ped->altAction( ) )
            {
                auto* walk = new WalkToDirectionAction( );
                walk->setMaxDistanceToWalk( PanicComponent::kDistanceToRun );
                walk->setWarnBehaviour( true );
                ped->addToAltActions( walk );
                ped->addToAltActions( new ResetScriptedAction( Action::kActionAlt ) );
            }
            ped->setCurrentActionWithSource( Action::kActionAlt );
        }
    }
    else if ( event.evtType == Behaviour::kBehvEvtActionEnded && remainingMs_ )
    {
        // The repeatable walk will restart after this notification. Do not replace
        // the current action from here: executeAction still owns its next pointer.
        faceAway( ped );
    }
}

// Advance the civilian's response to a nearby threat.
void CivilianStressComponent::execute( const Behaviour::BehaviourParam& param )
{
    if ( !remainingMs_ )
    {
        return;
    }
    auto* ped = param.pPed;
    if ( ped->isImmunedToPanic( ) )
    {
        remainingMs_ = 0;
        ped->setInPanic( false );
        return;
    }
    remainingMs_ -= std::min( remainingMs_, param.elapsed );
    if ( remainingMs_ && ped->isMoving( ) )
    {
        ped->setSpeedToMax( );
    }
    if ( !remainingMs_ )
    {
        ped->setInPanic( false );
        ped->stop( );
        ped->setCurrentActionWithSource( Action::kActionDefault );
    }
}

// Record threats that trigger the gangster's response.
void CriminalSurvivalComponent::handleBehaviourEvent( const Behaviour::BehaviourEvent& event )
{
    if ( (event.evtType != Behaviour::kBehvEvtGunshot &&
           event.evtType != Behaviour::kBehvEvtProjectileImpact) ||
         event.pPed->isDead( ) || event.pPed->isImmunedToPanic( ) )
    {
        return;
    }
    WorldPoint threat;
    auto* source = nearbyShotSource( event, threat );
    if ( !source || source->type( ) == PedInstance::kPedTypeCriminal )
    {
        return;
    }
    if ( !hasThreat_ || threatId_ != source->id( ) )
    {
        reactionMs_ = 0;
        event.pPed->cancelAutonomousFire( );
    }
    threatId_ = source->id( );
    hasThreat_ = true;
}

// Update scavenging, escape and defensive fire for the gangster.
void CriminalSurvivalComponent::execute( const Behaviour::BehaviourParam& param )
{
    auto* ped = param.pPed;
    auto* mission = param.pMission;
    if ( !mission || ped->isDead( ) || ped->isImmunedToPanic( ) )
    {
        hasThreat_ = false;
        reactionMs_ = 0;
        ped->cancelAutonomousFire( );
        return;
    }
    // Encounter only: never replace the current route or walk toward a weapon.
    pickupMs_ -= std::min( pickupMs_, param.elapsed );
    if ( !pickupMs_ && ped->numWeapons( ) < WeaponHolder::kMaxHoldedWeapons )
    {
        pickupMs_ = 200;
        WeaponInstance* found = nullptr;
        double nearest = 97;
        for ( size_t i = 0; i < mission->numWeaponsOnGround( ); ++i )
        {
            auto* gun = mission->weaponOnGround( i );
            if ( gun->hasOwner( ) || gun->isDead( ) || gun->tileZ( ) != ped->tileZ( ) )
            {
                continue;
            }
            WorldPoint destination( gun->position( ) );
            const double distance = ped->distanceToPosition( destination );
            if ( distance > 96 || distance >= nearest )
            {
                continue;
            }
            WorldPoint origin( ped->position( ) );
            if ( mission->checkBlockedByTile( origin, &destination, false, 96 ) != 1 )
            {
                continue;
            }
            double blockerDistance = distance;
            auto* blocker = mission->checkBlockedByObject( &origin, &destination, &blockerDistance, ped );
            if ( blocker && blocker != gun )
            {
                continue;
            }
            nearest = distance;
            found = gun;
        }
        if ( found )
        {
            found->setOwner( ped );
            found->deactivate( );
            ped->addWeapon( found );
            mission->removeWeaponOnGround( found );
        }
    }
    if ( ped->isInPanic( ) && !ped->isUsingWeapon( ) &&
         (!ped->selectedWeapon( ) || !ped->selectedWeapon( )->canShoot( ) ||
           ped->selectedWeapon( )->ammoRemaining( ) <= 0) )
    {
        ped->deselectWeapon( );
        ped->selectShootingWeaponWithAmmo( );
    }
    if ( !ped->isInPanic( ) || !hasThreat_ )
    {
        hasThreat_ = false;
        reactionMs_ = 0;
        ped->cancelAutonomousFire( );
        return;
    }
    PedInstance* target = nullptr;
    for ( size_t i = 0; i < mission->numPeds( ); ++i )
    {
        if ( mission->ped( i )->id( ) == threatId_ )
        {
            target = mission->ped( i );
            break;
        }
    }
    auto* gun = ped->selectedWeapon( );
    bool visible = false;
    if ( target && !target->isDead( ) && !target->inVehicle( ) && gun && gun->canShoot( ) &&
         gun->ammoRemaining( ) > 0 )
    {
        const int range = std::min( PanicComponent::kScoutDistance, gun->range( ) );
        WorldPoint origin( ped->position( ) );
        WorldPoint destination( target->position( ) );
        double distance = ped->distanceToPosition( destination );
        if ( distance <= range && mission->checkBlockedByTile( origin, &destination, false, range ) == 1 )
        {
            auto* blocker = mission->checkBlockedByObject( &origin, &destination, &distance, ped );
            visible = !blocker || blocker == target;
        }
    }
    if ( !visible )
    {
        reactionMs_ = 0;
        ped->cancelAutonomousFire( );
        return;
    }
    const auto reaction = static_cast<uint32_t>( ped->getShootReactionTime( ) );
    reactionMs_ += std::min( param.elapsed, reaction - std::min( reactionMs_, reaction ) );
    if ( reactionMs_ >= reaction && !ped->isUsingWeapon( ) )
    {
        ped->addActionShootAt( WorldPoint( target->position( ) ), true );
    }
}

// Update the pedestrian's response to a visible drawn weapon.
void WeaponThreatComponent::execute( const Behaviour::BehaviourParam& param )
{
    auto* ped = param.pPed;
    auto* mission = param.pMission;
    if ( !mission || ped->isDead( ) || ped->isImmunedToPanic( ) || ped->isOurAgent( ) )
    {
        return;
    }
    // Combat and corpse reactions own both movement and weapon selection.
    auto* current = ped->currentAction( );
    auto* walk = dynamic_cast<WalkToDirectionAction*>( current );
    if ( ped->isInPanic( ) || ped->isUsingWeapon( ) ||
         (current &&
           (!walk || current != ped->defaultAction( ) || !walk->isFreeWalk( ) || walk->isSuspended( ))) )
    {
        drewWeapon_ = false;
        holsterMs_ = 0;
        return;
    }
    turnMs_ -= std::min( turnMs_, param.elapsed );
    holsterMs_ -= std::min( holsterMs_, param.elapsed );
    scanMs_ -= std::min( scanMs_, param.elapsed );
    if ( scanMs_ )
    {
        return;
    }
    scanMs_ = 200;
    PedInstance* threat = nullptr;
    double nearest = 1501;
    bool sourceStillArmed = false;
    for ( size_t i = 0; i < mission->numPeds( ); ++i )
    {
        auto* source = mission->ped( i );
        auto* gun = source->selectedWeapon( );
        if ( !source->isOurAgent( ) || source->isDead( ) || source->inVehicle( ) ||
             source->tileZ( ) != ped->tileZ( ) || !gun || !gun->canShoot( ) )
        {
            continue;
        }
        WorldPoint origin( source->position( ) );
        WorldPoint destination( ped->position( ) );
        double distance = source->distanceToPosition( destination );
        if ( distance > 1500 || mission->checkBlockedByTile( origin, &destination, false, 1500 ) != 1 )
        {
            continue;
        }
        auto* blocker = mission->checkBlockedByObject( &origin, &destination, &distance, source );
        if ( blocker && blocker != ped )
        {
            continue;
        }
        if ( drewWeapon_ && source->id( ) == sourceId_ )
        {
            sourceStillArmed = true;
        }
        if ( origin.x == destination.x && origin.y == destination.y )
        {
            continue;
        }
        int toward = 0;
        source->setDirection( destination.x - origin.x, destination.y - origin.y, &toward );
        const int difference = std::abs( toward - source->direction( ) );
        // +/- 32 of the 256-direction circle: a 90-degree cone.
        if ( std::min( difference, 256 - difference ) > 32 || distance >= nearest )
        {
            continue;
        }
        nearest = distance;
        threat = source;
    }
    if ( threat )
    {
        if ( walk && !turnMs_ )
        {
            const WorldPoint here( ped->position( ) );
            const WorldPoint away( threat->position( ) );
            ped->setDirection( here.x - away.x, here.y - away.y );
            // Restart only this free walk, clearing its old obstacle-bounce direction.
            // No panic flag: ordinary walking speed, unaffected by npc_flee_speed.
            walk->reset( );
            turnMs_ = 1000;
        }
        if ( ped->type( ) == PedInstance::kPedTypeCriminal && !ped->selectedWeapon( ) )
        {
            ped->selectShootingWeaponWithAmmo( );
            if ( auto* gun = ped->selectedWeapon( ) )
            {
                drewWeapon_ = true;
                drawnWeaponId_ = gun->id( );
            }
        }
        if ( drewWeapon_ )
        {
            sourceId_ = threat->id( );
            holsterMs_ = 2000;
        }
    }
    else if ( drewWeapon_ )
    {
        if ( sourceStillArmed )
        {
            holsterMs_ = 2000;
        }
        if ( !holsterMs_ )
        {
            auto* gun = ped->selectedWeapon( );
            // Do not hide a weapon selected by another behaviour in the meantime.
            if ( gun && gun->id( ) == drawnWeaponId_ )
            {
                ped->deselectWeapon( );
            }
            drewWeapon_ = false;
        }
    }
}

// End the pedestrian's current corpse reaction.
void CorpseReactionComponent::finish( PedInstance* ped, bool keepStress )
{
    if ( phase_ == Flee && !keepStress )
    {
        ped->setInPanic( false );
    }
    // Never reset an action installed by combat, a hit or a mission script.
    if ( ped->currentAction( ) == savedAction_ && !ped->isUsingWeapon( ) )
    {
        ped->clearDestination( );
        ped->goToState( PedInstance::pa_smStanding );
        if ( ped->type( ) == PedInstance::kPedTypePolice && !gunWasSelected_ && !keepStress )
        {
            ped->deselectWeapon( );
        }
    }
    phase_ = Idle;
    if ( savedAction_ && ped->defaultAction( ) == savedAction_ )
    {
        savedAction_->reset( );
    } // Restart free walk.
    savedAction_ = nullptr;
}

// Update the corpse reaction in response to mission events.
void CorpseReactionComponent::handleBehaviourEvent( const Behaviour::BehaviourEvent& event )
{
    if ( phase_ == Idle )
    {
        return;
    }
    if ( event.evtType == Behaviour::kBehvEvtHit || event.evtType == Behaviour::kBehvEvtWeaponOut )
    {
        finish( event.pPed );
    }
    else if ( event.evtType == Behaviour::kBehvEvtGunshot ||
              event.evtType == Behaviour::kBehvEvtProjectileImpact )
    {
        WorldPoint threat;
        auto* source = nearbyShotSource( event, threat );
        if ( !source )
        {
            return;
        }
        if ( event.pPed->type( ) == PedInstance::kPedTypeCriminal &&
             source->type( ) == PedInstance::kPedTypeCriminal )
        {
            return;
        }
        // Stress handles this event before us; do not clear its newly set flag.
        const bool stress =
            event.pPed->type( ) == PedInstance::kPedTypeCivilian
                ? g_Ctx.civilianStress( )
                : event.pPed->type( ) == PedInstance::kPedTypeCriminal && g_Ctx.criminalSurvival( );
        finish( event.pPed, stress );
    }
}

// Start the timed escape from the observed corpse.
void CorpseReactionComponent::startFlee( PedInstance* ped )
{
    phase_ = Flee;
    phaseMs_ = 5000;
    const WorldPoint here( ped->position( ) );
    if ( here.x == center_.x && here.y == center_.y )
    {
        ped->setDirection( (ped->id( ) * 37) % 256 );
    }
    else
    {
        ped->setDirection( here.x - center_.x, here.y - center_.y );
    }
    fleeDirection_.clear( );
    fleeDirection_.bounce = true;
    ped->setInPanic( true );
    ped->goToState( PedInstance::pa_smWalking );
    ped->setSpeedToMax( );
}

// Choose the next position for the officer's inspection.
void CorpseReactionComponent::nextPolicePoint( Mission* mission, PedInstance* ped )
{
    constexpr int dx[] = { 1, 0, -1 };
    constexpr int dy[] = { 0, 1, 0 };
    while ( point_ < 3 )
    {
        TilePoint point;
        auto center = center_;
        center.convertToTilePoint( &point );
        point.tx += dx[point_];
        point.ty += dy[point_];
        ++point_;
        if ( point.tx < 0 || point.ty < 0 || point.tx >= mission->mmax_x_ || point.ty >= mission->mmax_y_ )
        {
            continue;
        }
        if ( ped->initMovementToDestination( mission, point ) && ped->hasDestination( ) )
        {
            phase_ = Travel;
            phaseMs_ = 4000;
            ped->goToState( PedInstance::pa_smWalking );
            return;
        }
    }
    finish( ped );
}

// Advance the pedestrian's reaction to a visible body.
void CorpseReactionComponent::execute( const Behaviour::BehaviourParam& param )
{
    auto* ped = param.pPed;
    auto* mission = param.pMission;
    if ( !mission )
    {
        return;
    }
    if ( phase_ != Idle && (ped->currentAction( ) != savedAction_ || ped->isUsingWeapon( ) ||
                             ped->isImmunedToPanic( ) || !g_Ctx.corpseReactions( )) )
    {
        finish( ped );
        return;
    }
    if ( phase_ == Flee )
    {
        if ( param.elapsed >= phaseMs_ )
        {
            finish( ped );
            return;
        }
        phaseMs_ -= param.elapsed;
        ped->setSpeedToMax( );
        ped->moveToDir( mission, param.elapsed, fleeDirection_ );
        return;
    }
    if ( phase_ == Travel )
    {
        phaseMs_ -= std::min( phaseMs_, param.elapsed );
        ped->doMove( param.elapsed, mission );
        if ( !ped->hasDestination( ) || !phaseMs_ )
        {
            ped->clearDestination( );
            ped->goToState( PedInstance::pa_smStanding );
            phase_ = Look;
            phaseMs_ = 1000;
            lookMs_ = 0;
        }
        return;
    }
    if ( phase_ == Look )
    {
        lookMs_ += std::min( param.elapsed, phaseMs_ );
        ped->setDirection( (ped->id( ) * 17 + (lookMs_/250) * 32) % 256 );
        phaseMs_ -= std::min( phaseMs_, param.elapsed );
        if ( !phaseMs_ )
        {
            if ( ped->type( ) == PedInstance::kPedTypePolice )
            {
                nextPolicePoint( mission, ped );
            }
            else
            {
                startFlee( ped );
            }
        }
        return;
    }
    if ( !g_Ctx.corpseReactions( ) || ped->isDead( ) || ped->isImmunedToPanic( ) || ped->isOurAgent( ) ||
         ped->isInPanic( ) || ped->isUsingWeapon( ) )
    {
        return;
    }
    if ( ped->type( ) != PedInstance::kPedTypeCivilian && ped->type( ) != PedInstance::kPedTypeCriminal &&
         ped->type( ) != PedInstance::kPedTypePolice )
    {
        return;
    }
    auto* current = ped->currentAction( );
    if ( current && (current != ped->defaultAction( ) || !dynamic_cast<WalkToDirectionAction*>( current )) )
    {
        return;
    }
    scanMs_ -= std::min( scanMs_, param.elapsed );
    if ( scanMs_ )
    {
        return;
    }
    scanMs_ = 500;
    PedInstance* body = nullptr;
    double nearest = 769;
    for ( size_t i = 0; i < mission->numPeds( ); ++i )
    {
        auto* candidate = mission->ped( i );
        if ( !candidate->isDead( ) || !candidate->isState( PedInstance::pa_smDead ) ||
             !candidate->isDrawable( ) || candidate->inVehicle( ) || candidate->tileZ( ) != ped->tileZ( ) ||
             seen_.contains( candidate->id( ) ) )
        {
            continue;
        }
        WorldPoint origin( ped->position( ) );
        WorldPoint destination( candidate->position( ) );
        double distance = ped->distanceToPosition( destination );
        if ( distance > 768 || distance >= nearest ||
             mission->checkBlockedByTile( origin, &destination, false, 768 ) != 1 )
        {
            continue;
        }
        auto* blocker = mission->checkBlockedByObject( &origin, &destination, &distance, ped );
        if ( blocker && blocker != candidate )
        {
            continue;
        }
        nearest = distance;
        body = candidate;
    }
    if ( !body )
    {
        return;
    }
    // Only a free walk is suspended; authored routes and exclusive actions are untouched.
    if ( current )
    {
        current->execute( 0, mission, ped );
        current->suspend( ped );
    }
    savedAction_ = current;
    seen_.insert( body->id( ) );
    center_ = WorldPoint( body->position( ) );
    point_ = 0;
    lookMs_ = 0;
    gunWasSelected_ = ped->selectedWeapon( ) != nullptr;
    if ( ped->type( ) == PedInstance::kPedTypeCivilian )
    {
        startFlee( ped );
    }
    else
    {
        ped->clearDestination( );
        ped->goToState( PedInstance::pa_smStanding );
        if ( ped->type( ) == PedInstance::kPedTypePolice )
        {
            ped->selectShootingWeaponWithAmmo( );
        }
        phase_ = Look;
        phaseMs_ = 1000;
    }
}

PanicComponent::PanicComponent():
        BehaviourComponent(), scoutTimer_(500) {
    backFromPanic_ = false;
    status_ = kPanicStatusCalm;
    // this component will be activated by event to
    // lower CPU consumption
    setEnabled(false);
}

void PanicComponent::execute(const Behaviour::BehaviourParam &param) {
    if (status_ == kPanicStatusCalm && scoutTimer_.update(param.elapsed)) {
        pArmedPed_ = findNearbyArmedPed(param.pMission, param.pPed);
        if (pArmedPed_) {
            runAway(param.pPed);
            status_ = kPanicStatusInPanic;
        } else if (backFromPanic_) {
            backFromPanic_ = false;
            param.pPed->setCurrentActionWithSource(Action::kActionDefault);
            status_ = kPanicStatusCalm;
        }
    }
}

void PanicComponent::handleBehaviourEvent(const Behaviour::BehaviourEvent &event) {
    if (event.pPed->isImmunedToPanic()) {
        return;
    }

    switch(event.evtType) {
    case Behaviour::kBehvEvtWeaponOut:
        // Someone has shown a gun, so activate panic behaviour for peds
        if (!isEnabled()) {
            setEnabled(true);
            status_ = kPanicStatusCalm;
        }
        break;
    case Behaviour::kBehvEvtWeaponCleared:
        if (g_missionCtrl.mission()->numArmedPeds() == 0) {
            setEnabled(false);
            if (!event.pPed->isCurrentActionFromSource(Action::kActionDefault)) {
                event.pPed->setCurrentActionWithSource(Action::kActionDefault);
                status_ = kPanicStatusCalm;
            }
        }
        break;
    case Behaviour::kBehvEvtActionEnded:
        if (!event.pPed->isCloseTo(pArmedPed_, kScoutDistance)) {
            // Ped is far from armed guy,
            pArmedPed_ = NULL;
            // so next time check if there another enemy around
            status_ = kPanicStatusCalm;
            scoutTimer_.setToMax();
            backFromPanic_ = true;
        }
        break;
    default:
        break;
    }
}

/*!
 * Return the first armed ped that is close to the given ped.
 * \param pMission
 * \param pPed
 * \return NULL if no ped is found
 */
PedInstance * PanicComponent::findNearbyArmedPed(Mission *pMission, PedInstance *pPed) {
    for (size_t i = 0; i < pMission->numArmedPeds(); i++) {
        PedInstance *pOtherPed = pMission->armedPedAtIndex(i);
        if (pPed->isCloseTo(pOtherPed, kScoutDistance)) {
            return pOtherPed;
        }
    }
    return NULL;
}

/*!
 * Makes the ped runs in the opposite way of the armed ped.
 * \param pPed The panicking ped
 */
void  PanicComponent::runAway(PedInstance *pPed) {
    // setting opposite direction for movement
    WorldPoint thisPedLocW(pPed->position());
    WorldPoint otherLocW(pArmedPed_->position());

    pPed->setDirection( thisPedLocW.x - otherLocW.x, thisPedLocW.y - otherLocW.y );
    if (pPed->altAction() == NULL) {
        // Adds the action of running away
        WalkToDirectionAction *pAction =
            new WalkToDirectionAction();
        // walk for a certain distance
        pAction->setMaxDistanceToWalk(kDistanceToRun);
        pAction->setWarnBehaviour(true);
        pPed->addToAltActions(pAction);
        pPed->addToAltActions(new ResetScriptedAction(Action::kActionAlt));
    }

    pPed->setCurrentActionWithSource(Action::kActionAlt);
}

PoliceBehaviourComponent::PoliceBehaviourComponent():
        BehaviourComponent(), scoutTimer_(200) {
    status_ = kPoliceStatusDefault;
    pTarget_ = NULL;
}

void PoliceBehaviourComponent::execute(const Behaviour::BehaviourParam &param) {
    if ( status_ == kPoliceStatusEngageAttacker )
    {
        if ( param.pPed->isCurrentActionOfType( Action::kActTypeHit ) )
        {
            return;
        }
        if ( pTarget_ && pTarget_->isAlive( ) )
        {
            followAndShootTarget( param.pPed, pTarget_ );
        }
        else
        {
            status_ = kPoliceStatusCheckReengageOrDefault;
        }
    }
    else if ( status_ == kPoliceStatusAlert && scoutTimer_.update( param.elapsed ) )
    {
        findAndEngageNewTarget(param.pMission, param.pPed);
    } else if (status_ == kPoliceStatusCheckReengageOrDefault) {
        // check if there is a nearby enemy
        bool foundNewTarget = findAndEngageNewTarget(param.pMission, param.pPed);
        if ( !foundNewTarget && !param.pPed->isCurrentActionFromSource(Action::kActionDefault)) {
            // there is no one around so go back to patrol if it's not already the case
            param.pPed->deselectWeapon();
            param.pPed->setCurrentActionWithSource(Action::kActionDefault);
            if (param.pMission->numArmedPeds() != 0) {
                // There are still some armed peds so keep on alert
                status_ = kPoliceStatusAlert;
            } else {
                status_ = kPoliceStatusDefault;
            }
        }
    }
}

void PoliceBehaviourComponent::handleBehaviourEvent(const Behaviour::BehaviourEvent &event) {
    switch(event.evtType) {
    case Behaviour::kBehvEvtEjectedFromVehicle:
        handleEjectionFromVehicle(event.pPed, event.pCtxt);
        break;
    case Behaviour::kBehvEvtWeaponOut:
        if (status_ == kPoliceStatusDefault && !event.pPed->inVehicle()) {
            // When someone get his weapon out, police is on alert
            status_ = kPoliceStatusAlert;
        }
        break;
    case Behaviour::kBehvEvtWeaponCleared:
        // our target has dropped his weapon
        if (status_ == kPoliceStatusFollowAndShootTarget && pTarget_ == event.pCtxt) {
            status_ = kPoliceStatusPendingEndFollow;
            event.pPed->stopShooting();

            // just wait a few time before engaging another target or simply
            // continue with default behavior
            WaitAction *pWait = new WaitAction(WaitAction::kWaitWeapon, kPolicePendingTime);
            pWait->setWarnBehaviour(true);
            event.pPed->addMovementAction(pWait, false);
        } else if (status_ == kPoliceStatusAlert) {
            status_ = kPoliceStatusCheckReengageOrDefault;
        }
        break;
    case Behaviour::kBehvEvtActionEnded:
        {
            if ( status_ == kPoliceStatusOutOfVehicle && pTarget_ && pTarget_->isAlive( ) )
            {
                // executeAction still owns its next pointer during this callback.
                status_ = kPoliceStatusEngageAttacker;
                break;
            }
            Action::ActionType *pType = static_cast<Action::ActionType *> (event.pCtxt);
            if (*pType == Action::kActTypeWait) {
                // We are at the end of waiting period so check if we need to engage right now
                // of if we can go back on patrol
                status_ = kPoliceStatusCheckReengageOrDefault;
            } else {
                status_ = kPoliceStatusAlert;
            }
        }

        break;
    default:
        break;
    }
}

void PoliceBehaviourComponent::handleEjectionFromVehicle(PedInstance *pPed, void *pCtxt) {
    pPed->destroyAllActions(true);
    pPed->addToDefaultActions(new WalkToDirectionAction());
    PedInstance *pShooter = static_cast<PedInstance *>(pCtxt);
    pTarget_ = pShooter;
    pPed->setDirectionTowardObject(*pShooter);
    // Add a walk action just to get away from the vehicle so that the ped can shoot
    // without being blocked by the vehicle
    WalkToDirectionAction *outOfCarAction = new WalkToDirectionAction();
    outOfCarAction->setMaxDistanceToWalk(20);
    outOfCarAction->setWarnBehaviour(true);
    pPed->addMovementAction(outOfCarAction, true);
    status_ = kPoliceStatusOutOfVehicle;
}

bool PoliceBehaviourComponent::findAndEngageNewTarget(Mission *pMission, PedInstance *pPed) {
    PedInstance *pArmedGuy = findArmedPedNotPolice(pMission, pPed);
    if (pArmedGuy != NULL) {
        followAndShootTarget(pPed, pArmedGuy);
    }
    return pArmedGuy != NULL;
}

/*!
 * Return a ped that has his weapon out and is not a police man and is close to this policeman.
 */
PedInstance * PoliceBehaviourComponent::findArmedPedNotPolice(Mission *pMission, PedInstance *pPed) {
    for (size_t i = 0; i < pMission->numArmedPeds(); i++) {
        PedInstance *pOtherPed = pMission->armedPedAtIndex(i);
        if (pPed != pOtherPed && pOtherPed->type() != PedInstance::kPedTypePolice && pPed->isCloseTo(pOtherPed, kPoliceScoutDistance)) {
            return pOtherPed;
        }
    }
    return NULL;
}

void PoliceBehaviourComponent::followAndShootTarget(PedInstance *pPed, PedInstance *pArmedGuy) {
    pTarget_ = pArmedGuy;
    status_ = kPoliceStatusFollowAndShootTarget;

    // Set new actions
    if (pPed->altAction() == NULL) { // the first time
        WaitBeforeShootingAction *pWarnAction = new WaitBeforeShootingAction(pArmedGuy);
        pPed->addToAltActions(pWarnAction);
        FollowToShootAction* pFollowAction = new FollowToShootAction(pArmedGuy);
        pPed->addToAltActions(pFollowAction);
        pPed->addToAltActions(new FireWeaponAction(pArmedGuy));
        pPed->addToAltActions(new ResetScriptedAction(Action::kActionAlt));
    } else { // just update the target in the existing chain of actions
        MovementAction *pAction = pPed->altAction();
        while (pAction != NULL) {
            switch(pAction->type()) {
            case Action::kActTypeWaitShoot:
                {
                WaitBeforeShootingAction *pAct = dynamic_cast<WaitBeforeShootingAction *>(pAction);
                pAct->setTarget(pArmedGuy);
                }
                break;
            case Action::kActTypeFollowToShoot:
                {
                FollowToShootAction *pAct = dynamic_cast<FollowToShootAction *>(pAction);
                pAct->setTarget(pArmedGuy);
                }
                break;
            case Action::kActTypeFire:
                {
                FireWeaponAction *pAct = dynamic_cast<FireWeaponAction *>(pAction);
                pAct->setTarget(pArmedGuy);
                }
                break;
            default:
                break;
            }
            pAction = pAction->next();
        }
    }
    pPed->setCurrentActionWithSource(Action::kActionAlt);
}

PlayerHostileBehaviourComponent::PlayerHostileBehaviourComponent():
        BehaviourComponent() {
    status_ = kHostileStatusDefault;
}

void PlayerHostileBehaviourComponent::execute(const Behaviour::BehaviourParam &param) {
    if ( retaliationPending_ )
    {
        // Hit actions own the recoil/damage sequence and must finish first.
        if ( param.pPed->isCurrentActionOfType( Action::kActTypeHit ) )
        {
            return;
        }
        retaliationPending_ = false;
        if ( param.pMission && param.pPed->isAlive( ) && !param.pPed->isOurAgent( ) &&
             !param.pPed->isPersuaded( ) && !param.pPed->inVehicle( ) )
        {
            for ( size_t i = 0; i < param.pMission->numPeds( ); ++i )
            {
                auto* attacker = param.pMission->ped( i );
                if ( attacker->id( ) != attackerId_ || attacker->isDead( ) || !attacker->isPlayerTeam( ) )
                {
                    continue;
                }
                param.pPed->stopShooting( );
                lootPending_ = false;
                status_ = kHostileStatusFollowAndShoot;
                followAndShootTarget( param.pPed, attacker, true );
                return;
            }
        }
    }
    if ( lootPending_ )
    {
        auto* ped = param.pPed;
        if ( !g_Ctx.agentLoot( ) || ped->type( ) != PedInstance::kPedTypeAgent || ped->isOurAgent( ) ||
             ped->isPersuaded( ) || ped->inVehicle( ) )
        {
            lootPending_ = false;
        }
        else if ( findPlayerAgent( param.pMission, ped ) )
        {
            lootPending_ = false;
        }
        else
        {
            ped->stopShooting( );
            if ( ped->isUsingWeapon( ) || ped->isCurrentActionOfType( Action::kActTypeHit ) )
            {
                return;
            }
            auto* loot = new AgentLootAction( lootCenter_ );
            loot->setWarnBehaviour( true );
            loot->link( new ResetScriptedAction( Action::kActionDefault ) );
            ped->addMovementAction( loot, false );
            status_ = kHostileStatusLoot;
            pTarget_ = nullptr;
            lootPending_ = false;
            return;
        }
    }
    if ( status_ == kHostileStatusLoot )
    {
        if ( auto* target = findPlayerAgent( param.pMission, param.pPed ) )
        {
            status_ = kHostileStatusFollowAndShoot;
            followAndShootTarget( param.pPed, target );
        }
        return;
    }
    if (status_ == kHostileStatusDefault) {
        // In this mode, ped is looking for an enemy
        PedInstance *pArmedGuy = findPlayerAgent(param.pMission, param.pPed);
        if (pArmedGuy != NULL) {
            status_ = kHostileStatusFollowAndShoot;
            followAndShootTarget(param.pPed, pArmedGuy);
        }
    } else if (status_ == kHostileStatusFollowAndShoot && pTarget_->isDead()) {
        status_ = kHostileStatusPendingEndFollow;
        pTarget_ = NULL;
        param.pPed->stopShooting();
        // just wait a few time before engaging another target or simply
        // continue with default behavior
        WaitAction *pWait = new WaitAction(WaitAction::kWaitWeapon);
        pWait->setWarnBehaviour(true);
        param.pPed->addMovementAction(pWait, false);
    } else if (status_ == kHostileStatusCheckForDefault) {
        // check if there is a nearby enemy
        PedInstance *pArmedGuy = findPlayerAgent(param.pMission, param.pPed);
        if (pArmedGuy != NULL) {
            status_ = kHostileStatusFollowAndShoot;
            followAndShootTarget(param.pPed, pArmedGuy);
        } else {
            param.pPed->deselectWeapon();
            param.pPed->setCurrentActionWithSource(Action::kActionDefault);
            status_ = kHostileStatusDefault;
        }
    }
}

void PlayerHostileBehaviourComponent::handleBehaviourEvent(const Behaviour::BehaviourEvent &event) {
    if ( event.evtType == Behaviour::kBehvEvtProjectileImpact && event.pPed->isAlive( ) &&
         event.pPed->type( ) == PedInstance::kPedTypeAgent && !event.pPed->isPlayerTeam( ) &&
         !event.pPed->inVehicle( ) )
    {
        WorldPoint threat;
        auto* source = nearbyShotSource( event, threat );
        if ( source && source->isAlive( ) && source->isPlayerTeam( ) )
        {
            attackerId_ = source->id( );
            retaliationPending_ = true;
        }
    }
    else if ( event.evtType == Behaviour::kBehvEvtKilledPed && event.pCtxt && g_Ctx.agentLoot( ) &&
              event.pPed->type( ) == PedInstance::kPedTypeAgent && !event.pPed->isOurAgent( ) &&
              !event.pPed->isPersuaded( ) && !event.pPed->inVehicle( ) )
    {
        auto* victim = static_cast<PedInstance*>( event.pCtxt );
        if ( victim->isDead( ) && (victim->isOurAgent( ) || attackers_.contains( victim->id( ) )) )
        {
            lootPending_ = true;
            lootCenter_ = WorldPoint( victim->position( ) );
        }
    }
    else if ( event.evtType == Behaviour::kBehvEvtHit && event.pCtxt &&
              event.pPed->type( ) == PedInstance::kPedTypeAgent && !event.pPed->isOurAgent( ) &&
              !event.pPed->isPersuaded( ) && !event.pPed->inVehicle( ) )
    {
        const auto* damage = static_cast<const DamageToInflict*>( event.pCtxt );
        if ( damage->dvalue <= 0 ||
             !(damage->dtype & (kDmgTypeBullet | kDmgTypeLaser | kDmgTypeBurn | kDmgTypeExplosion)) ||
             !damage->d_owner || damage->d_owner == event.pPed ||
             !damage->d_owner->is( MapObject::kNaturePed ) )
        {
            return;
        }
        auto* attacker = static_cast<PedInstance*>( damage->d_owner );
        if ( attacker->isAlive( ) )
        {
            attackers_.insert( attacker->id( ) );
        }
        if ( attacker->isAlive( ) && attacker->isPlayerTeam( ) )
        {
            attackerId_ = attacker->id( );
            retaliationPending_ = true;
        }
    }
    else if ( event.evtType == Behaviour::kBehvEvtActionEnded )
    {
        // We are at the end of waiting period so check if we need to engage right now
        // of if we can go back to default
        status_ = kHostileStatusCheckForDefault;
    }
}

PedInstance * PlayerHostileBehaviourComponent::findPlayerAgent(Mission *pMission, PedInstance *pPed) {
    for (size_t i = 0; i < pMission->getSquad()->size(); i++) {
        PedInstance *pAgent = pMission->getSquad()->member(i);
        if (pAgent && pAgent->isAlive() && pPed->isCloseTo(pAgent, kEnemyScoutDistance)) {
            return pAgent;
        }
    }
    return NULL;
}

// Advance the hostile pedestrian's pursuit and attack.
void PlayerHostileBehaviourComponent::followAndShootTarget( PedInstance* pPed, PedInstance* pArmedGuy,
                                                            bool retaliating )
{
    pTarget_ = pArmedGuy;

    // Set new actions
    if (pPed->altAction() == NULL) { // the first time
        WaitBeforeShootingAction *pWarnAction = new WaitBeforeShootingAction(pArmedGuy);
        pWarnAction->setImmediate( retaliating );
        pPed->addToAltActions(pWarnAction);
        FollowToShootAction* pFollowAction = new FollowToShootAction(pArmedGuy);
        pPed->addToAltActions(pFollowAction);
        pPed->addToAltActions(new FireWeaponAction(pArmedGuy));
        pPed->addToAltActions(new ResetScriptedAction(Action::kActionAlt));
    } else { // just update the target in the existing chain of actions
        MovementAction *pAction = pPed->altAction();
        while (pAction != NULL) {
            switch(pAction->type()) {
            case Action::kActTypeWaitShoot:
                {
                WaitBeforeShootingAction *pAct = dynamic_cast<WaitBeforeShootingAction *>(pAction);
                pAct->setTarget(pArmedGuy);
                pAct->setImmediate( retaliating );
                }
                break;
            case Action::kActTypeFollowToShoot:
                {
                FollowToShootAction *pAct = dynamic_cast<FollowToShootAction *>(pAction);
                pAct->setTarget(pArmedGuy);
                }
                break;
            case Action::kActTypeFire:
                {
                FireWeaponAction *pAct = dynamic_cast<FireWeaponAction *>(pAction);
                pAct->setTarget(pArmedGuy);
                }
                break;
            default:
                break;
            }
            pAction = pAction->next();
        }
    }
    if ( pPed->isCurrentActionOfType( Action::kActTypeAgentLoot ) )
    {
        pPed->addMovementAction( new ResetScriptedAction( Action::kActionAlt ), false );
    }
    else
    {
        pPed->setCurrentActionWithSource( Action::kActionAlt );
    }
}

}
