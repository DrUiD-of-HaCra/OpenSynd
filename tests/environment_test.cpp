#include "fs-engine/gfx/environmentpalette.h"
#include "sdl/system_sdl.h"
#include "fs-engine/gfx/weather.h"
#include "fs-utils/debug/debug.h"
#include "core/regionweather.h"
#include <cstdio>
#include <cstdlib>
#undef main

namespace
{

// Report the regression failure when the condition is false.
void check( bool value, const char* message )
{
    if ( !value )
    {
        std::fprintf( stderr, "FAIL: %s\n", message );
        std::exit( 1 );
    }
}
class Display : public fs_eng::SystemSDL
{
public:

    // Open the SDL fixture used by this check.
    void open( )
    {
        check( SDL_Init( SDL_INIT_VIDEO ) == 0, "video init" );
        pWindow_ = createWindow( false, 1 );
        pRenderer_ = SDL_CreateRenderer( pWindow_, -1, SDL_RENDERER_SOFTWARE | SDL_RENDERER_TARGETTEXTURE );
        check( pRenderer_ != nullptr, "software renderer" );
        configureRenderer( );
    }

    // Return the fixture's SDL renderer.
    SDL_Renderer* renderer( )
    {
        return pRenderer_;
    }
};

// Check the boundaries and transitions of artificial lighting.
void daylightSchedule( )
{
    using namespace fs_utl;
    EnvironmentSettings settings;
    settings.hour = 12;
    settings.transition = 0;
    EnvironmentState state;
    for ( double hour : { 0.0, 7.999, 8.0, 8.001, 12.0, 18.0, 18.001, 19.0, 19.999, 20.0, 20.001, 23.999 } )
    {
        const auto view = state.sample( settings, 0, 0.2, hour );
        check( view.hour == hour,
               "first frame and subsequent samples use global campaign hour, not manual noon" );
        check( view.artificialLights( ) == (hour < 8 || hour > 18),
               "artificial light schedule respects dusk boundaries and midnight" );
        if ( hour == 18 )
        {
            check( view.artificialLightStrength( ) == 0, "dusk begins without a brightness jump" );
        }
        if ( hour == 19 )
        {
            check( view.artificialLightStrength( ) == 0.5, "dusk reaches half strength at 19" );
        }
        if ( hour == 20 )
        {
            check( view.artificialLightStrength( ) == 1, "dusk reaches full strength at 20" );
        }
        if ( hour == 18.001 )
        {
            check( view.artificialLightStrength( ) < 0.000001, "continuous start of dusk" );
        }
        if ( hour == 19.999 )
        {
            check( view.artificialLightStrength( ) > 0.999999, "continuous end of dusk" );
        }
        check( view.artificialLightStrength( false ) == 1, "manual override preserves full strength" );
        check( view.artificialLights( false ), "day_auto override retains artificial lights at every hour" );
        if ( hour == 8 || hour == 12 )
        {
            check( view.ambient == 1, "day cycle reaches full daylight by 08:00" );
        }
        check( state.sample( settings, 0, 0.2, hour ).hour == hour,
               "same frame environment queries do not advance clocks" );
    }
    settings.enabled = 0;
    check( state.sample( settings, 0, 0.2, 12 ).artificialLights( ),
           "original/disabled environment keeps manual lighting behavior" );
    settings.enabled = 1;
    settings.sync = settings.cycle = 0;
    settings.hour = 21;
    check( state.sample( settings, 0, 0.2, 12 ).artificialLights( ),
           "manual night follows selected env hour, not hidden campaign hour" );
    settings.hour = 9;
    check( !state.sample( settings, 0, 0.2, 0 ).artificialLights( ), "manual day applies the same schedule" );
}

// Verify the weather selection for representative regions.
void regionalWeather( )
{
    using namespace fs_utl;
    using namespace region_weather;
    std::array<bool, 51> covered{ };
    for ( const auto& region : regions )
    {
        check( region.mission > 0 && region.mission <= 50 && !covered[region.mission],
               "unique region mission IDs" );
        covered[region.mission] = true;
        for ( uint32_t day : { 1u, 100u, 200u, 300u } )
        {
            std::array<bool, 11> variants{ };
            int count = 0;
            for ( uint32_t roll = 0; roll < 10; ++roll )
            {
                const auto kind = *forMission( region.mission, day, roll );
                if ( !variants[int( kind )] )
                {
                    variants[int( kind )] = true;
                    ++count;
                }
                check( kind != Weather::Original, "every campaign region has automatic weather" );
                if ( region.climate == Climate::Dry || region.climate == Climate::Tropical ||
                     region.climate == Climate::Mild || region.climate == Climate::Maritime )
                {
                    check( kind != Weather::Winter, "warm and dry regions do not receive automatic snow" );
                }
                if ( region.climate == Climate::Tropical )
                {
                    check( kind != Weather::Cold, "tropics do not receive winter cold" );
                }
            }
            check( count >= 3, "multiple weather variants in each region and season" );
        }
    }
    for ( int id = 1; id <= 50; ++id )
    {
        check( covered[id], "all fifty mission IDs covered" );
    }
    check( !forMission( -1, 1, 0 ) && !forMission( 51, 1, 0 ), "unknown maps have no invented geography" );
    check( forMission( 22, 1, 0 ) == Weather::Winter && forMission( 22, 200, 0 ) == Weather::Summer,
           "Siberia changes season" );
    check( choose( Climate::Highland, true, 1, 0 ) == choose( Climate::Highland, false, 183, 0 ),
           "southern seasons shifted" );
    EnvironmentSettings s;
    s.hour = 12;
    s.cycle = s.sync = 0;
    s.weather = Weather::Storm;
    EnvironmentState state;
    state.sample( s, 0, 1 );
    s.weatherEffects = 0;
    const auto off = state.sample( s, 2, 1 );
    check( off.rain == 0 && off.snow == 0 && off.snowCover == 0 && off.fogAmount == 0 && off.flash == 0 &&
               off.ambient == 1,
           "OFF removes weather immediately during transition" );
    for ( auto weather : { Weather::Winter, Weather::Foggy, Weather::Storm } )
    {
        EnvironmentSettings active;
        active.cycle = active.sync = 0;
        active.weather = weather;
        EnvironmentState weatherState;
        weatherState.sample( active, 0, 1 );
        active.weatherEffects = 0;
        for ( int tick = 1; tick < 700; ++tick )
        {
            const auto disabled = weatherState.sample( active, tick * 0.05, 1 );
            check( disabled.rain == 0 && disabled.snow == 0 && disabled.snowCover == 0 &&
                       disabled.fogAmount == 0 && disabled.flash == 0,
                   "OFF suppresses snow cover, fog and scheduled lightning throughout transition" );
        }
    }
    s.hour = 0;
    check( state.sample( s, 3, 1 ).ambient == 0.15, "weather OFF preserves night" );
    s.weatherEffects = 1;
    s.weather = Weather::Cold;
    s.transition = 0;
    const auto cold = state.sample( s, 4, 1 );
    check( cold.snow == 0 && cold.snowCover == 0 && cold.tint[2] > cold.tint[0], "cold without snow" );
    auto& c = DebugConsole::instance( );
    c.environment.weatherEffects = 0;
    c.execute( "env.original" );
    check( !c.environment.weatherEffects, "console reset preserves weather OFF" );
    c.environment = { };
}

// Check how the weather is sampled over simulation time.
void sampledWeather( )
{
    using namespace fs_eng;
    fs_utl::EnvironmentView view;
    view.enabled = true;
    view.rain = 1;
    view.snow = 1;
    view.ambient = 0.7;
    const LightViewport sampling{ 2 };
    std::vector<FlatLightReceiver> fullOwners( size_t( 1151 ) * 800, { 2, 3, 1 } );
    std::vector<FlatLightReceiver> smallOwners( size_t( 640 ) * 400, { 2, 3, 1 } );
    std::vector<uint32_t> full( size_t( 1151 ) * 800, 0xff606060 );
    std::vector<uint32_t> small( size_t( 640 ) * 400, 0xff606060 );
    std::vector<float> fullLight( full.size( ) );
    std::vector<float> smallLight( small.size( ) );
    for ( int y = 0; y < 800; ++y )
    {
        for ( int x = 129; x < 1151; ++x )
        {
            fullLight[size_t( y ) * 1151 + x] = x < 600 ? 0.7 : 1;
        }
    }
    for ( int y = 0; y < 400; ++y )
    {
        for ( int x = 129; x < 640; ++x )
        {
            smallLight[size_t( y ) * 640 + x] =
                fullLight[size_t( sampling.sourceY( y ) ) * 1151 + sampling.sourceX( x )];
        }
    }
    weatherParticles( full, 1151, 800, view, 12.17, &fullOwners, { }, &fullLight );
    weatherParticles( small, 640, 400, view, 12.17, &smallOwners, sampling, &smallLight );
    for ( int y = 0; y < 400; ++y )
    {
        for ( int x = 129; x < 640; ++x )
        {
            check( small[size_t( y ) * 640 + x] ==
                       full[size_t( sampling.sourceY( y ) ) * 1151 + sampling.sourceX( x )],
                   "sampled rain/snow/splashes preserve logical positions, density and speed" );
        }
    }
}

// Verify the environment fields used for shading.
void fields( )
{
    fs_eng::Palette palette;
    for ( int i = 0; i < 256; ++i )
    {
        palette[i] = { uint8_t( i ), uint8_t( i * 31 ), uint8_t( i * 73 ), 255 };
    }
    fs_eng::EnvironmentPalette lut;
    fs_utl::EnvironmentSettings options;
    options.transition = 0;
    options.sync = options.cycle = 0;
    fs_utl::EnvironmentState weather;
    for ( const auto profile : { fs_utl::Weather::Rainy, fs_utl::Weather::Winter, fs_utl::Weather::Storm,
                                 fs_utl::Weather::Original } )
    {
        options.weather = profile;
        options.flash = profile == fs_utl::Weather::Storm ? 160 : 0;
        const auto view = weather.sample( options, 0, 0.2 );
        lut.prepare( palette, view );
        for ( int ground = 0; ground < 2; ++ground )
        {
            for ( int emission = 0; emission < 256; ++emission )
            {
                for ( int i = 0; i < 256; ++i )
                {
                    const auto c = palette[i];
                    const auto ref = view.color( c.r, c.g, c.b, emission / 255.0, ground );
                    const uint32_t expected =
                        0xff000000u | (uint32_t( ref[0] ) << 16) | (uint32_t( ref[1] ) << 8) | ref[2];
                    check( lut.color( i, emission, ground ) == expected,
                           "weather palette LUT exactly matches scalar RGB, all masks and ground states" );
                }
            }
        }
    }
    palette[7] = { 3, 5, 9, 255 };
    fs_utl::EnvironmentView identity;
    lut.prepare( palette, identity );
    check( lut.color( 7, 0, false ) == 0xff030509u,
           "palette replacement and disabled environment invalidate LUT" );

    using namespace fs_utl;
    EnvironmentSettings settings;
    settings.enabled = settings.cycle = 0;
    EnvironmentState state;
    const auto original = state.sample( settings, 0, 0.2 );
    check( !original.enabled && original.color( 100, 150, 200 ) == std::array<int, 3>{ 100, 150, 200 },
           "original palette unchanged" );
    settings.enabled = 1;
    settings.hour = 12;
    const auto day = state.sample( settings, 0, 0.2 );
    settings.hour = 0;
    const auto night = state.sample( settings, 0, 0.2 );
    check( day.ambient == 1 && night.ambient == 0.15 && night.tint[2] > night.tint[0],
           "day/night change ambient and palette" );
    settings.cycle = 1;
    check( state.sample( settings, 1, 0.2, 18.75 ).hour == 18.75,
           "synchronized cycle follows the campaign fractional hour" );
    check( state.sample( settings, 1, 0.2, 18.75 ).hour == 18.75,
           "campaign cycle freezes with paused mission time" );
    settings.cycle = 0;
    check( state.sample( settings, 2, 0.2, 19 ).hour == 18.75,
           "stopping synchronized cycle preserves the actual campaign hour" );
    settings.sync = 0;
    settings.cycle = 0;
    check( environmentQuantize( 0.10, 16 ) == 0.125 && environmentQuantize( 0.11, 16 ) == 0.125,
           "palette interpolation uses sixteen discrete steps" );
    settings.hour = 23;
    settings.cycle = 1;
    settings.daySeconds = 24;
    state.sample( settings, 0, 0.2 );
    check( state.sample( settings, 2, 0.2 ).hour == 1, "cycle wraps midnight using elapsed seconds" );
    check( state.sample( settings, 2, 0.2 ).hour == 1, "paused presentation time freezes daylight" );
    settings.cycle = 0;
    state.sample( settings, 2, 0.2 );
    check( state.sample( settings, 20, 0.2 ).hour == 1, "stopping cycle preserves current hour" );
    settings.hour = 12;
    ++settings.clockRevision;
    state.sample( settings, 20, 0.2 );
    settings.cycle = 1;
    state.sample( settings, 20, 0.2 );
    check( state.sample( settings, 21, 0.2 ).hour == 13, "cycle resumes from chosen hour" );
    ++settings.clockRevision;
    check( state.sample( settings, 21, 0.2 ).hour == 12,
           "repeating hour command resets clock even when setting value is unchanged" );
    settings.cycle = 0;
    settings.transition = 0;
    for ( int i = 0; i < int( weatherNames.size( ) ); ++i )
    {
        settings.weather = Weather( i );
        const auto view = state.sample( settings, 22, 0.2 );
        const auto color = view.color( 80, 120, 160 );
        check( color[0] >= 0 && color[0] <= 255 && color[1] >= 0 && color[1] <= 255,
               "all weather palettes remain bounded" );
        check( view.color( 80, 120, 160, 1 ) == std::array<int, 3>{ 80, 120, 160 },
               "emissive masks retain authored colors through grading" );
    }
    settings.weather = Weather::Foggy;
    const auto fog = state.sample( settings, 23, 0.2 );
    check( fog.fogAmount > 0 && fog.fog[2] > fog.fog[0], "fog is cool haze" );
    settings.weather = Weather::Winter;
    const auto winter = state.sample( settings, 24, 0.2 );
    check( winter.snow > 0 && winter.color( 80, 80, 80, 0, true ) != winter.color( 80, 80, 80, 0, false ),
           "winter coats horizontal ground separately from objects" );
    settings.weather = Weather::Storm;
    settings.flash = 160;
    check( state.sample( settings, 25, 0.2 ).ambient >= 1.6, "console can force ambient above 100 percent" );
    settings.flash = 0;
    bool flashed = false;
    for ( int i = 0; i < 2100; ++i )
    {
        if ( state.sample( settings, i / 30.0, 0.2 ).ambient > 1 )
        {
            flashed = true;
        }
    }
    check( flashed, "storm produces occasional timed flashes without gameplay RNG" );
    std::vector<uint32_t> pixels( 640 * 400, 0xff404040u );
    std::vector<uint32_t> same = pixels;
    fs_eng::weatherParticles( pixels, 640, 400, winter, 2 );
    check( pixels != same && pixels[100] == same[100], "snow changes map pixels while preserving HUD" );
    auto again = same;
    fs_eng::weatherParticles( again, 640, 400, winter, 2 );
    check( again == pixels,
           "particle positions remain identical during pause and independent of render count" );
    fs_eng::weatherParticles( same, 640, 400, original, 2 );
    check( same == std::vector<uint32_t>( 640 * 400, 0xff404040u ), "original mode has no precipitation" );
    fs_utl::EnvironmentView rain;
    rain.enabled = true;
    rain.rain = 1;
    rain.rainVariation = false;
    rain.rainDensity = 1;
    const std::vector<uint32_t> blank( 640 * 400, 0xff404040u );
    auto sparse = blank;
    auto dense = blank;
    fs_eng::weatherParticles( sparse, 640, 400, rain, 4.1 );
    rain.rainDensity = fs_utl::EnvironmentView{ }.rainDensity;
    fs_eng::weatherParticles( dense, 640, 400, rain, 4.1 );
    const auto changed = [&]( const auto& image )
    {
        return std::count_if( image.begin( ), image.end( ),
                              []( auto p )
                              {
                                  return p != 0xff404040u;
                              } );
    };
    check( changed( dense ) > changed( sparse ) * 2, "default rain has substantially more drops" );
    auto rainNight = rain;
    rainNight.ambient = 0.15;
    const std::vector<uint32_t> dark( 640 * 400, 0xff000000u );
    std::vector<float> levels( dark.size( ), 0.15 );
    auto unlit = dark;
    auto lit = dark;
    fs_eng::weatherParticles( unlit, 640, 400, rainNight, 4.1 );
    for ( int y = 0; y < 400; ++y )
    {
        for ( int x = 385; x < 640; ++x )
        {
            levels[size_t( y ) * 640 + x] = 1;
        }
    }
    fs_eng::weatherParticles( lit, 640, 400, rainNight, 4.1, nullptr, { }, &levels );
    bool brighter = false;
    for ( int y = 0; y < 400; ++y )
    {
        for ( int x = 0; x < 640; ++x )
        {
            const size_t i = size_t( y ) * 640 + x;
            check( x >= 385 || lit[i] == unlit[i], "unlit night rain and HUD retain ambient brightness" );
            check( lit[i] >= unlit[i], "local light never dims rain on dark ground" );
            brighter |= lit[i] > unlit[i];
        }
    }
    check( brighter, "night rain brightens inside local light" );
    auto paused = dark;
    fs_eng::weatherParticles( paused, 640, 400, rainNight, 4.1, nullptr, { }, &levels );
    check( paused == lit, "locally lit rain freezes on pause" );
    levels.resize( 1 );
    auto missing = dark;
    fs_eng::weatherParticles( missing, 640, 400, rainNight, 4.1, nullptr, { }, &levels );
    check( missing == unlit, "invalid light buffer falls back to ambient" );
    auto snowOnly = rainNight;
    snowOnly.rain = 0;
    snowOnly.snow = 1;
    levels.assign( dark.size( ), 1 );
    auto snowAmbient = dark;
    auto snowLit = dark;
    fs_eng::weatherParticles( snowAmbient, 640, 400, snowOnly, 4.1 );
    fs_eng::weatherParticles( snowLit, 640, 400, snowOnly, 4.1, nullptr, { }, &levels );
    check( snowAmbient == snowLit, "local rain lighting preserves snow appearance" );
    check( fs_eng::rainShower( 0 ) != fs_eng::rainShower( 10 ),
           "rain intensity changes continuously with simulation time" );
    double weakest = 2;
    double strongest = 0;
    for ( int tick = 0; tick < 1200; ++tick )
    {
        const double amount = fs_eng::rainShower( tick / 10.0 );
        weakest = std::min( weakest, amount );
        strongest = std::max( strongest, amount );
        check( amount > 0 && amount <= 1.7, "shower intensity stays positive and bounded" );
    }
    check( strongest > weakest * 4, "showers have a substantial intensity range" );
    std::vector<fs_eng::FlatLightReceiver> ground( 640 * 400, { 2, 2, 1 } );
    auto wet = blank;
    fs_eng::weatherParticles( wet, 640, 400, rain, 4.1, &ground );
    check( wet != dense, "visible ground receives extra splash pixels" );
    auto repeated = blank;
    fs_eng::weatherParticles( repeated, 640, 400, rain, 4.1, &ground );
    check( wet == repeated, "splash positions freeze on pause" );
    auto impacts = [&]( double density, double time )
    {
        auto rainfall = rain;
        rainfall.rainDensity = density;
        auto drops = blank;
        auto splashed = blank;
        fs_eng::weatherParticles( drops, 640, 400, rainfall, time );
        fs_eng::weatherParticles( splashed, 640, 400, rainfall, time, &ground );
        int count = 0;
        for ( size_t i = 0; i < drops.size( ); ++i )
        {
            count += drops[i] != splashed[i];
        }
        return count;
    };
    check( impacts( 6, 4.1 ) > impacts( 1, 4.1 ) * 3,
           "heavier rainfall produces more visible ground impacts" );
    for ( double time : { 4.05, 4.15, 4.25, 4.35, 4.44 } )
    {
        check( impacts( 6, time ) > 30, "splash phases stay distributed throughout each cycle" );
    }
    for ( auto& r : ground )
    {
        r.object = true;
    }
    auto objects = blank;
    fs_eng::weatherParticles( objects, 640, 400, rain, 4.1, &ground );
    check( objects == dense, "objects cannot receive splash pixels" );
    for ( auto& r : ground )
    {
        r.object = false;
        r.surface = fs_eng::ReceiverSurface::SideX;
    }
    auto walls = blank;
    fs_eng::weatherParticles( walls, 640, 400, rain, 4.1, &ground );
    check( walls == dense, "vertical wall faces cannot receive splash pixels" );
}

// Validate the environment console commands.
void console( )
{
    auto& c = fs_utl::DebugConsole::instance( );
    check( c.environment.enabled && c.environment.sync && c.environment.cycle && c.environment.steps == 16 &&
               !c.weatherStats,
           "synchronized environment and no automatic weather panel by default" );
    c.execute( "env.weather clear_sky" );
    check( c.environment.enabled && c.environment.weather == fs_utl::Weather::Clear,
           "clear sky console alias" );
    c.execute( "env.weather foggy" );
    c.execute( "env.hour 18.5" );
    c.execute( "env.cycle 1" );
    c.execute( "env.steps 8" );
    check( c.environment.hour == 18.5 && c.environment.cycle && c.environment.steps == 8 && !c.weatherStats,
           "weather console controls remain independent of statistics" );
    c.execute( "env.hour nan" );
    c.execute( "env.steps 0" );
    c.execute( "env.day_seconds 0" );
    c.execute( "env.weather invalid" );
    check( c.environment.hour == 18.5 && c.environment.steps == 8 && c.environment.daySeconds == 240 &&
               c.environment.weather == fs_utl::Weather::Foggy,
           "invalid console values preserve settings" );
    check( c.execute( "stat weather" ) == "stat weather on" && c.weatherStats,
           "stat weather dispatches through the real stat command" );
    check( c.execute( "stat weather" ) == "stat weather off" && !c.weatherStats,
           "weather panel toggles independently" );
    c.execute( "env.original" );
    check( !c.environment.enabled && !c.environment.cycle && c.environment.steps == 16,
           "original command restores environment defaults" );
    c.execute( "env.sync 1" );
    check( c.environment.sync && c.environment.cycle && c.environment.enabled,
           "campaign sync command enables cycle" );
    c.execute( "env.hour 9" );
    check( !c.environment.sync, "manual hour leaves campaign sync" );
    c.execute( "env.sync 1" );
    c.execute( "env.day_seconds 600" );
    check( c.environment.sync, "day duration preserves campaign sync" );
    c.execute( "env.rain_density 600" );
    c.execute( "env.splashes 0" );
    c.execute( "env.clock 0" );
    check( c.environment.rainDensity == 600 && !c.environment.splashes && !c.environment.clock,
           "rain and HUD console toggles" );
    c.execute( "env.original" );
}

// Return the fixture's SDL renderer.
void renderer( )
{
    Display display;
    display.open( );
    auto* renderer = display.renderer( );
    auto& c = fs_utl::DebugConsole::instance( );
    c.lights.shadows = 0;
    c.lights.ambient = 20;
    c.lights.color = -1;
    c.lights.dither = 0;
    fs_eng::Palette palette{ };
    for ( int i = 0; i < 256; ++i )
    {
        palette[i] = { uint8_t( i ), uint8_t( i ), uint8_t( i ), 255 };
    }
    std::vector<uint32_t> pixels( 640 * 400 );
    uint32_t normal = 0;
    for ( int mode = 0; mode < 3; ++mode )
    {
        c.environment.enabled = mode != 0;
        c.environment.hour = 12;
        c.environment.transition = 0;
        c.environment.weather = fs_utl::Weather::Clear;
        c.environment.flash = mode == 2 ? 160 : 0;
        SDL_SetRenderDrawColor( renderer, 100, 100, 100, 255 );
        SDL_RenderClear( renderer );
        check( display.beginFlatLighting( ), "begin weather scene" );
        SDL_SetRenderDrawColor( renderer, 100, 100, 100, 255 );
        SDL_RenderClear( renderer );
        display.setPresentationTime( 0, 1.0 / 30 );
        check( display.endFlatLighting( palette, { }, 32, 16 ), "shade weather scene" );
        check( SDL_RenderReadPixels( renderer, nullptr, SDL_PIXELFORMAT_ARGB8888, pixels.data( ), 640 * 4 ) ==
                   0,
               "read weather scene" );
        const auto value = pixels[200 * 640 + 300] & 255;
        if ( !mode )
        {
            normal = value;
        }
        else
        {
            check( mode == 1 ? value > normal : value > 100,
                   "SDL day and above-100 flash actually brighten the map" );
        }
        check( (pixels[100] & 255) == 100, "weather preserves HUD" );
    }
    c.environment = { };
}
}

// Run the palette and transition regression checks.
void weatherPaletteTests( );

// Run the environment regression checks.
int main( )
{
    daylightSchedule( );
    regionalWeather( );
    sampledWeather( );
    fields( );
    console( );
    renderer( );
    weatherPaletteTests( );
    std::puts( "Environment regression passed" );
}
