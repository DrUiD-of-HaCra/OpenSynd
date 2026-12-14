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

struct CombatScene {
    fs_eng::AppContext context;
    fs_eng::AnimationManager animations;
    fs_knl::MissionManager missions{nullptr};
    fs_eng::SoundManager sound;
    fs_eng::TileManager tiles;
    fs_eng::Tile emptyTile{0, false, fs_eng::Tile::kNone, Point2D{}};
    CombatMap map{&tiles, &emptyTile};
    fs_knl::Mission mission{LevelData::MapInfos{}, &map};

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
