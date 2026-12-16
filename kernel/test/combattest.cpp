#include "fs-kernel/model/vehicle.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <set>
#include <tuple>

#include "fs-engine/appcontext.h"
#include "fs-engine/gfx/animationmanager.h"
#include "fs-engine/sound/soundmanager.h"
#include "fs-kernel/mgr/missionmanager.h"
#include "fs-kernel/model/map.h"
#include "fs-kernel/model/mission.h"
#include "fs-kernel/model/ped.h"
#include "fs-kernel/model/shot.h"
#include "fs-kernel/model/objectivedesc.h"
#include "fs-utils/log/log.h"
#include "menus/squadselection.h"

namespace {
class CombatMap : public fs_knl::Map {
public:
    CombatMap(fs_eng::TileManager* manager, fs_eng::Tile* tile) : Map(manager, 1) {
        max_x_ = max_y_ = 8; max_z_ = 3;
        map_width_ = map_height_ = 512;
        a_tiles_ = new fs_eng::Tile*[8 * 8 * 3];
        std::fill_n(a_tiles_, 8 * 8 * 3, tile);
    }
};

class CombatPlayer : public fs_eng::AnimationPlayer {
public:
    uint8_t frame() const { return frame_; }
};

class CombatPed : public fs_knl::PedInstance {
public:
    CombatPed(uint16_t id, bool ours, PedType type, fs_knl::Map* map) : PedInstance(id, map, type, ours, 128) {
        animationPlayer_ = std::make_unique<CombatPlayer>();
        setAnimations(type == kPedTypeAgent ? 1 : 2);
        setStartHealth(100, true);
        setSize(32, 32, 96);
        goToState(pa_smStanding);
    }
    uint16_t animation() const { return animationPlayer_->currentAnimationId(); }
    uint8_t frame() const { return static_cast<CombatPlayer*>(animationPlayer_.get())->frame(); }
    void advance(uint32_t elapsed) {
        if (animationPlayer_->handleTick(elapsed)) handleAnimationEnded();
    }
    void persuadedForTest(fs_knl::PedInstance* owner) {
        setDescStateMasks(pd_smControlled); setNewOwner(owner);
    }
};

// Movement without pathfinding, to exercise shooting's real suspend/resume path.
class CombatWalk : public fs_knl::MovementAction {
public:
    CombatWalk() : MovementAction(kActTypeWalk) { targetState_ = fs_knl::PedInstance::pa_smWalking; }
    bool suspend(fs_knl::PedInstance* ped) override {
        ped->stop(); return MovementAction::suspend(ped);
    }
protected:
    bool doExecute(uint32_t, fs_knl::Mission*, fs_knl::PedInstance* ped) override {
        ped->setSpeedToMax(); return true;
    }
};

class CombatMission : public fs_knl::Mission
{
public:
    using Mission::Mission;

    // Ground items belong to the fixture even after an inventory exchange.
    ~CombatMission( )
    {
        weaponsOnGround_.clear( );
    }
};

struct CombatScene {
    fs_eng::AppContext context;
    fs_eng::AnimationManager animations;
    fs_knl::MissionManager missions{nullptr};
    fs_eng::SoundManager sound;
    fs_eng::TileManager tiles;
    fs_eng::Tile emptyTile{0, false, fs_eng::Tile::kNone, Point2D{}};
    CombatMap map{&tiles, &emptyTile};
    CombatMission mission{LevelData::MapInfos{}, &map};

    CombatScene() {
        context.setFlyingBullets(false); // Legacy hitscan fixture; P61 cases enable flight explicitly.
        animations.addFrameElement(fs_eng::GameSpriteFrameElement{});
        fs_eng::GameSpriteFrame frame{};
        frame.nextFrame = 1; animations.addFrame(frame);
        frame.nextFrame = 0; animations.addFrame(frame);
        for (int i = 0; i < 2000; ++i) animations.addFramesAnimation(0);
        sound.initialize(nullptr, true, false);
        mission.mmax_m_xy = 8 * 8;
        mission.mtsurfaces_ = static_cast<uint8_t*>(std::calloc(8 * 8 * 3, 1));
        REQUIRE(mission.mtsurfaces_ != nullptr);
        mission.stats()->init(2);
    }
    CombatPed* add(uint16_t id, bool ours, int x, int y,
                   fs_knl::PedInstance::PedType type = fs_knl::PedInstance::kPedTypeAgent) {
        auto* ped = new CombatPed(id, ours, type, &map);
        ped->setPosition(x, y, 1, 128, 128, 0);
        mission.addPed(ped);
        return ped;
    }
    void navigation() {
        mission.mdpoints_ = static_cast<fs_knl::floodPointDesc*>(std::calloc(8*8*3, sizeof(fs_knl::floodPointDesc)));
        mission.mdpoints_cp_ = static_cast<fs_knl::floodPointDesc*>(std::calloc(8*8*3, sizeof(fs_knl::floodPointDesc)));
        REQUIRE(mission.mdpoints_); REQUIRE(mission.mdpoints_cp_);
        for (int z=0; z<3; ++z) for (int y=0; y<8; ++y) for (int x=0; x<8; ++x) {
            auto& node=mission.mdpoints_[x+y*8+z*64];
            node.bfNodeDesc=fs_knl::m_fdNonWalkable;
            if (z!=1 || x==0 || y==0 || x==7 || y==7) continue;
            node.bfNodeDesc=fs_knl::m_fdWalkable | fs_knl::m_fdSafeWalk;
            constexpr int dx[]={0,1,1,1,0,-1,-1,-1};
            constexpr int dy[]={1,1,0,-1,-1,-1,0,1};
            for (int d=0; d<8; ++d)
                if (x+dx[d]>0 && x+dx[d]<7 && y+dy[d]>0 && y+dy[d]<7)
                    node.dirm |= static_cast<uint8_t>(1<<d);
        }
    }
};

ConfigFile weaponConfig() {
    return ConfigFile((std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()
                       / "data/ref/weapons.dat").string());
}

fs_knl::DamageToInflict bulletDamage(fs_knl::WeaponInstance* gun, CombatPed* shooter, CombatPed* target) {
    fs_knl::DamageToInflict damage{};
    damage.dtype = gun->dmgType();
    damage.dvalue = gun->getClass()->damagePerShot();
    damage.pWeapon = gun;
    damage.d_owner = shooter;
    damage.originLocW = fs_knl::WorldPoint(shooter->position());
    damage.originLocW.z += 48;
    damage.aimedLocW = fs_knl::WorldPoint(target->position());
    damage.aimedLocW.z += 48;
    return damage;
}
}



TEST_CASE("Optional bullet flight delays contact, consumes ammo at fire and pauses", "[kernel][combat][P61]") {
    CombatScene scene;
    const bool flying = GENERATE(false, true);
    const bool ours = GENERATE(false, true);
    scene.context.setFlyingBullets(flying);
    scene.context.setExperimentalIPA(false);
    auto config = weaponConfig(); fs_knl::Weapon pistol(fs_knl::Weapon::Pistol, config);
    fs_knl::WeaponInstance gun(&pistol, 10, &scene.map, 10);
    auto* shooter = scene.add(1, ours, 1, 3);
    auto* target = scene.add(2, !ours, 5, 3);
    gun.setOwner(shooter); shooter->addWeapon(&gun);
    auto damage = bulletDamage(&gun, shooter, target);
    gun.fire(&scene.mission, damage, 0);
    REQUIRE(gun.ammoRemaining() == 9);
    REQUIRE(scene.mission.stats()->nbOfShots() == (ours ? 1 : 0));
    REQUIRE(scene.mission.numProjectiles() == (flying ? 1 : 0));
    REQUIRE((target->currentAction() == nullptr) == flying);
    if (!flying) return;
    scene.mission.handleTick(0, 0); // Same-tick creation must not borrow the preceding frame's dt.
    const auto start = scene.mission.sfxObjects(0)->position();
    scene.mission.handleTick(0, 0);
    REQUIRE(scene.mission.sfxObjects(0)->position().equals(start));
    scene.mission.handleTick(33, 33);
    REQUIRE(target->currentAction() == nullptr);
    REQUIRE(fs_knl::WorldPoint(scene.mission.sfxObjects(0)->position()).x > damage.originLocW.x);
    gun.setOwner(nullptr); // Flight and hit statistics must not depend on current gun ownership.
    scene.mission.handleTick(66, 33);
    REQUIRE(target->currentAction() != nullptr);
    REQUIRE(scene.mission.numProjectiles() == 0);
    if (ours) REQUIRE(scene.mission.stats()->precision() == 100);
}

TEST_CASE("Shot readiness follows single and automatic firing cycles", "[kernel][combat][P104]") {
    CombatScene scene;
    const bool automatic=GENERATE(false,true);
    auto config=weaponConfig();
    fs_knl::Weapon weapon(automatic ? fs_knl::Weapon::Uzi : fs_knl::Weapon::Pistol,config);
    fs_knl::WeaponInstance gun(&weapon,1,&scene.map,100);
    auto* shooter=scene.add(1,true,1,3);
    auto* target=scene.add(2,false,5,3);
    gun.setOwner(shooter);shooter->addWeapon(&gun);shooter->selectWeapon(&gun);
    REQUIRE(shooter->shotReadiness()==1.0);
    shooter->addActionShootAt(fs_knl::WorldPoint(target->position()));
    shooter->executeUseWeaponAction(1,&scene.mission);
    REQUIRE(shooter->shotReadiness()==0.0);
    shooter->executeUseWeaponAction(0,&scene.mission);
    REQUIRE(shooter->shotReadiness()==0.0);
    if (automatic) {
        const int half=weapon.fireRate()/2;
        shooter->executeUseWeaponAction(half,&scene.mission);
        REQUIRE(shooter->shotReadiness()>0.0);
        REQUIRE(shooter->shotReadiness()<1.0);
        shooter->executeUseWeaponAction(weapon.fireRate()-half+1,&scene.mission);
        REQUIRE(shooter->shotReadiness()==0.0); // Next automatic discharge resets the ring.
        shooter->stopShooting();
    } else {
        shooter->executeUseWeaponAction(100,&scene.mission);
        REQUIRE(shooter->shotReadiness()>0.0);
        REQUIRE(shooter->shotReadiness()<1.0);
        shooter->advance(shooter->shootAnimationDuration(&gun));
        shooter->executeUseWeaponAction(1,&scene.mission);
    }
    const double before=shooter->shotReadiness();
    shooter->executeUseWeaponAction(shooter->getTimeBetweenShoots(&gun)/2,&scene.mission);
    REQUIRE(shooter->shotReadiness()>before);
    REQUIRE(shooter->shotReadiness()<1.0);
    const double paused=shooter->shotReadiness();
    shooter->executeUseWeaponAction(0,&scene.mission);
    REQUIRE(shooter->shotReadiness()==paused);
    shooter->executeUseWeaponAction(shooter->getTimeBetweenShoots(&gun)+1,&scene.mission);
    REQUIRE(shooter->shotReadiness()==1.0);
}

TEST_CASE("Team shots pass protected allies but stop on enemies and terrain", "[kernel][combat][P105]") {
    CombatScene scene;
    const bool flying=GENERATE(false,true);
    const bool ff=GENERATE(false,true);
    const bool persuaded=GENERATE(false,true);
    const bool wall=GENERATE(false,true);
    const auto type=GENERATE(fs_knl::Weapon::Pistol,fs_knl::Weapon::Laser);
    scene.context.setFriendlyFire(ff);scene.context.setFlyingBullets(flying);
    auto config=weaponConfig();fs_knl::Weapon weapon(type,config);
    fs_knl::WeaponInstance gun(&weapon,1,&scene.map,100);
    auto* shooter=scene.add(1,true,1,3);
    auto* ally=scene.add(2,!persuaded,3,3);
    if (persuaded) ally->persuadedForTest(shooter);
    auto* target=scene.add(3,false,5,3);
    gun.setOwner(shooter);shooter->addWeapon(&gun);
    if (wall) scene.mission.mtsurfaces_[4+3*8+64]=0x0A;
    auto damage=bulletDamage(&gun,shooter,target);
    // Fix dispersion to zero so this case only tests collision policy.
    if (flying) {
        fs_knl::BulletShot shot(&scene.mission,damage);
        shot.animate(0,&scene.mission);shot.animate(1000,&scene.mission);
    } else {
        fs_knl::ShootableMapObject* hit=nullptr;
        auto end=damage.aimedLocW;
        scene.mission.checkIfBlockersInShootingLine(damage.originLocW,&hit,&end,true,false,weapon.range(),nullptr,shooter);
        REQUIRE(hit==(ff ? ally : wall ? nullptr : target));
        return;
    }
    REQUIRE((ally->currentAction()!=nullptr)==ff);
    REQUIRE((target->currentAction()!=nullptr)==(!ff && !wall));
}

