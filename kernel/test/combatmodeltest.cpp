#include <catch2/catch_test_macros.hpp>
#include "fs-utils/misc/simulationrandom.h"
#include <catch2/catch_approx.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <algorithm>
#include <cstdlib>
#include <memory>
#include <iostream>
#include "fs-engine/appcontext.h"
#include "fs-engine/gfx/animationmanager.h"
#include "fs-engine/sound/soundmanager.h"
#include "fs-kernel/model/mission.h"
#include "fs-kernel/model/ped.h"
#include "fs-kernel/model/shot.h"
#include "fs-kernel/mgr/missionmanager.h"
#include "testcase.h"

namespace
{
class CombatMap : public fs_knl::Map
{
public:

    // Create the tile grid for the combat fixture.
    CombatMap( fs_eng::TileManager* tiles, fs_eng::Tile* empty ) : Map( tiles, 1 )
    {
        max_x_ = 32;
        max_y_ = 32;
        max_z_ = 4;
        map_width_ = 2048;
        map_height_ = 1024;
        a_tiles_ = new fs_eng::Tile*[32 * 32 * 4];
        std::fill_n( a_tiles_, 32 * 32 * 4, empty );
    }
};
class RecordingTarget : public fs_knl::PedInstance
{
public:

    // Create a target that counts incoming hits.
    explicit RecordingTarget( fs_knl::Map* map ) : PedInstance( 20, map, kPedTypeAgent, false, 128 )
    {
        setStartHealth( 16, true );
        setPosition( 8, 4, 1 );
        setSize( 2, 2, 128 );
    }

    // Count a hit delivered to the fixture target.
    void handleHit( fs_knl::DamageToInflict& ) override
    {
        ++hits;
    }
    int hits = 0;
};
struct CombatFixture
{
    fs_eng::AppContext context;
    fs_eng::AnimationManager animations;
    fs_eng::SoundManager sounds;
    fs_eng::TileManager tiles;
    fs_knl::MissionManager missions{ &tiles };
    fs_eng::Tile emptyTile{ 0, false, fs_eng::Tile::kNone, Point2D{ } };
    CombatMap map{ &tiles, &emptyTile };
    fs_knl::Mission mission{ LevelData::MapInfos{ }, &map };
    ConfigFile config;
    std::unique_ptr<fs_knl::Weapon> pistolClass;
    std::unique_ptr<fs_knl::Weapon> shieldClass;
    std::vector<std::unique_ptr<fs_knl::WeaponInstance>> weapons;

    // Set up the mission and entities used by combat checks.
    CombatFixture( )
    {
        context.setFriendlyFire( true ); // isolate shield/IPA rules from team protection
        animations.addFrameElement( fs_eng::GameSpriteFrameElement{ } );
        fs_eng::GameSpriteFrame frame{ };
        frame.nextFrame = 0;
        animations.addFrame( frame );
        for ( int i = 0; i < 900; ++i )
        {
            animations.addFramesAnimation( 0 );
        }
        initWeaponConfigFile( config );
        pistolClass = std::make_unique<fs_knl::Weapon>( fs_knl::Weapon::Pistol, config );
        shieldClass = std::make_unique<fs_knl::Weapon>( fs_knl::Weapon::EnergyShield, config );
        mission.mmax_m_xy = 32 * 32;
        mission.mtsurfaces_ = static_cast<uint8_t*>( std::calloc( 32 * 32 * 4, 1 ) );
        sounds.initialize( nullptr, true, false );
        mission.stats( )->init( 1 );
    }

    // Create a pedestrian for the combat fixture.
    fs_knl::PedInstance* ped( uint16_t id, bool ours = true, int x = 4, int y = 4 )
    {
        auto* p = new fs_knl::PedInstance( id, &map, fs_knl::PedInstance::kPedTypeAgent, ours, 128 );
        p->setStartHealth( 16, true );
        p->setAnimations( 1 );
        p->setPosition( x, y, 1 );
        p->setSize( 32, 32, 128 );
        p->goToState( fs_knl::PedInstance::pa_smStanding );
        p->setObjGroupDef( fs_knl::PedInstance::og_dmAgent );
        p->setObjGroupID( ours ? 1 : 2 );
        if ( ours )
        {
            p->addEnemyGroupDef( 2 );
        }
        p->setSightRange( 1792 );
        mission.addPed( p );
        return p;
    }

