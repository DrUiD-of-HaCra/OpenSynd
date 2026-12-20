/*
 *  FreeSynd - a remake of the classic Bullfrog game "Syndicate".
 *
 *   Copyright (C) 2013  Bohdan Stelmakh <chamel@users.sourceforge.net>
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

#ifndef IA_BEHAVIOUR_H_
#define IA_BEHAVIOUR_H_

#include <list>
#include <set>

#include "fs-utils/misc/timer.h"
#include "fs-kernel/ia/actions.h"

namespace fs_knl {
class Mission;
class PedInstance;
class BehaviourComponent;
class WeaponInstance;

/*!
 * A Behaviour drives the ped's reactions.
 * It is composed of a set of components, each one
 * responsible for an aspect of the reaction.
 * Behaviour reacts to events and modify the ped's
 * actions.
 */
class Behaviour {
public:
    /*!
     * List of events that may affect behaviours.
     */
    enum BehaviourEventType {
        //! An agent has activated his Persuadotron
        kBehvEvtPersuadotronActivated,
        //! An agent has deactivated his Persuadotron
        kBehvEvtPersuadotronDeactivated,
        //! A ped has been hit; optional synchronous DamageToInflict context.
        kBehvEvtHit,
        //! This ped killed another ped; synchronous victim context, after equipment drop.
        kBehvEvtKilledPed,
        //! Actual shot; context is the firing ped (synchronous, not retained).
        kBehvEvtGunshot,
        //! Terminal bullet/laser contact; synchronous ProjectileImpact context.
        kBehvEvtProjectileImpact,
        //! A ped has shown his weapon
        kBehvEvtWeaponOut,
        //! A ped has cleared his weapon
        kBehvEvtWeaponCleared,
        //! An action has ended
        kBehvEvtActionEnded,
        //! An agent is getting into a vehicle so do his persuadeds
        kBehvEvtEnterVehicle,
        //! Car driver has been shot so he is ejected from the car
        kBehvEvtEjectedFromVehicle,
    };

    struct BehaviourEvent {
        PedInstance *pPed;
        BehaviourEventType evtType;
        void *pCtxt;
    };

    struct ProjectileImpact
    {
        PedInstance* source;
        WorldPoint position;
    };

    struct BehaviourParam {
        //! elapsed Time elapsed since last frame
        uint32_t elapsed;
        //! Mission data
        Mission *pMission;
        //! The owner of the behaviour
        PedInstance *pPed;
    };

    virtual ~Behaviour();

    void setOwner(PedInstance *pPed) { pThisPed_ = pPed; }

    // Enable or disable this behavior component.
    void setEnabled( bool enabled )
    {
        enabled_ = enabled;
    }

    // Check whether this behavior component is enabled.
    bool isEnabled( ) const
    {
        return enabled_;
    }
    //! Adds a component to the behaviour
    void addComponent(BehaviourComponent *pComp);
    //! Destroy existing components and set given one as new one
    void replaceAllcomponentsBy(BehaviourComponent *pComp);

    virtual void execute(uint32_t elapsed, Mission *pMission);

    virtual void handleBehaviourEvent(BehaviourEventType evtType, void *pCtxt = NULL);
protected:
    void destroyComponents();
protected:
    /*! The ped that use this behaviour.*/
    PedInstance *pThisPed_;
    bool enabled_ = true;
    /*! List of behaviour components.*/
    std::list <BehaviourComponent *> compLst_;
};

/*!
 * Abstract class that represent an aspect of a behaviour.
 * A component may be disabled according to certain types of events.
 */
class BehaviourComponent {
public:
    BehaviourComponent() { enabled_ = true; }
    virtual ~BehaviourComponent() {}

    bool isEnabled() { return enabled_; }
    void setEnabled(bool val) { enabled_ = val; }

    virtual void execute(const Behaviour::BehaviourParam &param) = 0;

    virtual void handleBehaviourEvent([[maybe_unused]] const Behaviour::BehaviourEvent &event){};

protected:
    bool enabled_;
};

/*!
 * This class defines commons behaviours for all agents (good or bad).
 * It is responsible for :
 * - regenerating life for agents that are hurt
 */
class CommonAgentBehaviourComponent : public BehaviourComponent {
public:
    //! Amount of health regenerated each period
    static const int kRegeratesHealthStep;

    CommonAgentBehaviourComponent(PedInstance *pPed);

    void execute(const Behaviour::BehaviourParam &param) override;

    void handleBehaviourEvent(const Behaviour::BehaviourEvent &event) override;
private:
    /*! Flag to indicate whether ped can regenerate his health.*/
    bool doRegenerates_;
    //! used for health regeneration
    fs_utl::Timer healthTimer_;
    uint64_t regenerationElapsed_ = 0;
    uint32_t regenerationPeriod_ = 0;
};

/*!
 * Component for user of Persuadotron. Only our agents use this component.
 */