TEST_CASE("Fast bullets sweep walls and moving blockers, shield and allegiance at contact", "[kernel][combat][P61]") {
    CombatScene scene;
    auto config = weaponConfig(); fs_knl::Weapon pistol(fs_knl::Weapon::Pistol, config);
    fs_knl::WeaponInstance gun(&pistol, 10, &scene.map, 10);
    auto* shooter = scene.add(1, true, 1, 3);
    auto* target = scene.add(2, false, 5, 3);
    gun.setOwner(shooter); shooter->addWeapon(&gun);
    auto damage = bulletDamage(&gun, shooter, target);
    fs_knl::BulletShot bullet(&scene.mission, damage);
    bullet.animate(0, &scene.mission);
    bool targetHit = true;
    CombatPed* blocker = nullptr;
    bool blockerHit = false;
    SECTION("full step contacts the target") {}
    SECTION("wall stops even a one-second step") {
        scene.mission.mtsurfaces_[3 + 3*8 + 64] = 0x0A; targetHit = false;
    }
    SECTION("target moves out of the fixed trajectory") {
        target->setPosition(5, 4, 1, 128, 128, 0); targetHit = false;
    }
    SECTION("another enemy enters the trajectory") {
        blocker = scene.add(3, false, 3, 3); targetHit = false; blockerHit = true;
    }
    SECTION("protected ally lets the shot through") {
        blocker = scene.add(3, true, 3, 3);
    }
    SECTION("friendly fire allows contact damage") {
        scene.context.setFriendlyFire(true);
        blocker = scene.add(3, true, 3, 3); targetHit = false; blockerHit = true;
    }
    SECTION("shield activated during flight") {
        target->setEnergyActivated(true); targetHit = false;
    }
    SECTION("dead shooter and transferred gun retain the launch allegiance") {
        shooter->setHealth(0); gun.setOwner(target);
        blocker = scene.add(3, true, 3, 3);
    }
    bullet.animate(1000, &scene.mission);
    REQUIRE(bullet.isLifeOver());
    REQUIRE((target->currentAction() != nullptr) == targetHit);
    if (blocker) REQUIRE((blocker->currentAction() != nullptr) == blockerHit);
    // A terminal streak expires in simulation time, independent of sprite animations.
    auto* trace = scene.mission.sfxObjects(0);
    trace->animate(0); REQUIRE_FALSE(trace->sfxLifeOver());
    trace->animate(40); REQUIRE_FALSE(trace->bulletTraceVisible());
    trace->animate(80); REQUIRE(trace->sfxLifeOver());
}

TEST_CASE("Bullet zero length and map boundaries finish safely", "[kernel][combat][P61]") {
    CombatScene scene;
    auto config = weaponConfig(); fs_knl::Weapon pistol(fs_knl::Weapon::Pistol, config);
    fs_knl::WeaponInstance gun(&pistol, 10, &scene.map, 10);
    auto* shooter = scene.add(1, true, 1, 3);
    gun.setOwner(shooter); shooter->addWeapon(&gun);
    auto damage = bulletDamage(&gun, shooter, shooter);
    SECTION("zero") {}
    SECTION("negative x") { damage.aimedLocW.x = -10000; }
    SECTION("positive x") { damage.aimedLocW.x = 10000; }
    SECTION("negative z") { damage.aimedLocW.z = -10000; }
    fs_knl::BulletShot bullet(&scene.mission, damage);
    bullet.animate(0, &scene.mission);
    bullet.animate(1000, &scene.mission);
    REQUIRE(bullet.isLifeOver());
    REQUIRE(shooter->currentAction() == nullptr);
    const fs_knl::WorldPoint end(scene.mission.sfxObjects(0)->position());
    REQUIRE(end.x >= 0); REQUIRE(end.x < 8*256);
    REQUIRE(end.z >= 0); REQUIRE(end.z <= 256);
}

TEST_CASE("Shotgun contacts in one tick retain damage and one recoil per target", "[kernel][combat][P61]") {
    CombatScene scene;
    scene.context.setFlyingBullets(true);
    scene.context.setExperimentalIPA(false);
    auto config = weaponConfig();
    config.add("weapon.3.shotangle", 0.0); // Isolate pellet aggregation from random spread.
    fs_knl::Weapon shotgun(fs_knl::Weapon::Shotgun, config);
    fs_knl::WeaponInstance gun(&shotgun, 10, &scene.map, 10);
    auto* shooter = scene.add(1, true, 1, 3);
    auto* target = scene.add(2, false, 4, 3);
    gun.setOwner(shooter); shooter->addWeapon(&gun);
    auto damage = bulletDamage(&gun, shooter, target);
    gun.fire(&scene.mission, damage, 0);
    REQUIRE(scene.mission.numProjectiles() == shotgun.impactsPerAmmo());
    scene.mission.handleTick(0, 0);
    scene.mission.handleTick(100, 100);
    REQUIRE(scene.mission.numProjectiles() == 0);
    REQUIRE(target->currentAction() != nullptr);
    target->executeAction(1, &scene.mission);
    target->advance(1000);
    target->executeAction(1, &scene.mission);
    REQUIRE(target->health() == 100 - shotgun.impactsPerAmmo() * shotgun.damagePerShot());
    REQUIRE(target->currentAction() == nullptr);
    REQUIRE(scene.mission.stats()->precision() == 100);
}

TEST_CASE("Recoil retains launch allegiance for delayed damage", "[kernel][combat][P61][friendly-fire]") {
    class InspectRecoil : public fs_knl::RecoilHitAction {
    public:
        using RecoilHitAction::RecoilHitAction;
        const fs_knl::DamageToInflict& damage() const { return damage_; }
    };
    CombatScene scene;
    const bool player = GENERATE(false, true);
    auto* shooter = scene.add(1, !player, 1, 3); // Owner faction has changed since launch.
    fs_knl::DamageToInflict damage{};
    damage.d_owner = shooter; damage.playerOrigin = player;
    InspectRecoil reaction(damage);
    REQUIRE(reaction.damage().isFromPlayerTeam() == player);
}

TEST_CASE("Every bullet weapon snapshots its own speed, trace length and brightness", "[kernel][combat][P61]") {
    CombatScene scene;
    const auto type = GENERATE(fs_knl::Weapon::Pistol, fs_knl::Weapon::Shotgun,
        fs_knl::Weapon::Uzi, fs_knl::Weapon::Minigun, fs_knl::Weapon::LongRange, fs_knl::Weapon::Laser);
    const int id = static_cast<int>(type);
    scene.context.setBulletProfile(id, {30, 100, 50});
    auto config = weaponConfig(); fs_knl::Weapon weapon(type, config);
    fs_knl::WeaponInstance gun(&weapon, 10, &scene.map, 10);
    auto* shooter = scene.add(1, true, 1, 3);
    auto* target = scene.add(2, false, 6, 3);
    gun.setOwner(shooter); shooter->addWeapon(&gun);
    auto damage = bulletDamage(&gun, shooter, target);
    fs_knl::BulletShot slower(&scene.mission, damage);
    scene.context.setBulletProfile(id, {60, 25, 100});
    fs_knl::BulletShot faster(&scene.mission, damage);
    slower.animate(0, &scene.mission); faster.animate(0, &scene.mission);
    slower.animate(50, &scene.mission); faster.animate(50, &scene.mission);
    auto* slowTrace = scene.mission.sfxObjects(0);
    auto* fastTrace = scene.mission.sfxObjects(1);
    REQUIRE(fs_knl::WorldPoint(slowTrace->position()).x - damage.originLocW.x == 384);
    REQUIRE(fs_knl::WorldPoint(fastTrace->position()).x - damage.originLocW.x == 768);
    REQUIRE(slowTrace->bulletTail().x == -32);
    REQUIRE(fastTrace->bulletTail().x == -8);
    REQUIRE(slowTrace->bulletIntensity() == 50);
    REQUIRE(fastTrace->bulletIntensity() == 100);
    REQUIRE_FALSE(slower.isLifeOver()); REQUIRE_FALSE(faster.isLifeOver());
    // Hiding the trace must not alter contacts or damage.
    scene.context.setBulletProfile(id, {60, 0, 0});
    fs_knl::BulletShot invisible(&scene.mission, damage);
    invisible.animate(0, &scene.mission); invisible.animate(1000, &scene.mission);
    REQUIRE(invisible.isLifeOver());
    if (weapon.range() >= 1280) REQUIRE(target->currentAction() != nullptr);
}

TEST_CASE("Laser bolt flies at its own speed while retaining laser hits and blockers", "[kernel][combat][P61][laser]") {
    CombatScene scene;
    const bool flying=GENERATE(false,true);
    const int mode=GENERATE(0,1,2,3); // clear, wall, protected ally, active shield
    scene.context.setFlyingBullets(flying);
    scene.context.setExperimentalIPA(false);
    auto config=weaponConfig();fs_knl::Weapon laser(fs_knl::Weapon::Laser,config);
    fs_knl::WeaponInstance gun(&laser,10,&scene.map,10);
    auto* shooter=scene.add(1,true,1,3);
    auto* target=scene.add(2,false,5,3);
    CombatPed* ally=nullptr;
    if (mode==1) scene.mission.mtsurfaces_[3+3*8+64]=0x0A;
    if (mode==2) ally=scene.add(3,true,3,3);
    if (mode==3) target->setEnergyActivated(true);
    gun.setOwner(shooter);shooter->addWeapon(&gun);
    auto damage=bulletDamage(&gun,shooter,target);
    REQUIRE(damage.dtype==fs_knl::kDmgTypeLaser);
    gun.fire(&scene.mission,damage,0);
    REQUIRE(gun.ammoRemaining()==10-laser.ammoPerShot());
    REQUIRE(scene.mission.numProjectiles()==(flying ? 1 : 0));
    const bool targetHit=mode!=1; // P105: protected ally lets both hitscan and bolt through.
    if (flying) {
        REQUIRE(target->currentAction()==nullptr);
        auto* trace=scene.mission.sfxObjects(0);
        REQUIRE(trace->isLaserTrace());
        scene.mission.handleTick(0,0);
        scene.mission.handleTick(20,20);
        if (targetHit) {
            REQUIRE(target->currentAction()==nullptr);
            REQUIRE(fs_knl::WorldPoint(trace->position()).x-damage.originLocW.x==460); // 90 tiles/s
            REQUIRE(std::abs(trace->bulletTail().x)>8); // Captured 200% trail, clipped to traveled distance.
        }
        scene.mission.handleTick(66,46);
        REQUIRE(scene.mission.numProjectiles()==0);
    }
    REQUIRE((target->currentAction()!=nullptr)==targetHit);
    if (ally) REQUIRE(ally->currentAction()==nullptr);
    if (targetHit) {
        target->executeAction(1,&scene.mission);
        REQUIRE(target->isState(fs_knl::PedInstance::pa_smHitByLaser));
        target->advance(1000);target->executeAction(1,&scene.mission);
        REQUIRE(target->health()==100-laser.damagePerShot());
    }
}

TEST_CASE("DOS scenario endings are global and preserve the first result", "[kernel][P66]") {
    CombatScene scene;
    auto* actor = scene.add(1,false,3,3);
    const bool success = GENERATE(false,true);
    fs_knl::ScriptMissionEndAction end(success), opposite(!success);
    end.execute(0,&scene.mission,actor);
    REQUIRE(scene.mission.isRunning());
    end.execute(33,&scene.mission,actor);
    REQUIRE(scene.mission.completed() == success);
    REQUIRE(scene.mission.failed() == !success);
    auto* pending = new fs_knl::ObjAssassinate(actor);
    scene.mission.addObjective(pending);
    opposite.execute(33,&scene.mission,actor);
    scene.mission.checkObjectives();
    REQUIRE(pending->status == fs_knl::kNotStarted);
    REQUIRE(scene.mission.completed() == success);
    REQUIRE(scene.mission.failed() == !success);
}

