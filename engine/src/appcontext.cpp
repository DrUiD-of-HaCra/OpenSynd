/*
 *  FreeSynd - a remake of the classic Bullfrog game "Syndicate".
 *
 *   Copyright (C) 2005  Stuart Binge  <skbinge@gmail.com>
 *   Copyright (C) 2005  Joost Peters  <joostp@users.sourceforge.net>
 *   Copyright (C) 2006  Trent Waddington <qg@biodome.org>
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

#include "fs-engine/appcontext.h"

#include <locale>
#include <algorithm>
#include <format>

#include "fs-utils/io/file.h"
#include "fs-utils/log/log.h"
#include "fs-utils/debug/debug.h"
#include "fs-engine/system/system.h"

namespace fs_eng {

// Return the starting flight and trail settings for the weapon.
AppContext::BulletProfile AppContext::defaultBulletProfile( int weaponType )
{
    return weaponType == 6 ? BulletProfile{ 90, 200, 100, 120 } : BulletProfile{ };
}

AppContext::AppContext() {
    for ( size_t i = 0; i < bulletProfiles_.size( ); ++i )
    {
        bulletProfiles_[i] = defaultBulletProfile( kBulletWeaponTypes[i] );
    }
    time_for_click_ = 80;
    fullscreen_ = false;
    windowScale_ = 1;
    playIntro_ = true;
    language_ = NULL;
    soundVolume_ = 0;
}

AppContext::~AppContext() {
    if (language_) {
        delete language_;
        language_ = NULL;
    }
}

/*!
 * Read configuration in freesynd.ini and user.conf
 * @param iniFolder 
 * @param userConfFolder
 * @throw InitializationFailedException if any problem during reading config files
 */
void AppContext::readConfiguration(const std::string& iniFolder, const std::string& userConfFolder) {

    readFreesyndIni(iniFolder);

    readOrCreateUserConf(userConfFolder);
}

/*!
 * @brief Read configuration in freesynd.ini
 * @param iniFolder Folder where freesynd.ini file should be
 * @throw InitializationFailedException if any problem during reading config file
 */
void AppContext::readFreesyndIni(const std::string& iniFolder) {
    ConfigFile freesyndIni;

    if (!fs_utl::File::getFreesyndConf(iniFolder, freesyndIni)) {
        throw InitializationFailedException(std::format("Failed to read configuration in folder: {}", iniFolder));
    }

    time_for_click_ = freesyndIni.read("time_for_click", 80u);

    std::string freesynDataDir;
    if (freesyndIni.readInto(freesynDataDir, "freesynd_data_dir")) {
        fs_utl::File::setFreesyndDataFolder(freesynDataDir);
    } else {
        throw InitializationFailedException("Cannot find key freesynd_data_dir in config file freesynd.ini");
    }


    std::string originalDataDir;
    if (freesyndIni.readInto(originalDataDir, "data_dir")) {
        fs_utl::File::setOriginalDataFolder(originalDataDir);
    } else {
        throw InitializationFailedException("Cannot find key data_dir in config file freesynd.ini");
    }
}

/** \brief
 *
 * \param userConfFolder const std::string& Only set if there was a Cli param
 * @throw InitializationFailedException if any problem during reading config file
 */
