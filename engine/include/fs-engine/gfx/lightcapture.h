#pragma once
#include "fs-engine/gfx/lightdebug.h"
#include <bit>
#include <filesystem>
#include <fstream>
#include <limits>
#include <stdexcept>

namespace fs_eng
{
// Versioned, little-endian diagnostics, independent of ABI/struct padding and
// original GAME/MAP/HPAL files. Replays lighting inputs, not game simulation.
struct LightCapture
{
    inline static thread_local LightCapture* active = nullptr;
    std::filesystem::path directory;
    std::string metadata;
    int width = 0;
    int height = 0;
    int sampling = 1;
    int halfWidth = 32;
    int halfHeight = 16;
    double zoom = 1;
    float radius = 5;
    float ambient = 0.2f;
    float intensity = 1;
    int falloff = 1;
    int steps = 4;
    bool shadows = true;
    bool gouraud = true;
    bool local = false;
    bool rendered = false;
    std::vector<FlatLight> lights;
    std::vector<LocalLight> locals;
    std::vector<FlatLightReceiver> receivers;
    std::vector<uint8_t> mask;
    // Diagnostics retain binary64 reference samples from older captures. These
    // buffers exist only on capture; the live renderer and replay use float.
    std::vector<double> agentLevels;
    std::vector<double> localLevels;
    std::vector<uint32_t> input;
    std::vector<uint32_t> output;

    // Locate a capture sample for the given screen coordinates.
    size_t sampleIndex( int x, int y ) const
    {
        if ( x < 129 || x >= 640 || y < 0 || y >= 400 || width <= 129 || height <= 0 )
        {
            throw std::invalid_argument( "Pixel is outside the captured game map view" );
        }
        // Match nearest texture presentation at destination pixel centres,
        // including ceil-rounded zoom extents and the reduced 0.5x buffer.
        const int px = 129 + int( (x - 129 + 0.5) / (zoom*sampling) );
        const int py = int( (y+0.5) / (zoom*sampling) );
        if ( px >= width || py >= height )
        {
            throw std::invalid_argument( "Pixel outside capture extent" );
        }
        return size_t( py ) * width + px;
    }

    // Write the frame and its lighting inputs in capture format.
    void save( const std::filesystem::path& path ) const;

    // Validate and reconstruct a saved lighting frame.
    static LightCapture load( const std::filesystem::path& path );

    // Recompute lighting from the captured inputs.
    std::pair<std::vector<float>, std::vector<float>> replay( ) const
    {
        FlatLightKernel radial;
        FlatShadowKernel shadow;
        FlatShadowStats stats;
        std::vector<float> agent;
        const auto* owners = receivers.empty( ) ? nullptr : &receivers;
        if ( shadows )
        {
            shadow.build( agent, width, height, 129, lights, radius, halfWidth, halfHeight, ambient,
                          intensity, falloff, steps, radial, stats, owners, gouraud );
        }
        else
        {
            radial.build( agent, width, height, 129, lights, radius, halfWidth, halfHeight, ambient,
                          intensity, falloff );
        }
        auto result = agent;
        EmissionFrame emission( width, height, 0, 0, false, local, false, false );
        emission.sources = locals;
        emission.illuminate( result, owners, ambient, gouraud );
        return { std::move( agent ), std::move( result ) };
    }
};
struct LightCaptureScope
{
    LightCapture* previous = LightCapture::active;

    // Set the destination for lighting data captured in this scope.
    explicit LightCaptureScope( LightCapture* frame )
    {
        LightCapture::active = frame;
    }

    // Restore the previous light capture context.
    ~LightCaptureScope( )
    {
        LightCapture::active = previous;
    }
};
namespace capture_io
{

// Reject invalid or truncated capture data.
inline void require( bool condition )
{
    if ( !condition )
    {
        throw std::runtime_error( "Invalid or truncated lighting capture (schema 1)" );
    }
}
struct Writer
{
    std::ofstream stream;
    std::array<char, 65536> buffer{ };
    size_t used = 0;

