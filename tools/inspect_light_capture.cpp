#include "fs-engine/gfx/lightcapture.h"
#include <charconv>
#include <iomanip>
#include <iostream>

namespace
{

// Parse a coordinate for the capture inspector.
int coordinate( const char* value )
{
    int result = 0;
    const std::string_view text = value;
    const auto [end, error] = std::from_chars( text.data( ), text.data( ) + text.size( ), result );
    if ( error != std::errc{ } || end != text.data( ) + text.size( ) )
    {
        throw std::invalid_argument( "Invalid pixel coordinate" );
    }
    return result;
}
}

// Inspect the requested samples in a saved lighting capture.
int main( int argc, char** argv )
{
    try
    {
        if ( argc != 2 && argc != 4 )
        {
            std::cerr
                << "Usage: light_capture <capture-directory> [screenX screenY]\n"
                << "Coordinates use the 640x400 game view, not physical screen pixels. No original game data required.\n";
            return 1;
        }
        auto capture = fs_eng::LightCapture::load( std::filesystem::path( argv[1] ) / "frame.bin" );
        const auto [agent, local] = capture.replay( );
        double agentError = 0;
        double localError = 0;
        size_t agentDifferent = 0;
        size_t localDifferent = 0;
        for ( size_t i = 0; i < agent.size( ); ++i )
        {
            if ( i % capture.width < 129 )
            {
                continue;
            }
            const double a = std::abs( agent[i] - capture.agentLevels[i] );
            const double b = std::abs( local[i] - capture.localLevels[i] );
            agentError = std::max( agentError, a );
            localError = std::max( localError, b );
            agentDifferent += a > 1e-12;
            localDifferent += b > 1e-12;
        }
        std::cout << std::setprecision( 17 ) << "capture_schema=1 width=" << capture.width
                  << " height=" << capture.height << " zoom=" << capture.zoom
                  << " sampling=" << capture.sampling << " agent_sources=" << capture.lights.size( )
                  << " local_sources=" << capture.locals.size( ) << "\nagent_max_error=" << agentError
                  << " agent_different=" << agentDifferent << "\nlocal_max_error=" << localError
                  << " local_different=" << localDifferent << '\n';
        if ( argc == 4 )
        {
            const int x = coordinate( argv[2] );
            const int y = coordinate( argv[3] );
            const size_t i = capture.sampleIndex( x, y );
            const int px = int( i % capture.width );
            const int py = int( i / capture.width );
            fs_eng::LightInspection p;
            p.x = px;
            p.y = py;
            p.ambient = capture.ambient;
            p.intensity = capture.intensity;
            p.ownerBuffer = !capture.receivers.empty( );
            p.receiver = p.ownerBuffer ? capture.receivers[i] : fs_eng::FlatLightReceiver{ };
            p.owner = p.receiver.x >= 0 && p.receiver.y >= 0 && p.receiver.z >= 0;
            fs_eng::EmissionFrame emission( capture.width, capture.height, 0, 0, false, capture.local, false,
                                            false );
            emission.sources = capture.locals;
            fs_eng::inspectLightContributions( p, capture.lights, &emission, capture.radius,
                                               capture.halfWidth, capture.halfHeight, capture.falloff,
                                               capture.steps, capture.shadows, capture.gouraud );
            const double mask = capture.mask.empty( ) ? 0 : capture.mask[i] / 255.0;
            std::cout << "sample=" << px << ',' << py << " receiver=" << p.receiver.x << ',' << p.receiver.y
                      << ',' << p.receiver.z
                      << " surface=" << fs_eng::receiverSurfaceName( p.receiver.surface )
                      << " object=" << p.receiver.object << "\nambient=" << capture.ambient
                      << " agent=" << capture.agentLevels[i] << " local=" << capture.localLevels[i]
                      << " emissive=" << mask << " final=" << std::max( capture.localLevels[i], mask )
                      << " input_argb=" << capture.input[i] << " output_argb=" << capture.output[i] << '\n';
            std::cout << "corners_agent";
            for ( auto v : p.agentCorners )
            {
                std::cout << ' ' << v;
            }
            std::cout << "\ncorners_local";
            for ( auto v : p.localCorners )
            {
                std::cout << ' ' << v;
            }
            std::cout << '\n';
            for ( const auto& s : p.sources )
            {
                std::cout << (s.agent ? "agent_index=" : "local_index=") << s.index
                          << " xyz=" << s.position.x << ',' << s.position.y << ',' << s.position.z
                          << " power=" << s.power << " radius=" << s.radius << " distance=" << s.distance
                          << " visibility_raw=" << s.rawVisibility << " visibility=" << s.visibility
                          << " level=" << s.level << " reason=" << std::quoted( s.reason ) << '\n';
                for ( const auto& ray : s.rays )
                {
                    std::cout << "ray clear=" << ray.clear << " blocker=" << ray.hit.x << ',' << ray.hit.y
                              << ',' << ray.hit.z << " kind=" << fs_eng::tileShadowName( ray.hit.kind )
                              << " outside=" << ray.hit.outside << '\n';
                }
            }
        }
        std::cout
            << "Replay uses float lighting (P125); older double captures may differ at rounding boundaries.\n"
            << "Replay verifies brightness fields only. Retained PNGs show the captured final RGB, weather and glow.\n";
        return agentDifferent || localDifferent ? 2 : 0;
    }
    catch ( const std::exception& e )
    {
        std::cerr << "ERROR: " << e.what( ) << '\n';
        return 1;
    }
}
