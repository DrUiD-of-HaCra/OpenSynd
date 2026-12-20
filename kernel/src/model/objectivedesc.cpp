/*
 *  FreeSynd - a remake of the classic Bullfrog game "Syndicate".
 *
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

#include "fs-kernel/model/objectivedesc.h"

#include "fs-engine/appcontext.h"
#include "fs-engine/events/event.h"
#include "fs-kernel/model/ped.h"
#include "fs-kernel/model/vehicle.h"
#include "fs-kernel/model/squad.h"
#include "fs-kernel/model/mission.h"

namespace fs_knl {

/*!
 * Evaluate the objective. By default, only started objectives can
 * be evaluated. Moreover, this method checks that not all squad is dead.
 * If so, the objective is failed.
 * @param pMission 
 */
void ObjectiveDesc::evaluate(Mission *pMission) {
    if ( status == kStarted) {
        if (pMission->getSquad()->isAllDead()) {
            endObjective(false);
        } else {
            doEvaluate(pMission);
        }
    }
}

/*!
 * A common method to end targeted objective.
 * \param succeeded True means objective is completed with success.
 */
void ObjectiveDesc::endObjective(bool succeeded) {
    if ( status == kStarted) {
        status = succeeded ? kCompleted : kFailed;

        EventManager::fire<ObjectiveEndedEvent>(succeeded);
    }
}

/*!
 * All targeted objectives sets the current target to the objective target.
 */
void TargetObjective::handleStart() {
    EventManager::fire<TargetObjectiveStartedEvent>(p_target_);
}

ObjPersuade::ObjPersuade(MapObject * pMapObject) : TargetObjective(pMapObject) {
    msg = g_Ctx.getMessage("GOAL_PERSUADE");
}

/*!
 * Evaluate the objective.
 * \param evt
 * \param pMission
 */
void ObjPersuade::doEvaluate([[maybe_unused]] Mission *pMission) {
    PedInstance *p = static_cast<PedInstance *>(p_target_);
    if (p->isDead())
    {
        // Target is dead -> mission is failed
        endObjective(false);
    } else if (p->isPersuaded()) {
        endObjective(true);
    }
}

ObjAssassinate::ObjAssassinate(MapObject * pMapObject) : TargetObjective(pMapObject) {
    msg = g_Ctx.getMessage("GOAL_ASSASSINATE");
}

/*!
 * Evaluate the objective.
 * \param evt
 * \param pMission
 */
void ObjAssassinate::doEvaluate([[maybe_unused]] Mission *pMission) {
    PedInstance *p = static_cast<PedInstance *>(p_target_);
    if (p->isDead()) {
        // Target is dead -> objective is completed
        endObjective(true);
    } else if (p->hasEscaped()) {
        endObjective(false);
    }
}

// Create the objective for protecting the designated target.
ObjProtect::ObjProtect( MapObject* pMapObject, bool scriptEndsMission )
    : TargetObjective( pMapObject ), scriptEndsMission_( scriptEndsMission )
{
    msg = g_Ctx.getMessage("GOAL_PROTECT");
}

/*!
 * Evaluate the objective.
 * \param evt
 * \param pMission
 */
void ObjProtect::doEvaluate([[maybe_unused]] Mission *pMission) {
    PedInstance *p = static_cast<PedInstance *>(p_target_);
    if (p->isDead()) {
        // Target is dead -> objective is failed
        endObjective(false);
    }
    else if ( !scriptEndsMission_ && p->currentAction( ) == NULL )
    {
        // Ped has finished all his actions
        endObjective(true);
    }
}

/*!
 * Constructeur.
 * \param
 */
ObjDestroyVehicle::ObjDestroyVehicle(MapObject * pVehicle) : TargetObjective(pVehicle) {
    msg = g_Ctx.getMessage("GOAL_DESTROY_VEHICLE");
}

/*!
 * Evaluate the objective.
 * \param evt
 * \param pMission
 */
void ObjDestroyVehicle::doEvaluate([[maybe_unused]] Mission *pMission) {
    Vehicle *pVehicle = static_cast<Vehicle *>(p_target_);

    if (pVehicle->isDead()) {
        endObjective(true);
    }
}

/*!
 * Constructor.
 * \param
 */
ObjUseVehicle::ObjUseVehicle(MapObject * pVehicle) : TargetObjective(pVehicle) {
    msg = g_Ctx.getMessage("GOAL_USE_VEHICLE");
}

/*!
 * Evaluate the objective.
 * \param evt
 * \param pMission
 */
