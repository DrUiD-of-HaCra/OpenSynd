#include "fs-engine/gfx/weatherpalettes.h"
#include "fs-engine/gfx/flatlight.h"
#include "fs-engine/gfx/scenelighting.h"
#include "sdl/system_sdl.h"
#include <cstdio>
#include <cstdlib>
#include <set>

namespace
{
using namespace fs_eng;
using namespace fs_utl;

// Report the regression failure when the condition is false.
void check( bool value, const char* message )
{
    if ( !value )
    {
        std::fprintf( stderr, "FAIL: %s\n", message );
        std::exit( 1 );
    }
}

// Pack a palette color into the expected ARGB representation.
uint32_t rgb( FSColor c )
{
    return 0xff000000u | (uint32_t( c.r ) << 16) | (uint32_t( c.g ) << 8) | c.b;
}

// Build a mission palette with recognizable test colors.
Palette missionPalette( )
{
    Palette result{ };
    for ( int i = 0; i < 256; ++i )
    {
        result[i] = { 255, 255, 255, 255 };
    }
    for ( int i = 0; i < 16; ++i )
    {
        result[i] = { uint8_t( i * 15 ), uint8_t( i * 13 ), uint8_t( i * 11 ), 255 };
    }
    return result;
}

// Build palette variants from synthetic original palettes.
WeatherPaletteBank syntheticBank( )
{
    WeatherPaletteBank bank;
    for ( int id = 1; id <= 5; ++id )
    {
        Palette palette{ };
        for ( int i = 0; i < 256; ++i )
        {
            palette[i] = { uint8_t( i ), uint8_t( i ), uint8_t( i ), 255 };
        }
        palette[1] = { uint8_t( 40 * id ), uint8_t( 30 * id ), uint8_t( 20 * id ), 255 };
        palette[3] = { 210, 210, 210, 255 };
        bank.set( id, palette );
    }
    return bank;
}

// Build the test palette's shade lookup.
PaletteShades shades( const Palette& palette )
{
    PaletteShades result{ };
    for ( int i = 0; i < 256; ++i )
    {
        for ( int shade = 0; shade <= 32; ++shade )
        {
            const auto c = palette[i];
            result[i][shade] =
                rgb( palette[shade == 32 ? i
                                         : nearestLightColor( palette, c.r * shade / 32.0, c.g * shade / 32.0,
                                                              c.b * shade / 32.0 )] );
        }
    }
    return result;
}

// Construct an environment view for the requested test weather.
EnvironmentView profile( Weather weather )
{
    EnvironmentView v;
    v.enabled = true;
    v.ambient = 1;
    v.paletteWeights = { };
    v.paletteWeights[int( weather )] = 1;
    return v;
}

// Verify how weather profiles select and derive palette colors.
void palettes( )
{
    Palette decoded{ };
    decoded[0] = { 12, 34, 56, 255 };
    std::vector<uint8_t> bytes( 768, 0 );
    bytes[3] = 63;
    bytes[4] = 31;
    bytes[5] = 15;
    check( !WeatherPaletteBank::decode( std::span<const uint8_t>( bytes.data( ), 767 ), decoded ) &&
               decoded[0].r == 12,
           "truncated palette rejected without modifying output" );
    bytes[0] = 64;
    check( !WeatherPaletteBank::decode( bytes, decoded ), "invalid six-bit channel rejected" );
    bytes[0] = 0;
    check( WeatherPaletteBank::decode( bytes, decoded ) && decoded[1].r == 255 && decoded[1].g == 125 &&
               decoded[1].b == 60,
           "HPAL six-bit expansion matches original loader" );
    const auto mission = missionPalette( );
    auto bank = syntheticBank( );
    const auto sunny = bank.profile( Weather::Clear, mission );
    const auto muted = bank.profile( Weather::Rainy, mission );
    check( sunny[1].r == 200 && muted[1].r == 160, "clear selects HPAL05, wet weather selects HPAL04" );
    check( bank.profile( Weather::Summer, mission )[1].r == 40 &&
               bank.profile( Weather::Spring, mission )[1].r == 80 &&
               bank.profile( Weather::Autumn, mission )[1].r == 120,
           "seasonal profiles use authored material entries from HPAL01/02/03" );
    check( rgb( bank.profile( Weather::Summer, mission )[64] ) == rgb( sunny[64] ),
           "sparse palettes borrow full HPAL05 shading colors" );
    check( rgb( bank.profile( Weather::Original, mission )[1] ) == rgb( mission[1] ),
           "original retains mission palette" );
    WeatherPaletteBank missing;
    check( rgb( missing.profile( Weather::Winter, mission )[1] ) == rgb( mission[1] ),
           "missing installed assets retain mission palette" );
    WeatherPaletteBank sparseBank;
    sparseBank.set( 4, mission );
    sparseBank.set( 5, mission );
    const auto completed = sparseBank.profile( Weather::Clear, mission );
    std::set<uint32_t> completedColors;
    for ( auto color : completed )
    {
        completedColors.insert( rgb( color ) );
    }
    check( completedColors.size( ) > 32,
           "duplicate lookup slots gain useful authored-material shading colors" );
    for ( int i = 0; i < 16; ++i )
    {
        check( rgb( completed[i] ) == rgb( mission[i] ), "completing ramps preserves all material slots" );
    }
    check( rgb( bank.profile( Weather::Cold, mission )[1] ) != rgb( muted[1] ) &&
               rgb( bank.profile( Weather::Winter, mission )[1] ) != rgb( muted[1] ),
           "additional cold and winter palettes differ from HPAL04" );
    for ( auto kind :
          { Weather::Clear, Weather::Rainy, Weather::Cold, Weather::Winter, Weather::Storm, Weather::Foggy } )
    {
        check( rgb( bank.profile( kind, mission )[0] ) == 0xff000000u,
               "palette templates retain the black material entry" );
    }

    auto authored = shades( mission );
    WeatherPaletteLighting lighting;
    auto v = profile( Weather::Clear );
    lighting.prepare( mission, authored, bank, v );
    check( lighting.color( 1, 32, 0, false ) == rgb( sunny[1] ),
           "selected palette is applied by material index before shading" );
    check( lighting.color( 1, 32, 255, false ) == rgb( mission[1] ),
           "full emission preserves authored mission color" );
    const auto partial = lighting.color( 1, 32, 128, false );
    check( ((partial >> 16) & 255) > mission[1].r && ((partial >> 16) & 255) < sunny[1].r,
           "partial emission blends with authored colors" );
    std::set<uint32_t> rich;
    std::set<uint32_t> old;
    for ( int shade = 0; shade <= 32; ++shade )
    {
        rich.insert( lighting.color( 3, shade, 0, false ) );
        old.insert( authored[3][shade] );
    }
    check( rich.size( ) > old.size( ) && rich.size( ) > 16,
           "rich HPAL ramps increase visible shading colors on sparse source artwork" );
    v.paletteWeights[int( Weather::Clear )] = 0.25;
    v.paletteWeights[int( Weather::Rainy )] = 0.75;
    lighting.prepare( mission, authored, bank, v );
    check( lighting.color( 1, 32, 0, false ) == 0xffaa8055u,
           "palette blend interpolates matching material entries exactly" );
    v = profile( Weather::Clear );
    v.dayTint[0] = 0.5;
    lighting.prepare( mission, authored, bank, v );
    check( ((lighting.color( 1, 32, 0, false ) >> 16) & 255) == 100,
           "day/night tint invalidates palette cache" );
    v = profile( Weather::Clear );
    auto replacement = sunny;
    replacement[1] = { 20, 200, 80, 255 };
    bank.set( 5, replacement );
    lighting.prepare( mission, authored, bank, v );
    check( lighting.color( 1, 32, 0, false ) == rgb( replacement[1] ),
           "reloading templates invalidates cached shading ramps" );
    v = profile( Weather::Original );
    lighting.prepare( mission, authored, bank, v );
    for ( int shade = 0; shade <= 32; ++shade )
    {
        check( lighting.color( 1, shade, 0, false ) == authored[1][shade],
               "weather OFF/original reproduces mission shading at every level" );
    }
}

// Compare weather palette colors during transitions.
void transitions( )
{
    EnvironmentSettings s;
    s.weather = Weather::Rainy;
    s.transition = 2;
    EnvironmentState state;
    check( state.sample( s, 0, 1 ).paletteWeights[int( Weather::Rainy )] == 1,
           "first frame starts at selected palette" );
    s.weather = Weather::Spring;
    check( state.sample( s, 0, 1 ).paletteWeights[int( Weather::Rainy )] == 1,
           "new target starts from displayed palette" );
    const auto part = state.sample( s, 0.75, 1 );
    check( part.paletteWeights[int( Weather::Spring )] == 0.375,
           "palette blending is continuous rather than quantized to sixteen steps" );
    auto continuing = state;
    const auto reference = continuing.sample( s, 1, 1 );
    s.weather = Weather::Winter;
    const auto interrupted = state.sample( s, 1, 1 );
    check( interrupted.paletteWeights[int( Weather::Spring )] == 0.5 &&
               interrupted.paletteWeights[int( Weather::Rainy )] == 0.5 &&
               interrupted.paletteWeights[int( Weather::Winter )] == 0,
           "retarget evaluates previous blend at the current instant without a jump" );
    check( interrupted.ambient == reference.ambient && interrupted.tint == reference.tint &&
               interrupted.fog == reference.fog && interrupted.fogAmount == reference.fogAmount &&
               interrupted.rain == reference.rain,
           "retarget preserves brightness, fog and precipitation as well as palette colors" );
    const auto paused = state.sample( s, 1.5, 1 );
    check( paused.paletteWeights[int( Weather::Winter )] == 0.25,
           "interrupted blend moves toward new target" );
    check( state.sample( s, 1.5, 1 ).paletteWeights == paused.paletteWeights, "pause freezes palette blend" );
    check( state.sample( s, 3, 1 ).paletteWeights[int( Weather::Winter )] == 1,
           "palette reaches exact endpoint" );
    s.weatherEffects = 0;
    check( state.sample( s, 3, 1 ).paletteWeights[0] == 1,
           "weather OFF immediately restores original palette" );
    s.weatherEffects = 1;
    s.transition = 0;
    check( state.sample( s, 3, 1 ).paletteWeights[int( Weather::Winter )] == 1,
           "zero duration selects target immediately" );
    s.weather = Weather::Clear;
    check( state.sample( s, 0, 1 ).paletteWeights[int( Weather::Clear )] == 1,
           "new mission clock resets palette transition" );
}
class Display : public SystemSDL
{
public:

    // Open the SDL fixture used by this check.
    void open( )
    {
        check( SDL_Init( SDL_INIT_VIDEO ) == 0, "palette renderer SDL init" );
        pWindow_ = createWindow( false, 1 );
        pRenderer_ = SDL_CreateRenderer( pWindow_, -1, SDL_RENDERER_SOFTWARE | SDL_RENDERER_TARGETTEXTURE );
        check( pRenderer_ != nullptr, "palette renderer software target" );
        configureRenderer( );
        weatherPalettes_ = syntheticBank( );
    }

    // Return the fixture's SDL renderer.
    SDL_Renderer* renderer( )
    {
        return pRenderer_;
    }
};

// Return the fixture's SDL renderer.
void renderer( )
{
    Display display;
    display.open( );
    auto& c = fs_eng::SceneLighting::instance( );
    c.environment = { };
    c.environment.cycle = c.environment.sync = 0;
    c.environment.transition = 0;
    c.environment.weather = Weather::Clear;
    c.lights.shadows = 0;
    c.lights.color = -1;
    c.lights.dither = 0;
    auto palette = missionPalette( );
    palette[100] = palette[0];
    std::vector<uint32_t> pixels( 640 * 400 );
    for ( bool enabled : { true, false } )
    {
        c.environment.weatherEffects = enabled;
        SDL_SetRenderDrawColor( display.renderer( ), 15, 13, 11, 255 );
        SDL_RenderClear( display.renderer( ) );
        check( display.beginFlatLighting( ), "palette renderer begin" );
        SDL_SetRenderDrawColor( display.renderer( ), 15, 13, 11, 255 );
        SDL_RenderClear( display.renderer( ) );
        SDL_SetRenderDrawColor( display.renderer( ), 0, 0, 0, 255 );
        const SDL_Rect black = { 400, 200, 1, 1 };
        SDL_RenderFillRect( display.renderer( ), &black );
        check( display.endFlatLighting( palette, { }, 32, 16 ), "palette renderer finish" );
        check( SDL_RenderReadPixels( display.renderer( ), nullptr, SDL_PIXELFORMAT_ARGB8888, pixels.data( ),
                                     640 * 4 ) == 0,
               "palette renderer readback" );
        check( pixels[200 * 640 + 300] == (enabled ? 0xffc89664u : rgb( palette[1] )),
               "actual SDL pass applies HPAL05 and restores original palette on OFF" );
        check(
            pixels[200 * 640 + 400] == 0xff000000u,
            "duplicate black lookup colors cannot replace the black material with an unrelated target slot" );
        check( pixels[100] == rgb( palette[1] ), "palette replacement preserves HUD outside map pass" );
    }
    c.environment = { };
}
}

// Run the palette and transition regression checks.
void weatherPaletteTests( )
{
    palettes( );
    transitions( );
    renderer( );
}
