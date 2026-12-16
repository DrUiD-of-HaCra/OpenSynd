#include "sdl/system_sdl.h"
#include "fs-engine/gfx/emissive.h"
#include "fs-engine/gfx/lightdebug.h"
#include "fs-engine/gfx/foreground.h"
#include "fs-engine/gfx/scenelighting.h"
#include <cstdio>
#include <cstdlib>
#include <sstream>
#undef main

namespace
{

// Report the regression failure when the condition is false.
void check( bool value, const char* message )
{
    if ( !value )
    {
        std::fprintf( stderr, "FAIL: %s (%s)\n", message, SDL_GetError( ) );
        std::exit( 1 );
    }
}
class Display : public fs_eng::SystemSDL
{
public:

    // Open the SDL fixture used by this check.
    void open( )
    {
        check( SDL_Init( SDL_INIT_VIDEO ) == 0, "SDL video init" );
        pWindow_ = createWindow( false, 1 );
        check( pWindow_ != nullptr, "emission test window" );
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

// Verify the behavior of emissive surfaces in daylight.
void daylightEmission( )
{
    using namespace fs_eng;
    EmissionRule rule{ 0x1000, 0, 0, 8, 8, 2, 50, -1 };
    for ( bool scenery : { false, true } )
    {
        EmissionFrame frame( 640, 400, 0, 1.0 / 30, false, true, true, true );
        frame.sceneryStrength = 0.5;
        frame.anchor = { 4.5, 5.5, 1, 24, 123, scenery, false };
        uint8_t mask = 0;
        {
            EmissionDrawScope draw( &rule, 129, 0 );
            mask = draw.stamp( 130, 1, 12, 1, 1 );
        }
        check( mask == (scenery ? 128 : 255), "dusk fades fixture mask but preserves combat emission" );
        check( frame.sources.size( ) == 1 && frame.sources[0].power == (scenery ? 0.5 : 1),
               "dusk fades local fixture light but preserves combat light" );
    }
    for ( bool night : { false, true } )
    {
        for ( int kind = 0; kind < 5; ++kind )
        {
            EmissionFrame frame( 640, 400, 0, 1.0 / 30, true, true, true, true );
            frame.sceneryLights = night;
            frame.anchor = { 4.5, 5.5, 1, 24, 123, kind == 0, kind == 1 };
            // Tile/static/healthy vehicle fixtures vs ped, SFX and burning wreck contexts.
            uint8_t mask = 0;
            {
                EmissionDrawScope draw( &rule, 129, 0 );
                mask = draw.stamp( 130, 1, 12, 1, 1 );
            }
            const bool active = night || kind >= 2;
            check( (mask != 0) == active && (!frame.sources.empty( )) == active,
                   "daytime suppresses fixture mask/source but preserves agent/SFX emission" );
            frame.mask[640 + 130] = mask;
            std::vector<uint32_t> pixels( 640 * 400, 0xffffffffu );
            std::vector<uint32_t> glow;
            frame.buildGlow( glow, pixels );
            check( std::any_of( glow.begin( ), glow.end( ),
                                []( auto pixel )
                                {
                                    return pixel != 0;
                                } ) == active,
                   "fixture glow is absent by day while combat glow remains" );
            check( !EmissionDrawScope::active, "nested emission scope is restored after daytime filtering" );
        }
    }
}

// Check projectile glow across the day and night transition.
void projectileDayGlow( )
{
    using namespace fs_eng;
    fs_utl::EnvironmentView environment{ };
    environment.enabled = true;
    const int w = 640;
    const int h = 16;
    const size_t projectile = 8 * w + 180;
    const size_t fire = 8 * w + 220;
    EmissionFrame frame( w, h, 0, 1.0 / 30, false, true, true, true );
    std::vector<uint32_t> pixels( size_t( w ) * h, 0xffffffffu );
    std::vector<uint32_t> glow;
    std::vector<FlatLightReceiver> receivers( size_t( w ) * h );
    receivers[projectile] = { 2, 2, 1, ReceiverSurface::Plane, true };
    receivers[projectile].projectile = true;
    receivers[fire] = { 4, 2, 1, ReceiverSurface::Plane, true };
    frame.mask[projectile] = frame.mask[fire] = 255;
    frame.sources.push_back( { 2.5, 2.5, 1, 1.5, 0.65 } );
    const auto beforeMask = frame.mask;
    const double beforeLight = frame.lightAt( { 2, 2, 1 }, 0.2 );
    for ( double hour : { 0.0, 8.0, 12.0, 18.0, 19.0, 20.0, 23.0 } )
    {
        environment.hour = hour;
        frame.sceneryStrength = environment.artificialLightStrength( true );
        frame.buildGlow( glow, pixels, &receivers );
        const auto expected = uint32_t( 255 * 0.32 * frame.sceneryStrength );
        check( (glow[projectile] & 255) == expected,
               "projectile halo fades with the exact agent-light day/night strength" );
        check( (glow[fire] & 255) == uint32_t( 255 * 0.32 ),
               "fire and other combat glow keep their existing daytime strength" );
        check( frame.mask == beforeMask, "daylight glow fade does not change emissive pixels" );
        check( frame.lightAt( { 2, 2, 1 }, 0.2 ) == beforeLight,
               "daylight glow fade does not change local illumination" );
    }
    environment.hour = 12;
    frame.sceneryStrength = environment.artificialLightStrength( false );
    frame.buildGlow( glow, pixels, &receivers );
    check( (glow[projectile] & 255) == uint32_t( 255 * 0.32 ),
           "manual lights preserve projectile glow in daytime" );
    environment.enabled = false;
    frame.sceneryStrength = environment.artificialLightStrength( true );
    frame.buildGlow( glow, pixels, &receivers );
    check( (glow[projectile] & 255) == uint32_t( 255 * 0.32 ),
           "original environment preserves manual projectile glow" );
    frame.glow = false;
    frame.buildGlow( glow, pixels, &receivers );
    check( std::all_of( glow.begin( ), glow.end( ),
                        []( auto color )
                        {
                            return color == 0;
                        } ),
           "global glow off still disables every halo" );
}

// Check how the moving flame stamps pixels and light.
void flamerProjectilePixels( )
{
    using namespace fs_eng;
    const auto path =
        std::filesystem::path( __FILE__ ).parent_path( ).parent_path( ) / "data/ref/emissive-lights.defaults.conf";
    std::ifstream input( path );
    check( input.good( ), "Flamer emission defaults" );
    EmissionRules rules;
    rules.read( input );
    for ( int id : { 827, 828, 829, 830 } )
    {
        const auto* rule = rules.find( "sprite", id );
        check( rule != nullptr, "all four Flamer projectile frames have emission rules" );
        for ( int color : { 6, 9, 11, 12, 14 } )
        {
            check( rule->contains( 0, 0, color ), "red, orange and bright flame colors remain emissive" );
        }
        for ( int color : { 0, 8 } )
        {
            check( !rule->contains( 0, 0, color ), "dark smoke and black contours remain shaded" );
        }
        check( rule->radius == 2, "shared flame artwork retains its existing local light radius" );
    }
    Display display;
    display.open( );
    auto& c = fs_eng::SceneLighting::instance( );
    const auto saved = c.lights;
    c.lights.enabled = 1;
    c.lights.ambient = 20;
    c.lights.intensity = 100;
    c.lights.shadows = 0;
    c.lights.color = -1;
    Palette palette{ };
    for ( int i = 0; i < 256; ++i )
    {
        palette[i] = { uint8_t( i ), uint8_t( i ), uint8_t( i ), 255 };
    }
    // Synthetic indexed artwork; no original game assets are embedded in this test.
    palette[6] = { 255, 32, 16, 255 };
    palette[9] = { 255, 128, 32, 255 };
    palette[11] = { 255, 200, 0, 255 };
    palette[12] = { 255, 255, 224, 255 };
    palette[14] = { 255, 64, 0, 255 };
    palette[8] = { 40, 40, 40, 255 };
    const uint8_t texels[]{ 6, 9, 11, 12, 14, 8, 0, 255 };
    auto texture = display.createTexture( );
    check( texture->create8bitsSurfaceFromData( texels, 8, 1, 255 ) && texture->setPalette( palette ) &&
               texture->loadTextureFromSurface( ),
           "synthetic Flamer sprite" );
    EmissionFrame frame( 640, 400, 0, 1.0 / 30, false, false, false, true );
    frame.sceneryLights = false;
    frame.sceneryStrength = 0;
    check( display.beginFlatLighting( ), "night Flamer target" );
    {
        EmissionDrawScope emission( rules.find( "sprite", 827 ), 300, 200 );
        texture->render( { 0, 0 }, { 300, 200 }, 8, 1 );
    }
    for ( int x = 0; x < 8; ++x )
    {
        check( (frame.mask[200 * 640 + 300 + x] != 0) == (x < 5),
               "Flamer emission excludes smoke and transparency" );
    }
    check( frame.sources.empty( ), "local off isolates projectile self-emission from point lighting" );
    check( display.endFlatLighting( palette, { }, 32, 16 ), "night Flamer shading" );
    std::vector<uint32_t> pixels( 640 * 400 );
    std::vector<uint32_t> glow;
    check( SDL_RenderReadPixels( display.renderer( ), nullptr, SDL_PIXELFORMAT_ARGB8888, pixels.data( ),
                                 640 * 4 ) == 0,
           "night Flamer pixels" );
    for ( int x = 0; x < 5; ++x )
    {
        const auto color = palette[texels[x]];
        const uint32_t expected = (uint32_t( color.r ) << 16) | (uint32_t( color.g ) << 8) | color.b;
        check( (pixels[200 * 640 + 300 + x] & 0xffffffu) == expected,
               "warm projectile flame retains its full color at night" );
    }
    check( (pixels[200 * 640 + 305] & 255) < 40, "Flamer smoke still receives the night ambient" );
    frame.glow = true;
    frame.buildGlow( glow, pixels );
    check( std::any_of( glow.begin( ), glow.end( ),
                        []( auto color )
                        {
                            return color != 0;
                        } ),
           "Flamer fire glow remains active independent of the bullet-only daytime fade" );
    c.lights = saved;
}

// Check emission masks at reduced sampling resolutions.
void sampledMasks( )
{
    using namespace fs_eng;
    Display display;
    display.open( );
    Palette palette;
    for ( int i = 0; i < 256; ++i )
    {
        palette[i] = { uint8_t( i ), uint8_t( i ), uint8_t( i ), 255 };
    }
    const uint8_t texels[] = { 255, 12, 2, 12, 14, 255, 12, 255, 12, 255, 12, 2, 255, 12, 255, 14 };
    auto sprite = display.createTexture( );
    check( sprite->create8bitsSurfaceFromData( texels, 8, 2, 255 ) && sprite->setPalette( palette ) &&
               sprite->loadTextureFromSurface( ),
           "sampled emission sprite" );
    EmissionRule rule{ 0x1000, 0, 0, 8, 2, 2, 0, -1 };
    std::vector<uint8_t> referenceMask;
    std::vector<FlatLightReceiver> referenceOwners;
    std::vector<LocalLight> referenceSources;
    for ( int step : { 1, 2 } )
    {
        const LightViewport sampling{ step };
        const int w = sampling.width( 1151 );
        const int h = sampling.height( 800 );
        EmissionFrame frame( w, h, 0, 1.0 / 30, false, true, false, true, sampling );
        frame.anchor = { 4.5, 6.5, 1, 50, 11, false };
        std::vector<FlatLightReceiver> owners( size_t( w ) * h );
        for ( bool flip : { false, true } )
        {
            for ( int ratio : { 1, 2 } )
            {
                const Point2D point{ 129 + int( flip ) * 21 + ratio, 11 + ratio };
                FlatObjectReceiverScope receiver(
                    &owners, w, h, { int16_t( ratio ), int16_t( flip ), 3, ReceiverSurface::Plane, true },
                    sampling );
                EmissionDrawScope scope( &rule, point.x, point.y );
                sprite->renderExtended( { 0, 0 }, point, 8, 2, ratio, flip );
            }
        }
        {
            EmissionRule thin{ 0x1000, 0, 1, 1, 1, 2, 0, -1 };
            EmissionDrawScope scope( &thin, 129, 10 );
            sprite->render( { 0, 0 }, { 129, 10 }, 8, 2 );
        }
        if ( step == 1 )
        {
            referenceMask = frame.mask;
            referenceOwners = owners;
            referenceSources = frame.sources;
        }
        else
        {
            check( frame.sources.size( ) == referenceSources.size( ),
                   "thin fixtures retain local sources when emissive texels are skipped" );
            for ( size_t i = 0; i < frame.sources.size( ); ++i )
            {
                check( frame.sources[i].z == referenceSources[i].z &&
                           frame.sources[i].power == referenceSources[i].power,
                       "source height/strength independent of mask sampling" );
            }
        }
        if ( step == 2 )
        {
            for ( int y = 0; y < h; ++y )
            {
                for ( int x = 129; x < w; ++x )
                {
                    const auto a = size_t( y ) * w + x;
                    const auto b = size_t( sampling.sourceY( y ) ) * 1151 + sampling.sourceX( x );
                    const auto r = owners[a];
                    const auto ref = referenceOwners[b];
                    check(
                        frame.mask[a] == referenceMask[b] && r.x == ref.x && r.y == ref.y && r.z == ref.z &&
                            r.object == ref.object,
                        "sampled masks and sprite ownership match full resolution, including flips/stretch/transparency/overlap" );
                }
            }
        }
    }
}

// Check rule parsing and its effect on local light fields.
void rulesAndFields( )
{
    using namespace fs_eng;
    {
        EmissionFrame frame( 640, 400, 0, 1.0 / 30, false, true, true, true );
        EmissionRule fire{ 0x5a40, 0, 0, 16, 25, 2, 0, -1 };
        {
            EmissionSpriteLightScope projectile( false );
            EmissionDrawScope mask( &fire, 300, 200 );
            frame.mask[200 * 640 + 300] = mask.stamp( 300, 200, 14, 0, 0 );
        }
        check( frame.mask[200 * 640 + 300] == 255, "managed Flamer retains sprite self-emission" );
        check( frame.sources.empty( ),
               "managed Flamer does not duplicate the projectile light with a sprite source" );
        check( frame.spriteLights, "sprite-light gate is restored after the projectile draw" );
        {
            EmissionDrawScope ordinary( &fire, 300, 200 );
            ordinary.stamp( 300, 200, 14, 0, 0 );
        }
        check( frame.sources.size( ) == 1,
               "shared flame art keeps its local light outside the managed projectile" );
    }
    EmissionRules rules;
    std::istringstream valid( "tile 90 0x1000 0 0 64 48 2 50 -1\nsprite 801 0x1800 0 0 32 16 0 0 -1\n" );
    rules.read( valid );
    check( rules.size( ) == 2 && rules.find( "tile", 90 )->contains( 20, 20, 12 ),
           "palette and region mask" );
    check( !rules.find( "tile", 90 )->contains( 64, 20, 12 ) &&
               !rules.find( "tile", 90 )->contains( 20, 20, 2 ),
           "mask rejects frame and non emissive palette pixels" );
    for ( auto text : { "tile 90 0x10000 0 0 64 48 2 50 -1\n", "tile 90 0x1000 0 0 64 48 2 49 -1\n",
                        "sprite 1 0x1000 0 0 16 16 2 0 4\n",
                        "tile 91 0x1000 0 0 64 48 2 0 -1\ntile 91 0x1000 0 0 64 48 2 0 -1\n" } )
    {
        bool rejected = false;
        std::istringstream invalid( text );
        try
        {
            rules.read( invalid );
        }
        catch ( const std::exception& )
        {
            rejected = true;
        }
        check( rejected && rules.size( ) == 2 && rules.find( "tile", 90 )->radius == 2,
               "invalid rules preserve complete table" );
    }
    EmissionFrame frame( 640, 400, 1, 1.0 / 30, true, true, false, true );
    frame.sources.push_back( { 4.5, 4.5, 1, 2, 1 } );
    check( frame.lightAt( { 4, 4, 1 }, 0.2 ) == 1 && frame.lightAt( { 5, 4, 1 }, 0.2 ) > 0.2f,
           "point emission lights its cell and nearby floor" );
    check( frame.lightAt( { 7, 4, 1 }, 0.2 ) == 0.2f && frame.lightAt( { 4, 4, 6 }, 0.2 ) == 0.2f,
           "local field respects radial and vertical distance" );
    frame.sources = { { 4.5, 4.5, 1, 4, 1, 1, 0, 0.8 } };
    check( frame.lightAt( { 6, 4, 1 }, 0.2 ) > 0.2f && frame.lightAt( { 2, 4, 1 }, 0.2 ) == 0.2f &&
               frame.lightAt( { 4, 6, 1 }, 0.2 ) == 0.2f,
           "headlight cone lights only the road ahead" );
    check( std::abs( emissionFlicker( 1, 1.0 / 30, 60, 5 ) - emissionFlicker( 2.123, 1.0 / 30, 60, 5 ) ) <
               1e-9,
           "60 Hz exposure does not alias into 30 FPS strobe" );
    check( emissionFlicker( 1.01, 1.0 / 30, 50, 5 ) != emissionFlicker( 1.01, 1.0 / 30, 50, 6 ),
           "sources have independent deterministic ripple phases" );
    check( emissionFlicker( 1, 1.0 / 30, 0, 5 ) == 1, "disabled ripple keeps constant emission" );
}

// Check the footprint of light fixtures above the receiving plane.
void elevatedFixtures( )
{
    using namespace fs_eng;
    EmissionFrame frame( 640, 400, 0, 1.0 / 30, false, true, false, true );
    const FlatLightReceiver floor{ 4, 4, 0 };
    const FlatLightReceiver side{ 4, 4, 0, ReceiverSurface::SideX };
    const FlatLightReceiver object{ 4, 4, 0, ReceiverSurface::Plane, true };
    const FlatLightReceiver above{ 4, 4, 8 };
    frame.sources = { { 4.5, 4.5, 4, 2, 1 } };
    const double oldFloor = frame.lightAt( floor, 0.2 );
    const double oldSide = frame.lightAt( side, 0.2 );
    const double oldObject = frame.lightAt( object, 0.2 );
    const double oldAbove = frame.lightAt( above, 0.2 );
    frame.sources[0].fixture = true;
    check( frame.lightAt( floor, 0.2 ) == 1 && frame.lightAt( floor, 0.2 ) > oldFloor,
           "high fixture retains strong illumination directly on the floor below" );
    const double center = frame.lightAt( floor, 0.2 );
    const double edge = frame.lightAt( { 5, 4, 0 }, 0.2 );
    const double corner = frame.lightAt( { 5, 5, 0 }, 0.2 );
    check( center > edge && edge > corner && corner > 0.2f,
           "floor pool fades softly towards edges and corners" );
    for ( int y = 2; y <= 6; ++y )
    {
        for ( int x = 2; x <= 6; ++x )
        {
            check( (frame.lightAt( { int16_t( x ), int16_t( y ), 0 }, 0.2 ) > 0.2f) ==
                       (x >= 3 && x <= 5 && y >= 3 && y <= 5),
                   "elevated fixture floor pool covers exactly its centered 3x3 cells" );
        }
    }
    check( frame.lightAt( object, 0.2 ) == frame.lightAt( floor, 0.2 ) &&
               frame.lightAt( object, 0.2 ) > oldObject,
           "actors under a fixture share the illuminated floor pool" );
    check( frame.lightAt( side, 0.2 ) == oldSide && frame.lightAt( above, 0.2 ) == oldAbove,
           "downward spread does not alter sides or upper floors" );
    const double lower = frame.lightAt( { 5, 5, 1 }, 0.2 );
    for ( double height : { 9.0, 9.5, 12.0 } )
    {
        frame.sources[0].z = height;
        check( frame.lightAt( { 4, 4, 1 }, 0.2 ) == 1,
               "high fixture fully illuminates floor Z1 from Z9 and above" );
        check( frame.lightAt( { 5, 5, 1 }, 0.2 ) == lower,
               "3x3 floor pool keeps its soft XY falloff regardless of height" );
        check( frame.lightAt( { 6, 4, 1 }, 0.2 ) == 0.2f,
               "projection from high fixtures stays inside 3x3 cells" );
    }
    frame.sources = { { 4.5, 4.5, 4, 4, 1, 1, 0, 0.8 } };
    const double cone = frame.lightAt( { 6, 4, 0 }, 0.2 );
    frame.sources[0].fixture = true;
    check( frame.lightAt( { 6, 4, 0 }, 0.2 ) == cone, "headlight cone retains its original field" );
    frame.sources.clear( );
    EmissionRule rule{ 0x1000, 0, 0, 64, 48, 2, 50, -1 };
    frame.anchor = { 4.5, 4.5, 4.5, 32, 1, true };
    {
        EmissionDrawScope draw( &rule, 129, 0 );
        draw.stamp( 140, 20, 12, 11, 20 );
    }
    check( frame.sources.size( ) == 1 && frame.sources[0].fixture, "tile fixture enables downward spread" );
    frame.sources.clear( );
    frame.anchor.tile = false;
    frame.anchor.scenery = false;
    {
        EmissionDrawScope draw( &rule, 129, 0 );
        draw.stamp( 140, 20, 12, 11, 20 );
    }
    check( frame.sources.size( ) == 1 && !frame.sources[0].fixture,
           "combat and agent emission retain original field" );
}

// Verify how foreground cutouts affect rendered pixels.
void foregroundPixels( )
{
    using namespace fs_eng;
    Display display;
    display.open( );
    auto* renderer = display.renderer( );
    Palette palette{ };
    palette[2] = { 255, 0, 0, 255 };
    palette[12] = { 0, 255, 0, 255 };
    std::vector<uint8_t> texels( 64 * 48, 12 );
    texels[0] = 255;
    auto sprite = display.createTexture( );
    check( sprite->create8bitsSurfaceFromData( texels.data( ), 64, 48, 255 ) &&
               sprite->setPalette( palette ) && sprite->loadTextureFromSurface( ),
           "foreground diagnostic sprite" );
    std::vector<FlatLightReceiver> receivers( 640 * 400, FlatLightReceiver{ 1, 1, 0 } );
    std::vector<uint32_t> output( 640 * 400 );
    for ( int step : { 1, 2 } )
    {
        for ( int variant = 0; variant < 5; ++variant )
        {
            const int ratio = variant == 4 ? 2 : 1;
            const bool flipped = variant == 3;
            SDL_SetRenderDrawColor( renderer, 255, 0, 0, 255 );
            SDL_RenderClear( renderer );
            const LightViewport sampling{ step };
            EmissionFrame emission( sampling.width( 640 ), sampling.height( 400 ), 0, 1.0 / 30, false, false,
                                    false, true, sampling );
            ForegroundFrame frame;
            frame.scenery = variant != 2;
            frame.sceneryZ = 2;
            frame.agents[0] = { 320, 220, 1, variant != 1, false, 1 };
            const FlatLightReceiver cover{ 2, 2, 2 };
            EmissionRule rule{ 0x1000, 0, 0, 64, 48, 0, 0, -1 };
            {
                FlatObjectReceiverScope receiver( &receivers, emission.width, emission.height, cover,
                                                  LightViewport{ step } );
                EmissionDrawScope draw( &rule, 288, 196 );
                sprite->renderExtended( { 0, 0 }, { 288, 196 }, 64, 48, ratio, flipped );
            }
            check( SDL_RenderReadPixels( renderer, nullptr, SDL_PIXELFORMAT_ARGB8888, output.data( ),
                                         640 * 4 ) == 0,
                   "read foreground pixels" );
            const bool cut = variant != 1 && variant != 2;
            check( (output[220 * 640 + 320] & 0xffffff) == (cut ? 0xff0000u : 0x00ff00u),
                   "foreground center reveals earlier image; actors and earlier scenery remain opaque" );
            const size_t index = size_t( 220 / step ) * emission.width + 129 + (320-129) / step;
            check( (emission.mask[index] != 0) == !cut,
                   "cutout emission follows image at both lighting sampling rates" );
            check( receivers[index].x == (cut ? 1 : 2), "cutout preserves underlying lighting receiver" );
            check( !cut || frame.agents[0].occluded, "opaque foreground detects agent obstruction" );
            std::fill( receivers.begin( ), receivers.end( ), FlatLightReceiver{ 1, 1, 0 } );
        }
    }
}

// Verify the emission mask against drawn pixels.
void pixels( )
{
    using namespace fs_eng;
    Display display;
    display.open( );
    auto* renderer = display.renderer( );
    auto& settings = fs_eng::SceneLighting::instance( ).lights;
    const auto saved = settings;
    settings.shadows = 0;
    settings.ambient = 20;
    settings.intensity = 100;
    settings.color = -1;
    settings.dither = 0;
    Palette palette{ };
    for ( int i = 0; i < 256; ++i )
    {
        palette[i] = { uint8_t( i ), uint8_t( i ), uint8_t( i ), 255 };
    }
    palette[12] = { 240, 240, 240, 255 };
    palette[2] = { 100, 100, 100, 255 };
    auto sprite = display.createTexture( );
    const uint8_t texels[] = { 255, 12, 2, 14 };
    check( sprite->create8bitsSurfaceFromData( texels, 4, 1, 255 ) && sprite->setPalette( palette ) &&
               sprite->loadTextureFromSurface( ),
           "diagnostic sprite" );
    auto occluder = display.createTexture( );
    const uint8_t cover[] = { 2, 255, 255, 255 };
    check( occluder->create8bitsSurfaceFromData( cover, 4, 1, 255 ) && occluder->setPalette( palette ) &&
               occluder->loadTextureFromSurface( ),
           "diagnostic occluder" );
    EmissionRule rule{ 0x1000, 0, 0, 4, 1, 1, 0, -1 };
    std::vector<uint32_t> pixels( 640 * 400 );
    for ( bool covered : { false, true } )
    {
        EmissionFrame frame( 640, 400, 1, 1.0 / 30, false, false, false, true );
        SDL_SetRenderDrawColor( renderer, 100, 100, 100, 255 );
        SDL_RenderClear( renderer );
        check( display.beginFlatLighting( ), "begin emission scene" );
        SDL_SetRenderDrawColor( renderer, 100, 100, 100, 255 );
        SDL_RenderClear( renderer );
        {
            EmissionDrawScope emission( &rule, 300, 200 );
            sprite->render( { 0, 0 }, { 300, 200 }, 4, 1 );
        }
        check( frame.mask[200 * 640 + 301] == 255 && frame.mask[200 * 640 + 302] == 0,
               "only selected bright texels emit" );
        if ( covered )
        {
            occluder->render( { 0, 0 }, { 301, 200 }, 4, 1 );
        }
        check( display.endFlatLighting( palette, { }, 32, 16 ), "shade emissive scene" );
        check( SDL_RenderReadPixels( renderer, nullptr, SDL_PIXELFORMAT_ARGB8888, pixels.data( ), 640 * 4 ) ==
                   0,
               "read emissive pixels" );
        check( covered ? (pixels[200 * 640 + 301] & 255) < 40 : (pixels[200 * 640 + 301] & 255) >= 235,
               "source glows in shadow and respects later opaque occlusion" );
        check( (pixels[200 * 640 + 302] & 255) < 40 && (pixels[200 * 640 + 300] & 255) < 40,
               "non luminous body and transparent holes retain normal shadow" );
        check( (pixels[200 * 640 + 100] & 255) == 100, "emission compositor preserves HUD" );
    }
    {
        EmissionFrame frame( 640, 400, 1, 1.0 / 30, false, true, true, true );
        EmissionAnchorScope anchor( { 4.5, 4.5, 1, 201, 1, true } );
        {
            EmissionDrawScope emission( &rule, 300, 200 );
            sprite->renderExtended( { 0, 0 }, { 300, 200 }, 4, 1, 2, true );
        }
        check( frame.mask[200 * 640 + 304] && frame.mask[201 * 640 + 305],
               "scaled flipped sprite keeps emission on the right texels" );
        check( !frame.mask[200 * 640 + 300] && !frame.mask[200 * 640 + 306],
               "flipped mask excludes other colors and transparent tail" );
        check( frame.sources.size( ) == 1, "one emissive draw produces one local light" );
        std::vector<uint32_t> original( 640 * 400, 0xff000000u );
        std::vector<uint32_t> glow;
        for ( size_t i = 0; i < frame.mask.size( ); ++i )
        {
            if ( frame.mask[i] )
            {
                original[i] = 0xfff0f0f0u;
            }
        }
        frame.buildGlow( glow, original );
        check( glow[200 * 640 + 303] != 0 && glow[200 * 640 + 290] == 0,
               "glow stays subtle and spatially bounded" );
    }
    settings = saved;
}
}

// Compare corner-interpolated emission against surface samples.
void gouraudEmission( )
{
    using namespace fs_eng;
    EmissionFrame frame( 3, 1, 0, 1.0 / 30, false, true, false, false );
    frame.sources.push_back( { 2.1, 2.7, 1, 4, 1 } );
    std::vector<FlatLightReceiver> owners;
    for ( int x : { 16, 32, 48 } )
    {
        owners.push_back( tileLightReceiver( 2, 2, 0, x, 16, TileShadowKind::Floor ) );
    }
    std::vector<float> flat( 3, 0.2 );
    std::vector<float> smooth = flat;
    frame.illuminate( flat, &owners, 0.2, false );
    frame.illuminate( smooth, &owners, 0.2, true );
    check( flat[0] == flat[1] && flat[1] == flat[2], "emission A/B retains original constant receiver" );
    check( std::abs( smooth[0] - smooth[2] ) > 0.001, "local emission interpolates inside tile" );
    for ( int i = 0; i < 3; ++i )
    {
        LightInspection probe;
        probe.owner = true;
        probe.receiver = owners[i];
        probe.ambient = 0.2f;
        probe.intensity = 1;
        inspectLightContributions( probe, { }, &frame, 5, 32, 16, 1, 4, true, true );
        check( std::abs( gouraudLight( owners[i], probe.localCorners ) - smooth[i] ) < 2e-6,
               "inspector local corners reproduce actual emission interpolation" );
        check( EmissionFrame::active == &frame,
               "diagnostic source evaluation restores active emission frame" );
    }
    for ( auto& r : owners )
    {
        r.object = true;
    }
    smooth.assign( 3, 0.2 );
    frame.illuminate( smooth, &owners, 0.2, true );
    check( smooth[0] == flat[0] && smooth[2] == flat[2], "object emission keeps original sampling" );
    frame.local = false;
    smooth.assign( 3, 0.2 );
    frame.illuminate( smooth, &owners, 0.2, true );
    check( smooth[0] == 0.2f, "local light toggle still disables Gouraud emission" );
}

// Check the placement and reach of vehicle headlight sources.
void vehicleHeadlights( )
{
    using namespace fs_eng;
    EmissionFrame frame( 16, 16, 0, 0, false, true, false, false );
    frame.addVehicleHeadlight( 4, 4, 1, 1, 0 );
    const FlatLightReceiver road{ 4, 4, 1, ReceiverSurface::Plane };
    check( frame.lightAtPoint( road, 0.2, { 5, 4, 1 } ) > 0.8, "near road has a bright headlight core" );
    check( frame.lightAtPoint( road, 0.2, { 6, 4, 1 } ) > 0.2f, "headlight reaches the second tile ahead" );
    check( frame.lightAtPoint( road, 0.2, { 7, 4, 1 } ) == 0.2f,
           "headlight ends after two tiles from the lamp" );
    check( frame.lightAtPoint( road, 0.2, { 3, 4, 1 } ) == 0.2f,
           "headlight does not illuminate behind the vehicle" );
    frame.sources.clear( );
    frame.sceneryLights = false;
    frame.addVehicleHeadlight( 4, 4, 1, 1, 0 );
    check( frame.sources.empty( ), "vehicle lamps respect scenery daytime switching" );
}

// Independent binary64 reference for P125. Includes arbitrary sample positions,
// map-edge coordinates, elevated fixtures and directional headlights.
void floatLightPrecision( )
{
    using namespace fs_eng;
    const auto reference =
        []( const LocalLight& light, const FlatLightReceiver& r, GridPoint3 p, double ambient )
    {
        const double dx = p.x - double( light.x );
        const double dy = p.y - double( light.y );
        const double drop = double( light.z ) - p.z;
        const auto weightAt = [&]( double radius, double dz )
        {
            if ( std::abs( dx ) >= radius || std::abs( dy ) >= radius || std::abs( dz ) >= radius )
            {
                return 0.0;
            }
            return std::max( 0.0, 1 - std::sqrt( dx * dx + dy * dy + dz * dz ) / radius );
        };
        double weight = weightAt( light.radius, drop * 0.5 );
        if ( light.fixture && light.coneCos < 0 && r.surface == ReceiverSurface::Plane && drop > 0 &&
             std::abs( r.x - int( std::floor( light.x ) ) ) <= 1 &&
             std::abs( r.y - int( std::floor( light.y ) ) ) <= 1 )
        {
            weight = std::max( weight, weightAt( 2, 0 ) );
        }
        double cone = 1;
        if ( light.coneCos >= 0 )
        {
            const double distance = std::hypot( dx, dy );
            const double dot =
                distance < 1e-9 ? 1 : (dx * light.directionX + dy * light.directionY) / distance;
            cone = std::clamp( (dot-light.coneCos) / (1 - double( light.coneCos )), 0.0, 1.0 );
        }
        return std::max( ambient, ambient + (1-ambient) * light.power * weight * weight * cone );
    };
    EmissionFrame frame( 0, 0, 0, 0, false, true, false, false );
    double maxError = 0;
    size_t samples = 0;
    for ( float origin : { 4.0f, 64.0f, 127.0f, 255.0f } )
    {
        for ( float radius : { 0.9f, 1.5f, 2.0f, 8.0f } )
        {
            for ( float ambient : { 0.0f, 0.2f, 0.9f, 1.0f } )
            {
                for ( int kind = 0; kind < 3; ++kind )
                {
                    LocalLight light{ origin + 0.3f, origin + 0.7f, kind == 1 ? 9.0f : 1.0f, radius, 0.85f };
                    light.fixture = kind == 1;
                    if ( kind == 2 )
                    {
                        light.directionX = 0.6f;
                        light.directionY = 0.8f;
                        light.coneCos = 0.8f;
                    }
                    frame.sources = { light };
                    for ( int y = -24; y <= 24; ++y )
                    {
                        for ( int x = -24; x <= 24; ++x )
                        {
                            const GridPoint3 p{ origin + x / 7.0, origin + y / 7.0, 1 };
                            const FlatLightReceiver r{ int16_t( std::floor( p.x ) ),
                                                       int16_t( std::floor( p.y ) ), 1 };
                            const double error = std::abs( double( frame.lightAtPoint( r, ambient, p ) ) -
                                                           reference( light, r, p, ambient ) );
                            maxError = std::max( maxError, error );
                            ++samples;
                            check( error < 3e-5,
                                   "float local light remains within 0.003 percent of binary64 reference" );
                        }
                    }
                }
            }
        }
    }
    // Accumulated time must not become float: a 60 Hz phase remains resolved
    // after a week, as does the exposure integral at the 30 FPS limit.
    const double t = 7 * 24 * 60 * 60 + 0.123456;
    check( std::abs( emissionFlicker( t, 1.0 / 120, 60, 17 ) - emissionFlicker( t + 1, 1.0 / 120, 60, 17 ) ) <
               1e-8,
           "long-session flicker retains its one-second periodicity" );
    check( std::abs( emissionFlicker( t, 1.0 / 30, 60, 17 ) - 0.96 ) < 1e-12,
           "long-session exposure still suppresses 60 Hz aliasing" );
    std::printf( "Float local-light precision: %zu samples, max absolute error %.9g\n", samples, maxError );
}

// Compare long-running fire flicker with the reference phase.
void firePhasePrecision( )
{
    using namespace fs_eng;
    EmissionFrame frame( 8, 8, 0, 1.0 / 240, true, true, false, false );
    double maxError = 0;
    size_t samples = 0;
    const auto sample = [&]( double time, uint32_t seed )
    {
        frame.time = time;
        frame.sources.clear( );
        collectFireLight( 1, 2, 3, seed, 2, 1 );
        check( frame.sources.size( ) == 1, "fire contributes one local source" );
        const double phase = emissionHash( seed ) / 4294967296.0 * 6.283185307179586;
        const double reference = 0.82 + 0.10 * std::sin( time * 17 + phase ) +
                                 0.05 * std::sin( time * 29 + phase * 1.7 ) +
                                 0.03 * std::sin( time * 7 + phase * 2.3 );
        const float value = frame.sources[0].power;
        const double error = std::abs( value - reference );
        maxError = std::max( maxError, error );
        ++samples;
        check( error < 3e-7, "bounded float fire phase matches binary64 through one year" );
        return value;
    };
    for ( double start : { 0.0, 3600.0, 86400.0, 604800.0, 31536000.0 } )
    {
        for ( uint32_t seed : { 0u, 1u, 17u, 123u, 65535u, 0xffffffffu } )
        {
            float previous = sample( start, seed );
            for ( int tick = 1; tick <= 600; ++tick )
            {
                const float value = sample( start + tick / 240.0, seed );
                // Sum of amplitude * angular frequency is 3.36 per second.
                check( std::abs( value - previous ) < 3.36 / 240 + 6e-7,
                       "fire remains smooth between frames including long sessions" );
                previous = value;
            }
            check( sample( frame.time, seed ) == previous, "paused fire repeats the same brightness" );
        }
    }
    // Seed zero has no phase offset: exercise both sides of each wrap.
    for ( double frequency : { 7.0, 17.0, 29.0 } )
    {
        for ( double turns : { 1.0, 1000000.0 } )
        {
            const double boundary = turns * 6.283185307179586 / frequency;
            const float before = sample( boundary - 1e-7, 0 );
            const float after = sample( boundary + 1e-7, 0 );
            check( std::abs( after - before ) < 1.3e-6, "fire phase wrap is continuous" );
        }
    }
    frame.flicker = false;
    frame.sources.clear( );
    collectFireLight( 1, 2, 3, 17, 2, 0.7f );
    check( frame.sources.size( ) == 1 && frame.sources[0].power == 0.7f,
           "disabled fire flicker preserves power" );
    frame.local = false;
    frame.sources.clear( );
    collectFireLight( 1, 2, 3, 17, 2, 0.7f );
    check( frame.sources.empty( ), "disabled local lighting omits fire" );
    std::printf( "Float fire-phase precision: %zu samples, max absolute error %.9g\n", samples, maxError );
}

// Run the emissive regression checks.
int main( )
{
    fs_eng::SceneLighting::instance( ).environment.enabled = 0;
    floatLightPrecision( );
    firePhasePrecision( );
    vehicleHeadlights( );
    gouraudEmission( );
    daylightEmission( );
    projectileDayGlow( );
    flamerProjectilePixels( );
    sampledMasks( );
    rulesAndFields( );
    elevatedFixtures( );
    pixels( );
    foregroundPixels( );
    std::puts( "Emissive and foreground regression passed" );
}
