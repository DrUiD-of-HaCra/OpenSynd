#include "fs-engine/gfx/weatherpalettes.h"
#include "fs-engine/gfx/flatlight.h"
#include "fs-utils/io/file.h"
#include "fs-utils/log/log.h"
#include <format>

namespace fs_eng
{
namespace
{

// Read the RGB components of a palette entry.
uint32_t paletteRgb( FSColor c )
{
    return (uint32_t( c.r ) << 16) | (uint32_t( c.g ) << 8) | c.b;
}

// Measure the squared RGB distance between palette entries.
int distance( FSColor a, FSColor b )
{
    const int r = int( a.r ) - int( b.r );
    const int g = int( a.g ) - int( b.g );
    const int blue = int( a.b ) - int( b.b );
    return r * r + g * g + blue * blue;
}

// Fill palette slots with shades needed for lighting.
void completeShadingColors( Palette& palette )
{
    // Only repeated lookup colors are replaced. The material slots 0..15 and
    // all distinct authored colors remain intact; no indexed artwork changes.
    std::vector<int> duplicate;
    for ( int i = 16; i < 256; ++i )
    {
        for ( int j = 0; j < i; ++j )
        {
            if ( paletteRgb( palette[i] ) == paletteRgb( palette[j] ) )
            {
                duplicate.push_back( i );
                break;
            }
        }
    }
    struct Candidate
    {
        FSColor color;
        int error;
    };
    std::vector<Candidate> candidates;
    for ( int material = 1; material < 16; ++material )
    {
        for ( int shade = 4; shade < 32; shade += 4 )
        {
            const auto c = palette[material];
            const FSColor color{ uint8_t( (int( c.r ) * shade + 16) / 32 ),
                                 uint8_t( (int( c.g ) * shade + 16) / 32 ),
                                 uint8_t( (int( c.b ) * shade + 16) / 32 ), 255 };
            int error = 3 * 255 * 255 + 1;
            for ( const auto existing : palette )
            {
                error = (std::min)( error, distance( color, existing ) );
            }
            candidates.push_back( { color, error } );
        }
    }
    for ( int slot : duplicate )
    {
        const auto best = std::max_element( candidates.begin( ), candidates.end( ),
                                            []( const auto& a, const auto& b )
                                            {
                                                return a.error < b.error;
                                            } );
        if ( best->error < 1 )
        {
            break;
        }
        palette[slot] = best->color;
        for ( auto& candidate : candidates )
        {
            candidate.error = (std::min)( candidate.error, distance( candidate.color, palette[slot] ) );
        }
    }
}
}

// Construct a palette from its original encoded colors.
bool WeatherPaletteBank::decode( std::span<const uint8_t> bytes, Palette& result )
{
    if ( bytes.size( ) != 768 || std::any_of( bytes.begin( ), bytes.end( ),
                                              []( uint8_t c )
                                              {
                                                  return c > 63;
                                              } ) )
    {
        return false;
    }
    Palette decoded{ };
    for ( size_t i = 0; i < decoded.size( ); ++i )
    {
        auto expand = []( uint8_t c )
        {
            return uint8_t( (c << 2) | (c >> 4) );
        };
        decoded[i] = { expand( bytes[i * 3] ), expand( bytes[i * 3 + 1] ), expand( bytes[i * 3 + 2] ), 255 };
    }
    result = decoded;
    return true;
}

// Store the palette for the specified slot.
void WeatherPaletteBank::set( int id, const Palette& palette )
{
    if ( id < 1 || id > 5 )
    {
        return;
    }
    palettes_[id] = palette;
    ++revision_;
}

// Load the mission palettes used to derive weather variants.
void WeatherPaletteBank::loadOriginals( )
{
    if ( attempted_ || available( ) )
    {
        return;
    }
    attempted_ = true;
    for ( int id = 1; id <= 5; ++id )
    {
        size_t size = 0;
        std::unique_ptr<uint8_t[]> bytes(
            fs_utl::File::loadOriginalFile( std::format( "hpal0{}.dat", id ), size ) );
        Palette palette;
        if ( bytes && decode( std::span<const uint8_t>( bytes.get( ), size ), palette ) )
        {
            set( id, palette );
        }
    }
    if ( !available( ) )
    {
        FSINFO( Log::k_FLG_GFX, "WeatherPaletteBank", "loadOriginals",
                ("HPAL04/05 unavailable: keeping mission palette and legacy weather grading") );
    }
}

// Select the palette for the requested weather profile.
Palette WeatherPaletteBank::profile( fs_utl::Weather weather, const Palette& mission ) const
{
    using W = fs_utl::Weather;
    if ( weather == W::Original || !available( ) )
    {
        return mission;
    }
    int id = 4;
    switch ( weather )
    {
        case W::Clear:
            id = 5;
            break;
        case W::Summer:
            id = 1;
            break;
        case W::Spring:
            id = 2;
            break;
        case W::Autumn:
            id = 3;
            break;
        default:
            break;
    }
    Palette result = palettes_[id].value_or( *palettes_[id <= 3 ? 5 : 4] );
    // 4-bit artwork uses material entries 0..15. HPAL01..03 have nearly
    // constant filler at 16..250; borrow the authored full-color HPAL05 ramps.
    if ( id <= 3 )
    {
        for ( size_t i = 16; i < result.size( ); ++i )
        {
            result[i] = (*palettes_[5])[i];
        }
    }
    for ( size_t i = 1; i < result.size( ); ++i )
    {
        auto& c = result[i];
        const double luma = (c.r * 0.2126 + c.g * 0.7152 + c.b * 0.0722);
        auto channel = []( double value )
        {
            return uint8_t( std::lround( std::clamp( value, 0.0, 255.0 ) ) );
        };
        // Local authored variants of HPAL04, with tone-dependent adjustments.
        if ( weather == W::Cold )
        {
            const double cool = 0.03 + 0.08 * (1 - luma / 255);
            c = { channel( c.r * (1-cool) ), channel( c.g * 0.99 ), channel( c.b * (1+cool) ), 255 };
        }
        else if ( weather == W::Winter )
        {
            const double lift = 0.08 + 0.16 * (luma/255);
            c = { channel( c.r * (1-lift) + 200 * lift ), channel( c.g * (1-lift) + 216 * lift ),
                  channel( c.b * (1-lift) + 231 * lift ), 255 };
        }
        else if ( weather == W::Foggy )
        {
            c = { channel( c.r * 0.8 + luma * 0.2 ), channel( c.g * 0.8 + luma * 0.2 ),
                  channel( c.b * 0.8 + luma * 0.2 ), 255 };
        }
        else if ( weather == W::Storm )
        {
            const double dark = 0.06 + 0.06 * (luma/255);
            c = { channel( c.r * (1-dark) ), channel( c.g * (1 - dark * 0.6) ), channel( c.b ), 255 };
        }
    }
    completeShadingColors( result );
    return result;
}

// Prepare the colors used to shade this weather transition.
void WeatherPaletteLighting::prepare( const Palette& source, const PaletteShades& authored,
                                      const WeatherPaletteBank& bank, const fs_utl::EnvironmentView& view,
                                      int tint )
{
    bool changed = !initialized_ || bankRevision_ != bank.revision( ) || tint_ != tint;
    for ( size_t i = 0; i < source.size( ) && !changed; ++i )
    {
        changed = source[i].r != source_[i].r || source[i].g != source_[i].g || source[i].b != source_[i].b;
    }
    authored_ = &authored;
    if ( changed )
    {
        for ( auto& ramp : ramps_ )
        {
            ramp.reset( );
        }
        source_ = source;
        bankRevision_ = bank.revision( );
        tint_ = tint;
    }
    const bool same = !changed && view.enabled == previous_.enabled &&
                      view.paletteWeights == previous_.paletteWeights && view.dayTint == previous_.dayTint &&
                      view.fog == previous_.fog && view.fogAmount == previous_.fogAmount &&
                      view.snowCover == previous_.snowCover && view.flash == previous_.flash &&
                      (std::max)( 1.0, view.ambient ) == (std::max)( 1.0, previous_.ambient );
    if ( same )
    {
        return;
    }
    for ( size_t profile = 0; profile < ramps_.size( ); ++profile )
    {
        if ( view.paletteWeights[profile] <= 0 || ramps_[profile] )
        {
            continue;
        }
        ramps_[profile] = std::make_unique<PaletteShades>( );
        if ( profile == 0 )
        {
            *ramps_[profile] = authored;
            continue;
        }
        const auto target = bank.profile( fs_utl::Weather( profile ), source );
        const auto lightTint = tint < 0 ? FSColor{ 255, 255, 255, 255 } : source[tint];
        for ( int i = 0; i < 256; ++i )
        {
            for ( int shade = 0; shade <= 32; ++shade )
            {
                const auto material = target[i];
                const auto index =
                    shade == 32 && tint < 0
                        ? i
                        : nearestLightColor( target, material.r * shade / 32.0 * lightTint.r / 255,
                                             material.g * shade / 32.0 * lightTint.g / 255,
                                             material.b * shade / 32.0 * lightTint.b / 255 );
                const auto c = target[index];
                (*ramps_[profile])[i][shade] =
                    0xff000000u | (uint32_t( c.r ) << 16) | (uint32_t( c.g ) << 8) | c.b;
            }
        }
    }
    auto grading = view;
    grading.tint = view.dayTint;
    displayed_.resize( 2 * 256 * 33 );
    for ( int i = 0; i < 256; ++i )
    {
        for ( int shade = 0; shade <= 32; ++shade )
        {
            std::array<double, 3> mixed{ };
            for ( size_t profile = 0; profile < ramps_.size( ); ++profile )
            {
                const auto weight = view.paletteWeights[profile];
                if ( weight <= 0 )
                {
                    continue;
                }
                const auto rgb = (*ramps_[profile])[i][shade];
                mixed[0] += ((rgb >> 16) & 255) * weight;
                mixed[1] += ((rgb >> 8) & 255) * weight;
                mixed[2] += (rgb & 255) * weight;
            }
            for ( int ground = 0; ground < 2; ++ground )
            {
                const auto rgb =
                    grading.color( int( std::lround( mixed[0] ) ), int( std::lround( mixed[1] ) ),
                                   int( std::lround( mixed[2] ) ), 0, ground != 0 );
                displayed_[(ground * 256 + i) * 33 + shade] =
                    0xff000000u | (uint32_t( rgb[0] ) << 16) | (uint32_t( rgb[1] ) << 8) | rgb[2];
            }
        }
    }
    previous_ = view;
    initialized_ = true;
}

// Look up the shaded palette color for the current weather.
uint32_t WeatherPaletteLighting::color( uint8_t source, int shade, uint8_t emission, bool ground ) const
{
    const auto shaded = displayed_[(int( ground ) * 256 + source) * 33 + shade];
    if ( !emission )
    {
        return shaded;
    }
    const auto authored = (*authored_)[source][shade];
    if ( emission == 255 )
    {
        return authored;
    }
    uint32_t result = 0xff000000u;
    for ( int shift : { 0, 8, 16 } )
    {
        const auto a = (shaded >> shift) & 255;
        const auto b = (authored >> shift) & 255;
        result |= ((a * (255-emission) + b * emission + 127) / 255) << shift;
    }
    return result;
}
}
