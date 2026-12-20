/*
 *  FreeSynd - a remake of the classic Bullfrog game "Syndicate".
 *
 *   Copyright (C) 2012, 2024-2025  Benoit Blancard <benblan@users.sourceforge.net>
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

#include "menus/squadselection.h"

#include <algorithm>

#include "fs-kernel/model/ped.h"
#include "fs-kernel/model/vehicle.h"
#include "fs-kernel/model/mission.h"
#include "fs-kernel/mgr/missionmanager.h"
#include "fs-engine/appcontext.h"


/*!
 * Default constructor.
 */
SquadSelection::SquadSelection() {
    pSquad_ = NULL;
    selected_agents_ = 0;
    leader_ = 0;
}

/*!
 * Sets the squad and selects the first selectable agent.
 * Pre existing selection has been cleared.
 * \param pSquad The current squad.
 */
void SquadSelection::setSquad(fs_knl::Squad *pSquad) {
    clear();
    pSquad_ = pSquad;

    for (size_t i = fs_knl::Squad::kSlot1; i < fs_knl::Squad::kMaxSlot; i++) {
        // try to select agent. if true means agent has been selected
        if (selectAgent(i, false)) {
            break;
        }
    }
}

/*!
 * Clear current selection.
 */
void SquadSelection::clear() {
    selected_agents_ = 0;
}

// Apply the requested IPA percentage to the specified squad slot or its selected group.
void SquadSelection::setIPAFromAgent( size_t slot, IPAStim::IPAType type, uint8_t percentage )
{
    auto sessionCommand = recordCommand( "ipa", { int64_t( slot ), int64_t( type ), percentage } );
    if ( !pSquad_ || slot >= fs_knl::Squad::kMaxSlot || !isAgentSelectable( slot ) )
    {
        return;
    }
    const bool group = isAgentSelected( slot );
    for ( size_t i = 0; i < fs_knl::Squad::kMaxSlot; ++i )
    {
        if ( (group ? isAgentSelected( i ) : i == slot) && isAgentSelectable( i ) )
        {
            pSquad_->member( i )->setIPAAmount( type, percentage );
        }
    }
}

// Request self-destruction for the selected squad leader.
bool SquadSelection::selfDestructActive( fs_knl::Mission* mission )
{
    auto sessionCommand = recordCommand( "suicide" );
    if ( !pSquad_ || !selected_agents_ || leader_ >= fs_knl::Squad::kMaxSlot || !isAgentSelected( leader_ ) )
    {
        return false;
    }
    auto* agent = pSquad_->member( leader_ );
    return agent && agent->commitSuicide( mission );
}

/*!
 * Returns the number of selected agents
 * \return 0 if no agent is selected.
 */
size_t SquadSelection::size() {
    size_t agents = 0;

    for (size_t i = fs_knl::Squad::kSlot1; i < fs_knl::Squad::kMaxSlot; i++) {
        if (isAgentSelected(i)) {
            agents++;
        }
    }

    return agents;
}

/*!
 * Selects or deselects the agent on the given slot.
 * \param agentNo
 * \param addToGroup True if agent is added to the selection.
 * \return True if agent has been selected or deselected.
 */
bool SquadSelection::selectAgent(size_t agentNo, bool addToGroup) {
    if (isAgentSelectable(agentNo)) {
        // saves the current selection to check if it changes
        size_t oldSelection = selected_agents_;
        if (addToGroup) {
            // Add/remove to the group
            selected_agents_ ^= size_t{ 1 } << agentNo;
            // check if leader was deselected
            checkLeader(agentNo);
        } else {
            selected_agents_ = size_t{ 1 } << agentNo;
            leader_ = agentNo;
        }

        return (oldSelection != selected_agents_);
    }

    return false;
}

/*!
 * Deselects an agent. Called when an agent died.
 * \param p_ped The agent to deselect.
 */
void SquadSelection::deselectAgent(fs_knl::PedInstance *p_ped) {
    for (size_t i = fs_knl::Squad::kSlot1; i < fs_knl::Squad::kMaxSlot; i++) {
        if (pSquad_->member(i) == p_ped) {
            selected_agents_ &= ~(size_t{ 1 } << i);
            // check if leader was deselected
            checkLeader(i);
            return;
        }
    }
}

/*!
 * Selects all agents.
 * \param b_selectAll True to select, false deselect
 */