TEST_CASE("DOS leave vehicle removes passenger and driver consistently", "[kernel][P66]") {
    CombatScene scene;
    auto* actor = scene.add(1,false,3,3);
    fs_knl::GenericCar car(7,fs_knl::Vehicle::kVehicleTypeRegularCar,&scene.map,100);
    car.setPosition(4,4,1,64,64,0);
    car.addPassenger(actor);
    fs_knl::ScriptLeaveVehicleAction leave;
    leave.execute(0,&scene.mission,actor);
    REQUIRE(car.containsPed(actor));
    leave.execute(33,&scene.mission,actor);
    REQUIRE_FALSE(car.containsPed(actor));
    REQUIRE(actor->inVehicle() == nullptr);
    REQUIRE(actor->isDrawable());
    REQUIRE(actor->position().equals(car.position()));
}

TEST_CASE("DOS trigger uses phased cells and height", "[kernel][P66]") {
    CombatScene scene;
    auto* actor = scene.add(1,false,1,1,fs_knl::PedInstance::kPedTypeCivilian);
    auto* target = scene.add(2,false,5,5); // category agent, not necessarily our squad
    bool matches = true;
    SECTION("inside") {}
    SECTION("outside columns") { target->setPosition(7,5,1,128,128,0); matches=false; }
    SECTION("outside rows") { target->setPosition(5,1,1,128,128,0); matches=false; }
    SECTION("different height") { target->setPosition(5,5,2,128,128,0); matches=false; }
    SECTION("hidden") { target->setDrawable(false); matches=false; }
    SECTION("dead") { target->setHealth(0); matches=false; }
    fs_knl::ScriptGridTriggerAction trigger(2,2,128);
    trigger.execute(0,&scene.mission,actor);
    REQUIRE_FALSE(trigger.isFinished());
    for (int i=0;i<7;++i) trigger.execute(33,&scene.mission,actor);
    REQUIRE(trigger.isFinished() == matches);
    trigger.reset();
    REQUIRE_FALSE(trigger.isFinished());
}

TEST_CASE("Imported protection waits for script instead of empty action queue", "[kernel][P66]") {
    CombatScene scene;
    scene.mission.getSquad()->setMember(0,scene.add(0,true,1,1));
    auto* actor = scene.add(1,false,3,3,fs_knl::PedInstance::kPedTypeCivilian);
    fs_knl::ObjProtect objective(actor,true);
    objective.start();
    objective.evaluate(&scene.mission);
    REQUIRE_FALSE(objective.isTerminated());
    actor->setHealth(0);
    objective.evaluate(&scene.mission);
    REQUIRE(objective.status == fs_knl::kFailed);
}

TEST_CASE("DOS evacuation uses XY boundary and acquired item owner", "[kernel][P66]") {
    CombatScene scene;
    auto* actor = scene.add(1,true,5,3);
    scene.mission.getSquad()->setMember(0,actor);
    auto config=weaponConfig(); fs_knl::Weapon pistol(fs_knl::Weapon::Pistol,config);
    fs_knl::WeaponInstance item(&pistol,1,&scene.map,10);
    item.setPosition(0,0,1,0,0,0);
    std::vector<fs_knl::PedInstance*> people;
    std::vector<fs_knl::WeaponInstance*> items{&item};
    fs_knl::ObjEvacuate objective(640,896,0,people,items);
    objective.start();
    objective.evaluate(&scene.mission);
    REQUIRE_FALSE(objective.isTerminated()); // equipment left outside, agent at 768 XY
    item.setOwner(actor);
    actor->setPosition(5,3,2,129,128,0); // 769 XY, height ignored
    objective.evaluate(&scene.mission);
    REQUIRE_FALSE(objective.isTerminated());
    actor->setPosition(5,3,2,128,128,0);
    objective.evaluate(&scene.mission);
    REQUIRE(objective.status == fs_knl::kCompleted);
}

TEST_CASE("Self destruct requires Chest V2 or V3 and targets only the active agent", "[kernel][P55]") {
    CombatScene scene;
    scene.mission.mdpoints_=static_cast<fs_knl::floodPointDesc*>(std::calloc(8*8*3,sizeof(fs_knl::floodPointDesc)));
    REQUIRE(scene.mission.mdpoints_!=nullptr);
    const int version=GENERATE(-1,0,1,2);
    const bool insideVehicle=GENERATE(false,true);
    fs_knl::Mod chest("Chest",fs_knl::Mod::MOD_CHEST,static_cast<fs_knl::Mod::EModVersion>(std::max(0,version)),0,"",0);
    auto* active=scene.add(27,true,1,2);
    auto* other=scene.add(93,true,6,6); // beyond the blast radius
    if(version>=0) active->addMod(&chest);
    scene.mission.getSquad()->setMember(0,active); scene.mission.getSquad()->setMember(2,other);
    SquadSelection selection; selection.setSquad(scene.mission.getSquad()); selection.selectAllAgents(true);
    REQUIRE_FALSE(selection.selfDestructActive(nullptr));
    fs_knl::GenericCar car(45,1,&scene.map,128);
    if(insideVehicle) active->putInVehicle(&car);
    const bool eligible=version>=1;
    REQUIRE(selection.selfDestructActive(&scene.mission)==eligible);
    REQUIRE((active->currentAction()!=nullptr)==eligible);
    REQUIRE(other->currentAction()==nullptr);
    REQUIRE(other->health()==100);
    const auto effects=scene.mission.numSfxObjects();
    REQUIRE_FALSE(selection.selfDestructActive(&scene.mission)); // held Ctrl+D cannot detonate again
    REQUIRE(scene.mission.numSfxObjects()==effects);
    if(eligible) {
        // Accept the synthetic burn timer without requiring navigation/animation assets.
        active->executeAction(1,&scene.mission);
        active->executeAction(1001,&scene.mission);
        REQUIRE(active->isDead()); // owner also dies with HP above normal or while seated
    } else {
        REQUIRE(active->health()==100); REQUIRE(effects==0);
    }
    if(insideVehicle) active->leaveVehicle();
}

TEST_CASE("Hitscan resolves the nearest body immediately", "[kernel][combat]") {
    CombatScene scene;
    // This scenario verifies blockers, not stochastic personal aim dispersion.
    scene.context.setExperimentalIPA(false);
    auto config = weaponConfig();
    fs_knl::Weapon pistol(fs_knl::Weapon::Pistol, config);
    fs_knl::WeaponInstance gun(&pistol, 1, nullptr);
    auto* shooter = scene.add(1, true, 1, 2);
    auto* ally = scene.add(2, true, 3, 2);
    auto* enemy = scene.add(3, false, 5, 2);
    const bool allyOnLine = GENERATE(true, false);
    const bool friendlyFire = GENERATE(false, true);
    scene.context.setFriendlyFire(friendlyFire);
    if (!allyOnLine) ally->setPosition(3, 3, 1, 128, 128, 0);
    gun.setOwner(shooter); shooter->addWeapon(&gun); shooter->selectWeapon(&gun);
    fs_knl::WorldPoint aim(enemy->position());
    const int ammo = gun.ammoRemaining();
    REQUIRE(shooter->addActionShootAt(aim) == fs_knl::ShootAction::kShootActionSingleShoot);
    shooter->executeUseWeaponAction(1, &scene.mission);
    REQUIRE(gun.ammoRemaining() == ammo - pistol.ammoPerShot());
    REQUIRE(scene.mission.numProjectiles() == 0);
    REQUIRE(scene.mission.numSfxObjects() == 1);
    auto* impact = scene.mission.sfxObjects(0);
    REQUIRE_FALSE(impact->sfxLifeOver());
    impact->animate(250);
    REQUIRE(impact->sfxLifeOver()); // effect was actually started and completes
    auto* victim = allyOnLine && friendlyFire ? ally : enemy;
    auto* untouched = victim==ally ? enemy : ally;
    REQUIRE(victim->currentAction() != nullptr); // hit chosen now, no flight delay
    REQUIRE(untouched->currentAction() == nullptr);
    REQUIRE(shooter->currentAction() == nullptr); // shooter excluded from blockers
    victim->executeAction(1, &scene.mission);
    victim->advance(334); // 2 recoil frames at 6 FPS; HP application follows recoil
    victim->executeAction(1, &scene.mission);
    REQUIRE(victim->health() == 100 - pistol.damagePerShot());
    REQUIRE(untouched->health() == 100);
    REQUIRE(shooter->health() == 100);

}

TEST_CASE("Automatic bullet weapons scatter every shot with and without IPA", "[kernel][combat][P96]") {
    CombatScene scene;
    const bool ipa = GENERATE(false, true);
    const auto actor = GENERATE(fs_knl::PedInstance::kPedTypeAgent, fs_knl::PedInstance::kPedTypePolice);
    const auto type = GENERATE(fs_knl::Weapon::Uzi, fs_knl::Weapon::Minigun);
    scene.context.setExperimentalIPA(ipa);
    auto config = weaponConfig();
    fs_knl::Weapon weapon(type, config);
    fs_knl::WeaponInstance gun(&weapon, 1, nullptr);
    auto* shooter = scene.add(1, actor == fs_knl::PedInstance::kPedTypeAgent, 1, 3, actor);
    gun.setOwner(shooter); shooter->addWeapon(&gun);
    REQUIRE(shooter->shotSpreadAngle(&weapon) > 0.0);

    fs_knl::DamageToInflict damage{};
    damage.dtype = fs_knl::kDmgTypeBullet;
    damage.d_owner = shooter;
    damage.pWeapon = &gun;
    damage.originLocW = fs_knl::WorldPoint(shooter->position());
    damage.originLocW.z += 48;
    damage.aimedLocW = damage.originLocW;
    damage.aimedLocW.x += 1024;
    std::set<std::tuple<int,int,int>> impacts;
    for (int shot = 0; shot < 48; ++shot) {
        fs_knl::InstantImpactShot(damage).inflictDamage(&scene.mission);
        REQUIRE(scene.mission.numProjectiles() == 0);
        REQUIRE(scene.mission.numSfxObjects() == shot + 1);
        const fs_knl::WorldPoint impact(scene.mission.sfxObjects(shot)->position());
        impacts.emplace(impact.x, impact.y, impact.z);
    }
    REQUIRE(impacts.size() > 12);
    // Disabled IPA still leaves unrelated single-impact weapons precise.
    scene.context.setExperimentalIPA(false);
    fs_knl::Weapon pistol(fs_knl::Weapon::Pistol, config);
    fs_knl::Weapon laser(fs_knl::Weapon::Laser, config);
    REQUIRE(shooter->shotSpreadAngle(&pistol) == 0.0);
    REQUIRE(shooter->shotSpreadAngle(&laser) == 0.0);
}

TEST_CASE("Player and AI shots run their animations", "[kernel][combat][animation]") {
    const bool automatic = GENERATE(false, true);
    const int actor = GENERATE(0, 1, 2); // player agent, enemy agent, police
    const bool moving = GENERATE(false, true);
    CombatScene scene;
    auto config = weaponConfig();
    fs_knl::Weapon weapon(automatic ? fs_knl::Weapon::Uzi : fs_knl::Weapon::Pistol, config);
    fs_knl::WeaponInstance gun(&weapon, 1, nullptr);
    fs_knl::WeaponInstance targetGun(&weapon, 2, nullptr);
    auto* shooter = scene.add(1, actor == 0, 1, 2,
        actor == 2 ? fs_knl::PedInstance::kPedTypePolice : fs_knl::PedInstance::kPedTypeAgent);
    auto* target = scene.add(2, actor != 0, 5, 2);
    if (actor == 2) { // police only fire at a visibly armed target
        targetGun.setOwner(target); target->addWeapon(&targetGun); target->selectWeapon(&targetGun);
    }
    gun.setOwner(shooter); shooter->addWeapon(&gun); shooter->selectWeapon(&gun);
    const auto idle = shooter->animation();
    if (moving) {
        shooter->addMovementAction(new CombatWalk, false);
        shooter->executeAction(1, &scene.mission);
        shooter->playStandOrWalkAnimation();
        REQUIRE(shooter->isMoving());
    }
    const int ammo = gun.ammoRemaining();
    fs_knl::FireWeaponAction aiShot(target);
    if (actor == 0) {
        fs_knl::WorldPoint aim(target->position());
        REQUIRE(shooter->addActionShootAt(aim) != fs_knl::ShootAction::kShootActionNotAdded);
    } else {
        aiShot.execute(1, &scene.mission, shooter);
    }
    REQUIRE(shooter->isUsingWeapon());
    shooter->executeUseWeaponAction(1, &scene.mission);
    const auto shooting = shooter->animation();
    REQUIRE(shooting != idle);
    REQUIRE(shooter->isState(fs_knl::PedInstance::pa_smFiring));
    REQUIRE_FALSE(shooter->isMoving());
    REQUIRE(gun.ammoRemaining() == ammo - weapon.ammoPerShot());
    shooter->advance(125);
    REQUIRE(shooter->frame() == 1);
    if (automatic) {
        shooter->executeUseWeaponAction(weapon.fireRate() + 1, &scene.mission);
        REQUIRE(shooter->animation() == shooting);
        REQUIRE(shooter->frame() == 1); // burst must not rewind each shot
        REQUIRE(gun.ammoRemaining() == ammo - 2 * weapon.ammoPerShot());
        shooter->stopUsingWeapon();
    } else {
        shooter->advance(125);
        shooter->executeUseWeaponAction(1, &scene.mission);
    }
    REQUIRE_FALSE(shooter->isState(fs_knl::PedInstance::pa_smFiring));
    REQUIRE(shooter->animation() == idle);
    if (moving) {
        shooter->executeAction(1, &scene.mission);
        shooter->playStandOrWalkAnimation();
        REQUIRE(shooter->isMoving());
        REQUIRE(shooter->animation() != idle);
    }
}

