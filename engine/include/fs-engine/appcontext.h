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

#ifndef CORE_APPCONTEXT_H_
#define CORE_APPCONTEXT_H_

#include <filesystem>
#include <array>

#include "fs-utils/common.h"
#include "fs-utils/misc/singleton.h"
#include "fs-utils/io/configfile.h"
#include "fs-engine/enginecommon.h"

namespace fs_eng {
/*!
 * This class stores application level parameters.
 */
class AppContext : public Singleton < AppContext > {
public:
    struct BulletProfile
    {
        int speed = 60;      // tiles/s
        int length = 25;     // percent of a tile
        int intensity = 100; // percent RGB brightness and moving-light power, not damage
        int fadeMs = 120;    // simulation ms of light fade after contact, 0 disables fade
    };
    // Stable weapon IDs from weapons.dat; engine does not depend on kernel.
    inline static constexpr std::array<int, 6> kBulletWeaponTypes{ 1, 3, 4, 5, 8, 6 };
    inline static constexpr std::array<const char*, 6> kBulletWeaponNames{ "pistol",  "shotgun",   "uzi",
                                                                           "minigun", "longrange", "laser" };

    // Look up flight and trail settings for this weapon type.
    const BulletProfile& bulletProfile( int weaponType ) const;

    // Update the flight and trail settings for this weapon type.
    void setBulletProfile( int weaponType, BulletProfile profile );

    // Persist projectile settings to the user configuration.
    void saveBulletProfiles( );

    // Register the projectile tuning commands.
    void registerBulletConsole( );

    // Remove the projectile tuning commands.
    void unregisterBulletConsole( );
    AppContext();
    ~AppContext();

    //! Reads the game config file from the given path
    void readConfiguration(const std::string& iniPath, const std::string& userConfFolder);

    bool isFullScreen() { return fullscreen_; }

    // Return the requested integer window scale.
    int getWindowScale( ) const
    {
        return windowScale_;
    }

    // Check whether fractional window scaling is enabled.
    bool isFreeScaling( ) const
    {
        return freeScaling_;
    }

    // Return the configured window width in pixels.
    int getWindowWidth( ) const
    {
        return windowWidth_;
    }

    // Return the configured window height in pixels.
    int getWindowHeight( ) const
    {
        return windowHeight_;
    }

    bool isPlayIntro() { return playIntro_; }

    bool isTestFiles() { return test_files_; }
    //! Return the sound volume parameter
    enum class CombatOption { ExperimentalIPA, ExperimentalChest, FriendlyFire, FlyingBullets, AimCursor, CooldownRing, Weather, Foreground, Count };
    // Save one combat preference while retaining the other profile settings.
    void updateCombatOption( CombatOption option, bool enabled );

    // Persist the display and audio values together.
    void updatePreferences( bool fullscreen, int scale, int sound, int music );

    // Read the saved music volume.
    int getMusicVolume( ) const
    {
        return musicVolume_;
    }

    int getSoundVolume() { return soundVolume_; }

    // Return the configured camera pan speed in pixels per second.
    int cameraSpeed( ) const
    {
        return cameraSpeed_;
    }

    // Apply the camera speed and save it to the user configuration.
    void updateCameraSpeed( int speed );

    // Check whether the settings enable experimental IPA rules.
    bool experimentalIPA( ) const
    {
        return experimentalIPA_;
    }

    // Toggle experimental IPA rules.
    void setExperimentalIPA( bool enabled )
    {
        experimentalIPA_ = enabled;
    }

    // Apply and save the setting for experimental IPA rules.
    void updateExperimentalIPA( bool enabled );

    // Check whether the settings enable experimental chest implant rules.
    bool experimentalChest( ) const
    {
        return experimentalChest_;
    }

    // Toggle experimental chest implant rules.
    void setExperimentalChest( bool enabled )
    {
        experimentalChest_ = enabled;
    }

    // Apply and save the setting for experimental chest implant rules.
    void updateExperimentalChest( bool enabled );

    // Check whether the settings enable friendly fire for the squad.
    bool friendlyFire( ) const
    {
        return friendlyFire_;
    }

    // Check whether the settings enable rectangle selection.
    bool rtsSelection( ) const
    {
        return rtsSelection_;
    }

    // Check whether the settings enable foreground cutouts around agents.
    bool foregroundCutout( ) const
    {
        return foregroundCutout_;
    }

    // Toggle foreground cutouts around agents.
    void setForegroundCutout( bool enabled )
    {
        foregroundCutout_ = enabled;
    }

    // Toggle rectangle selection.
    void setRtsSelection( bool enabled )
    {
        rtsSelection_ = enabled;
    }

    // Check whether the settings enable formation movement.
    bool squadFormation( ) const
    {
        return squadFormation_;
    }

    // Check whether the settings enable idle agent observation.
    bool agentObservation( ) const
    {
        return agentObservation_;
    }

    // Check whether the settings enable civilian reactions to nearby shots.
    bool civilianStress( ) const
    {
        return civilianStress_;
    }

    // Return the configured escape speed as a percentage of walking speed.
    int npcFleeSpeed( ) const
    {
        return npcFleeSpeed_;
    }

    // Clamp the NPC escape speed to the supported percentage range.
    void setNpcFleeSpeed( int percent );

    // Check whether the settings enable gangster survival behavior.
    bool criminalSurvival( ) const
    {
        return criminalSurvival_;
    }

    // Check whether the settings enable pedestrian reactions to visible bodies.
    bool corpseReactions( ) const
    {
        return corpseReactions_;
    }

