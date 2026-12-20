#pragma once
#include "fs-utils/environment.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <filesystem>
#include <map>
#include <string>
#include <vector>
#include <utility>

namespace fs_utl
{

struct DebugColor
{
    const char* name;
    uint8_t red;
    uint8_t green;
    uint8_t blue;
    uint8_t alpha = 255;
};
inline constexpr std::array<DebugColor, 17> debugColors{ { { "black", 0, 0, 0 },
                                                           { "white", 255, 255, 255 },
                                                           { "red", 255, 0, 0 },
                                                           { "green", 0, 128, 0 },
                                                           { "blue", 0, 0, 255 },
                                                           { "yellow", 255, 255, 0 },
                                                           { "cyan", 0, 255, 255 },
                                                           { "magenta", 255, 0, 255 },
                                                           { "gray", 128, 128, 128 },
                                                           { "silver", 192, 192, 192 },
                                                           { "orange", 255, 165, 0 },
                                                           { "lime", 0, 255, 0 },
                                                           { "navy", 0, 0, 128 },
                                                           { "teal", 0, 128, 128 },
                                                           { "purple", 128, 0, 128 },
                                                           { "maroon", 128, 0, 0 },
                                                           { "none", 0, 0, 0, 0 } } };

// Resolve a debug color name to its display color.
DebugColor DebugNamedColor( const std::string& name, bool allowNone = false );
struct DebugStyle
{

    // Return the shared debug style instance.
    static DebugStyle& instance( );
    DebugColor text{ "white", 255, 255, 255 };
    DebugColor outline{ "black", 0, 0, 0 };
    int panelOpacity = 86; // percent: 0 transparent, 100 opaque; text stays opaque
};

class SimulationTime
{
public:

    // Return the shared simulation time instance.
    static SimulationTime& instance( );

    // Return the current simulation time scale.
    double multiplier( ) const
    {
        return multiplier_;
    }

    // Change the time scale applied to simulation ticks.
    void setMultiplier( double value );

    // Scale elapsed time and carry the fractional remainder forward.
    uint32_t advance( uint32_t realMilliseconds );

    // Discard the fractional simulation time carried between ticks.
    void resetFraction( )
    {
        fraction_ = 0;
    }

private:
    double multiplier_ = 1;
    double fraction_ = 0;
};

enum class Metric : size_t
{
    Logic,
    Render,
    Present,
    Idle,
    Input,
    AI,
    Pathfinding,
    Actions,
    Projectiles,
    Objectives,
    MapDraw,
    HudDraw,
    MapSetup,
    MapTraversal,
    TileDraw,
    TileReceivers,
    ObjectDraw,
    ShadowFov,
    LightReadback,
    LightPalette,
    AgentLight,
    LocalLight,
    Glow,
    WeatherPalette,
    PixelShade,
    WeatherParticles,
    LightUpload,
    LightCopy,
    MapCompose,
    Count
};
constexpr size_t metricCount = static_cast<size_t>( Metric::Count );
using DebugClock = std::chrono::steady_clock;

struct AudioFrameTiming
{
    // Total measured mix span, ADLMIDI synthesis, remaining mixer/effects work.
    std::array<double, 3> milliseconds{ };
    uint64_t callbacks = 0;
    uint64_t dropped = 0;
};

// One audio producer, one main-thread consumer. No allocation or locking in record().
class AudioTelemetry
{
public:

    // Return the shared audio telemetry instance.
    static AudioTelemetry& instance( );

    // Set whether audio telemetry can be collected.
    void setAvailable( bool value )
    {
        available_.store( value, std::memory_order_release );
    }

    // Check whether audio measurements are available.
    bool available( ) const
    {
        return available_.load( std::memory_order_acquire );
    }

    // Accumulate audio activity for the telemetry display.
    void record( uint64_t totalNs, uint64_t musicNs );