TEST_CASE("Zero length fire line has no blocker", "[kernel][combat]") {
    CombatScene scene;
    auto* ped = scene.add(1, true, 2, 2);
    fs_knl::WorldPoint start(ped->position()), end(start);
    double distance = 0;
    REQUIRE(scene.mission.checkBlockedByObject(&start, &end, &distance, ped) == nullptr);
    REQUIRE(start.equals(end));
}

TEST_CASE("Pistol ground aim does not impact at the shooter's feet", "[kernel][combat][pistol-origin]") {
    CombatScene scene;
    scene.context.setFriendlyFire(true); // do not mask a real self hit
    scene.context.setExperimentalIPA(GENERATE(false,true));
    auto config = weaponConfig();
    fs_knl::Weapon pistol(fs_knl::Weapon::Pistol, config);
    fs_knl::WeaponInstance gun(&pistol, 1, &scene.map);
    auto* shooter = scene.add(1, true, 1, 2);
    shooter->perception().setAmount(GENERATE(0,50,100));
    gun.setOwner(shooter); shooter->addWeapon(&gun); shooter->selectWeapon(&gun);
    // Solid floor below z=128, empty shooting space above it.
    std::fill_n(scene.mission.mtsurfaces_, 8 * 8, static_cast<uint8_t>(0x0A));
    fs_knl::WorldPoint aim(shooter->position()); aim.x += 1024;
    for (unsigned seed=0; seed<128; ++seed) {
        std::srand(seed);
        gun.reload();
        REQUIRE(shooter->addActionShootAt(aim) == fs_knl::ShootAction::kShootActionSingleShoot);
        const auto before = scene.mission.numSfxObjects();
        shooter->executeUseWeaponAction(1, &scene.mission);
        REQUIRE(scene.mission.numProjectiles() == 0);
        REQUIRE(scene.mission.numSfxObjects() == before+1);
        fs_knl::WorldPoint impact(scene.mission.sfxObjects(before)->position());
        fs_knl::WorldPoint origin(shooter->position());
        const int dx=impact.x-origin.x, dy=impact.y-origin.y;
        INFO("seed=" << seed << " impact distance squared=" << dx*dx+dy*dy);
        REQUIRE(dx*dx+dy*dy > 64*64);
        REQUIRE(shooter->currentAction() == nullptr);
        REQUIRE(shooter->health() == 100);
        shooter->advance(334);
        shooter->executeUseWeaponAction(1, &scene.mission);
        shooter->executeUseWeaponAction(10000, &scene.mission);
        REQUIRE_FALSE(shooter->isUsingWeapon());
    }
}

TEST_CASE("Friendly fire filters only player team weapon damage", "[kernel][combat][friendly-fire]") {
    CombatScene scene;
    const bool enabled = GENERATE(false, true);
    const auto damageType = GENERATE(fs_knl::kDmgTypeBullet, fs_knl::kDmgTypeLaser,
                                    fs_knl::kDmgTypeBurn, fs_knl::kDmgTypeExplosion);
    const int sourceKind = GENERATE(0, 1, 2, 3, 4); // player, enemy, persuaded, none, self
    const bool persuadedVictim = GENERATE(false, true);
    scene.context.setFriendlyFire(enabled);
    auto* leader = scene.add(1, true, 1, 2);
    auto* victim = scene.add(2, !persuadedVictim, 3, 2);
    if (persuadedVictim) victim->handlePersuadedBy(leader);
    auto* attacker = scene.add(3, sourceKind == 0, 5, 2);
    if (sourceKind == 2) attacker->handlePersuadedBy(leader);
    fs_knl::DamageToInflict damage{};
    damage.dtype = damageType; damage.dvalue = 2;
    damage.d_owner = sourceKind == 3 ? nullptr : sourceKind == 4 ? victim : attacker;
    victim->handleHit(damage);
    const bool blocked = !enabled && (sourceKind == 0 || sourceKind == 2);
    REQUIRE((victim->currentAction() == nullptr) == blocked);
    REQUIRE(victim->health() == 100); // decisions occur before delayed reaction/damage
}

TEST_CASE("Explosions retain team attribution after dropping or secondary blasts", "[kernel][combat][friendly-fire]") {
    CombatScene scene;
    const bool enabled = GENERATE(false, true);
    const bool secondary = GENERATE(false, true);
    scene.context.setFriendlyFire(enabled);
    auto* shooter = scene.add(1, true, 1, 2);
    auto* ally = scene.add(2, true, 3, 2);
    auto* enemy = scene.add(3, false, 4, 2);
    auto config = weaponConfig();
    fs_knl::Weapon bombClass(fs_knl::Weapon::TimeBomb, config);
    fs_knl::WeaponInstance bomb(&bombClass, 1, &scene.map);
    bomb.setOwner(shooter);
    bomb.setOwner(nullptr);
    REQUIRE(bomb.playerOrigin());
    fs_knl::WorldPoint location(ally->position());
    if (secondary) {
        // Same explicit attribution path used by a destroyed car and a Gauss projectile.
        fs_knl::Explosion::createExplosion(&scene.mission, nullptr, location, 512, 2, true);
    } else {
        fs_knl::Explosion::createExplosion(&scene.mission, &bomb, location, 512, 2);
    }
    REQUIRE((ally->currentAction() != nullptr) == enabled);
    REQUIRE(enemy->currentAction() != nullptr);
    bomb.setOwner(enemy);
    REQUIRE_FALSE(bomb.playerOrigin()); // transfer does not retain the previous faction
}

TEST_CASE("Recorded hostile projectile stays hostile after weapon transfer", "[kernel][combat][friendly-fire]") {
    CombatScene scene;
    auto config = weaponConfig();
    fs_knl::Weapon weaponClass(fs_knl::Weapon::GaussGun, config);
    fs_knl::WeaponInstance weapon(&weaponClass, 1, &scene.map);
    auto* player = scene.add(1, true, 2, 2);
    weapon.setOwner(player);
    fs_knl::DamageToInflict hostile{};
    hostile.d_owner = &weapon; hostile.playerOrigin = false;
    REQUIRE_FALSE(hostile.isFromPlayerTeam());
    fs_knl::WorldPoint location(player->position());
    // Hostile projectile has a known false snapshot, even if its weapon changes owner.
    fs_knl::Explosion::createExplosion(&scene.mission, &weapon, location, 256, 2, hostile.isFromPlayerTeam());
    REQUIRE(player->currentAction() != nullptr);
    weapon.setOwner(nullptr);
    REQUIRE_NOTHROW(fs_knl::Explosion::createExplosion(&scene.mission, &weapon, location, 256, 2, false));
}

TEST_CASE( "Civilian gunshot stress runs away and expires in simulation time", "[kernel][P91]" )
{
    CombatScene scene;
    scene.navigation( );
    auto* source = scene.add( 1, true, 2, 3 );
    auto* civilian = scene.add( 2, false, 3, 3, fs_knl::PedInstance::kPedTypeCivilian );
    civilian->behaviour( ).addComponent( new fs_knl::CivilianStressComponent( ) );
    civilian->addToDefaultActions( new fs_knl::WalkToDirectionAction( ) );
    civilian->addToDefaultActions( new fs_knl::ResetScriptedAction( fs_knl::Action::kActionDefault ) );
    const int walkingSpeed = civilian->movementSpeedLimit( );
    civilian->behaviour( ).handleBehaviourEvent( fs_knl::Behaviour::kBehvEvtWeaponOut, source );
    REQUIRE_FALSE( civilian->isInPanic( ) ); // A shot, not the weapon-selection event.
    civilian->behaviour( ).handleBehaviourEvent( fs_knl::Behaviour::kBehvEvtGunshot, source );
    REQUIRE( civilian->isInPanic( ) );
    REQUIRE( civilian->movementSpeedLimit( ) == walkingSpeed * 5 / 2 );
    const fs_knl::WorldPoint before( civilian->position( ) );
    for ( int frame = 0; frame < 6; ++frame )
    {
        civilian->executeAction( 33, &scene.mission );
    }
    const fs_knl::WorldPoint after( civilian->position( ) );
    REQUIRE( after.x > before.x );
    REQUIRE( after.y == before.y );
    REQUIRE( civilian->speed( ) == walkingSpeed * 5 / 2 );
    civilian->behaviour( ).execute( 9999, &scene.mission );
    REQUIRE( civilian->isInPanic( ) );
    for ( int frame = 0; frame < 20; ++frame )
    {
        civilian->behaviour( ).execute( 0, &scene.mission );
    }
    REQUIRE( civilian->isInPanic( ) ); // No simulation time passes during a pause.
    SECTION( "expires" )
    {
        civilian->behaviour( ).execute( 1, &scene.mission );
    }
    SECTION( "new shot renews stress and replaces remembered origin" )
    {
        source->setPosition( 5, 3, 1, 128, 128, 0 );
        civilian->behaviour( ).handleBehaviourEvent( fs_knl::Behaviour::kBehvEvtGunshot, source );
        REQUIRE( civilian->direction( ) == 192 );
        source->setHealth( 0 ); // Neither death nor later movement invalidates a stored position.
        civilian->behaviour( ).execute( 9999, &scene.mission );
        REQUIRE( civilian->isInPanic( ) );
        civilian->behaviour( ).execute( 1, &scene.mission );
    }
    REQUIRE_FALSE( civilian->isInPanic( ) );
    REQUIRE( civilian->movementSpeedLimit( ) == walkingSpeed );
    civilian->executeAction( 0, &scene.mission ); // Consume the source-switch action.
    REQUIRE( civilian->isCurrentActionFromSource( fs_knl::Action::kActionDefault ) );
    civilian->executeAction( 33, &scene.mission );
    REQUIRE( civilian->speed( ) == walkingSpeed );
}

TEST_CASE( "Actual shots notify nearby civilians but not immune or distant civilians", "[kernel][P91]" )
{
    CombatScene scene;
    auto config = weaponConfig( );
    fs_knl::Weapon pistol( fs_knl::Weapon::Pistol, config );
    fs_knl::WeaponInstance gun( &pistol, 1, nullptr );
    auto* shooter = scene.add( 1, true, 1, 1 );
    auto* nearby = scene.add( 2, false, 2, 2, fs_knl::PedInstance::kPedTypeCivilian );
    auto* immune = scene.add( 3, false, 2, 3, fs_knl::PedInstance::kPedTypeCivilian );
    auto* distant = scene.add( 4, false, 6, 6, fs_knl::PedInstance::kPedTypeCivilian );
    auto* persuaded = scene.add( 5, false, 2, 4, fs_knl::PedInstance::kPedTypeCivilian );
    for ( auto* ped : { nearby, immune, distant, persuaded } )
    {
        ped->behaviour( ).addComponent( new fs_knl::CivilianStressComponent( ) );
    }
    immune->setPanicImmuned( );
    persuaded->persuadedForTest( shooter );
    gun.setOwner( shooter );
    shooter->addWeapon( &gun );
    shooter->selectWeapon( &gun );
    fs_knl::WorldPoint aim;
    aim.x = 1024;
    aim.y = 384;
    aim.z = 128;
    REQUIRE( shooter->addActionShootAt( aim ) == fs_knl::ShootAction::kShootActionSingleShoot );
    shooter->executeUseWeaponAction( 1, &scene.mission );
    REQUIRE( nearby->isInPanic( ) );
    REQUIRE_FALSE( immune->isInPanic( ) );
    REQUIRE_FALSE( distant->isInPanic( ) );
    REQUIRE_FALSE( persuaded->isInPanic( ) );
    nearby->setPanicImmuned( );
    nearby->behaviour( ).execute( 1, &scene.mission );
    REQUIRE_FALSE( nearby->isInPanic( ) );
}