    // Give the fixture pedestrian the requested weapon.
    fs_knl::WeaponInstance* equip( fs_knl::PedInstance* p, bool shield = false, int ammo = -1 )
    {
        auto gun =
            std::make_unique<fs_knl::WeaponInstance>( shield ? shieldClass.get( ) : pistolClass.get( ),
                                                      static_cast<uint16_t>( weapons.size( ) ), &map, ammo );
        auto* result = gun.get( );
        weapons.push_back( std::move( gun ) );
        p->addWeapon( result );
        result->setOwner( p );
        p->selectWeapon( result );
        return result;
    }
};
}

TEST_CASE( "Shield protection is evaluated at impact", "[kernel][P52]" )
{
    CombatFixture f;
    auto* target = f.ped( 1 );
    auto* shooter = f.ped( 2, false, 8, 4 );
    fs_knl::DamageToInflict bullet{ };
    bullet.dtype = fs_knl::kDmgTypeBullet;
    bullet.dvalue = 2;
    bullet.d_owner = shooter;
    SECTION( "active shield blocks bullets without damage or recoil" )
    {
        auto* shield = f.equip( target, true );
        REQUIRE( target->isEnergyShieldActivated( ) ); // effective before first target update
        const auto energy = shield->ammoRemaining( );
        target->handleHit( bullet );
        target->handleHit( bullet );
        REQUIRE( target->health( ) == 16 );
        REQUIRE( target->currentAction( ) == nullptr );
        REQUIRE( shield->ammoRemaining( ) == energy ); // time based, no extra cost per hit
        target->deselectWeapon( );
        REQUIRE_FALSE( target->isEnergyShieldActivated( ) );
        REQUIRE_FALSE( target->isUsingWeapon( ) );
        target->handleHit( bullet );
        REQUIRE( target->currentAction( ) != nullptr );
        target->executeAction( 33, &f.mission );
        target->currentAction( )->setRunning( );
        target->executeAction( 33, &f.mission );
        REQUIRE( target->health( ) == 14 );
    }
    SECTION( "activation in flight protects at impact" )
    {
        auto inFlight = bullet;
        f.equip( target, true );
        target->handleHit( inFlight );
        REQUIRE( target->currentAction( ) == nullptr );
        REQUIRE( target->health( ) == 16 );
    }
    SECTION( "activation after impact does not undo queued damage" )
    {
        target->handleHit( bullet );
        target->setEnergyActivated( true );
        target->executeAction( 33, &f.mission );
        target->currentAction( )->setRunning( );
        target->executeAction( 33, &f.mission );
        REQUIRE( target->health( ) == 14 );
    }
    SECTION( "expiry and weapon switch remove protection" )
    {
        auto* shield = f.equip( target, true, 1 );
        target->executeUseWeaponAction( 75, &f.mission );
        REQUIRE( shield->ammoRemaining( ) == 0 );
        REQUIRE_FALSE( target->isEnergyShieldActivated( ) );
        REQUIRE_FALSE( target->isUsingWeapon( ) );
        auto* spare = f.equip( target, true );
        REQUIRE( target->isEnergyShieldActivated( ) );
        f.equip( target, false );
        REQUIRE_FALSE( target->isEnergyShieldActivated( ) );
        REQUIRE_FALSE( target->isUsingWeapon( ) );
        const auto energy = spare->ammoRemaining( );
        target->executeUseWeaponAction( 1000, &f.mission );
        REQUIRE( spare->ammoRemaining( ) == energy );
    }
    SECTION( "empty shield cannot be selected" )
    {
        f.equip( target, true, 0 );
        REQUIRE( target->selectedWeapon( ) == nullptr );
        REQUIRE_FALSE( target->isEnergyShieldActivated( ) );
    }
    SECTION( "stop before first update ends protection" )
    {
        f.equip( target, true );
        target->stopUsingWeapon( );
        REQUIRE_FALSE( target->isEnergyShieldActivated( ) );
        target->executeUseWeaponAction( 1, &f.mission );
        REQUIRE_FALSE( target->isUsingWeapon( ) );
    }
    SECTION( "energy drains during a hit without replacing its animation" )
    {
        f.equip( target, true, 1 );
        bullet.dtype = fs_knl::kDmgTypeCollision;
        target->handleHit( bullet );
        target->animate( 75 );
        REQUIRE_FALSE( target->isEnergyShieldActivated( ) );
        REQUIRE( target->isState( fs_knl::PedInstance::pa_smHit ) );
        REQUIRE( target->currentAction( )->isWaitingForAnimation( ) );
    }
    SECTION( "other damage families retain their existing damage" )
    {
        for ( auto type : { fs_knl::kDmgTypeLaser, fs_knl::kDmgTypeBurn, fs_knl::kDmgTypeExplosion,
                            fs_knl::kDmgTypeCollision } )
        {
            target->setHealth( 16 );
            target->setEnergyActivated( true );
            auto damage = bullet;
            damage.dtype = type;
            REQUIRE_FALSE( target->takeDamage( damage ) );
            REQUIRE( target->health( ) == 14 );
        }
        bullet.dtype = fs_knl::kDmgTypePersuasion;
        target->handleHit( bullet );
        REQUIRE( target->currentAction( ) != nullptr );
    }
    SECTION( "hitscan path also honors shield and later expiry" )
    {
        auto* gun = f.equip( shooter, false );
        f.equip( target, true );
        bullet.pWeapon = gun;
        bullet.aimedLocW = fs_knl::WorldPoint( target->position( ) );
        bullet.originLocW = fs_knl::WorldPoint( shooter->position( ) );
        bullet.originLocW.z += shooter->sizeZ( ) / 2;
        f.context.setExperimentalIPA( false ); // exact aim isolates shield/impact
        fs_knl::InstantImpactShot first( bullet );
        first.inflictDamage( &f.mission );
        REQUIRE( target->currentAction( ) == nullptr );
        target->deselectWeapon( );
        fs_knl::InstantImpactShot second( bullet );
        second.inflictDamage( &f.mission );
        REQUIRE( target->currentAction( ) != nullptr );
    }
}

