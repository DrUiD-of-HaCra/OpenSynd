#include "fs-engine/sound/voc.h"
#include "fs-engine/sound/soundmanager.h"
#include "mixer/sdlmixeraudio.h"
#include "mixer/sdlmixersound.h"
#include "fs-engine/enginecommon.h"
#include "sdl/system_sdl.h"

#include "fs-utils/io/file.h"
#include "fs-utils/debug/debug.h"
#include <filesystem>
#include <fstream>
using namespace fs_eng;
using namespace fs_utl;
#include <SDL.h>
#include <SDL_mixer.h>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#undef main

namespace
{

// Report the regression failure when the condition is false.
void check( bool ok, const char* message )
{
    if ( !ok )
    {
        fprintf( stderr, "FAIL: %s\n", message );
        exit( 1 );
    }
}

// Build an audio sample for the mixer checks.
std::vector<uint8> sample( )
{
    std::vector<uint8> data( 26, 0 );
    memcpy( data.data( ), "Creative Voice File\x1a", 20 );
    data[20] = 26;
    // Type 1, three PCM bytes at 10 kHz, then terminator.
    const uint8 block[] = { 1, 5, 0, 0, 156, 0, 0, 128, 255, 0 };
    data.insert( data.end( ), block, block + sizeof(block) );
    return data;
}
class TestSounds : public SoundManager
{
public:

    // Create the sound fixture used to exercise the mixer.
    explicit TestSounds( Audio* audio )
    {
        audio_ = audio;
    }

    // Load the sound banks required by the audio fixture.
    void loadAll( )
    {
        loadSounds( SAMPLES_GAME );
        loadSounds( SAMPLES_INTRO );
    }

    // Load synthetic samples for audio playback checks.
    void loadSynthetic( )
    {
        loadSounds( "synthetic.tab", "synthetic.dat", sounds_ );
    }
};
std::atomic<unsigned> audibleBytes( 0 );
std::atomic<unsigned> observedBuffers( 0 );

// Observe the mixer output for the playback assertions.
void SDLCALL observeAudio( void*, Uint8* stream, int len )
{
    unsigned count = 0;
    for ( int i = 0; i < len; ++i )
    {
        if ( stream[i] )
        {
            ++count;
        }
    }
    audibleBytes.fetch_add( count );
    observedBuffers.fetch_add( 1 );
}

class FocusWindow : public SystemSDL
{
public:

    // Open the SDL fixture used by this check.
    void open( )
    {
        check( SDL_InitSubSystem( SDL_INIT_VIDEO ) == 0, "focus test video init" );
        pWindow_ = SDL_CreateWindow( "audio focus test", 0, 0, 640, 400, SDL_WINDOW_HIDDEN );
        check( pWindow_ != nullptr, "focus test window" );
        audio_ = std::make_unique<SdlMixerAudio>( );
        audio_->setWindowFocus( false ); // Exercise initialization without focus.
        check( audio_->init( ), "focus audio init" );
        SDL_FlushEvents( SDL_FIRSTEVENT, SDL_LASTEVENT );
    }