TEST_CASE( "Civilian stress keeps moving beyond the first flee segment", "[kernel][P91]" )
{
    CombatScene scene;
    scene.navigation( );
    auto* source = scene.add( 1, true, 1, 3 );
    auto* civilian = scene.add( 2, false, 2, 3, fs_knl::PedInstance::kPedTypeCivilian );
    civilian->behaviour( ).addComponent( new fs_knl::CivilianStressComponent( ) );
    civilian->behaviour( ).handleBehaviourEvent( fs_knl::Behaviour::kBehvEvtGunshot, source );
    const int initialX = fs_knl::WorldPoint( civilian->position( ) ).x;
    for ( int frame = 0; frame < 90; ++frame )
    {
        civilian->behaviour( ).execute( 33, &scene.mission );
        civilian->executeAction( 33, &scene.mission );
    }
    REQUIRE( civilian->isInPanic( ) );
    REQUIRE( fs_knl::WorldPoint( civilian->position( ) ).x > initialX + 500 );
    REQUIRE( civilian->direction( ) == 64 );
}

TEST_CASE( "Legacy weapon panic also moves away from the armed person", "[kernel][P91]" )
{
    CombatScene scene;
    scene.navigation( );
    auto* source = scene.add( 1, true, 2, 3 );
    auto* civilian = scene.add( 2, false, 3, 3, fs_knl::PedInstance::kPedTypeCivilian );
    civilian->behaviour( ).addComponent( new fs_knl::PanicComponent( ) );
    scene.mission.addArmedPed( source );
    civilian->behaviour( ).handleBehaviourEvent( fs_knl::Behaviour::kBehvEvtWeaponOut, source );
    civilian->behaviour( ).execute( 501, &scene.mission ); // Legacy Timer uses a strict > threshold.
    const int initialX = fs_knl::WorldPoint( civilian->position( ) ).x;
    civilian->executeAction( 33, &scene.mission );
    REQUIRE( fs_knl::WorldPoint( civilian->position( ) ).x > initialX );
    REQUIRE_FALSE( civilian->isInPanic( ) ); // Retains the previous speed in fallback mode.
}

TEST_CASE( "Criminals collect encountered guns in calm and danger with eligibility checks", "[kernel][P93]" )
{
    CombatScene scene;
    scene.navigation( );
    auto config = weaponConfig( );
    fs_knl::Weapon pistol( fs_knl::Weapon::Pistol, config );
    auto* gangster = scene.add( 1, false, 3, 3, fs_knl::PedInstance::kPedTypeCriminal );
    auto* source = scene.add( 2, true, 2, 3 );
    gangster->behaviour( ).addComponent( new fs_knl::CivilianStressComponent( ) );
    gangster->behaviour( ).addComponent( new fs_knl::CriminalSurvivalComponent( ) );
    const int mode = GENERATE( 0, 1, 2, 3, 4, 5, 6, 7, 8 );
    auto storage = std::make_unique<fs_knl::WeaponInstance>( &pistol, 10, &scene.map, mode == 2 ? 0 : 13 );
    auto* gun = storage.get( );
    gun->setPosition( 3, 3, mode == 3 ? 2 : 1, 160, 128, 0 );
    if ( mode == 4 )
    {
        gun->setPosition( 5, 3, 1, 128, 128, 0 );
    }
    if ( mode == 6 )
    {
        gun->setOwner( source );
    }
    if ( mode == 7 )
    {
        gangster->setPanicImmuned( );
    }
    if ( mode == 8 )
    {
        gangster->persuadedForTest( source );
    }
    scene.mission.addWeaponToGround( gun );
    std::vector<std::unique_ptr<fs_knl::WeaponInstance>> held;
    if ( mode == 5 )
    {
        for ( int i = 0; i < 8; ++i )
        {
            held.push_back( std::make_unique<fs_knl::WeaponInstance>(
                &pistol, static_cast<uint16_t>( 20 + i ), &scene.map, 13 ) );
            gangster->addWeapon( held.back( ).get( ) );
        }
    }
    if ( mode == 1 )
    {
        gangster->behaviour( ).handleBehaviourEvent( fs_knl::Behaviour::kBehvEvtGunshot, source );
    }
    auto* route = gangster->currentAction( );
    gangster->behaviour( ).execute( 1, &scene.mission );
    REQUIRE( gangster->currentAction( ) == route ); // No detour or replacement of the escape route.
    REQUIRE( (gun->owner( ) == gangster) ==
             (mode == 0 || mode == 1 || mode == 2) ); // P99 also permits empty loot.
    REQUIRE( scene.mission.numWeaponsOnGround( ) == ((mode == 0 || mode == 1 || mode == 2) ? 0 : 1) );
    if ( mode == 0 || mode == 1 )
    {
        REQUIRE( gangster->selectedWeapon( ) == gun );
    }
}

TEST_CASE( "Two criminals cannot collect the same encountered gun", "[kernel][P93]" )
{
    CombatScene scene;
    scene.navigation( );
    auto config = weaponConfig( );
    fs_knl::Weapon pistol( fs_knl::Weapon::Pistol, config );
    auto* first = scene.add( 1, false, 3, 3, fs_knl::PedInstance::kPedTypeCriminal );
    auto* second = scene.add( 2, false, 3, 3, fs_knl::PedInstance::kPedTypeCriminal );
    auto storage = std::make_unique<fs_knl::WeaponInstance>( &pistol, 10, &scene.map, 13 );
    auto* gun = storage.get( );
    gun->setPosition( first->position( ) );
    scene.mission.addWeaponToGround( gun );
    for ( auto* ped : { first, second } )
    {
        ped->behaviour( ).addComponent( new fs_knl::CriminalSurvivalComponent( ) );
        ped->behaviour( ).execute( 1, &scene.mission );
    }
    REQUIRE( gun->owner( ) == first );
    REQUIRE( first->numWeapons( ) == 1 );
    REQUIRE( second->numWeapons( ) == 0 );
}

TEST_CASE( "Criminal return fire leaves the escape moving away from the shooter", "[kernel][P93]" )
{
    CombatScene scene;
    scene.navigation( );
    auto config = weaponConfig( );
    fs_knl::Weapon pistol( fs_knl::Weapon::Pistol, config );
    fs_knl::WeaponInstance enemyGun( &pistol, 10, &scene.map, 13 );
    auto* source = scene.add( 1, true, 2, 3 );
    auto* gangster = scene.add( 2, false, 3, 3, fs_knl::PedInstance::kPedTypeCriminal );
    gangster->behaviour( ).addComponent( new fs_knl::CivilianStressComponent( ) );
    gangster->behaviour( ).addComponent( new fs_knl::CriminalSurvivalComponent( ) );
    auto storage = std::make_unique<fs_knl::WeaponInstance>( &pistol, 11, &scene.map, 13 );
    auto* gun = storage.get( );
    gun->setPosition( gangster->position( ) );
    scene.mission.addWeaponToGround( gun );
    enemyGun.setOwner( source );
    source->addWeapon( &enemyGun );
    source->selectWeapon( &enemyGun );
    fs_knl::WorldPoint aim( source->position( ) );
    aim.y += 512;
    REQUIRE( source->addActionShootAt( aim ) == fs_knl::ShootAction::kShootActionSingleShoot );
    source->executeUseWeaponAction( 1, &scene.mission );
    REQUIRE( gangster->isInPanic( ) );
    gangster->behaviour( ).execute( 200, &scene.mission );
    REQUIRE( gangster->selectedWeapon( ) == gun );
    gangster->executeAction( 33, &scene.mission );
    const int before = fs_knl::WorldPoint( gangster->position( ) ).x;
    gangster->executeUseWeaponAction( 33, &scene.mission );
    REQUIRE( gun->ammoRemaining( ) == 12 );
    REQUIRE( gangster->direction( ) == 64 );
    REQUIRE_FALSE( gangster->currentAction( )->isSuspended( ) );
    for ( int i = 0; i < 5; ++i )
    {
        gangster->executeAction( 33, &scene.mission );
    }
    REQUIRE( fs_knl::WorldPoint( gangster->position( ) ).x > before );
    gangster->behaviour( ).execute( 10000, &scene.mission );
    REQUIRE_FALSE( gangster->isInPanic( ) );
    REQUIRE_FALSE( gangster->isUsingWeapon( ) );
}

TEST_CASE( "Criminal defence requires a noncriminal shooter and a clear fire line", "[kernel][P93]" )
{
    CombatScene scene;
    scene.navigation( );
    auto config = weaponConfig( );
    fs_knl::Weapon pistol( fs_knl::Weapon::Pistol, config );
    fs_knl::WeaponInstance gun( &pistol, 10, &scene.map, 13 );
    const bool friendly = GENERATE( false, true );
    auto* source =
        scene.add( 1, false, 1, 3,
                   friendly ? fs_knl::PedInstance::kPedTypeCriminal : fs_knl::PedInstance::kPedTypeAgent );
    auto* gangster = scene.add( 2, false, 4, 3, fs_knl::PedInstance::kPedTypeCriminal );
    gangster->behaviour( ).addComponent( new fs_knl::CivilianStressComponent( ) );
    gangster->behaviour( ).addComponent( new fs_knl::CriminalSurvivalComponent( ) );
    gun.setOwner( gangster );
    gangster->addWeapon( &gun );
    gangster->selectWeapon( &gun );
    scene.mission.mtsurfaces_[2 + 3 * 8 + 64] = 0x0f;
    gangster->behaviour( ).handleBehaviourEvent( fs_knl::Behaviour::kBehvEvtGunshot, source );
    gangster->behaviour( ).execute( 200, &scene.mission );
    REQUIRE( gangster->isInPanic( ) == !friendly );
    REQUIRE_FALSE( gangster->isUsingWeapon( ) );
    REQUIRE( gun.ammoRemaining( ) == 13 );
}

TEST_CASE( "Long range hit makes an enemy agent pursue the actual shooter after recoil", "[kernel][P94]" )
{
    CombatScene scene;
    scene.navigation( );
    scene.context.setExperimentalIPA( false );
    auto config = weaponConfig( );
    fs_knl::Weapon rifle( fs_knl::Weapon::LongRange, config );
    fs_knl::Weapon pistol( fs_knl::Weapon::Pistol, config );
    fs_knl::WeaponInstance sniperGun( &rifle, 10, &scene.map, 13 );
    fs_knl::WeaponInstance enemyGun( &pistol, 11, &scene.map, 13 );
    auto* shooter = scene.add( 1, true, 1, 1 );
    auto* enemy = scene.add( 2, false, 6, 6 );
    enemy->behaviour( ).addComponent( new fs_knl::PlayerHostileBehaviourComponent( ) );
    scene.mission.getSquad( )->setMember( 0, shooter );
    enemyGun.setOwner( enemy );
    enemy->addWeapon( &enemyGun );
    enemy->behaviour( ).execute( 33, &scene.mission );
    REQUIRE( enemy->currentAction( ) == nullptr ); // Beyond normal scouting distance.
    REQUIRE_FALSE( enemy->isCloseTo( shooter, 1500 ) );
    SECTION( "closer squad member must not replace the attacker" )
    {
        auto* decoy = scene.add( 3, true, 5, 6 );
        scene.mission.getSquad( )->setMember( 0, decoy );
        scene.mission.getSquad( )->setMember( 1, shooter );
    }
    sniperGun.setOwner( shooter );
    shooter->addWeapon( &sniperGun );
    shooter->selectWeapon( &sniperGun );
    REQUIRE( shooter->addActionShootAt( fs_knl::WorldPoint( enemy->position( ) ) ) ==
             fs_knl::ShootAction::kShootActionSingleShoot );
    shooter->executeUseWeaponAction( 1, &scene.mission );
    REQUIRE( enemy->isCurrentActionOfType( fs_knl::Action::kActTypeHit ) );
    enemy->behaviour( ).execute( 33, &scene.mission );
    REQUIRE( enemy->altAction( ) == nullptr ); // Recoil/damage cannot be skipped by AI.
    enemy->executeAction( 1, &scene.mission );
    enemy->advance( 334 );
    enemy->executeAction( 1, &scene.mission );
    REQUIRE( enemy->health( ) == 100 - rifle.damagePerShot( ) );
    const fs_knl::WorldPoint before( enemy->position( ) );
    enemy->behaviour( ).execute( 33, &scene.mission );
    enemy->executeAction( 33, &scene.mission );
    const fs_knl::WorldPoint after( enemy->position( ) );
    REQUIRE( after.x < before.x );
    REQUIRE( after.y < before.y );
    REQUIRE( enemy->isCurrentActionOfType( fs_knl::Action::kActTypeFollowToShoot ) );
    REQUIRE( enemy->selectedWeapon( ) == &enemyGun );
    for ( int i = 0; i < 5; ++i )
    {
        enemy->behaviour( ).execute( 33, &scene.mission );
        enemy->executeAction( 33, &scene.mission );
    }
    REQUIRE( fs_knl::WorldPoint( enemy->position( ) ).x < after.x );
}

