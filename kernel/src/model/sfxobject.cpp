/*
 *  FreeSynd - a remake of the classic Bullfrog game "Syndicate".
 *
 *   Copyright (C) 2005  Stuart Binge  <skbinge@gmail.com>
 *   Copyright (C) 2005  Joost Peters  <joostp@users.sourceforge.net>
 *   Copyright (C) 2006  Trent Waddington <qg@biodome.org>
 *   Copyright (C) 2006  Tarjei Knapstad <tarjei.knapstad@gmail.com>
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

#include "fs-kernel/model/sfxobject.h"

#include "fs-utils/log/log.h"
#include "fs-engine/gfx/animationmanager.h"
#include "fs-engine/system/system.h"
#include "fs-engine/gfx/emissive.h"
#include <optional>

namespace fs_knl {
uint16_t SFXObject::sfxIdCnt = 0;

/*!
 * Constructor of the class.
 * \param pMap a pointer to the map
 * \param type Type of SfxObject (see SFXObject::SfxTypeEnum)
 * \param drawable True means the object will be drawn by default
 * \param addShow Used for fire animation to add randomized time to animation
 */
SFXObject::SFXObject(Map *pMap, SfxType type, bool drawable, uint32_t addShow) : 
        MapObject(sfxIdCnt++, pMap, kNatureUndefined), type_(type), sfx_life_over_(false), elapsed_left_(0) {
    setDrawable(drawable);
    
    switch(type) {
        case SFXObject::sfxt_BulletTrace:
            animationId_ = 0;
            break;
        case SFXObject::sfxt_Unknown:
            FSERR(Log::k_FLG_UI, "SFXObject", "SFXObject", ("Sfx object of type Unknown created"));
            sfx_life_over_ = true;
            break;
        case SFXObject::sfxt_BulletHit:
            animationId_ = animationPlayer_->addAnimation(382);
            break;
        case SFXObject::sfxt_FlamerFire:
            animationId_ = animationPlayer_->addAnimation(383, fs_eng::kAnimationModeLoop, 12);
            break;
        case SFXObject::sfxt_Smoke:
            animationId_ = animationPlayer_->addAnimation(244);
            break;
        case SFXObject::sfxt_Fire_LongSmoke:
            // point of impact for laser
            animationId_ = animationPlayer_->addAnimation(389);
            break;
        case SFXObject::sfxt_ExplosionFire:
            animationId_ = animationPlayer_->addAnimation(390, fs_eng::kAnimationModeSingle, 6);
            break;
        case SFXObject::sfxt_ExplosionBall:
            animationId_ = animationPlayer_->addAnimation(391, fs_eng::kAnimationModeSingle, 6);
            break;
        case SFXObject::sfxt_LargeFire:
            animationId_ = animationPlayer_->addAnimation(243, fs_eng::kAnimationModeLoop, 8, 3000 + addShow);
            break;
        case SFXObject::sfxt_SelArrow:
            animationId_ = animationPlayer_->addAnimation(601, fs_eng::kAnimationModeSingle, 6);
            break;
        case SFXObject::sfxt_AgentFirst:
            animationId_ = animationPlayer_->addAnimation(1951, fs_eng::kAnimationModeLoop, 4);
            break;
        case SFXObject::sfxt_AgentSecond:
            animationId_ = animationPlayer_->addAnimation(1952, fs_eng::kAnimationModeLoop, 4);
            break;
        case SFXObject::sfxt_AgentThird:
            animationId_ = animationPlayer_->addAnimation(1953, fs_eng::kAnimationModeLoop, 4);
            break;
        case SFXObject::sfxt_AgentFourth:
            animationId_ = animationPlayer_->addAnimation(1954, fs_eng::kAnimationModeLoop, 4);
            break;
    }
}

// Calculate the light intensity during flight or impact fade.
double SFXObject::bulletLightStrength( ) const
{
    if ( sfx_life_over_ || bulletIntensity_ <= 0 )
    {
        return 0;
    }
    if ( !bulletFinished_ )
    {
        return 1;
    }
    if ( !bulletFadeMs_ )
    {
        return 0;
    }
    const double remaining = double( bulletFadeLeft_ ) / bulletFadeMs_;
    return remaining * remaining *
           (3 - 2 * remaining); // Smooth start and end, no discontinuity at contact.
}