    // Take the accumulated audio measurements.
    AudioFrameTiming take( );

private:
    struct Sample
    {
        uint64_t total = 0;
        uint64_t music = 0;
    };
    static constexpr size_t capacity = 256;
    std::array<Sample, capacity> samples_{ };
    std::atomic<size_t> read_{ 0 };
    std::atomic<size_t> write_{ 0 };
    std::atomic<uint64_t> dropped_{ 0 };
    std::atomic<bool> available_{ false };
};

struct WorldSnapshot
{
    bool available = false;
    std::string name;
    int missionId = -1;
    int mapId = -1;
    int paletteId = -1;
    int x = 0;
    int y = 0;
    int z = 0;
    int width = 0;
    int height = 0;
    int minX = 0;
    int minY = 0;
    int maxX = 0;
    int maxY = 0;
    int status = 0;
    size_t total = 0;
    size_t alive = 0;
    size_t dead = 0;
    size_t ours = 0;
    size_t persuaded = 0;
    std::array<size_t, 6> types{ }; // live: civilian, agent, police, guard, criminal, other
    size_t vehicles = 0;
    size_t deadVehicles = 0;
    size_t statics = 0;
    size_t weapons = 0;
    size_t effects = 0;
    size_t projectiles = 0;
    size_t routes = 0;
    size_t failed = 0;
    uint64_t routeRequests = 0;
};
struct DebugWorldLabel
{
    int x;
    int y;
    std::string text;
    bool screenSpace = false;
};
struct DebugWorldLine
{
    int x1;
    int y1;
    int x2;
    int y2;
    DebugColor color;
};
struct DebugWorldDrawing
{
    std::vector<DebugWorldLabel> labels;
    std::vector<DebugWorldLine> lines;
};

// Queue a text label at a world position.
void DebugWorldText( int x, int y, std::string text );

// Queue a text label at a screen position.
void DebugScreenText( int x, int y, std::string text );

// Queue a line in world coordinates.
void DebugWorldLineTo( int x1, int y1, int x2, int y2, DebugColor color );

// Take the pending world drawing commands.
DebugWorldDrawing TakeDebugWorldDrawing( );
struct PathDebugFilter
{
    bool enabled = false;
    int id = -1;
    bool vehicle = false;

    // Check whether the entity matches the active diagnostic filter.
    bool matches( bool isVehicle, int objectId ) const
    {
        return enabled && (id < 0 || (vehicle == isVehicle && id == objectId));
    }
};

struct PerformanceSnapshot
{
    std::array<double, metricCount> average{ };
    std::array<double, metricCount> maximum{ };
    double frameAverage = 0;
    double frameMaximum = 0;
    double frameP95 = 0;
    double pathAverage = 0;
    uint64_t pathMaximum = 0;
    uint64_t pathTotal = 0;
    uint64_t frames = 0;
    bool mission = false;
    size_t peds = 0;
    size_t vehicles = 0;
    size_t projectiles = 0;
    bool audioAvailable = false;
    std::array<double, 3> audioAverage{ };
    std::array<double, 3> audioMaximum{ };
    uint64_t audioCallbacks = 0;
    uint64_t audioDropped = 0;
};

// Main-thread recorder. Times are elapsed milliseconds, not process CPU usage.
class Telemetry
{
public:

    // Return the shared telemetry instance.
    static Telemetry& instance( );

    // Start a fresh interval of frame measurements.
    void start( );

    // Finish the current frame's telemetry measurements.
    void endFrame( );

    // Accumulate the duration of a measured operation.
    void add( Metric metric, double milliseconds );

    // Update the mission measurements for the telemetry display.
    void mission( size_t peds, size_t vehicles, size_t projectiles );

    // Return the collected telemetry for display.
    const PerformanceSnapshot& snapshot( ) const
    {
        return snapshot_;
    }

    // Access the current world telemetry snapshot.
    void world( WorldSnapshot value )
    {
        world_ = std::move( value );
    }

    // Access the current world telemetry snapshot.
    const WorldSnapshot& world( ) const
    {
        return world_;
    }

    // Clear the current world telemetry.
    void clearWorld( )
    {
        world_ = { };
        renderSceneAvailable_ = false;
    }

    // Check whether a render scene has been recorded.
    bool hasRenderScene( ) const
    {
        return renderSceneAvailable_;
    }