void AppContext::readOrCreateUserConf(const std::string& userConfFolder) {
    ConfigFile userConf;
    fs::path userConfFullpath;

    if(!fs_utl::File::getOrCreateUserConfFolder(userConfFolder)) {
        throw InitializationFailedException(
                std::format("Failed to read user configuration in folder: {}", userConfFolder));
    }

    bool confExist = fs_utl::File::getUserConfFullPath(userConfFullpath);

    if (confExist) {
        // Load file
        FSINFO( Log::k_FLG_IO, "AppContext", "readOrCreateUserConf",
                ("Reading user configuration from existing file: %s",
                  Log::pathText( userConfFullpath ).c_str( )) );
        std::ifstream in( userConfFullpath );

        if( !in ) {
            throw InitializationFailedException("Failed to read user configuration");
        }

        in >> userConf;
    }

    fullscreen_ = userConf.read("fullscreen", false);
    windowScale_ = std::clamp( userConf.read( "window_scale", 1 ), 1, 8 );
    freeScaling_ = userConf.read( "free_scaling", false );
    windowWidth_ = std::clamp( userConf.read( "window_width", kScreenWidth ), kScreenWidth, 16384 );
    windowHeight_ = std::clamp( userConf.read( "window_height", kScreenHeight ), kScreenHeight, 16384 );
    playIntro_ = userConf.read("play_intro", true);
    test_files_ = userConf.read("test_data", true);
    soundVolume_ = std::clamp( userConf.read( "sound_volume", 100 ), 0, 128 );
    musicVolume_ = std::clamp( userConf.read( "music_volume", 100 ), 0, 128 );
    cameraSpeed_ = std::clamp( userConf.read( "camera_speed", 480 ), 60, 1200 );
    experimentalIPA_ = userConf.read( "experimental_ipa", true );
    experimentalChest_ = userConf.read( "experimental_chest", true );
    friendlyFire_ = userConf.read( "friendly_fire", false );
    weatherEnabled_ = userConf.read( "weather", true );
    aimCursor_ = userConf.read( "aim_cursor", true );
    cooldownRing_ = userConf.read( "cooldown_ring", true );
    fs_utl::DebugConsole::instance( ).environment.weatherEffects = weatherEnabled_;
    rtsSelection_ = userConf.read( "rts_selection", true );
    foregroundCutout_ = userConf.read( "foreground_cutout", true );
    squadFormation_ = userConf.read( "squad_formation", true );
    agentObservation_ = userConf.read( "agent_observation", true );
    civilianStress_ = userConf.read( "civilian_stress", true );
    setNpcFleeSpeed( userConf.read( "npc_flee_speed", 250 ) );
    criminalSurvival_ = userConf.read( "criminal_survival", true );
    corpseReactions_ = userConf.read( "corpse_reactions", true );
    agentLoot_ = userConf.read( "agent_loot", true );
    flyingBullets_ = userConf.read( "flying_bullets", true );
    for ( size_t i = 0; i < kBulletWeaponTypes.size( ); ++i )
    {
        const auto prefix = std::format( "bullet.{}.", kBulletWeaponNames[i] );
        const auto defaults = defaultBulletProfile( kBulletWeaponTypes[i] );
        setBulletProfile( kBulletWeaponTypes[i],
                          { userConf.read<int>( prefix + "speed", defaults.speed ),
                            userConf.read<int>( prefix + "length", defaults.length ),
                            userConf.read<int>( prefix + "intensity", defaults.intensity ),
                            userConf.read<int>( prefix + "fade_ms", defaults.fadeMs ) } );
    }
    movementSmoothing_ = userConf.read( "movement_smoothing", true );
    softPedCollision_ = userConf.read( "soft_ped_collision", true );
    const int languageID = userConf.read("language", 0);
    std::string defaultDir;
    fs_utl::File::getDefaultSaveFolder(defaultDir);
    std::string saveDataDir(userConf.read("save_data_dir", defaultDir));
    fs_utl::File::upsertSaveDataFolder(saveDataDir);

    if (!confExist) {
        // Save first ini file with default parameters
        FSINFO(
            Log::k_FLG_IO, "AppContext", "readConfiguration",
            ("Initializing user configuration file in %s\n", Log::pathText( userConfFullpath ).c_str( )) );
        userConf.add("fullscreen", fullscreen_);
        userConf.add( "window_scale", windowScale_ );
        userConf.add( "free_scaling", freeScaling_ );
        userConf.add( "window_width", windowWidth_ );
        userConf.add( "window_height", windowHeight_ );
        userConf.add("play_intro", playIntro_);
        userConf.add("test_data", test_files_);
        userConf.add("language", languageID);
        userConf.add("save_data_dir", saveDataDir);
        userConf.add("sound_volume", soundVolume_);
        userConf.add( "camera_speed", cameraSpeed_ );
        userConf.add( "experimental_ipa", experimentalIPA_ );
        userConf.add( "experimental_chest", experimentalChest_ );
        userConf.add( "friendly_fire", friendlyFire_ );
        userConf.add( "aim_cursor", aimCursor_ );
        userConf.add( "cooldown_ring", cooldownRing_ );
        userConf.add( "weather", weatherEnabled_ );
        userConf.add( "rts_selection", rtsSelection_ );
        userConf.add( "foreground_cutout", foregroundCutout_ );
        userConf.add( "squad_formation", squadFormation_ );
        userConf.add( "agent_observation", agentObservation_ );
        userConf.add( "civilian_stress", civilianStress_ );
        userConf.add( "npc_flee_speed", npcFleeSpeed_ );
        userConf.add( "criminal_survival", criminalSurvival_ );
        userConf.add( "corpse_reactions", corpseReactions_ );
        userConf.add( "agent_loot", agentLoot_ );
        userConf.add( "flying_bullets", flyingBullets_ );
        addBulletProfiles( userConf );
        userConf.add( "movement_smoothing", movementSmoothing_ );
        userConf.add( "soft_ped_collision", softPedCollision_ );

        if (!updateUserConf(userConf, userConfFullpath)) {
            throw InitializationFailedException(std::format("Failed to update user configuration in folder: {}", userConfFullpath.string()));
        }
    }

    readLanguage(languageID);
}