    // Open the binary capture for buffered writes.
    explicit Writer( const std::filesystem::path& path ) : stream( path, std::ios::binary | std::ios::trunc )
    {
        require( stream.good( ) );
    }

    // Write pending capture bytes and check the stream.
    void flush( )
    {
        stream.write( buffer.data( ), std::streamsize( used ) );
        used = 0;
        require( stream.good( ) );
    }

    // Buffer a little-endian 32-bit unsigned integer.
    void u32( uint32_t n )
    {
        if ( used + 4 > buffer.size( ) )
        {
            flush( );
        }
        for ( int i = 0; i < 4; ++i )
        {
            buffer[used++] = char( n >> (8*i) );
        }
    }

    // Write a signed 32-bit capture field.
    void integer( int n )
    {
        u32( std::bit_cast<uint32_t>( int32_t( n ) ) );
    }

    // Encode a sample as binary64.
    void real( double n )
    {
        const auto bits = std::bit_cast<uint64_t>( n );
        u32( uint32_t( bits ) );
        u32( uint32_t( bits >> 32 ) );
    }

    // Encode a boolean capture field as zero or one.
    void flag( bool value )
    {
        u32( value ? 1 : 0 );
    }

    // Write the element count followed by the capture elements.
    template <class T, class F> void vector( const std::vector<T>& values, F write )
    {
        require( values.size( ) <= std::numeric_limits<uint32_t>::max( ) );
        u32( uint32_t( values.size( ) ) );
        for ( const auto& v : values )
        {
            write( v );
        }
    }

    // Flush and verify the completed capture.
    void close( )
    {
        flush( );
        stream.flush( );
        require( stream.good( ) );
        stream.close( );
        require( !stream.fail( ) );
    }
};
struct Reader
{
    std::vector<uint8_t> bytes;
    size_t cursor = 0;

    // Open the binary capture for bounded reads.
    explicit Reader( const std::filesystem::path& path )
    {
        const auto size = std::filesystem::file_size( path );
        require( size <= 256 * 1024 * 1024 );
        bytes.resize( size_t( size ) );
        std::ifstream stream( path, std::ios::binary );
        stream.read( reinterpret_cast<char*>( bytes.data( ) ), std::streamsize( bytes.size( ) ) );
        require( stream.good( ) );
    }

    // Read a little-endian 32-bit unsigned integer.
    uint32_t u32( )
    {
        require( bytes.size( ) - cursor >= 4 );
        uint32_t result = 0;
        for ( int i = 0; i < 4; ++i )
        {
            result |= uint32_t( bytes[cursor++] ) << (8*i);
        }
        return result;
    }

    // Read a signed 32-bit capture field.
    int integer( )
    {
        return std::bit_cast<int32_t>( u32( ) );
    }

    // Read and validate a binary64 sample.
    double real( )
    {
        const auto lo = u32( );
        const auto hi = u32( );
        const auto n = std::bit_cast<double>( uint64_t( lo ) | (uint64_t( hi ) << 32) );
        require( std::isfinite( n ) );
        return n;
    }

    // Read a binary64 sample and check that it fits in a float.
    float scalar( )
    {
        const double n = real( );
        require( std::abs( n ) <= std::numeric_limits<float>::max( ) );
        return float( n );
    }

    // Read and validate a boolean capture field.
    bool flag( )
    {
        const auto n = u32( );
        require( n <= 1 );
        return n != 0;
    }

    // Validate the element count against the limit and remaining bytes.
    size_t count( size_t limit, size_t minimumBytes = 4 )
    {
        const auto n = u32( );
        require( n <= limit && n <= (bytes.size( ) - cursor) / minimumBytes );
        return n;
    }