TEST_CASE( "Provisional IPA connects to reaction, perception and aim", "[kernel][P14][P21]" )
{
    CombatFixture f;
    auto* ped = f.ped( 1 );
    auto* gun = f.equip( ped );
    const auto neutralReaction = ped->getShootReactionTime( );
    const auto reload = gun->getClass( )->reloadTime( );
    REQUIRE( neutralReaction == 200 );
    REQUIRE( ped->getShotSpreadMultiplier( ) == Catch::Approx( 1.0 ) );
    ped->adrenaline( ).setAmount( 100 );
    REQUIRE( ped->getShootReactionTime( ) < neutralReaction );
    REQUIRE( ped->getTimeBetweenShoots( gun ) - ped->getShootReactionTime( ) == reload );
    ped->adrenaline( ).setAmount( 0 );
    REQUIRE( ped->getShootReactionTime( ) > neutralReaction );
    ped->adrenaline( ).setAmount( 50 );
    const auto sight = ped->perceptionRange( );
    ped->perception( ).setAmount( 100 );
    REQUIRE( ped->perceptionRange( ) > sight );
    REQUIRE( ped->getShotSpreadMultiplier( ) < 1.0 );
    ped->perception( ).setAmount( 0 );
    REQUIRE( ped->perceptionRange( ) < sight );
    REQUIRE( ped->getShotSpreadMultiplier( ) > 1.0 );
    ped->perception( ).setAmount( 50 );
    ped->intelligence( ).setAmount( 0 );
    ped->adrenaline( ).setAmount( 100 );
    const auto hasty = ped->getShotSpreadMultiplier( );
    ped->intelligence( ).setAmount( 100 );
    REQUIRE( ped->getShotSpreadMultiplier( ) < hasty );
    fs_knl::Mod brain( "brain", fs_knl::Mod::MOD_BRAIN, fs_knl::Mod::MOD_V3, 0, "", 0 );
    const auto unmodifiedReaction = ped->getShootReactionTime( );
    ped->addMod( &brain );
    REQUIRE( ped->getShootReactionTime( ) < unmodifiedReaction );
    f.context.setExperimentalIPA( false );
    REQUIRE( ped->getShootReactionTime( ) == neutralReaction );
    REQUIRE( ped->getShotSpreadMultiplier( ) == 1.0 );
    REQUIRE( ped->perceptionRange( ) == sight );
    REQUIRE_FALSE( ped->autonomousDefenseEnabled( ) );
}