void SquadSelection::selectAllAgents(bool b_selectAll) {
    if (b_selectAll) {
        // Select all agents
        for (size_t i = fs_knl::Squad::kSlot1; i < fs_knl::Squad::kMaxSlot; i++) {
            if (isAgentSelectable(i)) {
                selected_agents_ |= (size_t{ 1 } << i);
            }
        }
    } else {
        // Deselect all except leader
        selected_agents_ = (size_t{ 1 } << leader_);
    }
}

/*!
 * Returns true if agent is active and alive.
 */
bool SquadSelection::isAgentSelectable(size_t agentNo) {
    fs_knl::PedInstance *pPed = pSquad_->member(agentNo);
    return  pPed && pPed->isAlive();
}

/*!
 * checks if leader has been deselected then finds
 * a new leader.
 */
void SquadSelection::checkLeader(size_t agentNo) {
    if (agentNo == leader_) {
        // The leader has been deselected
        // find another leader among the remaining selection
        for (size_t i = fs_knl::Squad::kSlot1; i < fs_knl::Squad::kMaxSlot; i++) {
            if ( isAgentSelected( i ) && isAgentSelectable( i ) )
            {
                leader_ = i;
                break;
            }
        }
    }
}

/*!
 * Deselects the leader selected weapon and for the other agents, it depends
 * on the leader's weapon.
 */
void SquadSelection::deselectWeaponOfSameCategory(fs_knl::Weapon *pWeaponFromLeader) {
    auto sessionCommand = recordCommand( "holster" );
    bool categoryShooting = pWeaponFromLeader->canShoot();
    for (SquadSelection::Iterator it = begin(); it != end(); ++it) {
        fs_knl::PedInstance *pAgent = *it;
        fs_knl::WeaponInstance *pWeaponToDeselect = pAgent->selectedWeapon();
        if (pWeaponToDeselect != NULL) {
            if (pAgent == leader() ||
                (categoryShooting && pWeaponToDeselect->getClass()->canShoot()) ||
                (pWeaponToDeselect->isInstanceOf(pWeaponFromLeader->getType()))) {
                pAgent->stopUsingWeapon();
                pAgent->deselectWeapon();
            }
        }
    }
}

/*!
 * Selects the given weapon for the leader and updates weapon selection
 * for other selected agents.
 * \param weapon_idx The index in the leader inventory of the weapon to select.
 * \param apply_to_all In case of Medikit, all selected agents must use one.
 */
void SquadSelection::selectWeaponFromLeader(uint8_t weapon_idx, bool applySelectionToAll) {
    auto sessionCommand = recordCommand( "weapon", { weapon_idx, applySelectionToAll } );
    fs_knl::PedInstance *pLeader = leader();
    fs_knl::WeaponInstance *pLeaderWeapon = pLeader->weapon(weapon_idx);

    for (SquadSelection::Iterator it = begin(); it != end(); ++it)
    {
        fs_knl::PedInstance *ped = *it;
        ped->stopUsingWeapon();
        if (pLeader == ped) {
            // Forces selection of the weapon for the leader
            pLeader->selectWeapon(weapon_idx);
        } else if (pLeaderWeapon->canShoot()) {
            ped->selectShootingWeaponWithSameTypeFirst(pLeaderWeapon);
        } else if (applySelectionToAll) {
            ped->selectMedikitOrShield(pLeaderWeapon->getClass()->getType());
        }
    } // end for
}

/*!
 * Choose the nearest living pedestrian with free inventory space and send
 * him pickup weapon.
 * \param pWeapon The weapon to pickup
 * \param addAction True to add the action at the end of the list of action,
 * false to set as the only action.
 */
