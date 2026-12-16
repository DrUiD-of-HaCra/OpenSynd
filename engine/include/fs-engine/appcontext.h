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
        int intensity = 100; // percent RGB brightness, not damage
    };
    // Stable weapon IDs from weapons.dat; engine does not depend on kernel.
    inline static constexpr std::array<int, 6> kBulletWeaponTypes{ 1, 3, 4, 5, 8, 6 };
    inline static constexpr std::array<const char*, 6> kBulletWeaponNames{ "pistol",  "shotgun",   "uzi",
                                                                           "minigun", "longrange", "laser" };

    // Look up flight and trail settings for this weapon type.
    const BulletProfile& bulletProfile( int weaponType ) const;

    // Update the flight and trail settings for this weapon type.
    void setBulletProfile( int weaponType, BulletProfile profile );

    enum class CombatOption { ExperimentalIPA, ExperimentalChest, FriendlyFire, FlyingBullets, AimCursor, CooldownRing, Weather, Foreground, Count };
    // Save one combat preference while retaining the other profile settings.
    void updateCombatOption( CombatOption option, bool enabled );

    // Return the active ipa model preference.
    bool experimentalIPA( ) const { return combatOptions_[0]; }

    // Change the ipa model option for this session.
    void setExperimentalIPA( bool enabled ) { combatOptions_[0] = enabled; }

    // Return the active chest model preference.
    bool experimentalChest( ) const { return combatOptions_[1]; }

    // Change the chest model option for this session.
    void setExperimentalChest( bool enabled ) { combatOptions_[1] = enabled; }

    // Return the active friendly fire preference.
    bool friendlyFire( ) const { return combatOptions_[2]; }

    // Change the friendly fire option for this session.
    void setFriendlyFire( bool enabled ) { combatOptions_[2] = enabled; }

    // Return the active flying bullets preference.
    bool flyingBullets( ) const { return combatOptions_[3]; }

    // Change the flying bullets option for this session.
    void setFlyingBullets( bool enabled ) { combatOptions_[3] = enabled; }

    // Return the active aim cursor preference.
    bool aimCursor( ) const { return combatOptions_[4]; }

    // Change the aim cursor option for this session.
    void setAimCursor( bool enabled ) { combatOptions_[4] = enabled; }

    // Return the active cooldown ring preference.
    bool cooldownRing( ) const { return combatOptions_[5]; }

    // Change the cooldown ring option for this session.
    void setCooldownRing( bool enabled ) { combatOptions_[5] = enabled; }

    // Apply the regional weather profile to this mission.
    bool weatherEnabled( ) const { return combatOptions_[6]; }

    // Reveal squad members when foreground scenery covers them.
    bool foregroundCutout( ) const { return combatOptions_[7]; }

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

    AppContext();
    ~AppContext();

    //! Reads the game config file from the given path
    void readConfiguration(const std::string& iniPath, const std::string& userConfFolder);

    bool isFullScreen() { return fullscreen_; }
    int getWindowScale() const { return windowScale_; }
    bool isFreeScaling() const { return freeScaling_; }
    int getWindowWidth() const { return windowWidth_; }
    int getWindowHeight() const { return windowHeight_; }

    bool isPlayIntro() { return playIntro_; }

    bool isTestFiles() { return test_files_; }
    //! Return the sound volume parameter
    int getSoundVolume() { return soundVolume_; }

    // Return the persistent music level.
    int getMusicVolume( ) const { return musicVolume_; }

    // Save basic preferences before changing their in-memory values.
    void updatePreferences( bool fullscreen, int scale, int sound, int music );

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

private:
    /*! True means the game will run in fullscreen. */
    static BulletProfile defaultBulletProfile( int weaponType );
    std::array<BulletProfile, 6> bulletProfiles_{};
    std::array<bool, static_cast<size_t>( CombatOption::Count )> combatOptions_{true,true,false,true,true,true,true,true};
    bool civilianStress_ = true;
    int npcFleeSpeed_ = 250;
    bool criminalSurvival_ = true;
    bool corpseReactions_ = true;
    bool agentLoot_ = true;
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
    int soundVolume_;
    int musicVolume_ = 100;
};

}

#define g_Ctx   fs_eng::AppContext::singleton()

#endif // CORE_APPCONTEXT_H_