TEST_CASE( "Perception changes actual bullet distribution", "[kernel][P14]" )
{
    CombatFixture f;
    auto* shooter = f.ped( 1 );
    auto* gun = f.equip( shooter );
    auto* target = new RecordingTarget( &f.map );
    f.mission.addPed( target );
    auto series = [&]( uint8_t perception )
    {
        shooter->perception( ).setAmount( perception );
        target->hits = 0;
        fs_utl::SimulationRandom::instance( ).seed( 12345 );
        for ( int shot = 0; shot < 500; ++shot )
        {
            fs_knl::DamageToInflict damage{ };
            damage.dtype = fs_knl::kDmgTypeBullet;
            damage.d_owner = shooter;
            damage.pWeapon = gun;
            damage.originLocW = fs_knl::WorldPoint( shooter->position( ) );
            damage.originLocW.z += shooter->sizeZ( ) / 2;
            damage.aimedLocW = fs_knl::WorldPoint( target->position( ) );
            fs_knl::InstantImpactShot impact( damage );
            impact.inflictDamage( &f.mission );
        }
        return target->hits;
    };
    const auto low = series( 0 );
    const auto high = series( 100 );
    std::cout << "Personal aim (seed 12345, 500 shots): low P=" << low << ", high P=" << high << '\n';
    REQUIRE( high > low );
    f.context.setExperimentalIPA( false );
    REQUIRE( series( 0 ) == 500 );
    REQUIRE( series( 100 ) == 500 );
}

TEST_CASE( "IPA reaction drives the real single shot cooldown", "[kernel][P21]" )
{
    CombatFixture f;
    auto* shooter = f.ped( 1 );
    auto* gun = f.equip( shooter );
    auto* target = new RecordingTarget( &f.map );
    f.mission.addPed( target );
    shooter->adrenaline( ).setAmount( GENERATE( 0, 50, 100 ) );
    shooter->addActionShootAt( fs_knl::WorldPoint( target->position( ) ) );
    const auto ammo = gun->ammoRemaining( );
    shooter->executeUseWeaponAction( 1, &f.mission );
    REQUIRE( gun->ammoRemaining( ) == ammo - 1 );
    shooter->animate( 125 );                          // complete the synthetic one-frame shooting animation
    shooter->executeUseWeaponAction( 1, &f.mission ); // enter reload/reaction wait
    const auto wait = shooter->getTimeBetweenShoots( gun );
    shooter->executeUseWeaponAction( static_cast<uint32_t>( wait - 1 ), &f.mission );
    REQUIRE( shooter->isUsingWeapon( ) );
    shooter->executeUseWeaponAction( 1, &f.mission );
    REQUIRE_FALSE( shooter->isUsingWeapon( ) );
    REQUIRE( gun->ammoRemaining( ) == ammo - 1 );
}