void SquadSelection::pickupWeapon(fs_knl::WeaponInstance *pWeapon, bool addAction) {
    size_t groundIndex = 0;
    const auto& tape = fs_utl::SessionTape::instance( );
    auto* mission = (tape.active && !tape.playing && !tape.applying && !tape.inTick)
                        ? g_missionCtrl.mission( )
                        : nullptr;
    while ( mission && groundIndex < mission->numWeaponsOnGround( ) &&
            mission->weaponOnGround( groundIndex ) != pWeapon )
    {
        ++groundIndex;
    }
    auto sessionCommand = recordCommand( "pickup", { int64_t( groundIndex ), addAction } );
    if ( !pWeapon || pWeapon->hasOwner( ) || pWeapon->isDead( ) )
    {
        return;
    }
    fs_knl::PedInstance* receiver = nullptr;
    for (SquadSelection::Iterator it = begin(); it != end(); ++it)
    {
        fs_knl::PedInstance *pAgent = *it;
        // Agent has space in inventory
        if ( pAgent->isAlive( ) && !pAgent->inVehicle( ) &&
             pAgent->numWeapons( ) < fs_knl::WeaponHolder::kMaxHoldedWeapons )
        {
            if ( !receiver || pAgent->distanceToPosition( fs_knl::WorldPoint( pWeapon->position( ) ) ) <
                                  receiver->distanceToPosition( fs_knl::WorldPoint( pWeapon->position( ) ) ) )
            {
                receiver = pAgent;
            }
        }
    }
    if ( receiver )
    {
        receiver->addMovementAction( receiver->createActionPickup( pWeapon ), addAction );
    }
}

/*!
 * All selected agents that are not in a vehicle, follows the given pedestrian.
 * This action replaces all actions in the agents list.
 * \param pPed The ped to follow
 */
void SquadSelection::followPed(fs_knl::PedInstance *pPed) {
    auto sessionCommand = recordCommand( "follow", { pPed->id( ) } );
    for (SquadSelection::Iterator it = begin(); it != end(); ++it)
    {
        fs_knl::PedInstance *pAgent = *it;
        if (!pAgent->inVehicle()) { // Agent must not be in a vehicle
            pAgent->addActionFollowPed(pPed);
        }
    }
}

/*!
 * Selected agents enter or leave the given vehicle.
 * - if he is in the vehicle, the vehicle stops and he gets out. It only works
 *    with cars : Trains automatically drop their passengers.
 * - else he gets in the given vehicle.
 * \param pVehicle The vehicle
 * \param addAction True to add the action at the end of the list of action,
 * false to set as the only action.
 */
bool SquadSelection::hijackVehicle( fs_knl::GenericCar* car )
{
    auto* mission = fs_knl::MissionManager::singletonPtr( ) ? g_missionCtrl.mission( ) : nullptr;
    if ( !car || !car->canBeHijacked( mission ) )
    {
        return false;
    }
    fs_knl::PedInstance* actor = nullptr;
    double nearest = 1e30;
    for ( auto it = begin( ); it != end( ); ++it )
    {
        auto* ped = *it;
        if ( !ped->isAlive( ) || ped->inVehicle( ) ||
             (ped->selectedWeapon( ) && ped->selectedWeapon( )->canShoot( )) )
        {
            continue;
        }
        const double distance = ped->distanceToPosition( fs_knl::WorldPoint( car->position( ) ) );
        if ( distance < nearest )
        {
            nearest = distance;
            actor = ped;
        }
    }
    if ( !actor )
    {
        return false;
    }
    auto sessionCommand = recordCommand( "hijack", { car->id( ) } );
    actor->addMovementAction( new fs_knl::HijackVehicleAction( car ), false );
    return true;
}

void SquadSelection::enterOrLeaveVehicle(fs_knl::Vehicle *pVehicle, bool addAction) {
    auto sessionCommand = recordCommand( "vehicle", { pVehicle->id( ), addAction } );
    for (SquadSelection::Iterator it = begin(); it != end(); ++it)
    {
        fs_knl::PedInstance *pAgent = *it;

        if (pVehicle->isCar() && pAgent->inVehicle() == pVehicle) {
            // Leaving a passenger seat must preserve the driver's route.
            auto* car = static_cast<fs_knl::GenericCar*>( pVehicle );
            if ( car->isDriver( pAgent ) && car->hasDestination( ) )
            {
                car->clearDestination( );
                pAgent->destroyAllActions( );
            }

            // then drop passenger
            pVehicle->dropPassenger(pAgent);
            pAgent->dropPersuadedFromCar(pVehicle);
        } else {
            // Agent is out
            fs_knl::MovementAction *pAction =
                pAgent->createActionEnterVehicle(pVehicle);
            pAgent->addMovementAction(pAction, addAction);
            pAgent->informPersuadedToEnterVehicle(pVehicle);
        }
    }
}

/*!
 * Tells every agents in the selection to go to the given point.
 * Agents in a drivable vehicle will use vehicle and other will walk.
 * \param mapPt The destination point
 * \param addAction True to add the action at the end of the list of action,
 * false to set as the only action.
 */