    // Return the current render frame counter.
    uint64_t renderFrame( ) const
    {
        return renderFrame_;
    }

    // Advance the render frame counter.
    void advanceRenderFrame( )
    {
        ++renderFrame_;
    }

    // Return the telemetry display refresh interval in milliseconds.
    int refreshMs( ) const
    {
        return refreshMs_;
    }

    // Set the interval between telemetry display updates.
    void setRefreshMs( int value );

    // Begin collecting timings for the render pass.
    void beginRenderProfile( unsigned frames, const std::filesystem::path& path );

    // Record the scene and viewport associated with the render profile.
    void renderScene( int mission, int map, int palette, int x, int y, int width, int height, double zoom )
    {
        renderSceneAvailable_ = true;
        profileScene_ = { double( mission ), double( map ),   double( palette ), double( x ),
                          double( y ),       double( width ), double( height ),  zoom };
    }
    std::array<unsigned, metricCount> depth{ };
    uint64_t pathRequests = 0;

private:
    DebugClock::time_point frameStart_{ };
    DebugClock::time_point windowStart_{ };
    std::array<double, metricCount> current_{ };
    std::array<double, metricCount> totals_{ };
    std::array<double, metricCount> maxima_{ };
    PerformanceSnapshot snapshot_{ };
    WorldSnapshot world_{ };
    bool renderSceneAvailable_ = false;
    uint64_t renderFrame_ = 0;
    double frameTotal_ = 0;
    double frameMaximum_ = 0;
    std::vector<double> frameSamples_;
    uint64_t frames_ = 0;
    uint64_t paths_ = 0;
    uint64_t pathMaximum_ = 0;
    bool mission_ = false;
    bool started_ = false;
    size_t peds_ = 0;
    size_t vehicles_ = 0;
    size_t projectiles_ = 0;
    int refreshMs_ = 250;
    std::array<double, 3> audioTotals_{ };
    std::array<double, 3> audioMaxima_{ };
    uint64_t audioCallbacks_ = 0;
    uint64_t audioDropped_ = 0;
    struct ProfileSample
    {
        uint64_t frame;
        double elapsed;
        std::array<double, 8> scene;
        std::array<double, metricCount> timings;
    };
    std::vector<ProfileSample> profileSamples_;
    std::filesystem::path profilePath_;
    unsigned profileRemaining_ = 0;
    bool profileSkip_ = false;
    std::array<double, 8> profileScene_{ -1, -1, -1, 0, 0, 0, 0, 0 };
};

class DebugScope
{
public:

    // Measure an operation until this scope ends.
    explicit DebugScope( Metric metric );

    // Submit the measured duration to telemetry.
    ~DebugScope( );

    // Keep ownership of this scope with its original instance.
    DebugScope( const DebugScope& ) = delete;

    // Keep ownership of this scope with its original instance.
    DebugScope& operator=( const DebugScope& ) = delete;

private:
    Metric metric_;
    DebugClock::time_point start_;
    bool root_;
};

struct DebugLabel
{
    int column;
    int row;
    std::string text;
};

// One presented frame; positions are character cells in the logical 640x400 image.
void DebugText( int column, int row, std::string text );

// Take the pending debug text for rendering.
std::vector<DebugLabel> TakeDebugText( );

class DebugConsole
{
public:
    using Arguments = std::vector<std::string>;
    using Command = std::function<std::string( const Arguments& )>;
    using Getter = std::function<std::string( )>;
    using Setter = std::function<void( const std::string& )>;

    // Return the shared debug console instance.
    static DebugConsole& instance( );

    // Install a named console command handler.
    void registerCommand( std::string name, std::string help, Command command );

    // Remove the named console command handler.
    void unregisterCommand( const std::string& name );

    // Expose a setting through the debug console.
    void registerVariable( std::string name, std::string help, Getter get, Setter set );

    // Remove the named console setting.
    void unregisterVariable( const std::string& name );

    // Parse and dispatch a console command line.
    std::string execute( const std::string& line );

    // Optional @start, invoked by the app after registering all settings/commands.
    std::string executeStartupScript( );