    // Read a bounded sequence of capture elements.
    template <class T, class F> std::vector<T> vector( size_t limit, F read, size_t minimumBytes = 4 )
    {
        const size_t n = count( limit, minimumBytes );
        std::vector<T> result;
        result.reserve( n );
        for ( size_t i = 0; i < n; ++i )
        {
            result.push_back( read( ) );
        }
        return result;
    }
};

// Serialize the shadow volume and its receiver data.
inline void writeGrid( Writer& w, const GridShadowVolume& g )
{
    for ( int n : { g.x0, g.y0, g.z0, g.size, g.layers, g.sourceZ, g.radius, g.restrictedPlane } )
    {
        w.integer( n );
    }
    for ( double n : { g.sourceX, g.sourceY, g.sourceFootZ, g.sourceEyeZ } )
    {
        w.real( n );
    }
    w.flag( g.indoor );
    w.flag( g.volume3D );
    w.vector( g.opaque,
              [&]( auto n )
              {
                  w.u32( n );
              } );
    w.vector( g.geometry,
              [&]( auto n )
              {
                  w.u32( uint32_t( n ) );
              } );
    w.vector( g.visible,
              [&]( float n )
              {
                  w.u32( std::bit_cast<uint32_t>( n ) );
              } );
    w.vector( g.sideVisible,
              [&]( auto pair )
              {
                  for ( float n : pair )
                  {
                      w.u32( std::bit_cast<uint32_t>( n ) );
                  }
              } );
}

// Reconstruct the shadow volume from the capture.
inline GridShadowVolume readGrid( Reader& r )
{
    GridShadowVolume g;
    g.x0 = r.integer( );
    g.y0 = r.integer( );
    g.z0 = r.integer( );
    g.size = r.integer( );
    g.layers = r.integer( );
    g.sourceZ = r.integer( );
    g.radius = r.integer( );
    g.restrictedPlane = r.integer( );
    require( g.size >= 0 && g.size <= 129 && g.layers >= 0 && g.layers <= 128 && g.radius >= 0 &&
             g.radius <= 64 );
    require( std::abs( double( g.sourceZ ) ) <= 65536 && g.restrictedPlane >= -1 &&
             g.restrictedPlane <= 65536 );
    require( std::abs( double( g.x0 ) ) <= 65536 && std::abs( double( g.y0 ) ) <= 65536 &&
             std::abs( double( g.z0 ) ) <= 65536 );
    g.sourceX = r.real( );
    g.sourceY = r.real( );
    g.sourceFootZ = r.real( );
    g.sourceEyeZ = r.real( );
    require( std::abs( g.sourceX ) <= 65536 && std::abs( g.sourceY ) <= 65536 &&
             std::abs( g.sourceFootZ ) <= 65536 && std::abs( g.sourceEyeZ ) <= 65536 );
    g.indoor = r.flag( );
    g.volume3D = r.flag( );
    const size_t cells = size_t( g.size ) * g.size * g.layers;
    require( cells <= 2 * 1024 * 1024 );
    g.opaque = r.vector<uint8_t>( cells,
                                  [&]
                                  {
                                      auto n = r.u32( );
                                      require( n <= 1 );
                                      return uint8_t( n );
                                  } );
    g.geometry = r.vector<TileShadowKind>( cells,
                                           [&]
                                           {
                                               auto n = r.u32( );
                                               require( n <= uint32_t( TileShadowKind::Auto ) );
                                               return TileShadowKind( n );
                                           } );
    auto visibility = [&]
    {
        auto n = std::bit_cast<float>( r.u32( ) );
        require( std::isfinite( n ) && n >= 0 && n <= 1 );
        return n;
    };
    g.visible = r.vector<float>( cells, visibility );
    g.sideVisible = r.vector<std::array<float, 2>>(
        cells,
        [&]
        {
            return std::array<float, 2>{ visibility( ), visibility( ) };
        },
        8 );
    require( g.opaque.size( ) == cells && g.visible.size( ) == cells );
    require( (g.geometry.empty( ) || g.geometry.size( ) == cells) &&
             (g.sideVisible.empty( ) || g.sideVisible.size( ) == cells) );
    require( !g.volume3D || (cells && g.geometry.size( ) == cells && g.sideVisible.size( ) == cells) );
    return g;
}
}

// Write the frame and its lighting inputs in capture format.
inline void LightCapture::save( const std::filesystem::path& path ) const
{
    using namespace capture_io;
    // Exclusive destination: caller reserves an otherwise empty capture folder.
    require( !std::filesystem::exists( path ) );
    Writer w( path );
    w.u32( 0x5041434c );
    w.u32( 1 );
    for ( int n : { width, height, sampling, halfWidth, halfHeight, falloff, steps } )
    {
        w.integer( n );
    }
    w.real( zoom );
    w.real( radius );
    w.real( ambient );
    w.real( intensity );
    for ( bool flag : { shadows, gouraud, local } )
    {
        w.flag( flag );
    }
    w.vector( lights,
              [&]( const auto& l )
              {
                  w.real( l.x );
                  w.real( l.y );
                  w.real( l.radius );
                  writeGrid( w, l.grid );
              } );
    w.vector( locals,
              [&]( const auto& l )
              {
                  for ( double n :
                        { l.x, l.y, l.z, l.radius, l.power, l.directionX, l.directionY, l.coneCos } )
                  {
                      w.real( n );
                  }
                  w.flag( l.fixture );
              } );
    w.vector( receivers,
              [&]( const auto& r )
              {
                  for ( int n : { int( r.x ), int( r.y ), int( r.z ), int( r.surface ), int( r.localX ),
                                  int( r.localY ) } )
                  {
                      w.integer( n );
                  }
                  w.flag( r.object );
                  w.flag( r.smooth );
                  w.flag( r.projectile );
              } );
    w.vector( mask,
              [&]( auto n )
              {
                  w.u32( n );
              } );
    w.vector( agentLevels,
              [&]( auto n )
              {
                  w.real( n );
              } );
    w.vector( localLevels,
              [&]( auto n )
              {
                  w.real( n );
              } );
    w.vector( input,
              [&]( auto n )
              {
                  w.u32( n );
              } );
    w.vector( output,
              [&]( auto n )
              {
                  w.u32( n );
              } );
    w.close( );
}

// Validate and reconstruct a saved lighting frame.
inline LightCapture LightCapture::load( const std::filesystem::path& path )
{
    using namespace capture_io;
    Reader r( path );
    require( r.u32( ) == 0x5041434c && r.u32( ) == 1 );
    LightCapture c;
    c.width = r.integer( );
    c.height = r.integer( );
    c.sampling = r.integer( );
    c.halfWidth = r.integer( );
    c.halfHeight = r.integer( );
    c.falloff = r.integer( );
    c.steps = r.integer( );
    c.zoom = r.real( );
    c.radius = r.scalar( );
    c.ambient = r.scalar( );
    c.intensity = r.scalar( );
    require( c.width > 129 && c.width <= 2048 && c.height > 0 && c.height <= 1024 &&
             (c.sampling == 1 || c.sampling == 2) );
    require( c.halfWidth > 0 && c.halfWidth <= 64 && c.halfHeight > 0 && c.halfHeight <= 32 &&
             c.falloff >= 1 && c.falloff <= 4 );
    require( c.steps >= 2 && c.steps <= 8 && c.zoom >= 0.5 && c.zoom <= 2 && c.radius > 0 && c.radius <= 64 );
    require( c.ambient >= 0 && c.ambient <= 1 && c.intensity >= c.ambient && c.intensity <= 1 );
    c.shadows = r.flag( );
    c.gouraud = r.flag( );
    c.local = r.flag( );
    c.lights = r.vector<FlatLight>( 4,
                                    [&]
                                    {
                                        FlatLight l;
                                        l.x = r.scalar( );
                                        l.y = r.scalar( );
                                        l.radius = r.scalar( );
                                        require( std::abs( l.x ) <= 10000000 && std::abs( l.y ) <= 10000000 );
                                        require( l.radius >= 0 && l.radius <= 64 );
                                        l.grid = readGrid( r );
                                        return l;
                                    } );
    c.locals = r.vector<LocalLight>(
        65536,
        [&]
        {
            LocalLight l;
            l.x = r.scalar( );
            l.y = r.scalar( );
            l.z = r.scalar( );
            l.radius = r.scalar( );
            l.power = r.scalar( );
            l.directionX = r.scalar( );
            l.directionY = r.scalar( );
            l.coneCos = r.scalar( );
            l.fixture = r.flag( );
            require( std::abs( l.x ) <= 65536 && std::abs( l.y ) <= 65536 && std::abs( l.z ) <= 65536 &&
                     std::abs( l.directionX ) <= 1 && std::abs( l.directionY ) <= 1 );
            require( l.radius > 0 && l.radius <= 64 && l.power >= 0 && l.power <= 2 && l.coneCos >= -1 &&
                     l.coneCos < 1 );
            return l;
        },
        68 );
    const size_t pixels = size_t( c.width ) * c.height;
    c.receivers = r.vector<FlatLightReceiver>(
        pixels,
        [&]
        {
            const int x = r.integer( );
            const int y = r.integer( );
            const int z = r.integer( );
            const int surface = r.integer( );
            const int lx = r.integer( );
            const int ly = r.integer( );
            require( x >= -1 && x <= 32767 && y >= -1 && y <= 32767 && z >= -1 && z <= 32767 &&
                     surface >= 0 && surface <= 2 && lx >= 0 && lx <= 255 && ly >= 0 && ly <= 255 );
            FlatLightReceiver v;
            v.x = int16_t( x );
            v.y = int16_t( y );
            v.z = int16_t( z );
            v.surface = ReceiverSurface( surface );
            v.localX = uint8_t( lx );
            v.localY = uint8_t( ly );
            v.object = r.flag( );
            v.smooth = r.flag( );
            v.projectile = r.flag( );
            return v;
        },
        36 );
    c.mask = r.vector<uint8_t>( pixels,
                                [&]
                                {
                                    auto n = r.u32( );
                                    require( n <= 255 );
                                    return uint8_t( n );
                                } );
    c.agentLevels = r.vector<double>(
        pixels,
        [&]
        {
            return r.real( );
        },
        8 );
    c.localLevels = r.vector<double>(
        pixels,
        [&]
        {
            return r.real( );
        },
        8 );
    c.input = r.vector<uint32_t>( pixels,
                                  [&]
                                  {
                                      return r.u32( );
                                  } );
    c.output = r.vector<uint32_t>( pixels,
                                   [&]
                                   {
                                       return r.u32( );
                                   } );
    require( (c.receivers.empty( ) || c.receivers.size( ) == pixels) &&
             (c.mask.empty( ) || c.mask.size( ) == pixels) );
    require( c.agentLevels.size( ) == pixels && c.localLevels.size( ) == pixels &&
             c.input.size( ) == pixels && c.output.size( ) == pixels );
    if ( c.shadows && !c.receivers.empty( ) && !c.lights.empty( ) &&
         std::all_of( c.lights.begin( ), c.lights.end( ),
                      []( const auto& l )
                      {
                          return l.grid.size > 0 && l.grid.volume3D;
                      } ) )
    {
        int x0 = c.lights[0].grid.x0;
        int y0 = c.lights[0].grid.y0;
        int z0 = c.lights[0].grid.z0;
        int x1 = x0;
        int y1 = y0;
        int z1 = z0;
        for ( const auto& light : c.lights )
        {
            const auto& g = light.grid;
            x0 = std::min( x0, g.x0 );
            y0 = std::min( y0, g.y0 );
            z0 = std::min( z0, g.z0 );
            x1 = std::max( x1, g.x0 + g.size );
            y1 = std::max( y1, g.y0 + g.size );
            z1 = std::max( z1, g.z0 + g.layers );
        }
        // The shading kernel allocates a union of fields, not just each grid.
        require( uint64_t( x1 - x0 ) * uint64_t( y1 - y0 ) * uint64_t( z1 - z0 ) <= 4 * 1024 * 1024 );
    }
    require( r.cursor == r.bytes.size( ) );
    c.rendered = true;
    return c;
}
}
