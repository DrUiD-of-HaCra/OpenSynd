// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "fs-engine/appcontext.h"
#include <vector>
#include <stdexcept>

// Capture gameplay settings needed for deterministic replay.
inline std::vector<int64_t> sessionConfiguration( )
{
    std::vector<int64_t> v = {
        g_Ctx.experimentalIPA( ),  g_Ctx.experimentalChest( ), g_Ctx.friendlyFire( ),
        g_Ctx.squadFormation( ),   g_Ctx.softPedCollision( ),  g_Ctx.movementSmoothing( ),
        g_Ctx.agentObservation( ), g_Ctx.civilianStress( ),    g_Ctx.criminalSurvival( ),
        g_Ctx.corpseReactions( ),  g_Ctx.agentLoot( ),         g_Ctx.flyingBullets( ),
        g_Ctx.npcFleeSpeed( ) };
    for ( auto type : fs_eng::AppContext::kBulletWeaponTypes )
    {
        const auto& p = g_Ctx.bulletProfile( type );
        v.insert( v.end( ), { p.speed, p.length, p.intensity, p.fadeMs } );
    }
    return v;
}

// Restore the settings recorded for replay.
inline void applySessionConfiguration( const std::vector<int64_t>& v )
{
    if ( v.size( ) != 37 )
    {
        throw std::runtime_error( "Invalid session settings" );
    }
    for ( size_t i = 0; i < 12; ++i )
    {
        if ( v[i] != 0 && v[i] != 1 )
        {
            throw std::runtime_error( "Invalid session flag" );
        }
    }
    if ( v[12] < 100 || v[12] > 500 )
    {
        throw std::runtime_error( "Invalid fleeing speed" );
    }
    for ( size_t i = 13; i < v.size( ); i += 4 )
    {
        if ( v[i] < 1 || v[i] > 240 || v[i + 1] < 0 || v[i + 1] > 400 || v[i + 2] < 0 || v[i + 2] > 100 ||
             v[i + 3] < 0 || v[i + 3] > 2000 )
        {
            throw std::runtime_error( "Invalid session projectile profile" );
        }
    }
    g_Ctx.setExperimentalIPA( v[0] );
    g_Ctx.setExperimentalChest( v[1] );
    g_Ctx.setFriendlyFire( v[2] );
    g_Ctx.setSquadFormation( v[3] );
    g_Ctx.setSoftPedCollision( v[4] );
    g_Ctx.setMovementSmoothing( v[5] );
    g_Ctx.setAgentObservation( v[6] );
    g_Ctx.setCivilianStress( v[7] );
    g_Ctx.setCriminalSurvival( v[8] );
    g_Ctx.setCorpseReactions( v[9] );
    g_Ctx.setAgentLoot( v[10] );
    g_Ctx.setFlyingBullets( v[11] );
    g_Ctx.setNpcFleeSpeed( int( v[12] ) );
    size_t i = 13;
    for ( auto type : fs_eng::AppContext::kBulletWeaponTypes )
    {
        g_Ctx.setBulletProfile( type, { int( v[i] ), int( v[i + 1] ), int( v[i + 2] ), int( v[i + 3] ) } );
        i += 4;
    }
}