bool AppContext::updateUserConf(const ConfigFile& userConf, const std::filesystem::path userConfPath) {
    const auto temporary = userConfPath.string( ) + ".tmp";
    try {
        std::ofstream file( temporary, std::ios::out | std::ios::trunc );
        if (file) {
            file << userConf;
            file.close();
            if ( !file )
            {
                std::error_code error;
                std::filesystem::remove( temporary, error );
                return false;
            }
        } else {
            FSERR( Log::k_FLG_IO, "AppContext", "readConfiguration",
                   ("Cannot write new configuration to file %s", Log::pathText( userConfPath ).c_str( )) )
            return false;
        }
        return fs_utl::File::replaceFile( temporary, userConfPath.string( ) );
    } catch (...) {
        FSERR(Log::k_FLG_IO, "AppContext", "readConfiguration", ("Error while writing configuration to file"))
        return false;
    }
}

// Look up flight and trail settings for this weapon type.
const AppContext::BulletProfile& AppContext::bulletProfile( int weaponType ) const
{
    const auto found = std::find( kBulletWeaponTypes.begin( ), kBulletWeaponTypes.end( ), weaponType );
    if ( found == kBulletWeaponTypes.end( ) )
    {
        throw std::invalid_argument( "Weapon has no bullet profile" );
    }
    return bulletProfiles_[static_cast<size_t>( found - kBulletWeaponTypes.begin( ) )];
}

// Update the flight and trail settings for this weapon type.
void AppContext::setBulletProfile( int weaponType, BulletProfile profile )
{
    const auto found = std::find( kBulletWeaponTypes.begin( ), kBulletWeaponTypes.end( ), weaponType );
    if ( found == kBulletWeaponTypes.end( ) )
    {
        throw std::invalid_argument( "Weapon has no bullet profile" );
    }
    profile.speed = std::clamp( profile.speed, 1, 240 );
    profile.length = std::clamp( profile.length, 0, 400 );
    profile.intensity = std::clamp( profile.intensity, 0, 100 );
    profile.fadeMs = std::clamp( profile.fadeMs, 0, 2000 );
    bulletProfiles_[static_cast<size_t>( found - kBulletWeaponTypes.begin( ) )] = profile;
}

// Add the weapon-specific settings to the supplied configuration.
void AppContext::addBulletProfiles( ConfigFile& conf ) const
{
    for ( size_t i = 0; i < bulletProfiles_.size( ); ++i )
    {
        const auto prefix = std::format( "bullet.{}.", kBulletWeaponNames[i] );
        conf.add( prefix + "speed", bulletProfiles_[i].speed );
        conf.add( prefix + "length", bulletProfiles_[i].length );
        conf.add( prefix + "intensity", bulletProfiles_[i].intensity );
        conf.add( prefix + "fade_ms", bulletProfiles_[i].fadeMs );
    }
}

