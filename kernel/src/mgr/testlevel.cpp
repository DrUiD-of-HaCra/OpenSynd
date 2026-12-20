#include "fs-kernel/mgr/missionmanager.h"
#include "fs-kernel/mgr/weaponmanager.h"
#include "fs-kernel/mgr/modmanager.h"
#include "fs-kernel/model/squad.h"
#include "fs-kernel/model/ped.h"
#include "fs-engine/gfx/tilemanager.h"
#include <stdexcept>
#include <map>

namespace fs_knl
{

// Construct a playable mission from the supplied test scenario.
Mission* MissionManager::loadTestLevel( const TestLevelScene& scene )
{
    scene.validate( );
    auto map = std::make_unique<Map>( testTileManager_, uint16_t{ 65535 } );
    const auto data = scene.mapData( );
    if ( !map->loadMap( data.data( ), data.size( ) ) )
    {
        throw std::runtime_error( "Cannot create test map" );
    }
    LevelData::MapInfos infos{ };
    fs_utl::WRITE_LE_UINT16( infos.map, 65535 );
    fs_utl::WRITE_LE_UINT16( infos.max_x, static_cast<uint16_t>( (scene.width-1) * 2 ) );
    fs_utl::WRITE_LE_UINT16( infos.max_y, static_cast<uint16_t>( (scene.height-1) * 2 ) );
    auto mission = std::make_unique<Mission>( infos, map.get( ) );
    mission->setTestLevel( );
    mission->setDebugSource( 0, scene.palette );
    mission->testResetZone = scene.resetZone;
    std::vector<std::pair<PedInstance*, WeaponInstance*>> selections;
    std::map<int, PedInstance*> peds;
    auto makeWeapon = [&]( const TestLevelWeapon& item )
    {
        auto* cls = g_weaponMgr.getWeapon( static_cast<Weapon::WeaponType>( item.type ) );
        if ( !cls )
        {
            throw std::runtime_error( "Unknown test-level weapon" );
        }
        auto weapon = std::unique_ptr<WeaponInstance>( WeaponInstance::createInstance( cls ) );
        weapon->setMap( map.get( ) );
        if ( item.ammo >= 0 && !weapon->restoreAmmo( item.ammo ) )
        {
            throw std::runtime_error( "Invalid weapon ammunition" );
        }
        fs_knl::TilePoint pos;
        auto point = item.position;
        point.convertToTilePoint( &pos );
        weapon->setPosition( pos );
        auto* result = weapon.get( );
        mission->ownTestWeapon( std::move( weapon ) );
        return result;
    };
    for ( const auto& item : scene.peds )
    {
        const bool ours = item.slot >= 0;
        auto owner = std::make_unique<PedInstance>( static_cast<uint16_t>( item.id ), map.get( ),
                                                    PedInstance::kPedTypeAgent, ours, 256 );
        auto* ped = owner.get( );
        ped->setAnimations( 1 );
        ped->setStartHealth( item.maxHealth, true );
        ped->setHealth( item.health );
        ped->setDirection( item.direction );
        ped->setSize( 32, 32, 256 );
        auto point = item.position;
        TilePoint position;
        point.convertToTilePoint( &position );
        ped->setPosition( position );
        ped->setObjGroupDef( PedInstance::og_dmAgent );
        ped->setObjGroupID( ours ? 1 : 2 );
        ped->addEnemyGroupDef( ours ? 2 : 1 );
        ped->setSightRange( 7 * 256 );
        ped->setTimeBeforeCheck( 400 );
        ped->setBaseModAcc( .5 );
        for ( int slot = 0; slot < 6; ++slot )
        {
            if ( item.mods[slot] >= 0 )
            {
                ped->addMod( g_modMgr.getMod( static_cast<Mod::EModType>( slot ),
                                              static_cast<Mod::EModVersion>( item.mods[slot] ) ) );
            }
        }
        IPAStim* stims[] = { &ped->intelligence( ), &ped->perception( ), &ped->adrenaline( ) };
        for ( int s = 0; s < 3; ++s )
        {
            stims[s]->restorePercentages( static_cast<uint8_t>( item.ipa[s * 3] ),
                                          static_cast<uint8_t>( item.ipa[s * 3 + 1] ),
                                          static_cast<uint8_t>( item.ipa[s * 3 + 2] ) );
        }
        if ( ours )
        {
            ped->behaviour( ).addComponent( new CommonAgentBehaviourComponent( ped ) );
            ped->behaviour( ).addComponent( new PersuaderBehaviourComponent( ) );
            ped->behaviour( ).addComponent( new PlayerAgentDefenceComponent( ) );
        }
        else
        {
            ped->behaviour( ).addComponent( new PlayerHostileBehaviourComponent( ) );
        }
        ped->behaviour( ).setEnabled( ours || scene.ai );
        if ( item.health > 0 )
        {
            ped->goToState( PedInstance::pa_smStanding );
        }
        else
        {
            ped->switchActionStateTo( PedInstance::pa_smDead );
            ped->playDeadAnimation( );
        }
        for ( const auto& weapon : item.weapons )
        {
            auto* instance = makeWeapon( weapon );
            ped->addWeapon( instance );
            instance->setOwner( ped );
            if ( weapon.selected && item.health > 0 )
            {
                selections.emplace_back( ped, instance );
            }
        }
        mission->addPed( owner.release( ) );
        peds.emplace( item.id, ped );
        if ( ours )
        {
            mission->getSquad( )->setMember( static_cast<size_t>( item.slot ), ped );
        }
    }
    for ( const auto& item : scene.groundWeapons )
    {
        mission->addWeaponToGround( makeWeapon( item ) );
    }
    // GameplayMenu reserves the first eight effects for squad selection markers.
    for ( int i = 0; i < 4; ++i )
    {
        mission->addSfxObject( std::make_unique<SFXObject>( map.get( ), SFXObject::sfxt_SelArrow, false ) );
    }
    const SFXObject::SfxType markers[] = { SFXObject::sfxt_AgentFirst, SFXObject::sfxt_AgentSecond,
                                           SFXObject::sfxt_AgentThird, SFXObject::sfxt_AgentFourth };
    for ( int i = 0; i < 4; ++i )
    {
        auto marker = std::make_unique<SFXObject>( map.get( ), markers[i] );
        if ( !mission->getSquad( )->member( i )->isAlive( ) )
        {
            marker->setDrawable( false );
        }
        mission->addSfxObject( std::move( marker ) );
    }
    if ( !mission->setSurfaces( ) )
    {
        throw std::runtime_error( "Cannot build test-level navigation" );
    }
    // The original importer moves dead peds to the top layer during graph construction.
    // Scenario corpses retain their saved world position.
    for ( const auto& item : scene.peds )
    {
        peds.at( item.id )->setPosition( item.position );
    }
    if ( !mapManager_.loadPalette( scene.palette ) )
    {
        throw std::runtime_error( "Cannot load test-level palette" );
    }
    // Commit only a fully validated and constructed scene; callers detach menu listeners first.
    destroyMission( );
    testMap_ = std::move( map );
    pMission_ = mission.release( );
    for ( const auto& item : scene.peds )
    {
        if ( item.owner >= 0 )
        {
            peds.at( item.id )->handlePersuadedBy( peds.at( item.owner ) );
        }
    }
    for ( const auto& [ped, weapon] : selections )
    {
        ped->selectWeapon( weapon );
        if ( weapon->canShoot( ) )
        {
            pMission_->addArmedPed( ped );
        }
    }
    return pMission_;
}
}