TEST_CASE( "Retaliation ignores dead attackers, missing sources and noncombat hits", "[kernel][P94]" )
{
    CombatScene scene;
    scene.navigation( );
    auto config = weaponConfig( );
    fs_knl::Weapon pistol( fs_knl::Weapon::Pistol, config );
    fs_knl::WeaponInstance gun( &pistol, 10, &scene.map, 13 );
    auto* shooter = scene.add( 1, true, 1, 1 );
    auto* enemy = scene.add( 2, false, 6, 6 );
    enemy->behaviour( ).addComponent( new fs_knl::PlayerHostileBehaviourComponent( ) );
    gun.setOwner( enemy );
    enemy->addWeapon( &gun );
    fs_knl::DamageToInflict damage{ };
    damage.dtype = fs_knl::kDmgTypeBullet;
    damage.dvalue = 1;
    damage.d_owner = shooter;
    const int mode = GENERATE( 0, 1, 2, 3, 4, 5 );
    if ( mode == 0 )
    {
        damage.d_owner = nullptr;
    }
    if ( mode == 1 )
    {
        shooter->setHealth( 0 );
    }
    if ( mode == 2 )
    {
        damage.dtype = fs_knl::kDmgTypePersuasion;
    }
    if ( mode == 3 )
    {
        damage.d_owner = enemy;
    }
    if ( mode == 4 )
    {
        damage.dvalue = 0;
    }
    enemy->behaviour( ).handleBehaviourEvent( fs_knl::Behaviour::kBehvEvtHit, &damage );
    if ( mode == 5 )
    {
        shooter->setHealth( 0 );
    } // Dies during recoil, before AI consumes the attacker ID.
    enemy->behaviour( ).execute( 33, &scene.mission );
    REQUIRE( enemy->altAction( ) == nullptr );
    REQUIRE( enemy->currentAction( ) == nullptr );
}

TEST_CASE( "Player agents, persuaded agents and guards do not acquire the new pursuit", "[kernel][P94]" )
{
    CombatScene scene;
    scene.navigation( );
    auto* shooter = scene.add( 1, true, 1, 1 );
    const int kind = GENERATE( 0, 1, 2 );
    auto* victim =
        scene.add( 2, kind == 0, 6, 6,
                   kind == 2 ? fs_knl::PedInstance::kPedTypeGuard : fs_knl::PedInstance::kPedTypeAgent );
    victim->behaviour( ).addComponent( new fs_knl::PlayerHostileBehaviourComponent( ) );
    if ( kind == 1 )
    {
        victim->persuadedForTest( shooter );
    }
    fs_knl::DamageToInflict damage{ };
    damage.dtype = fs_knl::kDmgTypeBullet;
    damage.dvalue = 1;
    damage.d_owner = shooter;
    victim->behaviour( ).handleBehaviourEvent( fs_knl::Behaviour::kBehvEvtHit, &damage );
    victim->behaviour( ).execute( 33, &scene.mission );
    REQUIRE( victim->altAction( ) == nullptr );
}

TEST_CASE( "Civilian flees a visible corpse for five seconds and remembers it", "[kernel][P99]" )
{
    CombatScene scene;
    scene.navigation( );
    auto* body = scene.add( 10, false, 2, 3, fs_knl::PedInstance::kPedTypeCivilian );
    body->setHealth( 0 );
    body->switchActionStateTo( fs_knl::PedInstance::pa_smDead );
    auto* ped = scene.add( 11, false, 3, 3, fs_knl::PedInstance::kPedTypeCivilian );
    ped->behaviour( ).addComponent( new fs_knl::CivilianStressComponent( ) );
    ped->behaviour( ).addComponent( new fs_knl::CorpseReactionComponent( ) );
    auto* walk = new fs_knl::WalkToDirectionAction( );
    ped->addToDefaultActions( walk );
    ped->addMovementAction( walk, false );
    ped->behaviour( ).execute( 1, &scene.mission );
    REQUIRE( ped->isInPanic( ) );
    REQUIRE( walk->isSuspended( ) );
    REQUIRE( ped->direction( ) == 64 );
    const auto before = fs_knl::WorldPoint( ped->position( ) );
    ped->behaviour( ).execute( 100, &scene.mission );
    ped->executeAction( 100, &scene.mission );
    REQUIRE( fs_knl::WorldPoint( ped->position( ) ).x > before.x );
    for ( int i = 0; i < 10; ++i )
    {
        ped->behaviour( ).execute( 0, &scene.mission );
    }
    REQUIRE( ped->isInPanic( ) );
    SECTION( "expires and does not repeat for the same corpse" )
    {
        ped->behaviour( ).execute( 4900, &scene.mission );
        REQUIRE_FALSE( ped->isInPanic( ) );
        ped->executeAction( 0, &scene.mission );
        REQUIRE_FALSE( walk->isSuspended( ) );
        ped->behaviour( ).execute( 501, &scene.mission );
        REQUIRE_FALSE( ped->isInPanic( ) );
    }
    SECTION( "gunfire takes over with its full ten second stress" )
    {
        auto* shooter = scene.add( 12, true, 2, 4 );
        ped->behaviour( ).handleBehaviourEvent( fs_knl::Behaviour::kBehvEvtGunshot, shooter );
        ped->behaviour( ).execute( 5000, &scene.mission );
        REQUIRE( ped->isInPanic( ) );
        ped->behaviour( ).execute( 5000, &scene.mission );
        REQUIRE_FALSE( ped->isInPanic( ) );
    }
}

TEST_CASE( "Corpse detection respects walls, floors, visibility, scripts and its switch", "[kernel][P99]" )
{
    CombatScene scene;
    scene.navigation( );
    auto* body = scene.add( 10, false, 1, 3, fs_knl::PedInstance::kPedTypeCivilian );
    body->setHealth( 0 );
    body->switchActionStateTo( fs_knl::PedInstance::pa_smDead );
    auto* ped = scene.add( 11, false, 3, 3, fs_knl::PedInstance::kPedTypeCivilian );
    ped->behaviour( ).addComponent( new fs_knl::CorpseReactionComponent( ) );
    const int mode = GENERATE( 0, 1, 2, 3, 4, 5, 6, 7 );
    if ( mode == 0 )
    {
        scene.mission.mtsurfaces_[2 + 3 * 8 + 64] = 0x0f;
    }
    if ( mode == 1 )
    {
        body->setPosition( 1, 3, 2, 128, 128, 0 );
    }
    if ( mode == 2 )
    {
        body->setDrawable( false );
    }
    if ( mode == 3 )
    {
        body->setHealth( 100 );
    }
    if ( mode == 4 )
    {
        scene.context.setCorpseReactions( false );
    }
    if ( mode == 5 )
    {
        ped->setPanicImmuned( );
    }
    if ( mode == 6 )
    {
        auto* script = new fs_knl::WaitAction( fs_knl::WaitAction::kWaitTime, 2000 );
        ped->addToDefaultActions( script );
        ped->addMovementAction( script, false );
    }
    if ( mode == 7 )
    {
        auto* owner = scene.add( 12, true, 3, 4 );
        ped->persuadedForTest( owner );
    }
    ped->behaviour( ).execute( 501, &scene.mission );
    REQUIRE_FALSE( ped->isInPanic( ) );
}

TEST_CASE( "Criminal looks, collects an encountered gun, then flees from the corpse", "[kernel][P99]" )
{
    CombatScene scene;
    scene.navigation( );
    auto config = weaponConfig( );
    fs_knl::Weapon pistol( fs_knl::Weapon::Pistol, config );
    fs_knl::Weapon scanner( fs_knl::Weapon::Scanner, config );
    const bool device = GENERATE( false, true );
    auto storage = std::make_unique<fs_knl::WeaponInstance>( device ? &scanner : &pistol, 20, &scene.map,
                                                             device ? -1 : 13 );
    auto* gun = storage.get( );
    auto* body = scene.add( 10, false, 2, 3, fs_knl::PedInstance::kPedTypeCivilian );
    body->setHealth( 0 );
    body->switchActionStateTo( fs_knl::PedInstance::pa_smDead );
    auto* ped = scene.add( 11, false, 3, 3, fs_knl::PedInstance::kPedTypeCriminal );
    gun->setPosition( ped->position( ) );
    scene.mission.addWeaponToGround( gun );
    ped->behaviour( ).addComponent( new fs_knl::CivilianStressComponent( ) );
    ped->behaviour( ).addComponent( new fs_knl::CriminalSurvivalComponent( ) );
    ped->behaviour( ).addComponent( new fs_knl::CorpseReactionComponent( ) );
    ped->behaviour( ).execute( 1, &scene.mission );
    REQUIRE( gun->owner( ) == ped );
    REQUIRE_FALSE( ped->isMoving( ) );
    const auto direction = ped->direction( );
    ped->behaviour( ).execute( 250, &scene.mission );
    REQUIRE( ped->direction( ) != direction );
    REQUIRE_FALSE( ped->isInPanic( ) );
    ped->behaviour( ).execute( 750, &scene.mission );
    REQUIRE( ped->isInPanic( ) );
    REQUIRE( ped->direction( ) == 64 );
    const auto before = fs_knl::WorldPoint( ped->position( ) );
    ped->behaviour( ).execute( 100, &scene.mission );
    REQUIRE( fs_knl::WorldPoint( ped->position( ) ).x > before.x );
    REQUIRE_FALSE( ped->isUsingWeapon( ) );
}

TEST_CASE( "Police investigate several points with a gun and can be interrupted by combat", "[kernel][P99]" )
{
    CombatScene scene;
    scene.navigation( );
    auto config = weaponConfig( );
    fs_knl::Weapon pistol( fs_knl::Weapon::Pistol, config );
    fs_knl::WeaponInstance gun( &pistol, 20, &scene.map, 13 );
    auto* body = scene.add( 10, false, 3, 3, fs_knl::PedInstance::kPedTypeCivilian );
    body->setHealth( 0 );
    body->switchActionStateTo( fs_knl::PedInstance::pa_smDead );
    auto* ped = scene.add( 11, false, 3, 4, fs_knl::PedInstance::kPedTypePolice );
    gun.setOwner( ped );
    ped->addWeapon( &gun );
    ped->behaviour( ).addComponent( new fs_knl::PoliceBehaviourComponent( ) );
    ped->behaviour( ).addComponent( new fs_knl::CorpseReactionComponent( ) );
    ped->behaviour( ).execute( 1, &scene.mission );
    REQUIRE( ped->selectedWeapon( ) == &gun );
    REQUIRE_FALSE( ped->isMoving( ) );
    SECTION( "patrol finishes and does not restart for this corpse" )
    {
        const auto initial = ped->position( );
        ped->behaviour( ).execute( 1000, &scene.mission );
        REQUIRE( ped->hasDestination( ) );
        bool moved = false;
        for ( int i = 0; i < 220; ++i )
        {
            ped->behaviour( ).execute( 100, &scene.mission );
            if ( !ped->sameTile( initial ) )
            {
                moved = true;
            }
        }
        REQUIRE( moved );
        REQUIRE_FALSE( ped->hasDestination( ) );
        REQUIRE( ped->selectedWeapon( ) == nullptr );
        ped->behaviour( ).execute( 501, &scene.mission );
        REQUIRE( ped->selectedWeapon( ) == nullptr );
    }
    SECTION( "an armed suspect takes priority" )
    {
        auto* suspect = scene.add( 12, true, 4, 4 );
        scene.mission.addArmedPed( suspect );
        ped->behaviour( ).handleBehaviourEvent( fs_knl::Behaviour::kBehvEvtWeaponOut, suspect );
        ped->behaviour( ).execute( 201, &scene.mission );
        REQUIRE( ped->altAction( ) != nullptr );
    }
}