    // Session storage; loading history never executes its commands.
    void setStorageDirectory( const std::filesystem::path& directory );

    // Base for top-level @ scripts, startup and filename suggestions; separate from history.
    void setScriptDirectory( const std::filesystem::path& directory );

    // Return the base directory for console scripts.
    const std::filesystem::path& scriptDirectory( ) const
    {
        return scriptDirectory_;
    }

    // Capture console variables for later restoration.
    std::string configurationSnapshot( ) const;

    // Return the console storage directory.
    const std::filesystem::path& storageDirectory( ) const
    {
        return storageDirectory_;
    }

    // Take the pending lighting capture request.
    std::filesystem::path takeCaptureRequest( );

    // Execute the current input and record the submitted command.
    void submit( );

    // Append input to the console command line.
    void append( const std::string& text );

    // Insert clipboard text into the console input.
    void paste( const std::string& text );

    // Select the entire console input.
    void selectAll( );

    // Check whether the console input is selected.
    bool inputSelected( ) const
    {
        return inputSelected_;
    }

    // Delete the selection or the previous input character.
    void backspace( );

    // Navigate previously submitted commands.
    void history( int direction );

    // Complete the current console command name.
    void complete( );
    struct Suggestion
    {
        std::string text;
        std::string help;
    };

    // Move the selection through matching command names.
    void navigateSuggestions( int direction );

    // Apply the selected command name to the input line.
    void acceptSuggestion( );

    // Dismiss the command completion list.
    void cancelSuggestions( );

    // Return the current command completion candidates.
    const std::vector<Suggestion>& suggestions( ) const
    {
        return suggestions_;
    }

    // Return the active completion list selection.
    size_t selectedSuggestion( ) const
    {
        return selectedSuggestion_;
    }

    // Clear the command line and reset its input state.
    void clearInput( );

    // Return the current command input text.
    const std::string& input( ) const
    {
        return input_;
    }
    uint64_t firstLogSequence = 0;
    bool open = false;
    bool unit = false;
    bool game = false;
    bool audio = false;
    bool world = false;
    bool ids = false;
    bool output = false;
    PathDebugFilter pathfinding;
    struct AgentDebugFilter
    {
        bool enabled = false;
        bool slot = true;
        int id = 1; // Slots are 1..4; entity IDs are 0..65535.
    };
    AgentDebugFilter agentStats;
    AgentDebugFilter agentDrawing;
    AgentDebugFilter visibility;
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
        int headlights = 1;
    } lights;
    bool lightStats = false;
    bool shadowStats = false;
    EnvironmentSettings environment;
    bool weatherStats = false;
    int zoomStable = 1;
    int cpuMap = 0;
    int tileCache = 1;
    int lightWorkers = 1;
    bool renderDigest = false;
    bool tileTypes = false;
    bool lightSources = false;
    bool lightInspect = false;
    bool lightGouraud = false;
    int scroll = 0;

private:

    // Initialize the built-in console commands and variables.
    DebugConsole( );

    // Read and execute commands from a console script.
    std::string executeScript( const std::string& name );

    // Write the command history to its configured directory.
    void saveHistory( );

    // Find completions for the current input text.
    void buildSuggestions( bool includeHistory );
    struct Entry
    {
        std::string help;
        Command command;
    };
    struct Variable
    {
        std::string help;
        Getter get;
        Setter set;
    };
    std::map<std::string, Entry> commands_;
    std::map<std::string, Variable> variables_;
    std::vector<std::string> history_;
    size_t historyIndex_ = 0;
    std::string input_;
    std::string draft_;
    bool inputSelected_ = false;
    std::filesystem::path storageDirectory_;
    std::filesystem::path captureRequest_;
    std::filesystem::path scriptDirectory_ = std::filesystem::current_path( );
    std::vector<std::filesystem::path> scriptStack_;
    size_t scriptCommands_ = 0;
    std::vector<Suggestion> suggestions_;
    size_t selectedSuggestion_ = 0;
};

// Strict decimal parsing shared by runtime settings.
int DebugInteger( const std::string& text, int minimum, int maximum );

} // namespace fs_utl