    // Queue a window focus event for the audio test.
    void event( Uint8 kind, bool ownWindow = true )
    {
        SDL_Event e{ };
        e.type = SDL_WINDOWEVENT;
        e.window.windowID = SDL_GetWindowID( pWindow_ ) + (ownWindow ? 0 : 100);
        e.window.event = kind;
        check( SDL_PushEvent( &e ) == 1, "queue focus event" );
        FS_Event out{ };
        while ( pumpEvents( out ) )
        {
        }
    }
};

// Fill the mixer callback buffer with a recognizable nonzero signal.
void SDLCALL syntheticMusic( void*, Uint8* stream, int len )
{
    SDL_memset( stream, 0x10, len );
}

// Check whether the observed mixer output is audible.
void expectOutput( bool audible )
{
    SDL_LockAudio( );
    audibleBytes.store( 0 );
    observedBuffers.store( 0 );
    SDL_UnlockAudio( );
    const Uint32 start = SDL_GetTicks( );
    while ( observedBuffers.load( ) < 3 && SDL_GetTicks( ) - start < 2000 )
    {
        SDL_Delay( 5 );
    }
    check( observedBuffers.load( ) >= 3, "audio callbacks continue without focus" );
    check( (audibleBytes.load( ) > 0) == audible,
           audible ? "focused PCM is audible" : "unfocused PCM is silent" );
}

// Verify window focus behavior.
void testWindowFocus( )
{
    FocusWindow window;
    window.open( );
    auto* audio = window.getAudio( );
    audio->setMusicVolume( 73 );
    audio->setSoundVolume( 51, -1 );
    std::vector<Sint16> pcm( 4096, 5000 );
    Mix_Chunk* chunk = Mix_QuickLoad_RAW( reinterpret_cast<Uint8*>( pcm.data( ) ),
                                          static_cast<Uint32>( pcm.size( ) * sizeof(Sint16) ) );
    check( chunk != nullptr, "synthetic sound" );
    Mix_SetPostMix( observeAudio, nullptr );
    Mix_HookMusic( syntheticMusic, nullptr );
    check( Mix_PlayChannel( 0, chunk, -1 ) == 0, "loop effect alongside music" );
    expectOutput( false );
    window.event( SDL_WINDOWEVENT_FOCUS_GAINED );
    expectOutput( true );
    window.event( SDL_WINDOWEVENT_FOCUS_LOST, false );
    expectOutput( true ); // Another window must not mute the game.
    for ( Uint8 kind : { SDL_WINDOWEVENT_FOCUS_LOST, SDL_WINDOWEVENT_MINIMIZED, SDL_WINDOWEVENT_HIDDEN } )
    {
        window.event( kind );
        expectOutput( false );
        check( Mix_PlayChannel( 1, chunk, -1 ) == 1, "new background effect" );
        expectOutput( false );
        window.event( SDL_WINDOWEVENT_FOCUS_GAINED, false );
        expectOutput( false );
        window.event( SDL_WINDOWEVENT_FOCUS_GAINED );
        expectOutput( true );
    }
    check( audio->getMusicVolume( ) == 73 && audio->getSoundVolume( 0 ) == 51,
           "focus changes preserve volume settings" );
    Mix_HaltChannel( -1 );
    window.event( SDL_WINDOWEVENT_FOCUS_LOST );
    expectOutput( false ); // Music alone.
    window.event( SDL_WINDOWEVENT_FOCUS_GAINED );
    expectOutput( true );
    Mix_HookMusic( nullptr, nullptr );
    check( Mix_PlayChannel( 0, chunk, -1 ) == 0, "effect without music" );
    window.event( SDL_WINDOWEVENT_FOCUS_LOST );
    expectOutput( false );
    window.event( SDL_WINDOWEVENT_FOCUS_GAINED );
    expectOutput( true );
    Mix_Pause( 0 );
    window.event( SDL_WINDOWEVENT_FOCUS_LOST );
    window.event( SDL_WINDOWEVENT_FOCUS_GAINED );
    check( Mix_Paused( 0 ) == 1, "focus does not resume manually paused channels" );
    Mix_HaltChannel( -1 );
    Mix_SetPostMix( nullptr, nullptr );
    Mix_FreeChunk( chunk );
}
}