// Persist projectile settings to the user configuration.
void AppContext::saveBulletProfiles( )
{
    std::filesystem::path path;
    fs_utl::File::getUserConfFullPath( path );
    ConfigFile conf( path.string( ) );
    conf.add( "flying_bullets", flyingBullets_ );
    addBulletProfiles( conf );
    if ( !updateUserConf( conf, path ) )
    {
        throw std::runtime_error( "Cannot save bullet profiles" );
    }
}

namespace
{
struct BulletParameter
{
    const char* name;
    int AppContext::BulletProfile::* member;
    int minimum;
    int maximum;
    const char* help;
};
constexpr BulletParameter bulletParameters[]{
    { "speed", &AppContext::BulletProfile::speed, 1, 240, "Bullet speed in tiles/s, 1..240 (new shots)" },
    { "length", &AppContext::BulletProfile::length, 0, 400,
      "Trace length in percent of a tile, 0..400 (new shots)" },
    { "intensity", &AppContext::BulletProfile::intensity, 0, 100,
      "Trace brightness and moving-light power percent, 0..100 (new shots)" },
    { "fade_ms", &AppContext::BulletProfile::fadeMs, 0, 2000,
      "Light fade after contact in simulation ms, 0..2000 (new shots)" } };
}

// Register the projectile tuning commands.
void AppContext::registerBulletConsole( )
{
    auto& console = fs_utl::DebugConsole::instance( );
    for ( size_t i = 0; i < kBulletWeaponTypes.size( ); ++i )
    {
        const int weaponType = kBulletWeaponTypes[i];
        for ( const auto parameter : bulletParameters )
        {
            console.registerVariable(
                std::format( "gameplay.bullets.{}.{}", kBulletWeaponNames[i], parameter.name ),
                parameter.help,
                [this, weaponType, parameter]
                {
                    return std::to_string( bulletProfile( weaponType ).*parameter.member );
                },
                [this, weaponType, parameter]( const std::string& value )
                {
                    auto profile = bulletProfile( weaponType );
                    profile.*parameter.member =
                        fs_utl::DebugInteger( value, parameter.minimum, parameter.maximum );
                    setBulletProfile( weaponType, profile );
                } );
        }
    }
    console.registerCommand( "gameplay.bullets.save", "Save bullet profiles and flying_bullets to user.conf",
                             [this]( const fs_utl::DebugConsole::Arguments& args )
                             {
                                 if ( !args.empty( ) )
                                 {
                                     throw std::invalid_argument( "Usage: gameplay.bullets.save" );
                                 }
                                 saveBulletProfiles( );
                                 return std::string( "Bullet profiles saved to user.conf" );
                             } );
}

// Remove the projectile tuning commands.
void AppContext::unregisterBulletConsole( )
{
    auto& console = fs_utl::DebugConsole::instance( );
    for ( const auto name : kBulletWeaponNames )
    {
        for ( const auto parameter : bulletParameters )
        {
            console.unregisterVariable( std::format( "gameplay.bullets.{}.{}", name, parameter.name ) );
        }
    }
    console.unregisterCommand( "gameplay.bullets.save" );
}

// Persist the scaling mode; the renderer applies it on the next launch.
void AppContext::updateFreeScaling( bool enabled )
{
    std::filesystem::path path;
    fs_utl::File::getUserConfFullPath( path );
    ConfigFile conf( path.string( ) );
    conf.add( "free_scaling", enabled );
    if ( !updateUserConf( conf, path ) )
    {
        throw std::runtime_error( "Cannot save scaling mode" );
    }
    freeScaling_ = enabled;
}

// Apply the camera speed and save it to the user configuration.
void AppContext::updateCameraSpeed( int speed )
{
    speed = std::clamp( speed, 60, 1200 );
    std::filesystem::path path;
    fs_utl::File::getUserConfFullPath( path );
    ConfigFile conf( path.string( ) );
    conf.add( "camera_speed", speed );
    if ( !updateUserConf( conf, path ) )
    {
        throw std::runtime_error( "Cannot save camera speed" );
    }
    cameraSpeed_ = speed;
}

// Clamp the NPC escape speed to the supported percentage range.
void AppContext::setNpcFleeSpeed( int percent )
{
    npcFleeSpeed_ = std::clamp( percent, 100, 500 );
}

