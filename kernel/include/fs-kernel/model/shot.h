/*
 *  FreeSynd - a remake of the classic Bullfrog game "Syndicate".
 *
 *   Copyright (C) 2005  Stuart Binge  <skbinge@gmail.com>
 *   Copyright (C) 2005  Joost Peters  <joostp@users.sourceforge.net>
 *   Copyright (C) 2006  Trent Waddington <qg@biodome.org>
 *   Copyright (C) 2006  Tarjei Knapstad <tarjei.knapstad@gmail.com>
 *   Copyright (C) 2010  Bohdan Stelmakh <chamel@users.sourceforge.net> 
 *   Copyright (C) 2013, 2025  Benoit Blancard <benblan@users.sourceforge.net>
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

#ifndef MODEL_SHOT_H_
#define MODEL_SHOT_H_

#include <vector>
#include <list>
#include <set>
#include <memory>

#include "fs-kernel/model/sfxobject.h"

namespace fs_knl {

class Mission;
class WeaponInstance;
class PedInstance;
struct BulletContacts;

/*!
 * A shot is the result of the action of a weapon.
 * It's the shot that inflicts damage.
 */
class Shot {
 public:
    explicit Shot(const DamageToInflict &dmg) {
        dmg_ = dmg;
    }
    virtual ~Shot() {}

    virtual void inflictDamage(Mission *pMission) = 0;

    DamageToInflict & getAttributes() { return dmg_; }
 protected:
    //! The damage that will be inflicted by this shot
    DamageToInflict dmg_;
};

/*!
 * This class represents a shot where the impacts are immediatly
 * made. Weapons who use this type of shot are pistol, minigun, Shotgun,
 * uzi, laser, long range.
 */
class InstantImpactShot : public Shot {
 public:
    explicit InstantImpactShot(
        const DamageToInflict &dmg) : Shot(dmg) {}

    void inflictDamage(Mission *pMission) override;

    //! Use the same spread, but resolve contacts during flight (local P61 mode).
    void launchBullets( Mission* pMission );
 private:

    // Apply the resolved contacts for this shot.
    void resolveImpacts( Mission* pMission, bool flying );
    //! Spread the impact on the ground
    void diffuseImpact(Mission *m, const WorldPoint &originLocW,
                       WorldPoint* pImpactPosW, double angle );

    //!
    void createImpactAnimation(Mission *pMission,
                               ShootableMapObject * pTargetHit,
                               const WorldPoint impactPosW);
};

/*!
 * This class represents an explosion caused by a time bomb, an agent's
 * suicide or a car explosion.
 */
class Explosion : public Shot {
 public:
    //! Creates an explosion at the location of owner
    static void createExplosion(Mission *pMission, ShootableMapObject *pOwner,
                                double range,
                                  int dmgValue = 16, std::optional<bool> playerOrigin = std::nullopt );
    //! Creates an explosion at the given location
    static void createExplosion(Mission *pMission, ShootableMapObject *pOwner,
                                const WorldPoint &location, double range,
                                int dmgValue,
                                  std::optional<bool> playerOrigin = std::nullopt );

    explicit Explosion(const DamageToInflict &dmg);

    void inflictDamage(Mission *pMission) override;
 private:
    void generateFlameWaves(Mission *pMission, WorldPoint *pOrigin, double dmg_rng);
    //!
    void getAllShootablesWithinRange(
        Mission *pMission,
        const WorldPoint &originLocW,
        std::vector<ShootableMapObject *> &objInRangeLst);

 private:
    /*! Type of animation for the explosion.*/
    SFXObject::SfxType rngDmgAnim_;
};

/*!
 * Base class of shots whose path is drawn.
 */
class ProjectileShot: public Shot {
 public:
    //! Constructor
    explicit ProjectileShot(const DamageToInflict &dmg);

    //! Animate the shot
    virtual bool animate(uint32_t elapsed, Mission *m);

    //! Returns true if shot can be destroyed
    bool isLifeOver() { return lifeOver_; }

 protected:
    //! Update projectile position
    virtual bool moveProjectile(uint32_t elapsed, Mission *pMission);
    virtual void drawTrace(Mission *pMission) = 0;
 protected:
    /*! This tells if the shot object shot be destroyed.*/
    bool lifeOver_;
    bool startMove_;
    /*! Projectile speed.*/
    double speed_;

    /*! Current position of projectile.*/
    WorldPoint curPosW_;
    /*! Position of the target.*/
    WorldPoint targetLocW_;

    /*! Projectile position incrementation on X axis.*/
    double incX_;
    /*! Projectile position incrementation on Y axis.*/
    double incY_;
    /*! Projectile position incrementation on Z axis.*/
    double incZ_;

    /*! Maximum distance the projectile can go.*/
    double distanceMax_;
    /*! Updated distance from origin to current projectile's position.*/
    double currentDistance_;
    /*! flag to know if we can draw the impact of the shot.*/
    bool drawImpact_;
    /*! Not null if the projectile has to touch smth destroyable.*/
    ShootableMapObject * pShootableHit_;
};

/*!
 * Local P61 bullet: fixed trajectory, swept contacts and a short moving trace.
 */
class BulletShot : public ProjectileShot
{
public:

    // Initialize the flying shot and its visual profile.
    BulletShot( Mission* mission, const DamageToInflict& damage,
                std::shared_ptr<BulletContacts> contacts = { } );

    // Advance the flying shot for the elapsed simulation time.
    bool animate( uint32_t elapsed, Mission* mission ) override;

    // Apply the projectile's damage at contact.
    void inflictDamage( Mission* mission ) override;

protected:

    // Advance the projectile and test the segment for contact.
    bool moveProjectile( uint32_t elapsed, Mission* mission ) override;

    // Draw the trail between the projectile's sampled positions.
    void drawTrace( Mission* mission ) override;

private:
    SFXObject* trace_;
    SFXObject::SfxType objectImpact_;
    SFXObject::SfxType groundImpact_;
    bool countHit_;
    double traceLength_;
    std::shared_ptr<BulletContacts> contacts_;
};

/*!
 * Gauss projectile: flies to contact and explodes, leaving smoke behind it.
 */
class GaussGunShot: public ProjectileShot {
 public:
    //! Constructor
    explicit GaussGunShot(const DamageToInflict &dmg);
    //! Destructor
    ~GaussGunShot() {}

    void inflictDamage(Mission *pMission) override;
 protected:
    //! Update projectile position
    void drawTrace(Mission *pMission);
 protected:
    /*! Position of the last trace animation.*/
    double lastAnimDist_;
};

/*!
 * Shot made with the flame thrower.
 */
class FlamerShot: public ProjectileShot {
 public:
    //! Constructor
    explicit FlamerShot(Mission *pMission, const DamageToInflict &dmg);

    void inflictDamage(Mission *pMission) override;

 protected:
    void drawTrace(Mission *pMission);
 protected:
    //! The flame that represents the shot
    SFXObject *pFlame_;
};

}

#endif  // MODEL_SHOT_H_