// Run the audio regression checks.
int main( int argc, char** argv )
{
    std::vector<uint8> voc = sample( );
    std::vector<uint8> wav;
    check( convertVocToWav( voc.data( ), voc.size( ), wav ), "valid VOC" );
    check( wav.size( ) == 48 && READ_LE_UINT32( wav.data( ) + 24 ) == 10000 &&
               READ_LE_UINT32( wav.data( ) + 40 ) == 3 && wav.back( ) == 0,
           "PCM size and sample rate preserved" );
    check( memcmp( wav.data( ) + 44, voc.data( ) + 32, 3 ) == 0, "PCM bytes preserved" );
    for ( size_t n = 0; n < voc.size( ); ++n )
    {
        check( !convertVocToWav( voc.data( ), n, wav ), "every truncated prefix rejected" );
        check( wav.empty( ), "failed conversion publishes no partial WAV" );
    }
    check( !convertVocToWav( NULL, 26, wav ), "null input rejected" );
    std::vector<uint8> bad = voc;
    bad[20] = 255;
    check( !convertVocToWav( bad.data( ), bad.size( ), wav ), "bad header offset" );
    bad = voc;
    bad[27] = 255;
    check( !convertVocToWav( bad.data( ), bad.size( ), wav ), "block overrun" );
    bad = voc;
    bad[31] = 1;
    check( !convertVocToWav( bad.data( ), bad.size( ), wav ), "compressed VOC rejected" );
    bad = voc;
    bad[26] = 9;
    check( !convertVocToWav( bad.data( ), bad.size( ), wav ), "unsupported block rejected" );
    std::vector<uint8> loop = voc;
    const uint8 start[] = { 6, 2, 0, 0, 99, 0 };
    const uint8 end[] = { 7, 0, 0, 0 };
    loop.insert( loop.begin( ) + 26, start, start + sizeof(start) );
    loop.insert( loop.end( ) - 1, end, end + sizeof(end) );
    check( convertVocToWav( loop.data( ), loop.size( ), wav ) && wav.size( ) == 48,
           "VOC loop markers do not duplicate game-controlled audio" );
    loop.erase( loop.end( ) - 5, loop.end( ) - 1 );
    check( !convertVocToWav( loop.data( ), loop.size( ), wav ), "unclosed repeat rejected" );
    bad = voc;
    const uint8 continuation[] = { 2, 1, 0, 0, 42 };
    bad.insert( bad.end( ) - 1, continuation, continuation + sizeof(continuation) );
    check( convertVocToWav( bad.data( ), bad.size( ), wav ) && wav.size( ) == 48 && wav.back( ) == 42,
           "PCM continuation preserved" );

    SdlMixerAudio audio;
    check( audio.init( ), "SDL2 mixer initialization" );
    {
        auto& telemetry = AudioTelemetry::instance( );
        telemetry.take( );
        AudioFrameTiming captured;
        const auto start = SDL_GetTicks( );
        while ( !captured.callbacks && SDL_GetTicks( ) - start < 2000 )
        {
            SDL_Delay( 5 );
            captured = telemetry.take( );
        }
        check( telemetry.available( ) && captured.callbacks > 0 && captured.milliseconds[0] > 0 &&
                   captured.milliseconds[1] == 0 && captured.milliseconds[2] > 0,
               "actual mixer callbacks measured while music is stopped" );
        auto sound = audio.createSound( );
        check( sound->loadSound( voc.data( ), voc.size( ) ), "load measured synthetic sound" );
        sound->play( 0, -1 );
        SDL_Delay( 100 );
        const auto effects = telemetry.take( );
        check( effects.callbacks > 0 && effects.milliseconds[2] > 0,
               "sound playback produces mixer timing samples" );
        audio.stopSound( 0 );
    }
    {
        SdlMixerSound truncated;
        check( !truncated.loadSound( voc.data( ), 4 ), "truncated VOC cannot enter old decoder" );
        SoundManager muted;
        muted.initialize( nullptr, true, true );
        check( muted.getNumberOfGameSounds( ) == 0, "no-sound mode skips resources" );
    }
    {
        auto folder = std::filesystem::current_path( ) / "audio-test-data";
        std::filesystem::create_directories( folder );
        File::setOriginalDataFolder( folder.string( ) );
        TestSounds invalid( &audio );
        std::vector<uint8> tab( 64, 0 );
        std::vector<uint8> data( 200, 0 );
        auto reject = [&]( size_t tabSize, uint8 sampleSize )
        {
            tab[58] = sampleSize;
            {
                std::ofstream f( folder / "synthetic.tab", std::ios::binary );
                f.write( reinterpret_cast<char*>( tab.data( ) ), tabSize );
            }
            {
                std::ofstream f( folder / "synthetic.dat", std::ios::binary );
                f.write( reinterpret_cast<char*>( data.data( ) ), data.size( ) );
            }
            bool rejected = false;
            try
            {
                invalid.loadSynthetic( );
            }
            catch ( const InitializationFailedException& )
            {
                rejected = true;
            }
            check( rejected && invalid.getNumberOfGameSounds( ) == 0,
                   "invalid bank rejected without empty sound index" );
        };
        reject( 64, 201 ); // sample beyond DAT
        reject( 61, 200 ); // short TAB
        reject( 64, 200 ); // decoder failure
        std::filesystem::remove( folder / "synthetic.tab" );
        std::filesystem::remove( folder / "synthetic.dat" );
        std::filesystem::remove( folder );
    }
    if ( argc > 1 )
    {
        File::setOriginalDataFolder( argv[1] );
        TestSounds sounds( &audio );
        sounds.loadAll( );
        check( sounds.getNumberOfGameSounds( ) == 33 && sounds.getNumberOfIntroSounds( ) == 34,
               "all 67 original VOC samples decoded on SDL2" );
        Mix_SetPostMix( observeAudio, nullptr );
        const size_t selected[] = { EXPLOSION, SPEECH_SELECTED, MENU_UP };
        for ( auto effect : selected )
        {
            audibleBytes.store( 0 );
            sounds.play( effect );
            SDL_Delay( 250 );
            Mix_HaltChannel( -1 );
            check( audibleBytes.load( ) > 0, "effect/speech/menu output" );
        }
        const char* musicFiles[] = { "INTRO.XMI", "SYNGAME.XMI" };
        for ( auto musicFile : musicFiles )
        {
            check( audio.openFile( (std::filesystem::path( argv[1] ) / musicFile).string( ) ),
                   "original XMI loads" );
            audibleBytes.store( 0 );
            audio.playMusic( 0, false );
            AudioTelemetry::instance( ).take( );
            SDL_Delay( 2000 );
            check( audibleBytes.load( ) > 0, "ADLMIDI XMI music emits non-silent PCM" );
            const auto music = AudioTelemetry::instance( ).take( );
            check( music.callbacks > 0 && music.milliseconds[1] > 0 &&
                       music.milliseconds[0] >= music.milliseconds[1],
                   "actual ADLMIDI synthesis measured separately from remaining mix" );
            audio.stopMusic( );
        }
        Mix_SetPostMix( nullptr, nullptr );
        for ( int iteration = 0; iteration < 50; ++iteration )
        {
            check(
                audio.openFile( (std::filesystem::path( argv[1] ) / musicFiles[iteration % 2]).string( ) ),
                "switch active original song" );
            audio.playMusic( 0, true );
            SDL_Delay( 10 );
            audio.pauseMusic( );
            SDL_Delay( 2 );
            audio.resumeMusic( );
            SDL_Delay( 10 );
        }
        audio.stopMusic( );
        puts( "PASS: 50 live XMI switches with concurrent audio callbacks and pause/resume" );
        puts( "PASS: 67 VOC samples, RNC bank, effect/speech/menu output and original XMI music" );
    }
    check( !audio.openFile( "missing-audio-regression.xmi" ),
           "invalid music file rejected without closing audio" );
    for ( int i = 0; i < 200; ++i )
    {
        audio.pauseMusic( );
        audio.resumeMusic( );
        audio.stopMusic( );
    }
    check( audio.isInitialized( ), "music failure preserves mixer lifetime" );
    audio.quit( );
    check( audio.quit( ), "audio shutdown is idempotent" );
    check( !AudioTelemetry::instance( ).available( ), "audio timing unavailable after backend shutdown" );
    testWindowFocus( );
    SDL_Quit( );
    puts( "PASS: SDL2 audio regression tests" );
    return 0;
}
