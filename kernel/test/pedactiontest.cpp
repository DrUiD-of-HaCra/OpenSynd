/*
 *  FreeSynd - a remake of the classic Bullfrog game "Syndicate".
 *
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
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "fs-kernel/model/ped.h"
#include "fs-engine/gfx/animationmanager.h"
#include "fs-engine/appcontext.h"
#include "testcase.h"
#include "fs-kernel/mgr/missionmanager.h"

class LocomotionPlayer : public fs_eng::AnimationPlayer
{
public:

    // Read the current animation frame for assertions.
    uint8_t frame( ) const
    {
        return frame_;
    }
};
class LocomotionPed : public fs_knl::PedInstance
{
public:

    // Create a pedestrian whose animation state can be inspected.
    LocomotionPed( ) : PedInstance( 1, nullptr, kPedTypeAgent, true, 128 )
    {
        animationPlayer_ = std::make_unique<LocomotionPlayer>( );
    }

    // Return the active animation ID.
    uint16_t animation( )
    {
        return animationPlayer_->currentAnimationId( );
    }

    // Advance the fixture pedestrian for the specified interval.
    void tick( uint32_t elapsed )
    {
        doUpdateState( elapsed );
    }

    // Advance the pedestrian animation and handle its completion.
    void advanceAnimation( uint32_t elapsed )
    {
        animationPlayer_->handleTick( elapsed );
    }

    // Read the current animation frame for assertions.
    uint8_t frame( )
    {
        return static_cast<LocomotionPlayer*>( animationPlayer_.get( ) )->frame( );
    }
};

// Like pursuit: movement begins during doExecute, after entering walking state.
class LateMovement : public fs_knl::MovementAction
{
public:

    // Create the movement action used to test delayed starts.
    LateMovement( ) : MovementAction( kActTypeWalk )
    {
        targetState_ = fs_knl::PedInstance::pa_smWalking;
    }

    // Suspend the fixture's delayed movement.
    bool suspend( fs_knl::PedInstance* ped ) override
    {
        ped->stop( );
        return MovementAction::suspend( ped );
    }
    bool finish = false;

protected:

    // Begin the fixture's delayed movement.
    void doStart( fs_knl::Mission*, fs_knl::PedInstance* ) override
    {
    }

    // Advance the fixture's delayed movement.
    bool doExecute( uint32_t, fs_knl::Mission*, fs_knl::PedInstance* ped ) override
    {
        if ( finish )
        {
            ped->stop( );
            setSucceeded( );
        }
        else
        {
            ped->setSpeedToMax( );
        }
        return true;
    }
};

TEST_CASE( "Locomotion after hit and delayed pursuit", "[kernel][ped][animation]" )
{
    fs_eng::AppContext context;
    fs_eng::AnimationManager animations;
    fs_knl::MissionManager missions( nullptr );
    animations.addFrameElement( fs_eng::GameSpriteFrameElement{ } );
    fs_eng::GameSpriteFrame frame{ };
    frame.nextFrame = 1;
    animations.addFrame( frame );
    frame.nextFrame = 0;
    animations.addFrame( frame );
    for ( int i = 0; i < 900; ++i )
    {
        animations.addFramesAnimation( 0 );
    }
    LocomotionPed ped;
    ped.setAnimations( 1 );
    ped.setStartHealth( 16, true );
    ped.goToState( fs_knl::PedInstance::pa_smStanding );
    const auto idle = ped.animation( );
    auto* walk = new LateMovement;
    ped.addMovementAction( walk, false );
    ped.tick( 33 );
    const auto walking = ped.animation( );
    REQUIRE( ped.isMoving( ) );
    REQUIRE( walking != idle );
    ped.advanceAnimation( 125 );
    REQUIRE( ped.frame( ) == 1 );
    ped.tick( 33 );
    REQUIRE( ped.frame( ) == 1 ); // refreshing locomotion must not rewind the walk

    SECTION( "weapon selection during pursuit" )
    {
        ConfigFile config;
        initWeaponConfigFile( config );
        fs_knl::Weapon weaponClass( fs_knl::Weapon::Pistol, config );
        fs_knl::WeaponInstance weapon( &weaponClass, 1, nullptr );
        ped.addWeapon( &weapon );
        ped.selectWeapon( &weapon );
        const auto armedWalk = ped.animation( );
        REQUIRE( armedWalk != walking );
        ped.tick( 33 );
        REQUIRE( ped.animation( ) == armedWalk );
        walk->finish = true;
        ped.tick( 33 );
        REQUIRE_FALSE( ped.isMoving( ) );
        REQUIRE( ped.animation( ) != armedWalk );
    }
    SECTION( "firing selects animation even with a walking state" )
    {
        ConfigFile config;
        initWeaponConfigFile( config );
        fs_knl::Weapon weaponClass( fs_knl::Weapon::Pistol, config );
        fs_knl::WeaponInstance weapon( &weaponClass, 1, nullptr );
        ped.addWeapon( &weapon );
        ped.selectWeapon( &weapon );
        const bool moving = GENERATE( true, false );
        if ( !moving )
        {
            ped.stop( );
        } // pursuit state can outlive actual movement
        const auto before = ped.animation( );
        ped.goToState( fs_knl::PedInstance::pa_smFiring );
        const auto firing = ped.animation( );
        REQUIRE( firing != before );
        if ( moving )
        {
            ped.playWalkAndShootAnimation( );
        }
        else
        {
            ped.playStandAndShootAnimation( );
        }
        REQUIRE( ped.animation( ) == firing );
        ped.advanceAnimation( 125 );
        REQUIRE( ped.frame( ) == 1 );
        ped.goToState( fs_knl::PedInstance::pa_smStanding );
        REQUIRE( ped.animation( ) == firing );
        REQUIRE( ped.frame( ) == 1 );
    }
    SECTION( "hit interrupts and resumes movement" )
    {
        fs_knl::DamageToInflict hit{ };
        hit.dtype = fs_knl::kDmgTypeBullet;
        hit.dvalue = 1;
        ped.handleHit( hit );
        ped.tick( 33 );
        REQUIRE( ped.isState( fs_knl::PedInstance::pa_smHit ) );
        ped.currentAction( )->setRunning( ); // completed recoil animation
        ped.tick( 33 );
        REQUIRE( ped.health( ) == 15 );
        REQUIRE( ped.animation( ) == walking );
        walk->finish = true;
        ped.tick( 33 );
        REQUIRE( ped.currentAction( ) == nullptr );
        REQUIRE_FALSE( ped.isMoving( ) );
        REQUIRE( ped.animation( ) == idle );
    }
    SECTION( "nested suspension preserves running status" )
    {
        walk->suspend( &ped );
        walk->suspend( &ped );
        walk->resume( nullptr, &ped );
        REQUIRE( walk->isRunning( ) );
    }
    SECTION( "failed route rebuild stays failed" )
    {
        fs_knl::WalkAction route( fs_knl::TilePoint( 1, 1, 0 ) );
        route.setRunning( );
        route.suspend( &ped );
        ped.setHealth( 0 ); // route preflight fails without accessing a map
        route.resume( nullptr, &ped );
        REQUIRE( route.isFinished( ) );
        REQUIRE_FALSE( ped.isMoving( ) );
    }
}

TEST_CASE( "PedAction", "[kernel][ped]" ) {
    fs_knl::PedInstance cut(1, nullptr, fs_knl::PedInstance::kPedTypeAgent, true, 128);
    cut.setStartHealth(10);
    cut.switchActionStateTo(fs_knl::PedInstance::pa_smStanding);

    SECTION( "can take hit action") {
        // Reject cause health is zero
        REQUIRE_FALSE( cut.canTakeAction(fs_knl::Action::kActTypeHit) );

        // Should accept
        cut.resetHealth();
        REQUIRE( cut.canTakeAction(fs_knl::Action::kActTypeHit) );

        // Reject cause state is already hit
        cut.switchActionStateTo(fs_knl::PedInstance::pa_smHit);
        REQUIRE_FALSE( cut.canTakeAction(fs_knl::Action::kActTypeHit) );
    }
}