class PersuaderBehaviourComponent : public BehaviourComponent {
public:
    PersuaderBehaviourComponent();

    void execute(const Behaviour::BehaviourParam &param) override;

    void handleBehaviourEvent(const Behaviour::BehaviourEvent &event) override;
private:
    /*! Flag to indicate an agent can use his persuadotron.*/
    bool doUsePersuadotron_;
    int persuadotronRange_;
};

// Provisional FreeSynd model: defend idle player agents, never replace orders.
class PlayerAgentDefenceComponent : public BehaviourComponent
{
public:

    // Update autonomous defense for the player agent.
    void execute( const Behaviour::BehaviourParam& param ) override;

private:
    uint16_t targetId_ = 0;
    bool hasTarget_ = false;
    uint32_t observedTime_ = 0;
    uint32_t retreatCooldown_ = 0;
};

/*!
 * Component for peds who are persuaded by an agent.
 * With this component, peds will follow their owner.
 * When owner has a gun, persuaded will look for a weapon if
 * he has not one already and will show it.
 */
class PersuadedBehaviourComponent : public BehaviourComponent {
public:
    PersuadedBehaviourComponent();

    void execute(const Behaviour::BehaviourParam &param) override;

    void handleBehaviourEvent(const Behaviour::BehaviourEvent &event) override;
private:
    WeaponInstance * findWeaponWithAmmo(Mission *pMission, PedInstance *pPed);
    void changeTargetWeaponInAltActions(WeaponInstance *pWeapon, PedInstance *pPed);

private:
    /*!
     * Status of persuaded.
     */
    enum PersuadedStatus {
        //! Behaviour will wait until current action is finished to initialize
        kPersuadStatusWaitForHitAction,
        //! Behaviour will run some initialization
        kPersuadStatusInitializing,
        //! Default status : just follow the leada
        kPersuadStatusFollow,
        //! Search for a nearby weapon
        kPersuadStatusLookForWeapon,
        //! Saw a weapon, go take it
        kPersuadStatusTakeWeapon
    };

    static const double kMaxRangeForSearchingWeapon;

    PersuadedStatus status_;

    //! used for delaying checking of nearby weapon search
    fs_utl::Timer checkWeaponTimer_;
};

// Optional provisional gunshot response for ordinary, non-scripted civilians.
class CivilianStressComponent : public BehaviourComponent
{
public:

    // Advance the civilian's response to a nearby threat.
    void execute( const Behaviour::BehaviourParam& param ) override;

    // Record events that trigger civilian stress.
    void handleBehaviourEvent( const Behaviour::BehaviourEvent& event ) override;

private:
    uint32_t remainingMs_ = 0;
    WorldPoint threat_{ };

    // Turn away from the perceived threat.
    void faceAway( PedInstance* ped );
};

// Local criminal model: collect encountered guns and defend without pursuing.
class CriminalSurvivalComponent : public BehaviourComponent
{
public:

    // Update scavenging, escape and defensive fire for the gangster.
    void execute( const Behaviour::BehaviourParam& param ) override;

    // Record threats that trigger the gangster's response.
    void handleBehaviourEvent( const Behaviour::BehaviourEvent& event ) override;

private:
    uint32_t pickupMs_ = 0;
    uint32_t reactionMs_ = 0;
    uint16_t threatId_ = 0;
    bool hasThreat_ = false;
};

// Local, calm response to a visible player pointing a gun at a free walker.
class WeaponThreatComponent : public BehaviourComponent
{
public:

    // Update the pedestrian's response to a visible drawn weapon.
    void execute( const Behaviour::BehaviourParam& param ) override;

private:
    uint32_t scanMs_ = 0;
    uint32_t turnMs_ = 0;
    uint32_t holsterMs_ = 0;
    uint16_t sourceId_ = 0;
    uint16_t drawnWeaponId_ = 0;
    bool drewWeapon_ = false;
};

// Local AI model: remember seen corpses and briefly react.
class CorpseReactionComponent : public BehaviourComponent
{
public:

    // Advance the pedestrian's reaction to a visible body.
    void execute( const Behaviour::BehaviourParam& param ) override;

    // Update the corpse reaction in response to mission events.
    void handleBehaviourEvent( const Behaviour::BehaviourEvent& event ) override;

private:
    enum Phase
    {
        Idle,
        Look,
        Travel,
        Flee
    } phase_ = Idle;
    std::set<uint16_t> seen_;
    uint32_t scanMs_ = 0;
    uint32_t phaseMs_ = 0;
    uint32_t lookMs_ = 0;
    int point_ = 0;
    WorldPoint center_{ };
    MovementAction* savedAction_ = nullptr; // Compare before use; combat may replace it.
    DirMoveType fleeDirection_{ };
    bool gunWasSelected_ = false;

    // End the pedestrian's current corpse reaction.
    void finish( PedInstance* ped, bool keepStress = false );

