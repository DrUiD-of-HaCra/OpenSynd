#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace fs_utl
{
enum class Weather
{
    Original,
    Clear,
    Rainy,
    Storm,
    Bad,
    Foggy,
    Autumn,
    Spring,
    Summer,
    Winter,
    Cold
};
inline constexpr std::array<std::string_view, 11> weatherNames = {
    "original", "clear", "rainy", "storm", "bad", "foggy", "autumn", "spring", "summer", "winter", "cold" };

// Map the weather profile to its environment table index.
inline int weatherIndex( std::string_view text )
{
    for ( int i = 0; i < int( weatherNames.size( ) ); ++i )
    {
        if ( weatherNames[i] == text )
        {
            return i;
        }
    }
    return -1;
}
struct EnvironmentSettings
{
    int enabled = 1;
    int cycle = 1;
    int steps = 16;
    int daySeconds = 240;
    int precipitation = 1;
    int dayAmbient = 100;
    int nightAmbient = 15;
    int flash = 0;
    int sync = 1;
    int clock = 1;
    int rainDensity = 600;
    int rainVariation = 1;
    int splashes = 1;
    int weatherEffects = 1;
    double hour = 12;
    double transition = 2;
    Weather weather = Weather::Original;
    uint64_t clockRevision = 0;
};

// Quantize the environment transition to the requested steps.
inline double environmentQuantize( double value, int steps )
{
    return std::round( std::clamp( value, 0.0, 1.0 ) * steps ) / steps;
}

// Mix the weather seed for repeatable presentation.
inline uint32_t weatherHash( uint32_t value )
{
    value ^= value >> 16;
    value *= 0x7feb352du;
    value ^= value >> 15;
    value *= 0x846ca68bu;
    return value ^ (value >> 16);
}
struct EnvironmentView
{
    bool enabled = false;
    double hour = 12;
    double ambient = 0.2;
    double flash = 0;
    double rain = 0;
    double snow = 0;
    double snowCover = 0;
    std::array<double, 3> tint = { 1, 1, 1 };
    std::array<double, 3> fog = { 0, 0, 0 };
    std::array<double, 3> dayTint = { 1, 1, 1 };
    std::array<double, 11> paletteWeights = { 1 };
    double fogAmount = 0;
    double rainDensity = 6;
    bool rainVariation = true;
    bool splashes = true;

    // Calculate artificial light intensity for the current time of day.
    double artificialLightStrength( bool automatic = true ) const
    {
        if ( !automatic || !enabled || hour < 8 )
        {
            return 1;
        }
        const double blend = std::clamp( (hour-18) / 2, 0.0, 1.0 );
        return blend * blend * (3 - 2 * blend);
    }

    // Check whether artificial lights are active.
    bool artificialLights( bool automatic = true ) const
    {
        return artificialLightStrength( automatic ) > 0;
    }

    // Apply the environmental tint and effects to the supplied color.
    std::array<int, 3> color( int r, int g, int b, double emission = 0, bool ground = false ) const
    {
        std::array<int, 3> result = { r, g, b };
        if ( !enabled )
        {
            return result;
        }
        const double boost = (std::max)( 1.0, ambient );
        for ( int i = 0; i < 3; ++i )
        {
            double value = result[i] * tint[i];
            value = value * (1-fogAmount) + fog[i] * fogAmount;
            if ( ground )
            {
                value = value * (1-snowCover) + 225 * snowCover;
            }
            value = (value*boost) * (1-flash) + 255 * flash;
            // Self emission keeps authored colors through night/weather grading.
            value = value * (1-emission) + result[i] * emission;
            result[i] = int( std::lround( std::clamp( value, 0.0, 255.0 ) ) );
        }
        return result;
    }
};
class EnvironmentState
{
public:

    // Evaluate the environment at the current simulation and campaign time.
    EnvironmentView sample( const EnvironmentSettings& settings, double time, double ambient,
                            double campaignHour = -1 )
    {
        const auto effectiveWeather = settings.weatherEffects ? settings.weather : Weather::Original;
        if ( !initialized_ || time < lastTime_ )
        {
            clockHour_ = settings.hour;
            clockStart_ = time;
            weatherStart_ = time;
            target_ = effectiveWeather;
            fromProfile_ = targetProfile_ = lastProfile_ = weather( effectiveWeather );
            previous_ = settings;
            initialized_ = true;
            fromWeights_ = targetWeights_ = { };
            fromWeights_[int( effectiveWeather )] = targetWeights_[int( effectiveWeather )] = 1;
        }
        lastTime_ = time;
        const double oldHour =
            previous_.sync && previous_.cycle && lastCampaignHour_ >= 0
                ? lastCampaignHour_
                : std::fmod(
                      clockHour_ +
                          (previous_.cycle ? (time-clockStart_) * 24 / previous_.daySeconds : 0) + 24,
                      24 );
        if ( settings.hour != previous_.hour || settings.clockRevision != previous_.clockRevision ||
             settings.cycle != previous_.cycle || settings.daySeconds != previous_.daySeconds ||
             settings.sync != previous_.sync )
        {
            clockHour_ = settings.hour != previous_.hour || settings.clockRevision != previous_.clockRevision
                             ? settings.hour
                             : oldHour;
            clockStart_ = time;
        }
        if ( effectiveWeather != target_ )
        {
            // Evaluate the old blend at this instant before changing its target.
            const double oldBlend =
                previous_.transition <= 0
                    ? 1
                    : std::clamp( (time-weatherStart_) / previous_.transition, 0.0, 1.0 );
            for ( size_t i = 0; i < fromWeights_.size( ); ++i )
            {
                fromWeights_[i] = fromWeights_[i] * (1-oldBlend) + targetWeights_[i] * oldBlend;
            }
            targetWeights_ = { };
            targetWeights_[int( effectiveWeather )] = 1;
            fromProfile_ = blendProfiles( fromProfile_, targetProfile_, oldBlend );
            target_ = effectiveWeather;
            targetProfile_ = weather( target_ );
            weatherStart_ = time;
        }
        if ( !settings.weatherEffects )
        {
            fromProfile_ = targetProfile_ = lastProfile_ = weather( Weather::Original );
            fromWeights_ = targetWeights_ = { };
            fromWeights_[0] = targetWeights_[0] = 1;
        }
        previous_ = settings;
        EnvironmentView view;
        view.ambient = ambient;
        view.hour = std::fmod(
            clockHour_ + (settings.cycle ? (time-clockStart_) * 24 / settings.daySeconds : 0) + 24,
            24 );
        if ( settings.sync && settings.cycle && campaignHour >= 0 )
        {
            view.hour = campaignHour;
        }
        lastCampaignHour_ = settings.sync && settings.cycle ? campaignHour : -1;
        view.rainDensity = settings.rainDensity / 100.0;
        view.rainVariation = settings.rainVariation != 0;
        view.splashes = settings.splashes != 0;
        if ( !settings.enabled )
        {
            return view;
        }
        view.enabled = true;
        constexpr std::array<double, 8> times = { 0, 5, 7, 8, 18, 20, 21, 24 };
        constexpr std::array<double, 8> sun = { 0, 0, 0.35, 1, 1, 0.3, 0, 0 };
        constexpr std::array<std::array<double, 3>, 8> colors = { { { 0.6, 0.72, 1.0 },
                                                                    { 0.6, 0.72, 1.0 },
                                                                    { 1.08, 0.8, 0.64 },
                                                                    { 1, 1, 1 },
                                                                    { 1, 1, 1 },
                                                                    { 1.12, 0.72, 0.56 },
                                                                    { 0.6, 0.72, 1 },
                                                                    { 0.6, 0.72, 1 } } };
        int segment = 0;
        while ( segment < 6 && view.hour >= times[segment + 1] )
        {
            ++segment;
        }
        const double blend = environmentQuantize(
            (view.hour - times[segment]) / (times[segment + 1] - times[segment]), settings.steps );
        const double sunlight = sun[segment] * (1-blend) + sun[segment + 1] * blend;
        view.ambient =
            (settings.nightAmbient + (settings.dayAmbient-settings.nightAmbient) * sunlight) / 100.0;
        for ( int i = 0; i < 3; ++i )
        {
            view.tint[i] = colors[segment][i] * (1-blend) + colors[segment + 1][i] * blend;
        }
        view.dayTint = view.tint;
        const double paletteBlend =
            settings.transition <= 0 ? 1
                                     : std::clamp( (time-weatherStart_) / settings.transition, 0.0, 1.0 );
        for ( size_t i = 0; i < view.paletteWeights.size( ); ++i )
        {
            view.paletteWeights[i] =
                fromWeights_[i] * (1-paletteBlend) + targetWeights_[i] * paletteBlend;
        }
        const auto source = fromProfile_;
        const auto target = targetProfile_;
        const double weatherBlend = paletteBlend;
        const auto mix = [&]( double a, double b )
        {
            return a * (1-weatherBlend) + b * weatherBlend;
        };
        view.ambient *= mix( source.ambient, target.ambient );
        for ( int i = 0; i < 3; ++i )
        {
            view.tint[i] *= mix( source.tint[i], target.tint[i] );
            view.fog[i] = mix( source.fog[i], target.fog[i] );
        }
        view.fogAmount = mix( source.fogAmount, target.fogAmount );
        view.rain = settings.precipitation ? mix( source.rain, target.rain ) : 0;
        view.snow = settings.precipitation ? mix( source.snow, target.snow ) : 0;
        view.snowCover = mix( source.snowCover, target.snowCover );
        lastProfile_ = { mix( source.ambient, target.ambient ),
                         { },
                         view.fog,
                         view.fogAmount,
                         mix( source.rain, target.rain ),
                         mix( source.snow, target.snow ),
                         view.snowCover };
        for ( int i = 0; i < 3; ++i )
        {
            lastProfile_.tint[i] = mix( source.tint[i], target.tint[i] );
        }
        if ( effectiveWeather == Weather::Storm )
        {
            const auto epoch = uint32_t( std::floor( time / 7 ) );
            const auto hash = weatherHash( epoch + 0x103db53u );
            const double phase = time - std::floor( time / 7 ) * 7;
            const double start = 1 + (hash%250) / 100.0;
            if ( (hash%3) == 0 && ((phase >= start && phase < start + 0.09) ||
                                        (phase >= start + 0.2 && phase < start + 0.34)) )
            {
                view.flash = 0.6;
            }
        }
        if ( settings.flash )
        {
            view.flash =
                (std::max)( view.flash, std::clamp( (settings.flash-100) / 100.0, 0.0, 0.8 ) * 0.6 );
            view.ambient = (std::max)( view.ambient, settings.flash / 100.0 );
        }
        else if ( view.flash )
        {
            view.ambient = (std::max)( view.ambient, 1.6 );
        }
        return view;
    }

private:
    struct Profile
    {
        double ambient;
        std::array<double, 3> tint;
        std::array<double, 3> fog;
        double fogAmount;
        double rain;
        double snow;
        double snowCover;
    };

    // Interpolate the colors of the two environment profiles.
    static Profile blendProfiles( const Profile& a, const Profile& b, double t )
    {
        const auto mix = [t]( double x, double y )
        {
            return x * (1-t) + y * t;
        };
        Profile result{ mix( a.ambient, b.ambient ),
                        { },
                        { },
                        mix( a.fogAmount, b.fogAmount ),
                        mix( a.rain, b.rain ),
                        mix( a.snow, b.snow ),
                        mix( a.snowCover, b.snowCover ) };
        for ( int i = 0; i < 3; ++i )
        {
            result.tint[i] = mix( a.tint[i], b.tint[i] );
            result.fog[i] = mix( a.fog[i], b.fog[i] );
        }
        return result;
    }

    // Return the rendering profile for this weather.
    static Profile weather( Weather kind )
    {
        switch ( kind )
        {
            case Weather::Rainy:
                return { 0.72, { 0.82, 0.91, 1 }, { 80, 95, 110 }, 0.08, 1, 0, 0 };
            case Weather::Storm:
                return { 0.48, { 0.7, 0.82, 1 }, { 60, 75, 95 }, 0.10, 1.5, 0, 0 };
            case Weather::Bad:
                return { 0.65, { 0.87, 0.92, 1 }, { 100, 110, 120 }, 0.06, 0, 0, 0 };
            case Weather::Foggy:
                return { 0.75, { 0.83, 0.96, 1.08 }, { 155, 175, 190 }, 0.35, 0, 0, 0 };
            case Weather::Autumn:
                return { 0.85, { 1.12, 0.86, 0.66 }, { 0, 0, 0 }, 0, 0, 0, 0 };
            case Weather::Spring:
                return { 0.95, { 0.97, 1.08, 0.96 }, { 0, 0, 0 }, 0, 0, 0, 0 };
            case Weather::Summer:
                return { 1, { 1.08, 1.03, 0.89 }, { 0, 0, 0 }, 0, 0, 0, 0 };
            case Weather::Winter:
                return { 0.9, { 0.83, 0.95, 1.13 }, { 150, 170, 190 }, 0.08, 0, 1, 0.22 };
            case Weather::Cold:
                return { 0.95, { 0.87, 0.96, 1.08 }, { 0, 0, 0 }, 0, 0, 0, 0 };
            default:
                return { 1, { 1, 1, 1 }, { 0, 0, 0 }, 0, 0, 0, 0 };
        }
    }
    bool initialized_ = false;
    double clockHour_ = 12;
    double clockStart_ = 0;
    double weatherStart_ = 0;
    double lastTime_ = 0;
    double lastCampaignHour_ = -1;
    Weather target_ = Weather::Original;
    Profile fromProfile_ = weather( Weather::Original );
    Profile targetProfile_ = fromProfile_;
    Profile lastProfile_ = fromProfile_;
    EnvironmentSettings previous_;
    std::array<double, 11> fromWeights_{ };
    std::array<double, 11> targetWeights_{ };
};
}