fs_knl::PedInstance* SquadSelection::minimapAgent( )
{
    if ( !pSquad_ || !size( ) )
    {
        return nullptr;
    }
    auto* active = leader( );
    if ( active && active->isAlive( ) && isAgentSelected( leader_ ) &&
         (size( ) == 1 || active->hasWeapon( fs_knl::Weapon::Scanner )) )
    {
        return active;
    }
    for ( auto it = begin( ); it != end( ); ++it )
    {
        auto* ped = *it;
        if ( ped && ped->isAlive( ) && ped->hasWeapon( fs_knl::Weapon::Scanner ) )
        {
            return ped;
        }
    }
    for ( auto it = begin( ); it != end( ); ++it )
    {
        auto* ped = *it;
        if ( ped && ped->isAlive( ) )
        {
            return ped;
        }
    }
    return nullptr;
}

// Issue a destination to the selected drivers.
bool SquadSelection::moveVehiclesTo( const fs_knl::TilePoint& mapPt, bool addAction, bool preciseDestination )
{
    auto sessionCommand = recordCommand( "drive", { mapPt.tx, mapPt.ty, mapPt.tz, mapPt.ox, mapPt.oy,
                                                    mapPt.oz, addAction, preciseDestination } );
    bool issued = false;
    for ( auto it = begin( ); it != end( ); ++it )
    {
        auto* agent = *it;
        auto* car = dynamic_cast<fs_knl::GenericCar*>( agent->inVehicle( ) );
        if ( !car || !agent->isAlive( ) || !car->isDriver( agent ) )
        {
            continue;
        }
        // Main-map input is projected; minimap input is already world XY.
        const int projection = preciseDestination ? 0 : 128 * (car->tileZ( ) - 1);
        const int targetX = mapPt.tx * 256 + mapPt.ox + projection;
        const int targetY = mapPt.ty * 256 + mapPt.oy + projection;
        fs_knl::TilePoint destination( targetX / 256, targetY / 256, 0, targetX % 256, targetY % 256 );
        agent->addActionDriveVehicle( car, destination, addAction );
        issued = true;
    }
    return issued;
}

// Distribute the movement order among the selected agents.
void SquadSelection::moveTo( fs_knl::TilePoint& mapPt, bool addAction, bool preciseDestination )
{
    auto sessionCommand = recordCommand( "move", { mapPt.tx, mapPt.ty, mapPt.tz, mapPt.ox, mapPt.oy, mapPt.oz,
                                                   addAction, preciseDestination } );
    moveVehiclesTo( mapPt, addAction, preciseDestination );
    // Recognize a settled compact or already spread group around the clicked
    // tile. Repeated clicks keep 2x spacing rather than multiplying it again.
    int centerX = 0;
    int centerY = 0;
    for ( size_t index = 0; index < size( ); ++index )
    {
        auto compact = mapPt;
        pSquad_->getPositionInSquadFormation( index, &compact );
        centerX += compact.ox;
        centerY += compact.oy;
    }
    if ( size( ) )
    {
        centerX /= static_cast<int>( size( ) );
        centerY /= static_cast<int>( size( ) );
    }
    const auto formationPosition = [&]( size_t index )
    {
        auto position = mapPt;
        pSquad_->getPositionInSquadFormation( index, &position );
        if ( preciseDestination )
        {
            fs_knl::WorldPoint target( mapPt );
            target.x = std::max( 0, target.x + position.ox - centerX );
            target.y = std::max( 0, target.y + position.oy - centerY );
            target.convertToTilePoint( &position );
        }
        return position;
    };
    const auto formationCenter =
        preciseDestination
            ? fs_knl::WorldPoint( mapPt )
            : fs_knl::WorldPoint( fs_knl::TilePoint( mapPt.tx, mapPt.ty, mapPt.tz, centerX, centerY ) );
    bool spread = size( ) > 1 && !addAction;
    size_t slot = 0;
    for ( auto it = begin( ); it != end( ) && spread; ++it, ++slot )
    {
        auto* ped = *it;
        auto compact = formationPosition( slot );
        fs_knl::WorldPoint wide( compact );
        wide.x += wide.x - formationCenter.x;
        wide.y += wide.y - formationCenter.y;
        spread = ped->isAlive( ) && !ped->inVehicle( ) && !ped->currentAction( ) && !ped->isUsingWeapon( ) &&
                 !ped->hasDestination( ) && ped->speed( ) == 0 &&
                 (ped->distanceToPosition( fs_knl::WorldPoint( compact ) ) <= 32 ||
                   ped->distanceToPosition( wide ) <= 32);
    }
    size_t i=0;
    for (SquadSelection::Iterator it = begin(); it != end(); ++it, i++)
    {
        fs_knl::PedInstance *pAgent = *it;
        fs_knl::Vehicle *pVehicle = pAgent->inVehicle();
        if ( !pVehicle )
        {
            fs_knl::TilePoint tmpPosT = mapPt;

            if (size() > 1) {
                tmpPosT = formationPosition( i );
            }

            if ( spread )
            {
                fs_knl::WorldPoint wide( tmpPosT );
                const int dx = wide.x - formationCenter.x;
                const int dy = wide.y - formationCenter.y;
                wide.x += dx;
                wide.y += dy;
                // Keep valid normalized coordinates at the map's top/left edge.
                if ( wide.x >= 0 && wide.y >= 0 )
                {
                    wide.convertToTilePoint( &tmpPosT );
                }
                auto* walk = new fs_knl::WalkAction( tmpPosT, true );
                walk->faceOnArrival( dx, dy );
                pAgent->addMovementAction( walk, addAction );
            }
            else
            {
                pAgent->addActionWalk( tmpPosT, addAction, size( ) > 1 );
            }
        }
    } // end of for
}