    // Start the timed escape from the observed corpse.
    void startFlee( PedInstance* ped );

    // Choose the next position for the officer's inspection.
    void nextPolicePoint( Mission* mission, PedInstance* ped );
};

// Legacy response to a drawn weapon; used with civilian_stress=false.
class PanicComponent : public BehaviourComponent {
public:
    //! Range for looking for armed ped
    static const int kScoutDistance;
    //! The distance a panicking ped walks before calming down
    static const int kDistanceToRun;

    PanicComponent();

    void execute(const Behaviour::BehaviourParam &param) override;

    void handleBehaviourEvent(const Behaviour::BehaviourEvent &event) override;
private:
    //! Checks whether there is an armed ped next to the ped : returns that ped
    PedInstance * findNearbyArmedPed(Mission *pMission, PedInstance *pPed);
    //! Makes the ped runs in the opposite direction from the armed ped
    void  runAway(PedInstance *pPed);
private:
    /*!
     * Status of police behaviour.
     */
    enum PanicStatus {
        //! Default status : not panicking
        kPanicStatusCalm,
        //! Ped is in panic
        kPanicStatusInPanic
    };

    PanicStatus status_;
    /*! This timer is used to delay checking by the ped in order to
     * not consume too much CPU.*/
    fs_utl::Timer scoutTimer_;
    /*! Use to detect if ped is getting from panic to not panic.*/
    bool backFromPanic_;
    /*! The ped that frightened this civilian.*/
    PedInstance *pArmedPed_;
};

class PoliceBehaviourComponent : public BehaviourComponent {
public:
    PoliceBehaviourComponent();

    void execute(const Behaviour::BehaviourParam &param) override;

    void handleBehaviourEvent(const Behaviour::BehaviourEvent &event) override;
private:
    void handleEjectionFromVehicle(PedInstance *pPed, void *pCtxt);
    //! Find a nearby armed Ped and follow and shoot him
    bool findAndEngageNewTarget(Mission *pMission, PedInstance *pPed);
    //! Checks whether there is an armed ped next to the ped : returns that ped
    PedInstance * findArmedPedNotPolice(Mission *pMission, PedInstance *pPed);
    //! Initiate the process of following and shooting at a target
    void followAndShootTarget(PedInstance *pPed, PedInstance *pArmedGuy);
private:
    static const int kPoliceScoutDistance;
    static const int kPolicePendingTime;
    /*!
     * Status of police behaviour.
     */
    enum PoliceStatus {
        //! Police is walking or driving car
        kPoliceStatusDefault,
        //! Search for someone who pulled his gun
        kPoliceStatusAlert,
        //! Move closer from target to shoot at him
        kPoliceStatusFollowAndShootTarget,
        //! When target drops his weapon, wait some time
        kPoliceStatusPendingEndFollow,
        //! after waiting, check if police should go on patrol again
        kPoliceStatusCheckReengageOrDefault,
        //! Police ped is going away from vehicle
        kPoliceStatusOutOfVehicle,
        kPoliceStatusEngageAttacker
    };

    PoliceStatus status_;
    /*! This timer is used to delay checking by the ped in order to
     * not consume too much CPU.*/
    fs_utl::Timer scoutTimer_;
    /*! The ped that the police officer is watching and eventually shooting at.*/
    PedInstance *pTarget_;
};

/*!
 * This behaviour is for peds that fight only player's agents.
 */
class PlayerHostileBehaviourComponent : public BehaviourComponent {
public:
    PlayerHostileBehaviourComponent();

    void execute(const Behaviour::BehaviourParam &param) override;

    void handleBehaviourEvent(const Behaviour::BehaviourEvent &event) override;

private:
    //! looking for the nearest player agent
    PedInstance * findPlayerAgent(Mission *pMission, PedInstance *pPed);

    // Advance the hostile pedestrian's pursuit and attack.
    void followAndShootTarget( PedInstance* pPed, PedInstance* pArmedGuy, bool retaliating = false );

private:
    static const int kEnemyScoutDistance;

   /*!
     * Status for behavior.
     */
    enum PlayerHostileStatus {
        //! Default status : ped execute default actions
        kHostileStatusDefault,
        //! The owner has found a target : so he follows it and shoot when nearby
        kHostileStatusFollowAndShoot,
        //! When target is dead, wait some time
        kHostileStatusPendingEndFollow,
        kHostileStatusLoot,
        //! after waiting, check if ped go back to default
        kHostileStatusCheckForDefault
    };

    PlayerHostileStatus status_;
    /*! The ped that the owner has targeted and potentially is shooting at.*/
    PedInstance* pTarget_ = nullptr;
    uint16_t attackerId_ = 0;
    bool retaliationPending_ = false;
    std::set<uint16_t> attackers_;
    bool lootPending_ = false;
    WorldPoint lootCenter_{ };
};

}

#endif // IA_BEHAVIOUR_H_
