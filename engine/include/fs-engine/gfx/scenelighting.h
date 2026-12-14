#pragma once
#include "fs-utils/environment.h"

namespace fs_eng
{
struct SceneLighting
{
    struct LightSettings
    {
        int enabled = 1;
        int radius = 5;
        int ambient = 20;
        int intensity = 100;
        int falloff = 1;
        int dither = 4;
        int slot = 0;
        int color = -1;
        int perception = 1;
        int dayAuto = 1;
        int screenSpace = 1;
        int gouraud = 1;
        int shadowBudget = 4;
        int shadowCache = 1;
        int shadows = 1;
        int shadowSteps = 4;
        int shadowDebug = 0;
        int shadowSpace = 0;
        int shadowVolume = 1;
        int emissive = 1;
        int local = 1;
        int glow = 1;
        int flicker = 1;
        int baked = 1;
    } lights;
    fs_utl::EnvironmentSettings environment;
    int previewTime = 0;
    fs_utl::Weather regionalWeather = fs_utl::Weather::Original;
    int previewWeather = 0;

    // Share mission presentation parameters between the map and its SDL pass.
    static SceneLighting& instance( )
    {
        static SceneLighting settings;
        return settings;
    }
};
}
