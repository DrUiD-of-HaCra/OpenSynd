// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "fs-kernel/model/mission.h"
#include "fs-kernel/model/vehicle.h"
#include "fs-utils/misc/simulationrandom.h"

// Diagnostic fingerprints, not restoration data. Excludes wall-clock path
// timings, audio, camera, rendering caches and dynamically allocated addresses.
inline uint64_t sessionMapHash( fs_knl::Mission* mission )
{
    uint64_t hash = UINT64_C( 14695981039346656037 );
    for ( int z = 0; z < mission->mmax_z_; ++z )
    {
        for ( int y = 0; y < mission->mmax_y_; ++y )
        {
            for ( int x = 0; x < mission->mmax_x_; ++x )
            {
                hash ^= uint64_t( mission->get_map( )->tileAt( x, y, z ) );
                hash *= UINT64_C( 1099511628211 );
            }
        }
    }
    return hash & UINT64_C( 0x7fffffffffffffff );
}

// Hash the mission simulation state for replay verification.
inline uint64_t sessionStateHash( fs_knl::Mission* mission )
{
    uint64_t hash = UINT64_C( 14695981039346656037 );
    auto add = [&]( uint64_t value )
    {
        for ( int i = 0; i < 8; ++i )
        {
            hash ^= value & 255;
            hash *= UINT64_C( 1099511628211 );
            value >>= 8;
        }
    };
    auto position = [&]( const fs_knl::TilePoint& p )
    {
        add( p.tx );
        add( p.ty );
        add( p.tz );
        add( p.ox );
        add( p.oy );
        add( p.oz );
    };
    auto object = [&]( fs_knl::ShootableMapObject* obj )
    {
        position( obj->position( ) );
        add( obj->health( ) );
        add( obj->direction( ) );
        add( obj->isDrawable( ) );
    };
    auto movement = [&]( fs_knl::ShootableMovableMapObject* obj )
    {
        object( obj );
        add( obj->speed( ) );
        add( obj->debugRoute( ).size( ) );
        for ( const auto& point : obj->debugRoute( ) )
        {
            position( point );
        }
        add( obj->pathDebug( ).requests );
        add( int( obj->pathDebug( ).result ) );
    };
    add( fs_utl::SimulationRandom::instance( ).state( ) );
    add( mission->stats( )->missionDuration( ) );
    add( mission->isRunning( ) );
    add( mission->completed( ) );
    add( mission->failed( ) );
    add( mission->numPeds( ) );
    add( mission->numVehicles( ) );
    add( mission->numProjectiles( ) );
    for ( size_t i = 0; i < mission->numPeds( ); ++i )
    {
        auto* p = mission->ped( i );
        add( p->id( ) );
        movement( p );
        add( p->isPersuaded( ) );
        add( p->objGroupID( ) );
        add( p->inVehicle( ) ? p->inVehicle( )->id( ) + 1 : 0 );
        add( p->numWeapons( ) );
        add( p->currentAction( ) ? int( p->currentAction( )->type( ) ) + 1 : 0 );
        for ( size_t j = 0; j < p->numWeapons( ); ++j )
        {
            auto* w = p->weapon( j );
            add( w->getClass( )->getType( ) );
            add( w->ammoRemaining( ) );
            add( w == p->selectedWeapon( ) );
        }
    }
    for ( size_t i = 0; i < mission->numVehicles( ); ++i )
    {
        auto* v = mission->vehicle( i );
        add( v->id( ) );
        movement( v );
        add( v->passengers( ).size( ) );
        for ( auto* p : v->passengers( ) )
        {
            add( p->id( ) );
        }
        if ( auto* car = dynamic_cast<fs_knl::GenericCar*>( v ) )
        {
            add( car->getDriver( ) ? car->getDriver( )->id( ) + 1 : 0 );
            add( car->trafficWaitMs( ) );
            add( car->trafficBlocker( ) ? car->trafficBlocker( )->id( ) + 1 : 0 );
            position( car->driveDestination( ) );
        }
    }
    add( mission->numWeaponsOnGround( ) );
    for ( size_t i = 0; i < mission->numWeaponsOnGround( ); ++i )
    {
        auto* w = mission->weaponOnGround( i );
        object( w );
        add( w->getClass( )->getType( ) );
        add( w->ammoRemaining( ) );
    }
    for ( size_t i = 0; i < mission->numStatics( ); ++i )
    {
        object( mission->statics( i ) );
    }
    return hash & UINT64_C( 0x7fffffffffffffff );
}
