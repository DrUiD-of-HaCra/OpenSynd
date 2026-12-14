#pragma once
#include "fs-utils/environment.h"
#include <optional>

// Local presentation model for the base campaign, keyed by GAME id, not MAP id.
namespace region_weather
{
enum class Climate
{
    Polar,
    Subarctic,
    Continental,
    Oceanic,
    Dry,
    Mild,
    Tropical,
    Highland,
    Maritime
};
struct Region
{
    int mission;
    const char* name;
    Climate climate;
    bool south = false;
};
inline constexpr std::array<Region, 50> regions = { { { 17, "Alaska", Climate::Subarctic },
                                                      { 39, "Northwest Territories", Climate::Subarctic },
                                                      { 8, "Northeast Territories", Climate::Subarctic },
                                                      { 16, "Greenland", Climate::Polar },
                                                      { 20, "Scandinavia", Climate::Subarctic },
                                                      { 18, "Ural", Climate::Continental },
                                                      { 22, "Siberia", Climate::Subarctic },
                                                      { 12, "Kamchatka", Climate::Subarctic },
                                                      { 21, "Yukon", Climate::Subarctic },
                                                      { 1, "Western Europe", Climate::Oceanic },
                                                      { 15, "Central Europe", Climate::Continental },
                                                      { 10, "Eastern Europe", Climate::Continental },
                                                      { 9, "Kazakhstan", Climate::Continental },
                                                      { 3, "Mongolia", Climate::Continental },
                                                      { 2, "Far East", Climate::Continental },
                                                      { 42, "Newfoundland", Climate::Continental },
                                                      { 5, "California", Climate::Mild },
                                                      { 23, "Rockies", Climate::Highland },
                                                      { 34, "Midwest", Climate::Continental },
                                                      { 29, "New England", Climate::Continental },
                                                      { 28, "Algeria", Climate::Dry },
                                                      { 35, "Libya", Climate::Dry },
                                                      { 6, "Iraq", Climate::Dry },
                                                      { 4, "Iran", Climate::Dry },
                                                      { 50, "China", Climate::Continental },
                                                      { 32, "Colorado", Climate::Highland },
                                                      { 24, "Southern States", Climate::Mild },
                                                      { 37, "Atlantic Accelerator", Climate::Maritime },
                                                      { 41, "Mauritania", Climate::Dry },
                                                      { 33, "Sudan", Climate::Dry },
                                                      { 38, "Arabia", Climate::Dry },
                                                      { 7, "India", Climate::Tropical },
                                                      { 48, "Pacific Rim", Climate::Tropical },
                                                      { 26, "Mexico", Climate::Mild },
                                                      { 44, "Colombia", Climate::Tropical },
                                                      { 45, "Nigeria", Climate::Tropical },
                                                      { 27, "Zaire", Climate::Tropical },
                                                      { 40, "Kenya", Climate::Tropical },
                                                      { 14, "Peru", Climate::Highland, true },
                                                      { 36, "Venezuela", Climate::Tropical },
                                                      { 46, "Brazil", Climate::Tropical, true },
                                                      { 31, "South Africa", Climate::Mild, true },
                                                      { 13, "Mozambique", Climate::Tropical, true },
                                                      { 11, "Western Australia", Climate::Dry, true },
                                                      { 19, "Northern Territories", Climate::Tropical, true },
                                                      { 43, "New South Wales", Climate::Mild, true },
                                                      { 49, "Paraguay", Climate::Mild, true },
                                                      { 30, "Argentina", Climate::Mild, true },
                                                      { 47, "Uruguay", Climate::Mild, true },
                                                      { 25, "Indonesia", Climate::Tropical, true } } };

// Each row contains ten equally likely slots. These weights are art direction,
// not meteorological probabilities. Day 1 is interpreted as January 1 locally.
inline fs_utl::Weather choose( Climate climate, bool south, uint32_t day, uint32_t roll )
{
    using W = fs_utl::Weather;
    const auto localDay = ((day ? day - 1 : 0) + (south ? 182u : 0u)) % 365;
    const bool winter = localDay < 59 || localDay >= 334;
    const bool summer = localDay >= 151 && localDay < 243;
    const W season = winter ? W::Cold : summer ? W::Summer : localDay < 151 ? W::Spring : W::Autumn;
    std::array<W, 10> options{ };
    switch ( climate )
    {
        case Climate::Polar:
            options = { W::Cold,   W::Cold,   W::Cold, W::Winter, W::Winter,
                        W::Winter, W::Winter, W::Bad,  W::Foggy,  W::Clear };
            break;
        case Climate::Subarctic:
            options = winter ? std::array<W, 10>{ W::Winter, W::Winter, W::Winter, W::Winter, W::Cold,
                                                  W::Cold,   W::Bad,    W::Foggy,  W::Clear,  W::Cold }
                             : std::array<W, 10>{ season, season, W::Cold,  W::Clear, W::Clear,
                                                  W::Bad, W::Bad, W::Rainy, W::Rainy, W::Foggy };
            break;
        case Climate::Continental:
        case Climate::Highland:
            options = winter ? std::array<W, 10>{ W::Winter, W::Winter, W::Winter, W::Cold,  W::Cold,
                                                  W::Clear,  W::Bad,    W::Bad,    W::Foggy, W::Rainy }
                             : std::array<W, 10>{ season, season,   season,   W::Clear, W::Clear,
                                                  W::Bad, W::Rainy, W::Rainy, W::Storm, W::Foggy };
            break;
        case Climate::Oceanic:
            options = { season,   W::Clear, W::Clear, W::Bad,   W::Bad,
                        W::Rainy, W::Rainy, W::Rainy, W::Foggy, winter ? W::Winter : W::Storm };
            break;
        case Climate::Dry:
            options = { W::Clear,  W::Clear,  W::Clear,  W::Clear,
                        W::Summer, W::Summer, W::Summer, winter ? W::Cold : W::Clear,
                        W::Bad,    W::Rainy };
            break;
        case Climate::Mild:
            options = { season, W::Clear, W::Clear, W::Clear, W::Summer,
                        W::Bad, W::Rainy, W::Rainy, W::Foggy, W::Storm };
            break;
        case Climate::Tropical:
            options = { W::Summer, W::Summer, W::Clear, W::Clear, W::Bad,
                        W::Rainy,  W::Rainy,  W::Rainy, W::Storm, W::Storm };
            break;
        case Climate::Maritime:
            options = { W::Clear, W::Clear, W::Bad,   W::Bad,   W::Rainy,
                        W::Rainy, W::Rainy, W::Foggy, W::Storm, W::Storm };
            break;
    }
    return options[roll % options.size( )];
}

// Choose the mission weather using region and campaign date.
inline std::optional<fs_utl::Weather> forMission( int mission, uint32_t day, uint32_t roll )
{
    for ( const auto& region : regions )
    {
        if ( region.mission == mission )
        {
            return choose( region.climate, region.south, day, roll );
        }
    }
    return std::nullopt;
}
}