TEST_CASE( "Idle agent defence respects visibility, intent and health", "[kernel][P13]" )
{
    CombatFixture f;
    auto* ped = f.ped( 1 );
    f.equip( ped );
    auto* enemy = f.ped( 2, false, 8, 4 );
    f.equip( enemy );
    fs_knl::PlayerAgentDefenceComponent defence;
    auto scan = [&]( uint32_t ms )
    {
        defence.execute( { ms, &f.mission, ped } );
    };
    scan( 1000 );
    REQUIRE_FALSE( ped->isUsingWeapon( ) ); // neutral I remains under manual control
    ped->intelligence( ).setAmount( 100 );
    SECTION( "reacts after a delay; player movement takes priority" )
    {
        scan( 100 );
        REQUIRE_FALSE( ped->isUsingWeapon( ) );
        scan( 100 );
        REQUIRE( ped->isAutonomousFiring( ) );
        ped->addActionWalk( fs_knl::TilePoint( 6, 6, 1 ), false );
        REQUIRE_FALSE( ped->isUsingWeapon( ) );
        scan( 1000 );
        REQUIRE_FALSE( ped->isUsingWeapon( ) );
        REQUIRE( ped->currentAction( ) != nullptr );
    }
    SECTION( "manual shooting replaces auto fire" )
    {
        scan( 200 );
        REQUIRE( ped->isAutonomousFiring( ) );
        ped->addActionShootAt( fs_knl::WorldPoint( enemy->position( ) ) );
        REQUIRE( ped->isUsingWeapon( ) );
        REQUIRE_FALSE( ped->isAutonomousFiring( ) );
        scan( 1000 );
        REQUIRE_FALSE( ped->isAutonomousFiring( ) );
    }
    SECTION( "wall blocks target acquisition" )
    {
        for ( int z = 0; z < 4; ++z )
        {
            for ( int y = 0; y < 32; ++y )
            {
                f.mission.mtsurfaces_[6 + y * 32 + z * 32 * 32] = 0x0A;
            }
        }
        scan( 1000 );
        REQUIRE_FALSE( ped->isUsingWeapon( ) );
    }
    SECTION( "friend on firing line blocks autonomous fire" )
    {
        f.ped( 3, true, 6, 4 );
        scan( 1000 );
        REQUIRE_FALSE( ped->isUsingWeapon( ) );
    }
    SECTION( "range follows perception and is bounded by weapon" )
    {
        ped->setSightRange( 800 );
        ped->perception( ).setAmount( 0 );
        scan( 1000 );
        REQUIRE_FALSE( ped->isUsingWeapon( ) );
        ped->perception( ).setAmount( 100 );
        scan( 200 );
        REQUIRE( ped->isAutonomousFiring( ) );
    }
    SECTION( "dead, shielded and unarmed enemies are ignored" )
    {
        enemy->setHealth( 0 );
        scan( 1000 );
        REQUIRE_FALSE( ped->isUsingWeapon( ) );
        enemy->setHealth( 16 );
        enemy->setEnergyActivated( true );
        scan( 1000 );
        REQUIRE_FALSE( ped->isUsingWeapon( ) );
        enemy->setEnergyActivated( false );
        enemy->deselectWeapon( );
        scan( 1000 );
        REQUIRE_FALSE( ped->isUsingWeapon( ) );
    }
    SECTION( "selected shield is never replaced by autonomy" )
    {
        ped->deselectWeapon( );
        auto* shield = f.equip( ped, true );
        scan( 1000 );
        REQUIRE( ped->selectedWeapon( ) == shield );
        REQUIRE_FALSE( ped->isAutonomousFiring( ) );
    }
    SECTION( "player can select shield immediately during autonomous fire" )
    {
        scan( 200 );
        REQUIRE( ped->isAutonomousFiring( ) );
        auto* shield = f.equip( ped, true );
        REQUIRE( ped->selectedWeapon( ) == shield );
        REQUIRE( ped->isEnergyShieldActivated( ) );
        REQUIRE_FALSE( ped->isAutonomousFiring( ) );
    }
    SECTION( "wounded cautious idle agent retreats; a new order replaces it" )
    {
        ped->setHealth( 4 );
        ped->perception( ).setAmount( 100 );
        scan( 200 );
        REQUIRE( ped->isCurrentActionOfType( fs_knl::Action::kActTypeWalk ) );
        REQUIRE_FALSE( ped->isUsingWeapon( ) );
        ped->addActionWalk( fs_knl::TilePoint( 10, 10, 1 ), false );
        auto* order = ped->currentAction( );
        scan( 1000 );
        REQUIRE( ped->currentAction( ) == order );
    }
    SECTION( "disabling model cancels only automatic fire" )
    {
        scan( 200 );
        REQUIRE( ped->isAutonomousFiring( ) );
        f.context.setExperimentalIPA( false );
        scan( 33 );
        REQUIRE_FALSE( ped->isUsingWeapon( ) );
    }
}