TEST_CASE( "Agent loot exchanges only useful loaded guns within final carrying capacity", "[kernel][P100]" )
{
    CombatScene scene;
    scene.navigation( );
    auto config = weaponConfig( );
    const int mode = GENERATE( 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12 );
    if ( mode == 6 )
    {
        config.add( "weapon.4.weight", 6 );
    }
    if ( mode == 7 )
    {
        config.add( "weapon.1.weight", 4 );
        config.add( "weapon.4.weight", 5 );
    }
    if ( mode == 8 )
    {
        config.add( "weapon.1.weight", 4 );
        config.add( "weapon.4.weight", 3 );
        config.add( "weapon.9.weight", 2 );
    }
    if ( mode == 9 )
    {
        config.add( "weapon.9.weight", 0 );
    }
    fs_knl::Weapon pistol( fs_knl::Weapon::Pistol, config );
    fs_knl::Weapon uzi( fs_knl::Weapon::Uzi, config );
    fs_knl::Weapon laser( fs_knl::Weapon::Laser, config );
    fs_knl::Weapon scanner( fs_knl::Weapon::Scanner, config );
    auto* ped = scene.add( 1, false, 2, 3 );
    const bool heldUzi = mode == 3 || mode == 4 || mode == 5;
    const bool pistolLoot = mode == 1 || mode == 2 || mode == 12 || heldUzi;
    fs_knl::WeaponInstance held( heldUzi ? &uzi : &pistol, 10, &scene.map,
                                 (mode == 4 || mode == 5) ? 0 : 3 );
    held.setOwner( ped );
    ped->addWeapon( &held );
    ped->selectWeapon( &held );
    std::vector<std::unique_ptr<fs_knl::WeaponInstance>> extra;
    if ( mode == 5 || mode == 8 || mode == 9 || mode == 12 )
    {
        for ( int i = 0; i < (mode == 9 ? 7 : 1); ++i )
        {
            extra.push_back( std::make_unique<fs_knl::WeaponInstance>( mode == 5    ? &laser
                                                                       : mode == 12 ? &pistol
                                                                                    : &scanner,
                                                                       static_cast<uint16_t>( 30 + i ),
                                                                       &scene.map, mode == 12 ? 1 : -1 ) );
            extra.back( )->setOwner( ped );
            ped->addWeapon( extra.back( ).get( ) );
        }
    }
    auto storage = std::make_unique<fs_knl::WeaponInstance>( pistolLoot ? &pistol : &uzi, 20, &scene.map,
                                                             mode == 2    ? 2
                                                             : mode == 10 ? 0
                                                                          : 13 );
    auto* gun = storage.get( );
    gun->setPosition( 4, 3, 1, 128, 128, 0 );
    scene.mission.addWeaponToGround( gun );
    auto* owner = scene.add( 2, false, 6, 6, fs_knl::PedInstance::kPedTypeCivilian );
    if ( mode == 11 )
    {
        gun->setOwner( owner );
    }
    fs_knl::AgentLootAction loot( fs_knl::WorldPoint( gun->position( ) ) );
    const auto before = ped->position( );
    loot.execute( 999, &scene.mission, ped );
    REQUIRE( ped->samePosition( gun ) == false );
    REQUIRE( ped->position( ).equals( before ) );
    loot.execute( 0, &scene.mission, ped );
    REQUIRE_FALSE( loot.isFinished( ) );
    for ( int i = 0; i < 400 && !loot.isFinished( ); ++i )
    {
        loot.execute( 33, &scene.mission, ped );
    }
    const bool accepted =
        mode == 0 || mode == 1 || mode == 4 || mode == 7 || mode == 8 || mode == 9 || mode == 12;
    CAPTURE( mode );
    REQUIRE( (gun->owner( ) == ped) == accepted );
    if ( accepted )
    {
        REQUIRE( held.owner( ) == nullptr );
        REQUIRE( ped->getInventoryWeight( ) <= ped->getMaxWeight( ) );
        REQUIRE( ped->selectedWeapon( ) == gun );
        REQUIRE( ped->numWeapons( ) == 1 + extra.size( ) );
        // Stack-owned old weapon is now ground loot; remove it before scene teardown.
        scene.mission.removeWeaponOnGround( &held );
    }
    else
    {
        REQUIRE( held.owner( ) == ped );
    }
}

TEST_CASE( "Agent loot abandons an item taken by another NPC without losing its own gun", "[kernel][P100]" )
{
    CombatScene scene;
    scene.navigation( );
    auto config = weaponConfig( );
    fs_knl::Weapon pistol( fs_knl::Weapon::Pistol, config );
    fs_knl::Weapon uzi( fs_knl::Weapon::Uzi, config );
    auto* ped = scene.add( 1, false, 2, 3 );
    auto* other = scene.add( 2, false, 4, 4, fs_knl::PedInstance::kPedTypeCriminal );
    fs_knl::WeaponInstance held( &pistol, 10, &scene.map, 13 );
    held.setOwner( ped );
    ped->addWeapon( &held );
    auto storage = std::make_unique<fs_knl::WeaponInstance>( &uzi, 20, &scene.map, 13 );
    auto* gun = storage.get( );
    gun->setPosition( 4, 3, 1, 128, 128, 0 );
    scene.mission.addWeaponToGround( gun );
    fs_knl::AgentLootAction loot( fs_knl::WorldPoint( gun->position( ) ) );
    loot.execute( 1000, &scene.mission, ped );
    REQUIRE_FALSE( loot.isFinished( ) );
    scene.mission.removeWeaponOnGround( gun );
    gun->setOwner( other );
    other->addWeapon( gun );
    loot.execute( 33, &scene.mission, ped );
    REQUIRE( loot.isFinished( ) );
    REQUIRE( held.owner( ) == ped );
    REQUIRE( ped->numWeapons( ) == 1 );
}

TEST_CASE( "Only an enemy agent's own eligible kill starts looting and combat interrupts it",
           "[kernel][P100]" )
{
    CombatScene scene;
    scene.navigation( );
    const int mode = GENERATE( 0, 1, 2, 3, 4, 5 );
    auto* killer = scene.add( 1, mode == 4, 2, 3 );
    auto* victim = scene.add( 2, mode != 1 && mode != 2, 4, 3,
                              mode == 1 || mode == 2 ? fs_knl::PedInstance::kPedTypeGuard
                                                     : fs_knl::PedInstance::kPedTypeAgent );
    killer->behaviour( ).addComponent( new fs_knl::PlayerHostileBehaviourComponent( ) );
    if ( mode == 3 )
    {
        scene.context.setAgentLoot( false );
    }
    if ( mode == 2 )
    {
        fs_knl::DamageToInflict hit{ };
        hit.dvalue = 1;
        hit.dtype = fs_knl::kDmgTypeBullet;
        hit.d_owner = victim;
        killer->behaviour( ).handleBehaviourEvent( fs_knl::Behaviour::kBehvEvtHit, &hit );
    }
    victim->setHealth( 0 );
    victim->switchActionStateTo( fs_knl::PedInstance::pa_smDead );
    if ( mode != 5 )
    {
        killer->behaviour( ).handleBehaviourEvent( fs_knl::Behaviour::kBehvEvtKilledPed, victim );
    }
    killer->behaviour( ).execute( 1, &scene.mission );
    const bool expected = mode == 0 || mode == 2;
    REQUIRE( killer->isCurrentActionOfType( fs_knl::Action::kActTypeAgentLoot ) == expected );
    if ( expected )
    {
        auto* threat = scene.add( 3, true, 2, 4 );
        scene.mission.getSquad( )->setMember( 0, threat );
        killer->behaviour( ).execute( 33, &scene.mission );
        REQUIRE_FALSE( killer->isCurrentActionOfType( fs_knl::Action::kActTypeAgentLoot ) );
        REQUIRE( killer->altAction( ) != nullptr );
    }
}

TEST_CASE( "NPC flee speed is tunable during gunshot and corpse escape without affecting police",
           "[kernel][P91][P99]" )
{
    CombatScene scene;
    scene.navigation( );
    const bool corpse = GENERATE( false, true );
    auto* source = scene.add( 1, false, 2, 3, fs_knl::PedInstance::kPedTypeCivilian );
    auto* civilian = scene.add( 2, false, 3, 3, fs_knl::PedInstance::kPedTypeCivilian );
    auto* police = scene.add( 3, false, 6, 6, fs_knl::PedInstance::kPedTypePolice );
    const int normal = civilian->movementSpeedLimit( );
    const int policeNormal = police->movementSpeedLimit( );
    civilian->behaviour( ).addComponent( new fs_knl::CivilianStressComponent( ) );
    if ( corpse )
    {
        source->setHealth( 0 );
        source->switchActionStateTo( fs_knl::PedInstance::pa_smDead );
        civilian->behaviour( ).addComponent( new fs_knl::CorpseReactionComponent( ) );
        civilian->behaviour( ).execute( 0, &scene.mission );
    }
    else
    {
        civilian->behaviour( ).handleBehaviourEvent( fs_knl::Behaviour::kBehvEvtGunshot, source );
        civilian->executeAction( 0, &scene.mission );
    }
    REQUIRE( civilian->speed( ) == normal * 5 / 2 );
    for ( int percent : { 300, 175, 100 } )
    {
        scene.context.setNpcFleeSpeed( percent );
        const fs_knl::WorldPoint before( civilian->position( ) );
        civilian->behaviour( ).execute( 100, &scene.mission );
        if ( !corpse )
        {
            civilian->executeAction( 100, &scene.mission );
        }
        REQUIRE( civilian->speed( ) == normal * percent / 100 );
        REQUIRE( fs_knl::WorldPoint( civilian->position( ) ).x > before.x );
        REQUIRE( police->movementSpeedLimit( ) == policeNormal );
    }
    scene.context.setNpcFleeSpeed( -50 );
    REQUIRE( scene.context.npcFleeSpeed( ) == 100 );
    scene.context.setNpcFleeSpeed( 900 );
    REQUIRE( scene.context.npcFleeSpeed( ) == 500 );
}

TEST_CASE( "Nearby bullet impact alerts NPCs despite a distant shooter", "[kernel][P114]" )
{
    CombatScene scene;
    scene.navigation( );
    const bool flying = GENERATE( false, true );
    const bool nearby = GENERATE( false, true );
    const bool civilian = GENERATE( false, true );
    scene.context.setFlyingBullets( flying );
    auto config = weaponConfig( );
    fs_knl::Weapon rifle( fs_knl::Weapon::LongRange, config );
    fs_knl::WeaponInstance gun( &rifle, 10, &scene.map, 10 );
    auto* source = scene.add( 1, true, 1, 1 );
    auto* ped =
        scene.add( 2, false, 6, 6,
                   civilian ? fs_knl::PedInstance::kPedTypeCivilian : fs_knl::PedInstance::kPedTypeAgent );
    if ( civilian )
    {
        ped->behaviour( ).addComponent( new fs_knl::CivilianStressComponent( ) );
    }
    else
    {
        ped->behaviour( ).addComponent( new fs_knl::PlayerHostileBehaviourComponent( ) );
    }
    REQUIRE_FALSE( ped->isCloseTo( source, 1500 ) );
    gun.setOwner( source );
    source->addWeapon( &gun );
    auto damage = bulletDamage( &gun, source, ped );
    damage.aimedLocW.x -= nearby ? 150 : 900; // Miss, without hitting the NPC.
    fs_knl::InstantImpactShot shot( damage );
    if ( flying )
    {
        fs_knl::BulletShot bullet( &scene.mission, damage, nullptr );
        REQUIRE_FALSE( ped->isInPanic( ) );
        REQUIRE( ped->altAction( ) == nullptr );
        bullet.animate( 0, &scene.mission );
        bullet.animate( 200, &scene.mission );
    }
    else
    {
        shot.inflictDamage( &scene.mission );
    }
    ped->behaviour( ).execute( 1, &scene.mission );
    REQUIRE( ped->isInPanic( ) == (civilian && nearby) );
    REQUIRE( (ped->altAction( ) != nullptr) == nearby );
    REQUIRE( ped->health( ) == 100 );
}