/*!
 * Each selected agent will use his weapon and shoot at the given target.
 * Agent will shoot only if he's armed and ready to shoot.
 * \param aimedLocW Where the agent must shoot
 */
void SquadSelection::shootAt(const fs_knl::WorldPoint &aimedLocW) {
    auto sessionCommand = recordCommand( "shoot", { aimedLocW.x, aimedLocW.y, aimedLocW.z } );
    for (SquadSelection::Iterator it = begin(); it != end(); ++it) {
        fs_knl::PedInstance *pAgent = *it;
        pAgent->addActionShootAt(aimedLocW);
    }
}

// Raise the selected agents' IPA settings for panic mode.
void SquadSelection::maximizeSelectedIPA( )
{
    for ( auto it = begin( ); it != end( ); ++it )
    {
        auto* ped = *it;
        if ( !ped || !ped->isAlive( ) )
        {
            continue;
        }
        ped->setIPAAmount( IPAStim::Adrenaline, 100 );
        ped->setIPAAmount( IPAStim::Intelligence, 100 );
        ped->setIPAAmount( IPAStim::Perception, 100 );
    }
}

// Equip the selected agents for the panic gesture.
void SquadSelection::preparePanicWeapons( )
{
    auto sessionCommand = recordCommand( "panic", { } );
    maximizeSelectedIPA( );
    for ( auto it = begin( ); it != end( ); ++it )
    {
        auto* ped = *it;
        if ( !ped || !ped->isAlive( ) )
        {
            continue;
        }
        fs_knl::WeaponInstance* best = nullptr;
        for ( size_t index = 0; index < ped->numWeapons( ); ++index )
        {
            auto* weapon = ped->weapon( index );
            if ( !weapon->canShoot( ) || (weapon->usesAmmo( ) && weapon->ammoRemaining( ) <= 0) )
            {
                continue;
            }
            if ( !best || weapon->rank( ) > best->rank( ) ||
                 (weapon->rank( ) == best->rank( ) && weapon->ammoRemaining( ) > best->ammoRemaining( )) )
            {
                best = weapon;
            }
        }
        if ( best && best != ped->selectedWeapon( ) )
        {
            ped->stopUsingWeapon( );
            ped->selectWeapon( best );
        }
    }
}


/**
 * Return true if the given object is in the line of fire of at least
 * one selected agent.
 * \param pMission Mission*
 * \param pTarget ShootableMapObject*
 * \return bool
 */
bool SquadSelection::isTargetInRange(fs_knl::Mission *pMission, fs_knl::ShootableMapObject *pTarget) {
    for (SquadSelection::Iterator it = begin(); it != end(); ++it) {
        if ((*it)->isArmed()) {
            fs_knl::WorldPoint shooterPosW((*it)->position());
            fs_knl::WeaponInstance *pWeapon = (*it)->selectedWeapon();

            uint8 blockRes = pMission->checkIfBlockersInShootingLine(
                shooterPosW, &pTarget, NULL, false, false, pWeapon->range(), NULL, (*it));

            if (blockRes == 1) {
                return true;
            }
        }
    }

    return false;
}