TEST_CASE( "Provisional Chest protection carries fractional bullet absorption", "[kernel][P15]" )
{
    CombatFixture f;
    const int version = GENERATE( -1, 0, 1, 2 );
    fs_knl::Mod chest( "Chest", fs_knl::Mod::MOD_CHEST,
                       static_cast<fs_knl::Mod::EModVersion>( std::max( 0, version ) ), 0, "", 0 );
    auto* target = f.ped( 1 );
    auto* enemy = f.ped( 2, false, 8, 4 );
    if ( version >= 0 )
    {
        target->addMod( &chest );
    }
    const int percent = version < 0 ? 0 : version == 0 ? 10 : version == 1 ? 25 : 40;
    REQUIRE( target->chestProtectionPercent( ) == percent );
    target->setStartHealth( 200, true );
    fs_knl::DamageToInflict damage{ };
    damage.dtype = fs_knl::kDmgTypeBullet;
    damage.d_owner = enemy;
    damage.dvalue = 2;
    for ( int i = 0; i < 50; ++i )
    {
        target->takeDamage( damage );
    }
    REQUIRE( target->health( ) == 100 + percent ); // 100 raw HP received, exact aggregate absorption
    f.context.setExperimentalChest( false );
    target->setHealth( 200 );
    target->takeDamage( damage );
    REQUIRE( target->health( ) == 198 );
    f.context.setExperimentalChest( true );
    for ( auto type : { fs_knl::kDmgTypeLaser, fs_knl::kDmgTypeBurn, fs_knl::kDmgTypeExplosion,
                        fs_knl::kDmgTypeCollision } )
    {
        target->setHealth( 200 );
        damage.dtype = type;
        target->takeDamage( damage );
        REQUIRE( target->health( ) == 198 );
    }
    target->setHealth( 200 );
    damage.dtype = fs_knl::kDmgTypeBullet;
    damage.d_owner = target;
    target->takeDamage( damage );
    REQUIRE( target->health( ) == 198 ); // self damage bypasses protection
}

TEST_CASE( "Shield blocks before Chest accounting and is independent of the model", "[kernel][P15][P52]" )
{
    CombatFixture f;
    auto* target = f.ped( 1 );
    auto* enemy = f.ped( 2, false, 8, 4 );
    fs_knl::Mod chest( "Chest", fs_knl::Mod::MOD_CHEST, fs_knl::Mod::MOD_V2, 0, "", 0 );
    target->addMod( &chest );
    fs_knl::DamageToInflict damage{ };
    damage.dtype = fs_knl::kDmgTypeBullet;
    damage.d_owner = enemy;
    damage.dvalue = 2;
    target->takeDamage( damage );
    REQUIRE( target->health( ) == 14 ); // 0.5 HP absorption carried
    f.equip( target, true );
    target->handleHit( damage );
    REQUIRE( target->health( ) == 14 );
    REQUIRE( target->currentAction( ) == nullptr );
    target->deselectWeapon( );
    target->takeDamage( damage );
    REQUIRE( target->health( ) == 13 ); // blocked shot did not advance the carry
    f.context.setExperimentalChest( false );
    f.equip( target, true );
    target->handleHit( damage );
    REQUIRE( target->health( ) == 13 );
    REQUIRE( target->currentAction( ) == nullptr );
}

TEST_CASE( "Provisional Chest regeneration requires V3 and respects elapsed time", "[kernel][P16]" )
{
    CombatFixture f;
    const int version = GENERATE( -1, 0, 1, 2 );
    const bool model = GENERATE( false, true );
    f.context.setExperimentalChest( model );
    auto* target = f.ped( 1 );
    fs_knl::Mod chest( "Chest", fs_knl::Mod::MOD_CHEST,
                       static_cast<fs_knl::Mod::EModVersion>( std::max( 0, version ) ), 0, "", 0 );
    if ( version >= 0 )
    {
        target->addMod( &chest );
    }
    target->setHealth( 10 );
    fs_knl::CommonAgentBehaviourComponent component( target );
    component.handleBehaviourEvent( { target, fs_knl::Behaviour::kBehvEvtHit, nullptr } );
    const bool eligible = model ? version == 2 : version >= 1;
    REQUIRE( target->chestRegenerationPeriod( ) == (eligible ? 4000u : 0u) );
    component.execute( { 3999, &f.mission, target } );
    REQUIRE( target->health( ) == 10 );
    component.execute( { 2, &f.mission, target } );
    REQUIRE( target->health( ) == (eligible ? 11 : 10) );
    if ( model && eligible )
    {
        component.execute( { 8000, &f.mission, target } );
        REQUIRE( target->health( ) == 13 );
        component.handleBehaviourEvent( { target, fs_knl::Behaviour::kBehvEvtHit, nullptr } );
        component.execute( { 3999, &f.mission, target } );
        REQUIRE( target->health( ) == 13 );
        component.execute( { 1, &f.mission, target } );
        REQUIRE( target->health( ) == 14 );
        component.execute( { 100000, &f.mission, target } );
        REQUIRE( target->health( ) == 16 );
    }
    target->setHealth( 0 );
    component.execute( { 100000, &f.mission, target } );
    REQUIRE( target->isDead( ) );
}