TEST_CASE( "Hit car driver remembers distant attacker after leaving the car", "[kernel][P114]" )
{
    CombatScene scene;
    scene.navigation( );
    const int kind = GENERATE( 0, 1, 2, 3, 4 );
    auto* source = scene.add( 1, true, 1, 1 );
    auto* driver = scene.add( 2, kind == 4, 6, 6,
                              kind == 1   ? fs_knl::PedInstance::kPedTypePolice
                              : kind == 2 ? fs_knl::PedInstance::kPedTypeCivilian
                                          : fs_knl::PedInstance::kPedTypeAgent );
    if ( kind == 0 )
    {
        driver->behaviour( ).addComponent( new fs_knl::PlayerHostileBehaviourComponent( ) );
    }
    if ( kind == 1 )
    {
        driver->behaviour( ).addComponent( new fs_knl::PoliceBehaviourComponent( ) );
    }
    if ( kind == 2 )
    {
        driver->behaviour( ).addComponent( new fs_knl::CivilianStressComponent( ) );
    }
    fs_knl::GenericCar car( 3, fs_knl::Vehicle::kVehicleTypeRegularCar, &scene.map, 100 );
    car.setStartHealth( 100, true );
    car.setPosition( driver->position( ) );
    car.setDriver( driver );
    if ( kind == 3 )
    {
        driver->persuadedForTest( source );
    }
    REQUIRE( driver->inVehicle( ) == &car );
    REQUIRE_FALSE( driver->isCloseTo( source, 1500 ) );
    fs_knl::DamageToInflict damage{ };
    damage.dtype = fs_knl::kDmgTypeBullet;
    damage.dvalue = 1;
    damage.d_owner = source;
    car.handleHit( damage );
    if ( kind >= 3 )
    {
        REQUIRE( driver->inVehicle( ) == &car );
        car.dropPassenger( driver );
        return;
    }
    REQUIRE( driver->inVehicle( ) == nullptr );
    REQUIRE( driver->health( ) == 100 ); // The hit damaged the car, not its driver.
    driver->behaviour( ).execute( 1, &scene.mission );
    if ( kind == 0 )
    {
        REQUIRE( driver->altAction( ) != nullptr );
    }
    if ( kind == 1 )
    {
        for ( int i = 0; i < 10; ++i )
        {
            driver->executeAction( 100, &scene.mission );
            driver->behaviour( ).execute( 100, &scene.mission );
            if ( driver->altAction( ) )
            {
                break;
            }
        }
        REQUIRE( driver->altAction( ) != nullptr );
        REQUIRE( driver->currentAction( ) != nullptr );
    }
    if ( kind == 2 )
    {
        REQUIRE( driver->isInPanic( ) );
    }
}

TEST_CASE( "Impact stress preserves height, immunity and criminal rules", "[kernel][P114]" )
{
    CombatScene scene;
    scene.navigation( );
    const int mode = GENERATE( 0, 1, 2, 3, 4, 5 );
    auto* source =
        scene.add( 1, true, 1, 1,
                   mode == 4 ? fs_knl::PedInstance::kPedTypeCriminal : fs_knl::PedInstance::kPedTypeAgent );
    auto* ped = scene.add( 2, false, 6, 6, fs_knl::PedInstance::kPedTypeCriminal );
    ped->behaviour( ).addComponent( new fs_knl::CivilianStressComponent( ) );
    ped->behaviour( ).addComponent( new fs_knl::CriminalSurvivalComponent( ) );
    fs_knl::Behaviour::ProjectileImpact impact{ source, fs_knl::WorldPoint( ped->position( ) ) };
    impact.position.x += 100;
    if ( mode == 1 )
    {
        impact.position.z += 129;
    }
    if ( mode == 2 )
    {
        ped->setPanicImmuned( );
    }
    if ( mode == 3 )
    {
        ped->persuadedForTest( source );
    }
    if ( mode == 5 )
    {
        impact.position.x += 512;
    }
    ped->behaviour( ).handleBehaviourEvent( fs_knl::Behaviour::kBehvEvtProjectileImpact, &impact );
    REQUIRE( ped->isInPanic( ) == (mode == 0) );
    if ( mode == 0 )
    {
        // Contact is east of the ped; shooter is southwest. Flee west, away from contact.
        REQUIRE( ped->direction( ) == 192 );
        ped->behaviour( ).execute( 0, &scene.mission );
        REQUIRE( ped->isInPanic( ) );
        ped->behaviour( ).execute( 10000, &scene.mission );
        REQUIRE_FALSE( ped->isInPanic( ) );
    }
}

TEST_CASE( "A wall contact does not alert NPCs near the blocked aim point", "[kernel][P114]" )
{
    CombatScene scene;
    const bool flying = GENERATE( false, true );
    auto config = weaponConfig( );
    fs_knl::Weapon rifle( fs_knl::Weapon::LongRange, config );
    fs_knl::WeaponInstance gun( &rifle, 10, &scene.map, 10 );
    auto* source = scene.add( 1, true, 1, 3 );
    auto* ped = scene.add( 2, false, 6, 3, fs_knl::PedInstance::kPedTypeCivilian );
    ped->behaviour( ).addComponent( new fs_knl::CivilianStressComponent( ) );
    scene.mission.mtsurfaces_[3 + 3 * 8 + 64] = 0x0A;
    gun.setOwner( source );
    source->addWeapon( &gun );
    auto damage = bulletDamage( &gun, source, ped );
    if ( flying )
    {
        fs_knl::BulletShot bullet( &scene.mission, damage, nullptr );
        bullet.animate( 0, &scene.mission );
        bullet.animate( 200, &scene.mission );
    }
    else
    {
        fs_knl::InstantImpactShot shot( damage );
        shot.inflictDamage( &scene.mission );
    }
    REQUIRE_FALSE( ped->isInPanic( ) );
    REQUIRE( ped->altAction( ) == nullptr );
    REQUIRE( ped->health( ) == 100 );
}

TEST_CASE( "Vehicle occupant inspection needs nearby squad vision and benefits from Eyes", "[kernel][P116]" )
{
    CombatScene scene;
    auto* observer = scene.add( 0, true, 1, 3 );
    observer->setSightRange( 7 * 256 );
    auto* car = new fs_knl::GenericCar( 13, fs_knl::Vehicle::kVehicleTypeRegularCar, &scene.map, 1024 );
    car->setStartHealth( 30, true );
    car->setSize( 128, 128, 96 );
    car->setPosition( 5, 3, 1, 128, 128 );
    scene.mission.addVehicle( car );
    REQUIRE( fs_knl::Vehicle::occupancyInspectionRange( observer ) == observer->perceptionRange( ) / 2 );
    REQUIRE_FALSE( car->canInspectOccupants( &scene.mission, observer ) );
    fs_knl::Mod eyes( "Eyes", fs_knl::Mod::MOD_EYES, fs_knl::Mod::MOD_V3, 0, "", 0 );
    observer->addMod( &eyes );
    REQUIRE( fs_knl::Vehicle::occupancyInspectionRange( observer ) > observer->perceptionRange( ) / 2 );
    REQUIRE( car->canInspectOccupants( &scene.mission, observer ) );
    const int mode = GENERATE( 0, 1, 2, 3 );
    if ( mode == 0 )
    {
        scene.mission.mtsurfaces_[3 + 3 * 8 + 64] = 0x0A;
        REQUIRE_FALSE( car->canInspectOccupants( &scene.mission, observer ) );
    }
    else if ( mode == 1 )
    {
        observer->setHealth( 0 );
        REQUIRE_FALSE( car->canInspectOccupants( &scene.mission, observer ) );
    }
    else if ( mode == 2 )
    {
        auto* npc = scene.add( 140, false, 4, 3, fs_knl::PedInstance::kPedTypeCivilian );
        REQUIRE_FALSE( car->canInspectOccupants( &scene.mission, npc ) );
    }
    else
    {
        car->addPassenger( observer );
        observer->setSightRange( 0 );
        REQUIRE( car->canInspectOccupants( &scene.mission, observer ) );
        REQUIRE( car->passengers( ).size( ) == 1 );
        car->dropPassenger( observer );
    }
}

TEST_CASE( "Explicit unarmed hijack approaches a door and ejects a living driver", "[kernel][P119]" )
{
    CombatScene scene;
    scene.navigation( );
    auto* actor = scene.add( 0, true, 2, 3 );
    actor->setPosition( 2, 3, 1, 32, 128 );
    auto* driver = scene.add( 140, false, 3, 3, fs_knl::PedInstance::kPedTypeCivilian );
    auto* car = new fs_knl::GenericCar( 13, fs_knl::Vehicle::kVehicleTypeRegularCar, &scene.map, 1024 );
    car->setStartHealth( 30, true );
    car->setSize( 256, 256, 192 );
    car->setPosition( 3, 3, 1, 128, 128 );
    car->setDirection( 0 );
    scene.mission.addVehicle( car );
    car->addPassenger( driver );
    SECTION( "critical target stays protected" )
    {
        scene.mission.addObjective( new fs_knl::ObjProtect( driver ) );
        REQUIRE_FALSE( car->canBeHijacked( &scene.mission ) );
    }
    SECTION( "critical scenario stays protected" )
    {
        driver->addToDefaultActions( new fs_knl::ScriptMissionEndAction( false ) );
        REQUIRE_FALSE( car->canBeHijacked( &scene.mission ) );
    }
    SECTION( "blocked exit leaves the driver inside" )
    {
        scene.mission.mdpoints_[5 + 3 * 8 + 64].bfNodeDesc = fs_knl::m_fdNonWalkable;
        fs_knl::HijackVehicleAction hijack( car );
        hijack.execute( 20, &scene.mission, actor );
        REQUIRE( driver->inVehicle( ) == car );
        REQUIRE( actor->inVehicle( ) == nullptr );
    }
    SECTION( "normal street driver falls, gets up alive and flees" )
    {
        REQUIRE( car->canBeHijacked( &scene.mission ) );
        fs_knl::HijackVehicleAction hijack( car );
        hijack.execute( 0, &scene.mission, actor );
        REQUIRE( driver->inVehicle( ) == car );
        hijack.execute( 20, &scene.mission, actor );
        REQUIRE( hijack.isFinished( ) );
        REQUIRE( driver->inVehicle( ) == nullptr );
        REQUIRE( car->getDriver( ) == actor );
        REQUIRE( actor->inVehicle( ) == car );
        REQUIRE( actor->position( ).equals( car->position( ) ) );
        REQUIRE( dynamic_cast<fs_knl::EjectedDriverAction*>( driver->currentAction( ) ) );
        const auto initial = driver->position( );
        for ( int i = 0; i < 100 && dynamic_cast<fs_knl::EjectedDriverAction*>( driver->currentAction( ) );
              ++i )
        {
            driver->executeAction( 100, &scene.mission );
            driver->advance( 100 );
        }
        REQUIRE( driver->health( ) == 100 );
        REQUIRE_FALSE( driver->isState( fs_knl::PedInstance::pa_smDead ) );
        REQUIRE_FALSE( driver->position( ).equals( initial ) );
        REQUIRE( driver->isInPanic( ) );
    }
    SECTION( "an armed driver fires only after getting up" )
    {
        auto config = weaponConfig( );
        fs_knl::Weapon pistol( fs_knl::Weapon::Pistol, config );
        fs_knl::WeaponInstance gun( &pistol, 77, &scene.map, 10 );
        gun.setOwner( driver );
        driver->addWeapon( &gun );
        fs_knl::HijackVehicleAction hijack( car );
        hijack.execute( 20, &scene.mission, actor );
        REQUIRE( driver->inVehicle( ) == nullptr );
        for ( int i = 0; i < 3; ++i )
        {
            driver->executeAction( 100, &scene.mission );
            driver->executeUseWeaponAction( 100, &scene.mission );
            driver->advance( 100 );
        }
        REQUIRE( gun.ammoRemaining( ) == 10 );
        REQUIRE( driver->canTakeAction( fs_knl::Action::kActTypeHit ) );
        for ( int i = 0; i < 30; ++i )
        {
            driver->executeAction( 100, &scene.mission );
            driver->executeUseWeaponAction( 100, &scene.mission );
            driver->advance( 100 );
        }
        REQUIRE( gun.ammoRemaining( ) < 10 );
        REQUIRE_FALSE( driver->isInPanic( ) );
    }
    SECTION( "a driver killed during the fall never gets up" )
    {
        fs_knl::HijackVehicleAction hijack( car );
        hijack.execute( 20, &scene.mission, actor );
        REQUIRE( driver->inVehicle( ) == nullptr );
        driver->executeAction( 100, &scene.mission );
        driver->advance( 100 );
        REQUIRE( driver->canTakeAction( fs_knl::Action::kActTypeHit ) );
        driver->setHealth( 0 );
        driver->executeAction( 100, &scene.mission );
        REQUIRE( driver->currentAction( ) == nullptr );
        REQUIRE( driver->isDead( ) );
    }
}