// Apply and save the setting for experimental IPA rules.
void AppContext::updateExperimentalIPA( bool enabled )
{
    std::filesystem::path path;
    fs_utl::File::getUserConfFullPath( path );
    ConfigFile conf( path.string( ) );
    conf.add( "experimental_ipa", enabled );
    if ( !updateUserConf( conf, path ) )
    {
        throw std::runtime_error( "Cannot save IPA model setting" );
    }
    experimentalIPA_ = enabled;
}

// Apply and save the setting for friendly fire for the squad.
void AppContext::updateFriendlyFire( bool enabled )
{
    std::filesystem::path path;
    fs_utl::File::getUserConfFullPath( path );
    ConfigFile conf( path.string( ) );
    conf.add( "friendly_fire", enabled );
    if ( !updateUserConf( conf, path ) )
    {
        throw std::runtime_error( "Cannot save friendly fire setting" );
    }
    friendlyFire_ = enabled;
}

// Apply and save the setting for the mission aim cursor.
void AppContext::updateAimCursor( bool enabled )
{
    std::filesystem::path path;
    fs_utl::File::getUserConfFullPath( path );
    ConfigFile conf( path.string( ) );
    conf.add( "aim_cursor", enabled );
    if ( !updateUserConf( conf, path ) )
    {
        throw std::runtime_error( "Cannot save aim cursor setting" );
    }
    aimCursor_ = enabled;
}

// Apply and save the setting for the shot cooldown ring.
void AppContext::updateCooldownRing( bool enabled )
{
    std::filesystem::path path;
    fs_utl::File::getUserConfFullPath( path );
    ConfigFile conf( path.string( ) );
    conf.add( "cooldown_ring", enabled );
    if ( !updateUserConf( conf, path ) )
    {
        throw std::runtime_error( "Cannot save cooldown ring setting" );
    }
    cooldownRing_ = enabled;
}

// Apply and save the setting for regional weather.
void AppContext::updateWeatherEnabled( bool enabled )
{
    std::filesystem::path path;
    fs_utl::File::getUserConfFullPath( path );
    ConfigFile conf( path.string( ) );
    conf.add( "weather", enabled );
    if ( !updateUserConf( conf, path ) )
    {
        throw std::runtime_error( "Cannot save weather setting" );
    }
    weatherEnabled_ = enabled;
    fs_utl::DebugConsole::instance( ).environment.weatherEffects = enabled;
}

// Apply and save the setting for experimental chest implant rules.
void AppContext::updateExperimentalChest( bool enabled )
{
    std::filesystem::path path;
    fs_utl::File::getUserConfFullPath( path );
    ConfigFile conf( path.string( ) );
    conf.add( "experimental_chest", enabled );
    if ( !updateUserConf( conf, path ) )
    {
        throw std::runtime_error( "Cannot save Chest model setting" );
    }
    experimentalChest_ = enabled;
}

/*!
 * Loads the right language file based on the given language id.
 * If id is 0, then look in the CTYPE category of the system Locale,
 * to find the language. By default, the language is English.
 * @param languageId const int
 * @throw InitializationFailedException if any problem during reading language file
 *
 */
// Persist one combat option after a successful profile write.
void AppContext::updateCombatOption( CombatOption option, bool enabled )
{
    static constexpr const char* keys[]{ "experimental_ipa", "experimental_chest", "friendly_fire",
                                        "flying_bullets", "aim_cursor", "cooldown_ring", "weather", "foreground_cutout" };
    bool* values[]{ &experimentalIPA_, &experimentalChest_, &friendlyFire_, &flyingBullets_,
                    &aimCursor_, &cooldownRing_, &weatherEnabled_, &foregroundCutout_ };
    static_assert( std::size( values ) == std::size( keys ) );
    static_assert( std::size( values ) == static_cast<size_t>( CombatOption::Count ) );
    const auto index = static_cast<size_t>( option );
    if ( index >= std::size( values ) )
    {
        throw std::invalid_argument( "Unknown combat setting" );
    }
    std::filesystem::path path;
    fs_utl::File::getUserConfFullPath( path );
    ConfigFile conf( path.string( ) );
    conf.add( keys[index], enabled );
    if ( !updateUserConf( conf, path ) )
    {
        throw std::runtime_error( "Cannot save combat setting" );
    }
    *values[index] = enabled;
}

