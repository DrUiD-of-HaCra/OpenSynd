#include "fs-utils/debug/debug.h"
#include "fs-utils/log/log.h"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <cmath>
#include <limits>
#include <fstream>
#include <format>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace fs_utl
{
namespace
{
std::vector<DebugLabel> labels;
DebugWorldDrawing worldDrawing;

// Convert the text to lowercase for command lookup.
std::string lower( std::string text )
{
    for ( auto& ch : text )
    {
        ch = static_cast<char>( std::tolower( static_cast<unsigned char>( ch ) ) );
    }
    return text;
}

// Split a console command into its operands.
DebugConsole::Arguments tokenize( const std::string& text )
{
    DebugConsole::Arguments args;
    std::string token;
    bool quoted = false;
    bool active = false;
    for ( char ch : text )
    {
        if ( ch == '"' )
        {
            quoted = !quoted;
            active = true;
        }
        else if ( !quoted && std::isspace( static_cast<unsigned char>( ch ) ) )
        {
            if ( active )
            {
                args.push_back( token );
                token.clear( );
                active = false;
            }
        }
        else
        {
            token += ch;
            active = true;
        }
    }
    if ( quoted )
    {
        throw std::invalid_argument( "Unclosed quote" );
    }
    if ( active )
    {
        args.push_back( token );
    }
    return args;
}

// Read the console script or history from disk.
std::string readConsoleFile( const std::filesystem::path& path )
{
    constexpr size_t maximum = 1024 * 1024;
    std::ifstream file( path, std::ios::binary );
    if ( !file )
    {
        throw std::runtime_error( "Cannot read " + Log::pathText( path ) );
    }
    std::string text( maximum + 1, '\0' );
    file.read( text.data( ), static_cast<std::streamsize>( text.size( ) ) );
    if ( file.bad( ) )
    {
        throw std::runtime_error( "Read failed: " + Log::pathText( path ) );
    }
    text.resize( static_cast<size_t>( file.gcount( ) ) );
    if ( text.size( ) > maximum )
    {
        throw std::runtime_error( "File exceeds 1 MiB: " + Log::pathText( path ) );
    }
    if ( text.starts_with( "\xef\xbb\xbf" ) )
    {
        text.erase( 0, 3 );
    }
    return text;
}
}

// Return the shared simulation time instance.
SimulationTime& SimulationTime::instance( )
{
    static SimulationTime value;
    return value;
}

// Change the time scale applied to simulation ticks.
void SimulationTime::setMultiplier( double value )
{
    if ( !std::isfinite( value ) || value < 0 || value > 10 )
    {
        throw std::invalid_argument( "Expected finite multiplier 0..10 (1 = normal speed)" );
    }
    if ( value != multiplier_ )
    {
        multiplier_ = value;
        resetFraction( );
    }
}

// Scale elapsed time and carry the fractional remainder forward.
uint32_t SimulationTime::advance( uint32_t realMilliseconds )
{
    const double scaled = realMilliseconds * multiplier_ + fraction_;
    if ( scaled >= std::numeric_limits<uint32_t>::max( ) )
    {
        resetFraction( );
        return std::numeric_limits<uint32_t>::max( );
    }
    const auto whole = static_cast<uint32_t>( scaled );
    fraction_ = scaled - whole;
    return whole;
}

// Return the shared debug style instance.
DebugStyle& DebugStyle::instance( )
{
    static DebugStyle value;
    return value;
}

// Resolve a debug color name to its display color.
DebugColor DebugNamedColor( const std::string& name, bool allowNone )
{
    const auto normalized = lower( name );
    for ( const auto& color : debugColors )
    {
        if ( normalized == color.name && (color.alpha || allowNone) )
        {
            return color;
        }
    }
    throw std::invalid_argument( "Unknown color; use named color" +
                                 std::string( allowNone ? " or none" : "" ) );
}

// Return the shared telemetry instance.
Telemetry& Telemetry::instance( )
{
    static Telemetry value;
    return value;
}

// Return the shared audio telemetry instance.
AudioTelemetry& AudioTelemetry::instance( )
{
    static AudioTelemetry value;
    return value;
}

// Accumulate audio activity for the telemetry display.
void AudioTelemetry::record( uint64_t totalNs, uint64_t musicNs )
{
    static_assert( std::atomic<size_t>::is_always_lock_free && std::atomic<uint64_t>::is_always_lock_free );
    if ( !available_.load( std::memory_order_relaxed ) )
    {
        return;
    }
    const auto write = write_.load( std::memory_order_relaxed );
    const auto next = (write+1) % capacity;
    if ( next == read_.load( std::memory_order_acquire ) )
    {
        dropped_.fetch_add( 1, std::memory_order_relaxed );
        return;
    }
    samples_[write] = { totalNs, std::min( totalNs, musicNs ) };
    write_.store( next, std::memory_order_release );
}

// Take the accumulated audio measurements.
AudioFrameTiming AudioTelemetry::take( )
{
    AudioFrameTiming result;
    auto read = read_.load( std::memory_order_relaxed );
    const auto end = write_.load( std::memory_order_acquire );
    while ( read != end )
    {
        const auto sample = samples_[read];
        result.milliseconds[0] += static_cast<double>( sample.total ) / 1000000.0;
        result.milliseconds[1] += static_cast<double>( sample.music ) / 1000000.0;
        result.milliseconds[2] += static_cast<double>( sample.total - sample.music ) / 1000000.0;
        ++result.callbacks;
        read = (read+1) % capacity;
    }
    read_.store( read, std::memory_order_release );
    result.dropped = dropped_.exchange( 0, std::memory_order_relaxed );
    return result;
}

// Start a fresh interval of frame measurements.
void Telemetry::start( )
{
    current_.fill( 0 );
    totals_.fill( 0 );
    maxima_.fill( 0 );
    depth.fill( 0 );
    snapshot_ = { };
    world_ = { };
    AudioTelemetry::instance( ).take( );
    audioTotals_.fill( 0 );
    audioMaxima_.fill( 0 );
    audioCallbacks_ = audioDropped_ = 0;
    frameTotal_ = frameMaximum_ = 0;
    frames_ = paths_ = pathMaximum_ = pathRequests = 0;
    mission_ = false;
    frameStart_ = windowStart_ = DebugClock::now( );
    started_ = true;
}

// Accumulate the duration of a measured operation.
void Telemetry::add( Metric metric, double milliseconds )
{
    current_[static_cast<size_t>( metric )] += milliseconds;
}

// Update the mission measurements for the telemetry display.
void Telemetry::mission( size_t peds, size_t vehicles, size_t projectiles )
{
    mission_ = true;
    peds_ = peds;
    vehicles_ = vehicles;
    projectiles_ = projectiles;
}

// Set the interval between telemetry display updates.
void Telemetry::setRefreshMs( int value )
{
    if ( value < 100 || value > 2000 )
    {
        throw std::invalid_argument( "Expected 100..2000 ms" );
    }
    refreshMs_ = value;
}

// Begin collecting timings for the render pass.
void Telemetry::beginRenderProfile( unsigned frames, const std::filesystem::path& path )
{
    if ( frames < 30 || frames > 3600 )
    {
        throw std::invalid_argument( "Expected 30..3600 frames" );
    }
    if ( profileRemaining_ )
    {
        throw std::invalid_argument( "Render profile already running" );
    }
    if ( std::filesystem::exists( path ) )
    {
        throw std::invalid_argument( "Profile destination already exists" );
    }
    profileSamples_.clear( );
    profileSamples_.reserve( frames );
    profilePath_ = path;
    profileRemaining_ = frames;
    profileSkip_ = true;
}

// Finish the current frame's telemetry measurements.
void Telemetry::endFrame( )
{
    if ( !started_ )
    {
        start( );
        return;
    }
    const auto now = DebugClock::now( );
    const double elapsed = std::chrono::duration<double, std::milli>( now - frameStart_ ).count( );
    frameStart_ = now;
    if ( profileRemaining_ && !DebugConsole::instance( ).open )
    {
        if ( profileSkip_ )
        {
            profileSkip_ = false;
        }
        else
        {
            profileSamples_.push_back(
                { renderFrame_, elapsed,
                  mission_ ? profileScene_ : std::array<double, 8>{ -1, -1, -1, 0, 0, 0, 0, 0 }, current_ } );
            if ( --profileRemaining_ == 0 )
            {
                try
                {
                    if ( std::filesystem::exists( profilePath_ ) )
                    {
                        throw std::runtime_error( "Profile destination already exists" );
                    }
                    std::ofstream file( profilePath_, std::ios::binary );
                    file.exceptions( std::ios::badbit | std::ios::failbit );
                    file
                        << "frame,frame_ms,mission,map,palette,camera_x,camera_y,map_width,map_height,zoom,logic,render,present,idle,input,ai,pathfinding,actions,projectiles,objectives,map_draw,hud_draw,map_setup,map_traversal,tile_draw,tile_receivers,object_draw,shadow_fov,readback,light_palette,agent_light,local_light,glow,weather_palette,pixel_shade,weather_particles,upload,light_copy,map_compose\n";
                    file.precision( 9 );
                    for ( const auto& row : profileSamples_ )
                    {
                        file << row.frame << ',' << row.elapsed;
                        for ( double value : row.scene )
                        {
                            file << ',' << value;
                        }
                        for ( double value : row.timings )
                        {
                            file << ',' << value;
                        }
                        file << '\n';
                    }
                    file.close( );
                    Log::write( "INFO", "Console", "Render profile saved: " + Log::pathText( profilePath_ ) );
                }
                catch ( const std::exception& error )
                {
                    Log::write( "ERROR", "Console",
                                "Render profile write failed: " + std::string( error.what( ) ) );
                }
                profileSamples_.clear( );
            }
        }
    }
    auto& audio = AudioTelemetry::instance( );
    const auto audioFrame = audio.take( );
    const bool audioAvailable = audio.available( );
    if ( !audioAvailable || audioAvailable != snapshot_.audioAvailable )
    {
        audioTotals_.fill( 0 );
        audioMaxima_.fill( 0 );
        audioCallbacks_ = audioDropped_ = 0;
        snapshot_.audioAverage.fill( 0 );
        snapshot_.audioMaximum.fill( 0 );
        snapshot_.audioCallbacks = snapshot_.audioDropped = 0;
    }
    snapshot_.audioAvailable = audioAvailable;
    if ( audioAvailable )
    {
        for ( size_t i = 0; i < 3; ++i )
        {
            audioTotals_[i] += audioFrame.milliseconds[i];
            audioMaxima_[i] = std::max( audioMaxima_[i], audioFrame.milliseconds[i] );
        }
        audioCallbacks_ += audioFrame.callbacks;
        audioDropped_ += audioFrame.dropped;
    }
    if ( mission_ != snapshot_.mission )
    {
        // Never display a previous mission's samples when switching menus/missions.
        for ( size_t i = static_cast<size_t>( Metric::AI ); i < metricCount; ++i )
        {
            totals_[i] = maxima_[i] = snapshot_.average[i] = snapshot_.maximum[i] = 0;
        }
        paths_ = pathMaximum_ = 0;
        snapshot_.pathAverage = 0;
        snapshot_.pathMaximum = 0;
        snapshot_.pathTotal = 0;
    }
    frameTotal_ += elapsed;
    frameMaximum_ = std::max( frameMaximum_, elapsed );
    ++frames_;
    frameSamples_.push_back( elapsed );
    for ( size_t i = 0; i < metricCount; ++i )
    {
        totals_[i] += current_[i];
        maxima_[i] = std::max( maxima_[i], current_[i] );
    }
    if ( mission_ )
    {
        snapshot_.pathTotal += pathRequests;
    }
    paths_ += pathRequests;
    pathMaximum_ = std::max( pathMaximum_, pathRequests );
    snapshot_.mission = mission_;
    snapshot_.peds = mission_ ? peds_ : 0;
    snapshot_.vehicles = mission_ ? vehicles_ : 0;
    snapshot_.projectiles = mission_ ? projectiles_ : 0;
    if ( std::chrono::duration<double, std::milli>( now - windowStart_ ).count( ) >= refreshMs_ )
    {
        for ( size_t i = 0; i < metricCount; ++i )
        {
            snapshot_.average[i] = totals_[i] / static_cast<double>( frames_ );
            snapshot_.maximum[i] = maxima_[i];
        }
        snapshot_.frameAverage = frameTotal_ / static_cast<double>( frames_ );
        snapshot_.frameMaximum = frameMaximum_;
        std::sort( frameSamples_.begin( ), frameSamples_.end( ) );
        snapshot_.frameP95 = frameSamples_[(frameSamples_.size( ) * 95 + 99) / 100 - 1];
        frameSamples_.clear( );
        snapshot_.pathAverage = static_cast<double>( paths_ ) / static_cast<double>( frames_ );
        snapshot_.pathMaximum = pathMaximum_;
        snapshot_.frames = frames_;
        for ( size_t i = 0; i < 3; ++i )
        {
            snapshot_.audioAverage[i] = audioTotals_[i] / static_cast<double>( frames_ );
            snapshot_.audioMaximum[i] = audioMaxima_[i];
        }
        snapshot_.audioCallbacks = audioCallbacks_;
        snapshot_.audioDropped = audioDropped_;
        audioTotals_.fill( 0 );
        audioMaxima_.fill( 0 );
        audioCallbacks_ = audioDropped_ = 0;
        totals_.fill( 0 );
        maxima_.fill( 0 );
        frames_ = paths_ = pathMaximum_ = 0;
        frameTotal_ = frameMaximum_ = 0;
        windowStart_ = now;
    }
    current_.fill( 0 );
    pathRequests = 0;
    mission_ = false;
}

// Measure an operation until this scope ends.
DebugScope::DebugScope( Metric metric ) : metric_( metric ), start_( DebugClock::now( ) )
{
    auto& t = Telemetry::instance( );
    root_ = t.depth[static_cast<size_t>( metric )]++ == 0;
    if ( root_ && metric == Metric::Pathfinding )
    {
        ++t.pathRequests;
    }
}

// Submit the measured duration to telemetry.
DebugScope::~DebugScope( )
{
    --Telemetry::instance( ).depth[static_cast<size_t>( metric_ )];
    if ( root_ )
    {
        Telemetry::instance( ).add(
            metric_, std::chrono::duration<double, std::milli>( DebugClock::now( ) - start_ ).count( ) );
    }
}

// Queue a text label at a world position.
void DebugWorldText( int x, int y, std::string value )
{
    worldDrawing.labels.push_back( { x, y, std::move( value ) } );
}

// Queue a text label at a screen position.
void DebugScreenText( int x, int y, std::string value )
{
    worldDrawing.labels.push_back( { x, y, std::move( value ), true } );
}

// Queue a line in world coordinates.
void DebugWorldLineTo( int x1, int y1, int x2, int y2, DebugColor color )
{
    worldDrawing.lines.push_back( { x1, y1, x2, y2, color } );
}

// Take the pending world drawing commands.
DebugWorldDrawing TakeDebugWorldDrawing( )
{
    DebugWorldDrawing result;
    std::swap( result, worldDrawing );
    return result;
}

// Queue a line of debug text.
void DebugText( int column, int row, std::string text )
{
    // Bound memory even if a caller submits an entire file or loops accidentally.
    if ( labels.size( ) < 512 && column < 80 && row < 40 )
    {
        labels.push_back( { std::max( column, -4096 ), std::max( row, -4096 ), text.substr( 0, 4096 ) } );
    }
}

// Take the pending debug text for rendering.
std::vector<DebugLabel> TakeDebugText( )
{
    return std::exchange( labels, { } );
}

// Parse an integer console operand with range checking.
int DebugInteger( const std::string& text, int minimum, int maximum )
{
    int value = 0;
    const auto result = std::from_chars( text.data( ), text.data( ) + text.size( ), value );
    if ( result.ec != std::errc{ } || result.ptr != text.data( ) + text.size( ) || value < minimum ||
         value > maximum )
    {
        throw std::invalid_argument( "Expected integer " + std::to_string( minimum ) + ".." +
                                     std::to_string( maximum ) );
    }
    return value;
}

// Return the shared debug console instance.
DebugConsole& DebugConsole::instance( )
{
    static DebugConsole value;
    return value;
}

// Initialize the built-in console commands and variables.
DebugConsole::DebugConsole( )
{
    auto lightVariable = [this]( const char* name, int& field, int minimum, int maximum, const char* help )
    {
        auto* value = &field;
        registerVariable(
            name, help,
            [value]
            {
                return std::to_string( *value );
            },
            [value, minimum, maximum]( const std::string& text )
            {
                *value = DebugInteger( text, minimum, maximum );
            } );
    };
    lightVariable( "lights.enabled", lights.enabled, 0, 1, "0/1: experimental flat palette lighting" );
    lightVariable( "lights.shadows", lights.shadows, 0, 1,
                   "0/1: experimental per-floor grid shadows (requires lights.enabled)" );
    lightVariable( "lights.shadow_volume", lights.shadowVolume, 0, 1,
                   "1 coupled pseudo-3D grid (default); 0 legacy independent floors" );
    lightVariable( "video.zoom_stable", zoomStable, 0, 1,
                   "stable half-zoom camera sampling and map-space dither (default 1); 0 previous phase" );
    lightVariable(
        "video.cpu_map", cpuMap, 0, 2,
        "experimental lit-map composition: 0 GPU/readback, 1 CPU ARGB, 2 compare both (default 0)" );
    lightVariable( "lights.tile_cache", tileCache, 0, 1,
                   "cached tile receiver geometry + shared emission traversal (default 1); 0 reference" );
    lightVariable(
        "lights.workers", lightWorkers, 1, 8,
        "experimental final-color row workers 1..8 (default 1); legacy mutable palette stays serial" );
    registerCommand( "render.digest", "render.digest: log next lit-map RGB, ownership and emission hashes",
                     [this]( const Arguments& args )
                     {
                         if ( !args.empty( ) )
                         {
                             throw std::invalid_argument( "Usage: render.digest" );
                         }
                         renderDigest = true;
                         return std::string( "Render digest armed" );
                     } );
    lightVariable( "lights.day_auto", lights.dayAuto, 0, 1,
                   "automatic agent/scenery lights OFF 08:00..20:00 (default 1); 0 always on" );
    lightVariable( "lights.screen_space", lights.screenSpace, 0, 1,
                   "0.5x zoom: sample lighting/masks at screen resolution (default 1); 0 full resolution" );
    lightVariable( "lights.shadow_budget", lights.shadowBudget, 1, 16,
                   "maximum incremental FOV milliseconds per frame (default 4)" );
    lightVariable( "lights.shadow_cache", lights.shadowCache, 0, 1,
                   "cached cell sources / incremental FOV (1); exact synchronous reference (0)" );
    lightVariable( "lights.shadow_steps", lights.shadowSteps, 2, 8,
                   "grid visibility brightness levels 2..8 (default 4)" );
    lightVariable( "lights.gouraud", lights.gouraud, 0, 1,
                   "interpolate tile lighting on two triangles (default 1); 0 flat surfaces" );
    lightVariable( "lights.shadow_space", lights.shadowSpace, 0, 2,
                   "0 auto connected 3D; 1 all layers; 2 force source plane only" );
    lightVariable( "lights.shadow_debug", lights.shadowDebug, 0, 1,
                   "0/1: grid visibility: green visible, orange partial, red shadow; per active floor" );
    lightVariable( "lights.radius", lights.radius, 1, 30, "radius in world tiles (default 5)" );
    lightVariable( "lights.perception", lights.perception, 0, 1,
                   "1 agent radius follows current perception (default); 0 fixed lights.radius" );
    lightVariable( "lights.emissive", lights.emissive, 0, 1,
                   "0/1: palette masks preserve emissive pixels (default 1)" );
    lightVariable( "lights.local", lights.local, 0, 1,
                   "0/1: unshadowed local light from emissive decorations/effects (default 1)" );
    lightVariable( "lights.glow", lights.glow, 0, 1, "0/1: subtle emissive bloom (default 1)" );
    lightVariable( "lights.flicker", lights.flicker, 0, 1,
                   "0/1: exposure-integrated unsynchronized 50/60 Hz ripple (default 1)" );
    lightVariable( "lights.baked", lights.baked, 0, 1,
                   "0/1: verified display-only replacements for baked light pools (default 1)" );
    lightVariable( "lights.headlights", lights.headlights, 0, 1, "0/1: vehicle headlight cones (default 1)" );
    lightVariable( "env.enabled", environment.enabled, 0, 1,
                   "0/1: day/night and weather grading (default 1, synchronized cycle)" );
    lightVariable( "env.steps", environment.steps, 1, 256,
                   "palette blend discretization (default 16 steps)" );
    registerVariable(
        "env.day_seconds", "game day duration in simulation seconds 1..86400 (default 240); preserves sync",
        [this]
        {
            return std::to_string( environment.daySeconds );
        },
        [this]( const std::string& text )
        {
            environment.daySeconds = DebugInteger( text, 1, 86400 );
        } );
    registerVariable(
        "env.hour_seconds", "game hour duration in simulation seconds 1..3600 (default 10); preserves sync",
        [this]
        {
            return std::format( "{:g}", environment.daySeconds / 24.0 );
        },
        [this]( const std::string& text )
        {
            environment.daySeconds = 24 * DebugInteger( text, 1, 3600 );
        } );
    registerVariable(
        "env.sync", "0 manual cycle / 1 campaign clock (default 1); 1 enables cycle and grading",
        [this]
        {
            return std::to_string( environment.sync );
        },
        [this]( const std::string& text )
        {
            environment.sync = DebugInteger( text, 0, 1 );
            if ( environment.sync )
            {
                environment.enabled = environment.cycle = 1;
            }
        } );
    lightVariable( "env.clock", environment.clock, 0, 1,
                   "show campaign date/time in mission HUD (default 1)" );
    lightVariable( "env.rain_density", environment.rainDensity, 0, 1000,
                   "rain density percent (default 600)" );
    lightVariable( "env.rain_variation", environment.rainVariation, 0, 1,
                   "time-varying rain showers (default 1)" );
    lightVariable( "env.splashes", environment.splashes, 0, 1,
                   "sparse rain splashes on visible horizontal surfaces (default 1)" );
    lightVariable( "env.precipitation", environment.precipitation, 0, 1,
                   "0/1: rain/snow particles (default 1)" );
    lightVariable( "env.day_ambient", environment.dayAmbient, 0, 100, "day ambient percent (default 100)" );
    lightVariable( "env.night_ambient", environment.nightAmbient, 0, 100,
                   "night ambient percent (default 15)" );
    lightVariable( "env.flash", environment.flash, 0, 200,
                   "forced ambient floor 0..200 percent; 0 automatic storm flashes" );
    registerVariable(
        "env.cycle", "0/1: cycle daylight; enabling also enables environment grading",
        [this]
        {
            return std::to_string( environment.cycle );
        },
        [this]( const std::string& text )
        {
            environment.cycle = DebugInteger( text, 0, 1 );
            if ( environment.cycle )
            {
                environment.enabled = 1;
            }
        } );
    auto hourSetter = [this]( const std::string& text )
    {
        size_t used = 0;
        double hour = std::stod( text, &used );
        if ( used != text.size( ) || !std::isfinite( hour ) || hour < 0 || hour >= 24 )
        {
            throw std::invalid_argument( "Hour must be 0 <= hour < 24" );
        }
        environment.sync = 0;
        environment.hour = hour;
        ++environment.clockRevision;
        environment.enabled = 1;
    };
    registerVariable(
        "env.hour", "time of day 0..<24; e.g. env.hour 18.5 (enables grading)",
        [this]
        {
            return std::format( "{:g}", environment.hour );
        },
        hourSetter );
    registerVariable(
        "env.time", "alias for env.hour",
        [this]
        {
            return std::format( "{:g}", environment.hour );
        },
        hourSetter );
    registerVariable(
        "env.transition", "weather transition duration in simulation seconds 0..120 (default 2)",
        [this]
        {
            return std::format( "{:g}", environment.transition );
        },
        [this]( const std::string& text )
        {
            size_t used = 0;
            double value = std::stod( text, &used );
            if ( used != text.size( ) || !std::isfinite( value ) || value < 0 || value > 120 )
            {
                throw std::invalid_argument( "Transition must be 0..120 seconds" );
            }
            environment.transition = value;
        } );
    registerVariable(
        "env.weather",
        "original|clear|rainy|storm|bad|foggy|autumn|spring|summer|winter|cold; enables grading",
        [this]
        {
            return std::string( weatherNames[int( environment.weather )] );
        },
        [this]( const std::string& text )
        {
            auto name = lower( text );
            if ( name == "clear_sky" || name == "clear sky" )
            {
                name = "clear";
            }
            if ( name == "bad_weather" || name == "bad weather" || name == "overcast" )
            {
                name = "bad";
            }
            if ( name == "fog" )
            {
                name = "foggy";
            }
            if ( name == "snow" || name == "snowy" )
            {
                name = "winter";
            }
            const int value = weatherIndex( name );
            if ( value < 0 )
            {
                throw std::invalid_argument( "Unknown weather profile" );
            }
            environment.weather = Weather( value );
            environment.enabled = environment.weather != Weather::Original;
        } );
    registerCommand( "env.original",
                     "restore original palette and disable day/night/weather (agent lights unchanged)",
                     [this]( const Arguments& args )
                     {
                         if ( !args.empty( ) )
                         {
                             throw std::invalid_argument( "Usage: env.original" );
                         }
                         const auto revision = environment.clockRevision + 1;
                         const auto effects = environment.weatherEffects;
                         environment = EnvironmentSettings{ };
                         environment.weatherEffects = effects;
                         environment.enabled = environment.cycle = 0;
                         environment.clockRevision = revision;
                         return std::string( "Original environment restored" );
                     } );
    lightVariable( "lights.ambient", lights.ambient, 0, 100, "unlit brightness percent" );
    lightVariable( "lights.intensity", lights.intensity, 0, 100,
                   "brightness at source percent (>= ambient)" );
    lightVariable( "lights.falloff", lights.falloff, 1, 4, "radial falloff exponent 1..4" );
    lightVariable( "lights.slot", lights.slot, 0, 4, "tracked squad slot 1..4; 0 = all living agents" );
    lightVariable( "lights.color", lights.color, -1, 255,
                   "-1 neutral; otherwise tint from map palette index" );
    registerCommand(
        "lights.test", "lights.test 0..5: off / single / dither / squad / single shadows / squad shadows",
        [this]( const Arguments& args )
        {
            if ( args.size( ) != 1 )
            {
                throw std::invalid_argument( "Usage: lights.test 0..5" );
            }
            const int test = DebugInteger( args[0], 0, 5 );
            lights = LightSettings{ };
            lights.enabled = test != 0;
            lights.slot = (test == 3 || test == 5) ? 0 : 1;
            lights.dither = test == 1 ? 0 : (test == 2 || test == 4) ? 4 : 8;
            if ( test == 3 || test == 5 )
            {
                lights.slot = 0;
                lights.falloff = 2;
            }
            lights.shadows = test >= 4;
            return "lights.test " + std::to_string( test ) +
                   (lights.shadows ? ": flat XY, grid shadows (coupled 3D, auto up/down through openings)"
                                    : ": flat XY, no shadows");
        } );
    registerVariable(
        "lights.dither", "ordered dither: 0 (nearest), 2, 4, 8",
        [this]
        {
            return std::to_string( lights.dither );
        },
        [this]( const std::string& text )
        {
            const int value = DebugInteger( text, 0, 8 );
            if ( value != 0 && value != 2 && value != 4 && value != 8 )
            {
                throw std::invalid_argument( "Expected 0, 2, 4 or 8" );
            }
            lights.dither = value;
        } );
    registerCommand( "help", "help [name]: list commands and settings",
                     [this]( const Arguments& args )
                     {
                         if ( args.size( ) > 1 )
                         {
                             throw std::invalid_argument( "Usage: help [name]" );
                         }
                         std::string result;
                         for ( const auto& [name, entry] : commands_ )
                         {
                             if ( args.empty( ) || name == lower( args[0] ) )
                             {
                                 result += name + ": " + entry.help + "\n";
                             }
                         }
                         for ( const auto& [name, variable] : variables_ )
                         {
                             if ( args.empty( ) || name == lower( args[0] ) )
                             {
                                 result += name + ": " + variable.help + "\n";
                             }
                         }
                         if ( args.empty( ) || args[0] == "@" )
                         {
                             result +=
                                 "@file: execute script (name value or console commands); optional .txt\n";
                         }
                         return result.empty( ) ? "Unknown name" : result;
                     } );
    registerCommand( "clear", "clear: clear console display",
                     [this]( const Arguments& args )
                     {
                         if ( !args.empty( ) )
                         {
                             throw std::invalid_argument( "Usage: clear" );
                         }
                         firstLogSequence = Log::latestSequence( ) + 1;
                         scroll = 0;
                         return std::string{ };
                     } );
    auto agentFilter = []( AgentDebugFilter& filter, const Arguments& args, const std::string& command )
    {
        auto next = filter;
        if ( args.empty( ) )
        {
            next.enabled = !next.enabled;
        }
        else if ( args.size( ) != 1 )
        {
            throw std::invalid_argument( "Usage: " + command + " [on|off|slot:1..4|ped:ID|ID]" );
        }
        else
        {
            auto value = lower( args[0] );
            if ( value == "off" || value == "on" )
            {
                next.enabled = value == "on";
            }
            else
            {
                next.slot = value.starts_with( "slot:" );
                if ( next.slot || value.starts_with( "ped:" ) || value.starts_with( "p:" ) )
                {
                    value = value.substr( value.find( ':' ) + 1 );
                }
                next.id = DebugInteger( value, next.slot ? 1 : 0, next.slot ? 4 : 65535 );
                next.enabled = true;
            }
        }
        filter = next;
        return command + (!next.enabled
                               ? " off"
                               : std::string( next.slot ? " slot:" : " ped:" ) + std::to_string( next.id ));
    };
    registerCommand(
        "debug.agent",
        "debug.agent [on|off|slot:1..4|ped:ID|ID]: draw sight/weapon ranges, movement, spread and meters",
        [this, agentFilter]( const Arguments& args )
        {
            return agentFilter( agentDrawing, args, "debug.agent" );
        } );
    registerCommand(
        "debug.visibility",
        "debug.visibility [on|off|slot:1..4|ped:ID|ID]: horizontal shooting visibility clipped by tiles and objects",
        [this, agentFilter]( const Arguments& args )
        {
            return agentFilter( visibility, args, "debug.visibility" );
        } );
    registerCommand(
        "stat",
        "stat unit|game|audio|world|lights|shadows|weather|agent [slot:1..4|ped:ID|ID|off]: toggle panels",
        [this, agentFilter]( const Arguments& args )
        {
            if ( !args.empty( ) && lower( args[0] ) == "agent" )
            {
                return agentFilter( agentStats, Arguments( args.begin( ) + 1, args.end( ) ), "stat agent" );
            }
            if ( args.size( ) != 1 )
            {
                throw std::invalid_argument(
                    "Usage: stat unit|game|audio|world|lights|shadows|weather|agent [slot:1..4|ped:ID|ID|off]" );
            }
            const auto name = lower( args[0] );
            if ( name == "weather" )
            {
                weatherStats = !weatherStats;
                return std::string( "stat weather " ) + (weatherStats ? "on" : "off");
            }
            if ( name == "lights" )
            {
                lightStats = !lightStats;
                return std::string( "stat lights " ) + (lightStats ? "on" : "off");
            }
            if ( name == "shadows" )
            {
                shadowStats = !shadowStats;
                return std::string( "stat shadows " ) + (shadowStats ? "on" : "off");
            }
            if ( name == "unit" )
            {
                unit = !unit;
                return std::string( "stat unit " ) + (unit ? "on" : "off");
            }
            if ( name == "game" )
            {
                game = !game;
                return std::string( "stat game " ) + (game ? "on" : "off");
            }
            if ( name == "audio" )
            {
                audio = !audio;
                return std::string( "stat audio " ) + (audio ? "on" : "off");
            }
            if ( name == "world" )
            {
                world = !world;
                return std::string( "stat world " ) + (world ? "on" : "off");
            }
            throw std::invalid_argument(
                "Usage: stat unit|game|audio|world|lights|shadows|weather|agent [slot:1..4|ped:ID|ID|off]" );
        } );
    for ( auto [name, flag] :
          { std::pair{ "debug.lights", &lightSources }, std::pair{ "debug.lighting", &lightInspect },
            std::pair{ "debug.gouraud", &lightGouraud } } )
    {
        registerCommand(
            name,
            std::string( name ) + " [on|off]: light sources / pixel lighting probe / hovered Gouraud face",
            [flag, name]( const Arguments& args )
            {
                bool next = *flag;
                if ( args.empty( ) )
                {
                    next = !next;
                }
                else if ( args.size( ) == 1 && (lower( args[0] ) == "on" || lower( args[0] ) == "off") )
                {
                    next = lower( args[0] ) == "on";
                }
                else
                {
                    throw std::invalid_argument( std::string( "Usage: " ) + name + " [on|off]" );
                }
                *flag = next;
                return std::string( name ) + (next ? " on" : " off");
            } );
    }
    registerCommand(
        "debug.tile", "debug.tile [on|off]: tile ID/XYZ/type, lighting probe and source lines under cursor",
        [this]( const Arguments& args )
        {
            bool value = tileTypes;
            if ( args.empty( ) )
            {
                value = !value;
            }
            else if ( args.size( ) == 1 && (lower( args[0] ) == "on" || lower( args[0] ) == "off") )
            {
                value = lower( args[0] ) == "on";
            }
            else
            {
                throw std::invalid_argument( "Usage: debug.tile [on|off]" );
            }
            tileTypes = value;
            return std::string( "debug.tile " ) + (tileTypes ? "on" : "off");
        } );
    registerCommand( "debug.id", "debug.id [on|off]: IDs above peds and vehicles",
                     [this]( const Arguments& args )
                     {
                         bool value = ids;
                         if ( args.empty( ) )
                         {
                             value = !value;
                         }
                         else if ( args.size( ) == 1 &&
                                   (lower( args[0] ) == "on" || lower( args[0] ) == "off") )
                         {
                             value = lower( args[0] ) == "on";
                         }
                         else
                         {
                             throw std::invalid_argument( "Usage: debug.id [on|off]" );
                         }
                         ids = value;
                         return std::string( "debug.id " ) + (ids ? "on" : "off");
                     } );
    registerCommand(
        "debug.pathfinding",
        "debug.pathfinding [all|off|ped:ID|vehicle:ID|ID]: routes and last query; bare ID selects ped",
        [this]( const Arguments& args )
        {
            auto next = pathfinding;
            if ( args.empty( ) )
            {
                next.enabled = !next.enabled;
            }
            else if ( args.size( ) != 1 )
            {
                throw std::invalid_argument( "Usage: debug.pathfinding [all|on|off|ped:ID|vehicle:ID|ID]" );
            }
            else
            {
                auto value = lower( args[0] );
                if ( value == "off" )
                {
                    next.enabled = false;
                }
                else if ( value == "all" || value == "on" )
                {
                    next.enabled = true;
                    next.id = -1;
                }
                else
                {
                    next.vehicle = value.starts_with( "vehicle:" ) || value.starts_with( "v:" );
                    if ( value.starts_with( "ped:" ) || value.starts_with( "p:" ) || next.vehicle )
                    {
                        value = value.substr( value.find( ':' ) + 1 );
                    }
                    next.id = DebugInteger( value, 0, 65535 );
                    next.enabled = true;
                }
            }
            pathfinding = next;
            return std::string( "debug.pathfinding " ) +
                   (!next.enabled ? "off"
                     : next.id < 0
                         ? "all"
                         : std::string( next.vehicle ? "vehicle:" : "ped:" ) + std::to_string( next.id ));
        } );
    registerCommand(
        "debug.capture", "debug.capture [cancel]: capture next mission lighting frame after closing console",
        [this]( const Arguments& args )
        {
            if ( args.size( ) == 1 && lower( args[0] ) == "cancel" )
            {
                if ( !captureRequest_.empty( ) )
                {
                    std::ofstream status( captureRequest_ / "status.txt" );
                    status << "CANCELLED before frame capture\n";
                    status.close( );
                    if ( status.fail( ) )
                    {
                        throw std::runtime_error( "Cannot mark capture as cancelled" );
                    }
                }
                captureRequest_.clear( );
                return std::string( "Debug capture cancelled" );
            }
            if ( !args.empty( ) )
            {
                throw std::invalid_argument( "Usage: debug.capture [cancel]" );
            }
            if ( !Telemetry::instance( ).hasRenderScene( ) )
            {
                throw std::invalid_argument( "debug.capture requires an active mission" );
            }
            if ( !lights.enabled && !environment.enabled )
            {
                throw std::invalid_argument(
                    "Lighting pipeline is disabled; enable lights or environment before capture" );
            }
            if ( !captureRequest_.empty( ) )
            {
                throw std::invalid_argument(
                    "A debug capture is already armed; close console or use debug.capture cancel" );
            }
            const auto root = storageDirectory_ / "captures";
            std::filesystem::create_directories( root );
            for ( unsigned n = 1;; ++n )
            {
                const auto path = root / ("capture-" + std::to_string( n ));
                if ( !std::filesystem::create_directory( path ) )
                {
                    continue;
                }
                std::ofstream status( path / "status.txt" );
                status << "ARMED: close console to capture the next mission render frame\n";
                status.close( );
                if ( status.fail( ) )
                {
                    throw std::runtime_error( "Cannot write capture status" );
                }
                captureRequest_ = path;
                return "Debug capture armed: " + Log::pathText( path ) +
                       "; close console. This records a render frame, not campaign actions.";
            }
        } );
    registerCommand( "render.profile", "render.profile [30..3600 frames]: capture render stages to a new CSV",
                     [this]( const Arguments& args )
                     {
                         if ( args.size( ) > 1 )
                         {
                             throw std::invalid_argument( "Usage: render.profile [30..3600 frames]" );
                         }
                         const unsigned frames = args.empty( ) ? 300 : DebugInteger( args[0], 30, 3600 );
                         std::filesystem::create_directories( storageDirectory_ );
                         unsigned index = 1;
                         std::filesystem::path path;
                         do
                         {
                             path = storageDirectory_ /
                                    ("render-profile-" + std::to_string( index++ ) + ".csv");
                         } while (std::filesystem::exists( path ));
                         Telemetry::instance( ).beginRenderProfile( frames, path );
                         return "Render profile armed: " + Log::pathText( path ) +
                                "; close console, recording starts next frame";
                     } );
    registerCommand(
        "stat.report", "stat.report: report latest timing window in milliseconds",
        []( const Arguments& args )
        {
            if ( !args.empty( ) )
            {
                throw std::invalid_argument( "Usage: stat.report" );
            }
            const auto& s = Telemetry::instance( ).snapshot( );
            return "frames=" + std::to_string( s.frames ) +
                   " frame_avg_ms=" + std::to_string( s.frameAverage ) +
                   " frame_p95_ms=" + std::to_string( s.frameP95 ) +
                   " frame_max_ms=" + std::to_string( s.frameMaximum ) +
                   " path_requests_avg=" + std::to_string( s.pathAverage ) +
                   " path_ms=" + std::to_string( s.average[static_cast<size_t>( Metric::Pathfinding )] ) +
                   " map_draw_ms=" + std::to_string( s.average[static_cast<size_t>( Metric::MapDraw )] ) +
                   " render_frame=" + std::to_string( Telemetry::instance( ).renderFrame( ) ) +
                   " world_available=" + std::to_string( Telemetry::instance( ).world( ).available ) +
                   " world_mission=" + std::to_string( Telemetry::instance( ).world( ).missionId ) +
                   " world_map=" + std::to_string( Telemetry::instance( ).world( ).mapId ) +
                   " world_palette=" + std::to_string( Telemetry::instance( ).world( ).paletteId ) +
                   " world_peds=" + std::to_string( Telemetry::instance( ).world( ).total ) +
                   " world_routes=" + std::to_string( Telemetry::instance( ).world( ).routes ) +
                   " world_route_requests=" + std::to_string( Telemetry::instance( ).world( ).routeRequests );
        } );
    registerCommand( "get", "get <setting>",
                     [this]( const Arguments& args )
                     {
                         if ( args.size( ) != 1 )
                         {
                             throw std::invalid_argument( "Usage: get <setting>" );
                         }
                         auto it = variables_.find( lower( args[0] ) );
                         if ( it == variables_.end( ) )
                         {
                             throw std::invalid_argument( "Unknown setting" );
                         }
                         return it->first + " = " + it->second.get( );
                     } );
    registerCommand( "debug.output", "debug.output [on|off]: toggle live log panel at bottom",
                     [this]( const Arguments& args )
                     {
                         if ( args.empty( ) )
                         {
                             output = !output;
                         }
                         else if ( args.size( ) == 1 &&
                                   (lower( args[0] ) == "on" || lower( args[0] ) == "off") )
                         {
                             output = lower( args[0] ) == "on";
                         }
                         else
                         {
                             throw std::invalid_argument( "Usage: debug.output [on|off]" );
                         }
                         return std::string( "debug.output " ) + (output ? "on" : "off");
                     } );
    registerCommand( "set", "set <setting> <value>: apply immediately",
                     [this]( const Arguments& args )
                     {
                         if ( args.size( ) != 2 )
                         {
                             throw std::invalid_argument( "Usage: set <setting> <value>" );
                         }
                         auto it = variables_.find( lower( args[0] ) );
                         if ( it == variables_.end( ) )
                         {
                             throw std::invalid_argument( "Unknown setting" );
                         }
                         it->second.set( args[1] );
                         return it->first + " = " + it->second.get( );
                     } );
    registerVariable(
        "debug.refresh_ms", "Panel refresh interval, 100..2000 ms",
        []
        {
            return std::to_string( Telemetry::instance( ).refreshMs( ) );
        },
        []( const std::string& value )
        {
            Telemetry::instance( ).setRefreshMs( DebugInteger( value, 100, 2000 ) );
        } );
    registerVariable(
        "slomo", "slomo <float 0..10>: mission dt multiplier; 0 freeze, 1 normal; audio unchanged",
        []
        {
            return std::format( "{:g}", SimulationTime::instance( ).multiplier( ) );
        },
        []( const std::string& text )
        {
            double value = 0;
            const auto [end, error] = std::from_chars( text.data( ), text.data( ) + text.size( ), value );
            if ( error != std::errc{ } || end != text.data( ) + text.size( ) )
            {
                throw std::invalid_argument( "Usage: slomo <float 0..10>; use decimal point, e.g. 0.5" );
            }
            SimulationTime::instance( ).setMultiplier( value );
        } );
    registerVariable(
        "debug.text_color", "Named text color, e.g. white, yellow, cyan",
        []
        {
            return std::string( DebugStyle::instance( ).text.name );
        },
        []( const std::string& value )
        {
            DebugStyle::instance( ).text = DebugNamedColor( value );
        } );
    registerVariable(
        "debug.outline_color", "Named outline color; none disables outline",
        []
        {
            return std::string( DebugStyle::instance( ).outline.name );
        },
        []( const std::string& value )
        {
            DebugStyle::instance( ).outline = DebugNamedColor( value, true );
        } );
    registerVariable(
        "debug.panel_opacity", "Panel opacity 0..100 percent; 0 transparent, 100 opaque",
        []
        {
            return std::to_string( DebugStyle::instance( ).panelOpacity );
        },
        []( const std::string& value )
        {
            DebugStyle::instance( ).panelOpacity = DebugInteger( value, 0, 100 );
        } );
    setStorageDirectory( std::filesystem::path( FS_DEBUG_CONSOLE_DIR ) );
}

// Choose where console history and logs are stored.
void DebugConsole::setStorageDirectory( const std::filesystem::path& directory )
{
    storageDirectory_ = std::filesystem::absolute( directory ).lexically_normal( );
    history_.clear( );
    clearInput( );
    try
    {
        const auto path = storageDirectory_ / "history.txt";
        if ( !std::filesystem::exists( path ) )
        {
            return;
        }
        std::istringstream file( readConsoleFile( path ) );
        std::string line;
        while ( std::getline( file, line ) )
        {
            if ( !line.empty( ) && line.back( ) == '\r' )
            {
                line.pop_back( );
            }
            if ( line.empty( ) || line.size( ) > 512 || line.find( '\0' ) != std::string::npos )
            {
                continue;
            }
            if ( history_.empty( ) || history_.back( ) != line )
            {
                history_.push_back( line );
            }
            if ( history_.size( ) > 64 )
            {
                history_.erase( history_.begin( ) );
            }
        }
        clearInput( );
    }
    catch ( const std::exception& error )
    {
        Log::write( "WARNING", "Console", "History unavailable: " + std::string( error.what( ) ) );
    }
}

// Choose the base directory for console command files.
void DebugConsole::setScriptDirectory( const std::filesystem::path& directory )
{
    scriptDirectory_ = std::filesystem::absolute( directory ).lexically_normal( );
    cancelSuggestions( );
}

// Write the command history to its configured directory.
void DebugConsole::saveHistory( )
{
    std::filesystem::path temporary;
    try
    {
        std::filesystem::create_directories( storageDirectory_ );
        const auto destination = storageDirectory_ / "history.txt";
        temporary = destination;
        temporary += ".tmp." + std::to_string( DebugClock::now( ).time_since_epoch( ).count( ) );
        {
            std::ofstream file( temporary, std::ios::binary | std::ios::trunc );
            if ( !file )
            {
                throw std::runtime_error( "Cannot write " + Log::pathText( temporary ) );
            }
            for ( const auto& line : history_ )
            {
                file << line << '\n';
            }
            file.flush( );
            if ( !file )
            {
                throw std::runtime_error( "History write failed" );
            }
            file.close( );
            if ( file.fail( ) )
            {
                throw std::runtime_error( "History close failed" );
            }
        }
        // Standard rename replaces an existing regular file, also on Windows.
        std::filesystem::rename( temporary, destination );
    }
    catch ( const std::exception& error )
    {
        if ( !temporary.empty( ) )
        {
            std::error_code ignored;
            std::filesystem::remove( temporary, ignored );
        }
        Log::write( "WARNING", "Console", "History not saved: " + std::string( error.what( ) ) );
    }
}

// Read and execute commands from a console script.
std::string DebugConsole::executeScript( const std::string& name )
{
    if ( name.empty( ) )
    {
        throw std::invalid_argument( "Usage: @filename" );
    }
    if ( scriptStack_.size( ) >= 8 )
    {
        throw std::runtime_error( "Script nesting limit (8) reached" );
    }
    auto path = std::filesystem::path( std::u8string( name.begin( ), name.end( ) ) );
    if ( path.is_relative( ) )
    {
        path = (scriptStack_.empty( ) ? scriptDirectory_ : scriptStack_.back( ).parent_path( )) / path;
    }
    if ( !path.has_extension( ) && !std::filesystem::exists( path ) )
    {
        path += ".txt";
    }
    path = std::filesystem::weakly_canonical( path );
    if ( !std::filesystem::is_regular_file( path ) )
    {
        throw std::runtime_error( "Script not found: " + Log::pathText( path ) );
    }
    for ( const auto& active : scriptStack_ )
    {
        if ( std::filesystem::equivalent( active, path ) )
        {
            throw std::runtime_error( "Recursive script: " + Log::pathText( path ) );
        }
    }
    std::istringstream file( readConsoleFile( path ) );
    if ( scriptStack_.empty( ) )
    {
        scriptCommands_ = 0;
    }
    scriptStack_.push_back( path );
    struct PopScript
    {
        std::vector<std::filesystem::path>& stack;

        // Remove the script from the active include stack on exit.
        ~PopScript( )
        {
            stack.pop_back( );
        }
    } pop{ scriptStack_ };
    std::string line;
    size_t number = 0;
    size_t executed = 0;
    while ( std::getline( file, line ) )
    {
        ++number;
        const auto first = line.find_first_not_of( " \t\r" );
        if ( first == std::string::npos || line[first] == '#' || line.compare( first, 2, "//" ) == 0 )
        {
            continue;
        }
        const auto location = Log::pathText( path ) + ":" + std::to_string( number );
        if ( line.size( ) > 4096 || line.find( '\0' ) != std::string::npos )
        {
            return "ERROR: " + location + ": Invalid or overlong command (max 4096 bytes)";
        }
        if ( ++scriptCommands_ > 4096 )
        {
            return "ERROR: " + location + ": Script command limit (4096) reached";
        }
        Log::write( "INFO", "Console", location + "> " + line );
        const auto result = execute( line );
        if ( result.starts_with( "ERROR:" ) )
        {
            return "ERROR: " + location + ":" + result.substr( 6 );
        }
        if ( !result.empty( ) )
        {
            Log::write( "INFO", "Console", result );
        }
        ++executed;
    }
    return "Script completed: " + Log::pathText( path ) + " (" + std::to_string( executed ) + " commands)";
}

// Install a named console command handler.
void DebugConsole::registerCommand( std::string name, std::string help, Command command )
{
    commands_.insert_or_assign( lower( std::move( name ) ),
                                Entry{ std::move( help ), std::move( command ) } );
}

// Remove the named console command handler.
void DebugConsole::unregisterCommand( const std::string& name )
{
    commands_.erase( lower( name ) );
}

// Expose a setting through the debug console.
void DebugConsole::registerVariable( std::string name, std::string help, Getter get, Setter set )
{
    variables_.insert_or_assign( lower( std::move( name ) ),
                                 Variable{ std::move( help ), std::move( get ), std::move( set ) } );
}

// Remove the named console setting.
void DebugConsole::unregisterVariable( const std::string& name )
{
    variables_.erase( lower( name ) );
}

// Run the console startup script from the script directory.
std::string DebugConsole::executeStartupScript( )
{
    try
    {
        const auto& scripts = scriptDirectory_;
        if ( !std::filesystem::exists( scripts / "start" ) &&
             !std::filesystem::exists( scripts / "start.txt" ) )
        {
            return { };
        }
        return execute( "@start" );
    }
    catch ( const std::exception& error )
    {
        return std::string( "ERROR: Startup script: " ) + error.what( );
    }
}

// Parse and dispatch a console command line.
std::string DebugConsole::execute( const std::string& line )
{
    try
    {
        const auto first = line.find_first_not_of( " \t\r\n" );
        if ( first != std::string::npos && line[first] == '@' )
        {
            const auto file = tokenize( line.substr( first + 1 ) );
            if ( file.size( ) != 1 )
            {
                throw std::invalid_argument( "Usage: @filename or @\"path with spaces.txt\"" );
            }
            return executeScript( file[0] );
        }
        auto args = tokenize( line );
        if ( args.empty( ) )
        {
            return { };
        }
        auto it = commands_.find( lower( args.front( ) ) );
        if ( it == commands_.end( ) )
        {
            auto variable = variables_.find( lower( args.front( ) ) );
            if ( variable == variables_.end( ) )
            {
                throw std::invalid_argument( "Unknown command: " + args.front( ) );
            }
            if ( args.size( ) > 2 )
            {
                throw std::invalid_argument( "Usage: <setting> [value]" );
            }
            if ( args.size( ) == 2 )
            {
                variable->second.set( args[1] );
            }
            return variable->first + " = " + variable->second.get( );
        }
        args.erase( args.begin( ) );
        return it->second.command( args );
    }
    catch ( const std::exception& error )
    {
        return std::string( "ERROR: " ) + error.what( );
    }
}

// Capture console variables for later restoration.
std::string DebugConsole::configurationSnapshot( ) const
{
    std::ostringstream out;
    for ( const auto& [name, variable] : variables_ )
    {
        out << name << ' ' << variable.get( ) << '\n';
    }
    return out.str( );
}

// Take the pending lighting capture request.
std::filesystem::path DebugConsole::takeCaptureRequest( )
{
    if ( open )
    {
        return { };
    }
    auto path = std::move( captureRequest_ );
    captureRequest_.clear( );
    return path;
}

// Execute the current input and record the submitted command.
void DebugConsole::submit( )
{
    if ( !suggestions_.empty( ) )
    {
        acceptSuggestion( );
        return;
    }
    if ( input_.empty( ) )
    {
        return;
    }
    if ( history_.empty( ) || history_.back( ) != input_ )
    {
        history_.push_back( input_ );
    }
    if ( history_.size( ) > 64 )
    {
        history_.erase( history_.begin( ) );
    }
    saveHistory( );
    Log::write( "INFO", "Console", "> " + input_ );
    const auto result = execute( input_ );
    if ( !result.empty( ) )
    {
        Log::write( result.starts_with( "ERROR:" ) ? "ERROR" : "INFO", "Console", result );
    }
    clearInput( );
    scroll = 0;
}

// Append input to the console command line.
void DebugConsole::append( const std::string& text )
{
    cancelSuggestions( );
    if ( std::none_of( text.begin( ), text.end( ),
                       []( unsigned char ch )
                       {
                           return ch >= 32 && ch < 127;
                       } ) )
    {
        return;
    }
    if ( inputSelected_ )
    {
        input_.clear( );
        inputSelected_ = false;
    }
    // Commands are ASCII; consume complete SDL UTF-8 events without splitting codepoints.
    for ( unsigned char ch : text )
    {
        if ( ch >= 32 && ch < 127 && input_.size( ) < 512 )
        {
            input_ += static_cast<char>( ch );
        }
    }
}

// Insert clipboard text into the console input.
void DebugConsole::paste( const std::string& text )
{
    std::string line;
    line.reserve( 512 );
    for ( unsigned char ch : text )
    {
        if ( ch == '\r' || ch == '\n' || ch == '\t' )
        {
            ch = ' ';
        }
        if ( ch >= 32 && ch < 127 )
        {
            line += static_cast<char>( ch );
        }
        if ( line.size( ) == 512 )
        {
            break;
        }
    }
    append( line ); // Single input line only; clipboard text never submits commands.
}

// Select the entire console input.
void DebugConsole::selectAll( )
{
    cancelSuggestions( );
    inputSelected_ = !input_.empty( );
}

// Delete the selection or the previous input character.
void DebugConsole::backspace( )
{
    cancelSuggestions( );
    if ( inputSelected_ )
    {
        input_.clear( );
    }
    else if ( !input_.empty( ) )
    {
        input_.pop_back( );
    }
    inputSelected_ = false;
}

// Clear the command line and reset its input state.
void DebugConsole::clearInput( )
{
    cancelSuggestions( );
    input_.clear( );
    inputSelected_ = false;
    draft_.clear( );
    historyIndex_ = history_.size( );
}

// Navigate previously submitted commands.
void DebugConsole::history( int direction )
{
    cancelSuggestions( );
    inputSelected_ = false;
    if ( historyIndex_ == history_.size( ) )
    {
        draft_ = input_;
    }
    if ( direction < 0 && historyIndex_ > 0 )
    {
        --historyIndex_;
    }
    if ( direction > 0 && historyIndex_ < history_.size( ) )
    {
        ++historyIndex_;
    }
    input_ = historyIndex_ < history_.size( ) ? history_[historyIndex_] : draft_;
}

// Find completions for the current input text.
void DebugConsole::buildSuggestions( bool includeHistory )
{
    cancelSuggestions( );
    auto add = [this]( std::string value, std::string help )
    {
        if ( value.size( ) > 512 || suggestions_.size( ) >= 512 )
        {
            return;
        }
        if ( std::none_of( suggestions_.begin( ), suggestions_.end( ),
                           [&]( const auto& item )
                           {
                               return lower( item.text ) == lower( value );
                           } ) )
        {
            suggestions_.push_back( { std::move( value ), std::move( help ) } );
        }
    };
    auto describe = [this]( const std::string& value )
    {
        const auto name = lower( value.substr( 0, value.find( ' ' ) ) );
        if ( auto it = commands_.find( name ); it != commands_.end( ) )
        {
            return it->second.help;
        }
        if ( auto it = variables_.find( name ); it != variables_.end( ) )
        {
            return it->second.help;
        }
        return std::string( "Saved command" );
    };
    if ( includeHistory )
    {
        for ( auto it = history_.rbegin( ); it != history_.rend( ); ++it )
        {
            if ( lower( *it ).starts_with( lower( input_ ) ) )
            {
                add( *it, describe( *it ) );
            }
        }
    }
    const auto split = input_.find_last_of( ' ' );
    const auto start = split == std::string::npos ? 0 : split + 1;
    const auto prefix = lower( input_.substr( start ) );
    if ( start == 0 )
    {
        for ( const auto& [name, entry] : commands_ )
        {
            if ( name.starts_with( prefix ) )
            {
                add( name, entry.help );
            }
        }
        for ( const auto& [name, variable] : variables_ )
        {
            if ( name.starts_with( prefix ) )
            {
                add( name, variable.help );
            }
        }
    }
    else if ( lower( input_.substr( 0, start ) ) == "stat " )
    {
        for ( const auto* name :
              { "unit", "game", "audio", "world", "agent", "lights", "shadows", "weather" } )
        {
            if ( std::string( name ).starts_with( prefix ) )
            {
                add( input_.substr( 0, start ) + name,
                     "stat unit|game|audio|world|lights|shadows|weather|agent: toggle panel" );
            }
        }
    }
    else if ( (lower( input_.substr( 0, start ) ) == "debug.output " ||
                lower( input_.substr( 0, start ) ) == "debug.id " ||
                lower( input_.substr( 0, start ) ) == "debug.tile " ||
                lower( input_.substr( 0, start ) ) == "debug.lights " ||
                lower( input_.substr( 0, start ) ) == "debug.lighting " ||
                lower( input_.substr( 0, start ) ) == "debug.gouraud ") )
    {
        for ( const auto* name : { "on", "off" } )
        {
            if ( std::string( name ).starts_with( prefix ) )
            {
                add( input_.substr( 0, start ) + name,
                     commands_.at( lower( input_.substr( 0, start - 1 ) ) ).help );
            }
        }
    }
    else if ( lower( input_.substr( 0, start ) ) == "get " || lower( input_.substr( 0, start ) ) == "set " )
    {
        for ( const auto& [name, variable] : variables_ )
        {
            if ( name.starts_with( prefix ) )
            {
                add( input_.substr( 0, start ) + name, variable.help );
            }
        }
    }
    if ( lower( input_.substr( 0, start ) ) == "debug.pathfinding " )
    {
        for ( const auto* value : { "all", "on", "off", "ped:", "vehicle:" } )
        {
            if ( std::string_view( value ).starts_with( prefix ) )
            {
                add( input_.substr( 0, start ) + value, "Select all or a typed entity ID" );
            }
        }
    }
    if ( lower( input_.substr( 0, start ) ) == "debug.agent " ||
         lower( input_.substr( 0, start ) ) == "stat agent " ||
         lower( input_.substr( 0, start ) ) == "debug.visibility " )
    {
        for ( const auto* value : { "on", "off", "slot:", "ped:" } )
        {
            if ( std::string_view( value ).starts_with( prefix ) )
            {
                add( input_.substr( 0, start ) + value, "Track a squad slot or a ped ID" );
            }
        }
    }
    // Complete color values in both shorthand and explicit set syntax.
    auto colorSetting = lower( input_.substr( 0, start ) );
    if ( colorSetting.starts_with( "set " ) )
    {
        colorSetting.erase( 0, 4 );
    }
    if ( colorSetting == "debug.text_color " || colorSetting == "debug.outline_color " )
    {
        for ( const auto& color : debugColors )
        {
            if ( (color.alpha || colorSetting == "debug.outline_color ") &&
                 std::string_view( color.name ).starts_with( prefix ) )
            {
                add( input_.substr( 0, start ) + color.name, "Named color; outline also accepts none" );
            }
        }
    }
    if ( input_.starts_with( '@' ) )
    {
        std::error_code error;
        for ( std::filesystem::directory_iterator it( scriptDirectory_, error ), end; !error && it != end;
              it.increment( error ) )
        {
            if ( !it->is_regular_file( error ) )
            {
                continue;
            }
            const auto name = Log::pathText( it->path( ).filename( ) );
            const auto value = "@" + (name.find( ' ' ) == std::string::npos ? name : "\"" + name + "\"");
            if ( lower( value ).starts_with( lower( input_ ) ) )
            {
                add( value, "Run console script" );
            }
        }
    }
}

// Dismiss the command completion list.
void DebugConsole::cancelSuggestions( )
{
    suggestions_.clear( );
    selectedSuggestion_ = 0;
}

// Move the selection through matching command names.
void DebugConsole::navigateSuggestions( int direction )
{
    if ( suggestions_.empty( ) )
    {
        buildSuggestions( true );
        return;
    }
    if ( direction < 0 && selectedSuggestion_ > 0 )
    {
        --selectedSuggestion_;
    }
    if ( direction > 0 && selectedSuggestion_ + 1 < suggestions_.size( ) )
    {
        ++selectedSuggestion_;
    }
}

// Apply the selected command name to the input line.
void DebugConsole::acceptSuggestion( )
{
    if ( suggestions_.empty( ) )
    {
        return;
    }
    input_ = suggestions_[selectedSuggestion_].text;
    inputSelected_ = false;
    historyIndex_ = history_.size( );
    cancelSuggestions( );
}

// Complete the current console command name.
void DebugConsole::complete( )
{
    if ( !suggestions_.empty( ) )
    {
        navigateSuggestions( 1 );
        return;
    }
    buildSuggestions( false );
    if ( suggestions_.size( ) == 1 )
    {
        acceptSuggestion( );
    }
}
} // namespace fs_utl