    // Check whether the settings enable looting by enemy agents.
    bool agentLoot( ) const
    {
        return agentLoot_;
    }

    // Check whether the settings enable projectile flight.
    bool flyingBullets( ) const
    {
        return flyingBullets_;
    }

    // Toggle projectile flight.
    void setFlyingBullets( bool enabled )
    {
        flyingBullets_ = enabled;
    }

    // Toggle looting by enemy agents.
    void setAgentLoot( bool enabled )
    {
        agentLoot_ = enabled;
    }

    // Toggle pedestrian reactions to visible bodies.
    void setCorpseReactions( bool enabled )
    {
        corpseReactions_ = enabled;
    }

    // Toggle gangster survival behavior.
    void setCriminalSurvival( bool enabled )
    {
        criminalSurvival_ = enabled;
    }

    // Toggle civilian reactions to nearby shots.
    void setCivilianStress( bool enabled )
    {
        civilianStress_ = enabled;
    }

    // Toggle idle agent observation.
    void setAgentObservation( bool enabled )
    {
        agentObservation_ = enabled;
    }

    // Check whether the settings enable smoothed squad movement.
    bool movementSmoothing( ) const
    {
        return movementSmoothing_;
    }

    // Toggle smoothed squad movement.
    void setMovementSmoothing( bool enabled )
    {
        movementSmoothing_ = enabled;
    }

    // Toggle formation movement.
    void setSquadFormation( bool enabled )
    {
        squadFormation_ = enabled;
    }

    // Check whether the settings enable soft pedestrian collisions.
    bool softPedCollision( ) const
    {
        return softPedCollision_;
    }

    // Toggle soft pedestrian collisions.
    void setSoftPedCollision( bool enabled )
    {
        softPedCollision_ = enabled;
    }

    // Toggle friendly fire for the squad.
    void setFriendlyFire( bool enabled )
    {
        friendlyFire_ = enabled;
    }

    // Apply and save the setting for friendly fire for the squad.
    void updateFriendlyFire( bool enabled );

    // Check whether the settings enable regional weather.
    bool weatherEnabled( ) const
    {
        return weatherEnabled_;
    }

    // Apply and save the setting for regional weather.
    void updateWeatherEnabled( bool enabled );

    // Check whether the settings enable the mission aim cursor.
    bool aimCursor( ) const
    {
        return aimCursor_;
    }

    // Check whether the settings enable the shot cooldown ring.
    bool cooldownRing( ) const
    {
        return cooldownRing_;
    }

    // Toggle the mission aim cursor.
    void setAimCursor( bool enabled )
    {
        aimCursor_ = enabled;
    }

    // Toggle the shot cooldown ring.
    void setCooldownRing( bool enabled )
    {
        cooldownRing_ = enabled;
    }

    // Apply and save the setting for the mission aim cursor.
    void updateAimCursor( bool enabled );

    // Apply and save the setting for the shot cooldown ring.
    void updateCooldownRing( bool enabled );

    // Save the scaling mode without changing other preferences.
    void updateFreeScaling( bool enabled );

    //! Sets the intro flag to false in the config file
    void updateIntroFlag();
    //! Sets the test files flag to false in the config file
    void deactivateTestFlag();
    //! Sets the sound volume parameter to the given value in the config file
    void updateSoundVolume(int volume);

    uint32_t getTimeForClick() { return time_for_click_; }

    fs_eng::FS_Lang currLanguage(void) {return curr_language_; }
    std::string getMessage(const std::string & id);
    void getMessage(const std::string & id, std::string & msg);

private:
    void readLanguage(const int languageId);
    void readFreesyndIni(const std::string& iniFolder);
    void readOrCreateUserConf(const std::string& userConfFolder);
    bool updateUserConf(const ConfigFile& userConf, const std::filesystem::path userConfPath);

    // Add the weapon-specific settings to the supplied configuration.
    void addBulletProfiles( ConfigFile& conf ) const;

    // Return the starting flight and trail settings for the weapon.
    static BulletProfile defaultBulletProfile( int weaponType );

private:
    /*! True means the game will run in fullscreen. */
    bool fullscreen_;
    int windowScale_;
    bool freeScaling_ = false;
    int windowWidth_ = kScreenWidth;
    int windowHeight_ = kScreenHeight;
    /*! True means the intro will be played.*/
    bool playIntro_;
    /*! Time range between mouse up and down that is treated as click,
     * if it will be longer it will be treated as dragging
    */
    uint32_t time_for_click_;
    /*! True means data files will be verified.*/
    bool test_files_;
    /*! Language file. */
    ConfigFile  *language_;
    fs_eng::FS_Lang curr_language_;
    //! Volume of sound : from 0 to 128
    int musicVolume_ = 100;
    int soundVolume_;
    int cameraSpeed_ = 480;
    bool experimentalIPA_ = true;
    bool experimentalChest_ = true;
    bool friendlyFire_ = false;
    bool weatherEnabled_ = true;
    bool aimCursor_ = true;
    bool cooldownRing_ = true;
    bool rtsSelection_ = true;
    bool foregroundCutout_ = true;
    bool squadFormation_ = true;
    bool agentObservation_ = true;
    bool civilianStress_ = true;
    int npcFleeSpeed_ = 250;
    bool criminalSurvival_ = true;
    bool corpseReactions_ = true;
    bool agentLoot_ = true;
    bool flyingBullets_ = true;
    std::array<BulletProfile, 6> bulletProfiles_{ };
    bool movementSmoothing_ = true;
    bool softPedCollision_ = true;
};

}

#define g_Ctx   fs_eng::AppContext::singleton()

#endif // CORE_APPCONTEXT_H_