void ObjUseVehicle::doEvaluate([[maybe_unused]] Mission *pMission) {
    GenericCar *pVehicle = static_cast<GenericCar *>(p_target_);

    if (pVehicle->isDead()) {
        endObjective(false);
        return;
    }

    PedInstance *p = pVehicle->getDriver();
    if (p && p->isOurAgent()) {
        endObjective(true);
    }
}

/*!
 * Constructeur.
 * \param
 */
ObjTakeWeapon::ObjTakeWeapon(MapObject * pWeapon) : TargetObjective(pWeapon) {
    msg = g_Ctx.getMessage("GOAL_TAKE_WEAPON");
}

/*!
 * Evaluate the objective.
 * \param evt
 * \param pMission
 */
void ObjTakeWeapon::doEvaluate([[maybe_unused]] Mission *pMission) {
    WeaponInstance *pWeapon = static_cast<WeaponInstance *>(p_target_);

    if (pWeapon->isDead()) {
        endObjective(false);
    } else {
        PedInstance *owner = pWeapon->owner();
        if (owner && owner->isOurAgent())
        {
            endObjective(true);
        }
    }
}

ObjEliminate::ObjEliminate(PedInstance::objGroupDefMasks subtype) :
        ObjectiveDesc() {
    if (subtype == PedInstance::og_dmAgent) {
        msg = g_Ctx.getMessage("GOAL_ELIMINATE_AGENTS");
        groupDefMask_ = subtype;
        indx_grpid.grpid = 2;
    } else if (subtype == PedInstance::og_dmPolice) {
        msg = g_Ctx.getMessage("GOAL_ELIMINATE_POLICE");
        groupDefMask_ = subtype;
        indx_grpid.grpid = 4;
    } else {
        groupDefMask_ = PedInstance::og_dmUndefined;
        indx_grpid.grpid = 0;
    }
}

/*!
 * Evaluate the objective.
 * \param pMission
 */
void ObjEliminate::doEvaluate(Mission *pMission) {
    for (size_t i = pMission->getSquad()->size(); i< pMission->numPeds(); i++) {
        PedInstance *pPed = pMission->ped(i);

        if(pPed->objGroupDef() == groupDefMask_
            // we can persuade them, will be
            // counted as eliminating for now
            && pPed->objGroupID() == indx_grpid.grpid
            && pPed->isAlive())
        {
            return;
        }
    }
    status = kCompleted;
}

// Create the objective for reaching the evacuation point.
ObjEvacuate::ObjEvacuate( int x, int y, int z, std::vector<PedInstance*>& lstOfPeds,
                          const std::vector<WeaponInstance*>& equipment )
    : LocationObjective( x, y, z ), equipmentToEvacuate_( equipment )
{
    msg = g_Ctx.getMessage("GOAL_EVACUATE");
    // Copy all peds in the local list
    for (std::vector<PedInstance *>::iterator it_p = lstOfPeds.begin();
            it_p != lstOfPeds.end(); it_p++)
    {
        pedsToEvacuate.push_back(*it_p);
    }
}

void ObjEvacuate::handleStart() {
    EventManager::fire<EvacuateObjectiveStartedEvent>(objectiveLocw_);
}


/*!
 * Evaluate the objective.
 * \param pMission
 */
void ObjEvacuate::doEvaluate(Mission *pMission) {
    const auto inZone = [&]( const MapObject* object )
    {
        const WorldPoint point( object->position( ) );
        const int64_t dx = int64_t( point.x ) - objectiveLocw_.x;
        const int64_t dy = int64_t( point.y ) - objectiveLocw_.y;
        // DOS compares floor(sqrt(dx*dx + dy*dy)) <= 768, ignoring Z.
        return dx * dx + dy * dy < 769LL * 769;
    };
    // evacuating people
    for (const auto &ped : pedsToEvacuate) {
        if (ped->isDead()) {
            // One of the peds is dead, objective is failed
            endObjective(false);
            return;
        }

        if ( !inZone( ped ) )
        {
            // one of the peds is not yet in the evacuation perimeter
            return;
        }
    }

    Squad *pSquad = pMission->getSquad();
    for (auto it = pSquad->alive_begin(); it != pSquad->alive_end(); ++it) {
        PedInstance *pAgent = *it;
        if ( !inZone( pAgent ) )
        {
            // one of the peds is not yet in the evacuation perimeter
            return;
        }
    }

    for ( auto* equipment : equipmentToEvacuate_ )
    {
        if ( equipment->isDead( ) )
        {
            endObjective( false );
            return;
        }
        // Carried items follow their owner; the ground position may be stale.
        const MapObject* location =
            equipment->hasOwner( ) ? static_cast<MapObject*>( equipment->owner( ) ) : equipment;
        if ( !inZone( location ) )
        {
            return;
        }
    }
    // All living agents, required people and acquired equipment are in range.
    endObjective(true);
}

}