// Persist the complete basic settings selection without losing existing options.
void AppContext::updatePreferences( bool fullscreen, int scale, int sound, int music )
{
    std::filesystem::path path;
    fs_utl::File::getUserConfFullPath( path );
    ConfigFile conf( path.string( ) );
    scale = std::clamp( scale, 1, 8 );
    sound = std::clamp( sound, 0, 128 );
    music = std::clamp( music, 0, 128 );
    conf.add( "fullscreen", fullscreen );
    conf.add( "window_scale", scale );
    conf.add( "free_scaling", freeScaling_ );
    conf.add( "sound_volume", sound );
    conf.add( "music_volume", music );
    if ( !updateUserConf( conf, path ) )
    {
        throw std::runtime_error( "Cannot save settings" );
    }
    fullscreen_ = fullscreen;
    windowScale_ = scale;
    soundVolume_ = sound;
    musicVolume_ = music;
}

void AppContext::readLanguage(const int languageId) {
    std::string filename;
        
    switch (languageId) {
    case 1:
        curr_language_ = fs_eng::FRENCH;
        break;
    case 2:
        curr_language_ = fs_eng::ITALIAN;
        break;
    case 3:
        curr_language_ = fs_eng::GERMAN;
        break;
    case 4:
        curr_language_ = fs_eng::ENGLISH;
        break;
    default: // In this case, we use the OS locale to define the language
        curr_language_ = g_System.getLanguageFromSystem();
        break;
    }

    switch (curr_language_) {
        case fs_eng::FRENCH:
            filename = "lang/french.lng";
            break;
        case fs_eng::ITALIAN:
            filename = "lang/italian.lng";
            break;
        case fs_eng::GERMAN:
            filename = "lang/german.lng";
            break;
        default:
            filename = "lang/english.lng";
            break;
    }

    try {
        language_ = new ConfigFile(fs_utl::File::getFreesyndDataFullPath(filename));
    } catch (...) {
        language_ = NULL;
        throw InitializationFailedException(std::format("Unable to load language file : {}", filename));
    }
}

std::string AppContext::getMessage(const std::string & id) {
    std::string msg;
    getMessage(id, msg);
    return msg;
}

void AppContext::getMessage(const std::string & id, std::string & msg) {
    if (!language_ || !language_->readInto(msg, id)) {
        msg = "?";
    }
}

/*!
 * Set the play intro parameter in the config file.
 * \param files
 */
void AppContext::updateIntroFlag() {
    std::filesystem::path userConfPath;
    fs_utl::File::getUserConfFullPath(userConfPath);
    LOG( Log::k_FLG_IO, "AppContext", "updateIntroFlag",
         ("Setting play_intro to false in %s", Log::pathText( userConfPath ).c_str( )) )
    ConfigFile conf(userConfPath.string());
    conf.add("play_intro", false);

    updateUserConf(conf, userConfPath);
}

void AppContext::deactivateTestFlag() {
    std::filesystem::path userConfPath;
    fs_utl::File::getUserConfFullPath(userConfPath);
    LOG( Log::k_FLG_IO, "AppContext", "deactivateTestFlag",
         ("Setting test_data to false in %s", Log::pathText( userConfPath ).c_str( )) )
    ConfigFile conf(userConfPath.string());
    conf.add("test_data", false);

    updateUserConf(conf, userConfPath);
}

/*!
 * Update the sound_volume parameter in the config file 
 * @param volume new volume. Must greater or equal zero
 */
void AppContext::updateSoundVolume(int volume) {
    if (volume < 0) {
        return;
    }
    std::filesystem::path userConfPath;
    fs_utl::File::getUserConfFullPath(userConfPath);
    LOG( Log::k_FLG_IO, "AppContext", "updateSoundVolume",
         ("Updating sound volume to %d in %s", volume, Log::pathText( userConfPath ).c_str( )) )
    ConfigFile conf(userConfPath.string());
    conf.add("sound_volume", volume);

    updateUserConf(conf, userConfPath);
}

}