// Add the projectile's current light to the render frame.
void SFXObject::collectBulletLight( ) const
{
    auto* frame = fs_eng::EmissionFrame::active;
    const float strength = float( bulletLightStrength( ) );
    if ( (type_ != sfxt_BulletTrace && !projectileLight_) || strength <= 0 || !frame || !frame->local )
    {
        return;
    }
    frame->sources.push_back( { pos_.tx + pos_.ox / 256.0f, pos_.ty + pos_.oy / 256.0f,
                                pos_.tz + pos_.oz / 128.0f, 1.5f,
                                0.65f * bulletIntensity_ / 100.0f * strength } );
}

void SFXObject::draw(const Point2D &screenPos) {
    if ( sfx_life_over_ || !isDrawable( ) )
    {
        return;
    }
    if ( projectileLight_ )
    {
        collectBulletLight( );
        if ( bulletFinished_ )
        {
            return;
        }
    }
    if ( !projectileLight_ &&
         (type_ == sfxt_LargeFire || type_ == sfxt_ExplosionFire || type_ == sfxt_FlamerFire) )
    {
        fs_eng::collectFireLight( pos_.tx + pos_.ox / 256.0, pos_.ty + pos_.oy / 256.0,
                                  pos_.tz + pos_.oz / 128.0 + 0.4, id( ),
                                  type_ == sfxt_LargeFire    ? 2.5
                                  : type_ == sfxt_FlamerFire ? 2.0
                                                             : 1.5,
                                  type_ == sfxt_FlamerFire ? 1.0 : 0.9 );
    }
    if ( type_ == sfxt_BulletTrace )
    {
        if ( bulletIntensity_ == 0 || sfx_life_over_ )
        {
            return;
        }
        collectBulletLight( );
        if ( !bulletTraceVisible( ) )
        {
            return;
        } // Retain only the fading light after the 40 ms streak.
        fs_eng::EmissivePrimitiveScope emissive;
        const auto head = addOffs( screenPos );
        const auto color = [this]( int r, int g, int b )
        {
            return fs_eng::FSColor{ static_cast<uint8_t>( r * bulletIntensity_ / 100 ),
                                    static_cast<uint8_t>( g * bulletIntensity_ / 100 ),
                                    static_cast<uint8_t>( b * bulletIntensity_ / 100 ), 255 };
        };
        g_System.drawLine( head.add( bulletTail_.x, bulletTail_.y ), head,
                           laserTrace_ ? color( 255, 64, 48 ) : color( 255, 209, 96 ) );
        g_System.drawPoint( head, laserTrace_ ? color( 255, 220, 200 ) : color( 255, 250, 220 ) );
        return;
    }
    std::optional<fs_eng::EmissionSpriteLightScope> spriteLight;
    if ( projectileLight_ )
    {
        spriteLight.emplace( false );
    }
    animationPlayer_->draw(addOffs(screenPos), 0);
}

void SFXObject::doUpdateState(uint32_t elapsed) {
    if ( (type_ == sfxt_BulletTrace || projectileLight_) && bulletFinished_ )
    {
        elapsed_left_ = elapsed >= elapsed_left_ ? 0 : elapsed_left_ - elapsed;
        bulletFadeLeft_ = elapsed >= bulletFadeLeft_ ? 0 : bulletFadeLeft_ - elapsed;
        sfx_life_over_ = elapsed_left_ == 0 && bulletFadeLeft_ == 0;
    }
    if (type_ == SFXObject::sfxt_ExplosionBall) {
        int z = pos_.tz * 128 + pos_.oz;
        // 250 per sec
        z += ((elapsed + elapsed_left_) >> 2);
        elapsed_left_ = elapsed &3;
        if (z > (pMap_->maxZ() - 1) * 128)
            z = (pMap_->maxZ() - 1) * 128;
        pos_.tz = z / 128;
        pos_.oz = z % 128;
    }
}

void SFXObject::handleAnimationEnded() {
    sfx_life_over_ = true;
}

/** \brief
 *
 * \param mapMaxZ int
 * \return void
 *
 */
void SFXObject::correctZ(int mapMaxZ) {
    if (type_ == SFXObject::sfxt_ExplosionBall) {
        int z = pos_.tz * 128 + pos_.oz;
        z += 512;

        if (z > (mapMaxZ - 1) * 128)
            z = (mapMaxZ - 1) * 128;
        pos_.tz = z / 128;
        pos_.oz = z % 128;
    }
}

}
