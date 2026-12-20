/*
 *  FreeSynd - a remake of the classic Bullfrog game "Syndicate".
 *
 *   Copyright (C) 2023-2025  Benoit Blancard <benblan@users.sourceforge.net>
 *
 *   This program is free software: you can redistribute it and/or
 *  modify it under the terms of the GNU General Public License as 
 *  published by the Free Software Foundation, either version 3 of the
 *  License, or (at your option) any later version.
 *
 *   This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of 
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 *  See the GNU General Public License for more details.
 *
 *   You should have received a copy of the GNU General Public License
 *  along with this program. If not, see <https://www.gnu.org/licenses/>. 
 * 
 */

#include "sdlmixeraudio.h"

#include <SDL.h>
#include <mutex>
#include <SDL_mixer.h>
#include "adlmidi.h"

#include "fs-utils/log/log.h"
#include "fs-utils/debug/debug.h"
#include "sdlmixersound.h"



/*!
 * This flag is used to control the execution of the callback
 */
static Uint32 is_playing = 0;
// Never call SDL_mixer functions while holding this mutex.
static std::mutex musicMutex;
//! The final format for audio
static struct ADLMIDI_AudioFormat s_audioFormat;
/*!
 * It's the midi player who is in charge of playing all music.
 * This midi player allows us to use AIL 2.0 banks which were used originally in Syndicate
 * The bank corresponding to Syndicate was 19.
 */
static struct ADL_MIDIPlayer    *pMidiPlayer = NULL;

// Accessed only by the single SDL audio thread. Publish completed samples via SPSC.
static fs_utl::DebugClock::time_point audioMixStart;
static uint64_t musicSynthesisNs = 0;
static bool audioMixPending = false;

// Posteffects include the custom ADLMIDI hook and all sound channels.
// Keep playback advancing so background gameplay does not queue old sounds.
static void SDLCALL silenceUnfocusedOutput( int, void* stream, int len, void* context )
{
    if ( !static_cast<std::atomic<bool>*>( context )->load( ) )
    {
        // Mix_OpenAudio requests MIX_DEFAULT_FORMAT (signed 16-bit PCM).
        SDL_memset( stream, 0, len );
    }
    if ( audioMixPending )
    {
        const auto elapsed =
            std::chrono::duration_cast<std::chrono::nanoseconds>( fs_utl::DebugClock::now( ) - audioMixStart )
                .count( );
        fs_utl::AudioTelemetry::instance( ).record( static_cast<uint64_t>( elapsed ), musicSynthesisNs );
        audioMixPending = false;
    }
}

/**
 * This is the audio callback function that SDL_Mixer will call when playing the music.
 * Here you have to copy the data of your audio buffer into the
 * requesting audio buffer (stream)
 * you should only copy as much as the requested length (len)
 * See https://github.com/Wohlstand/libADLMIDI/blob/master/examples/sdl2_mixer/sdl2_mixer_example.c
 */
void fs_audio_callback(void *midi_player, Uint8 *stream, int len)
{
    audioMixStart = fs_utl::DebugClock::now( );
    musicSynthesisNs = 0;
    audioMixPending = true;
    std::lock_guard<std::mutex> lock( musicMutex );
    SDL_memset( stream, 0, len );
    if (!is_playing)
      return;

    struct ADL_MIDIPlayer* p = (struct ADL_MIDIPlayer*)midi_player;

    /* Convert bytes length into total count of samples in all channels */
    int samples_count = len / s_audioFormat.containerSize;

    /* Take some samples from the ADLMIDI */
    const auto synthesisStart = fs_utl::DebugClock::now( );
    samples_count = adl_playFormat(p, samples_count,
                                   stream,
                                   stream + s_audioFormat.containerSize,
                                   &s_audioFormat);
    musicSynthesisNs = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>( fs_utl::DebugClock::now( ) - synthesisStart )
            .count( ) );

    if(samples_count <= 0)
    {
        is_playing = 0;
        SDL_memset(stream, 0, len);
    }
}

namespace fs_eng {

SdlMixerAudio::SdlMixerAudio() {
    initialized_ = false;
    pMidiPlayer = nullptr;
}

// Release the SDL mixer audio resources.
SdlMixerAudio::~SdlMixerAudio( )
{
    quit( );
}

/*!
 * Initialize the audio system using SDL_Mixer.
 * \param freq The frequency
 * \param fmt A format
 * \param chan Mono or stereo
 * \param chunksize Chunsize
 * \return True is initialization is ok.
 */
bool SdlMixerAudio::init( EFrequency freq, [[maybe_unused]] EFormat fmt, EChannel chan, int chunksize )
{

    LOG(Log::k_FLG_SND, "SdlMixerAudio", "init", ("Initializing sound system with SDL_Mixer..."));

    if (initialized_) {
        FSERR(Log::k_FLG_SND, "SdlMixerAudio", "init", ("SDL Mixer has already been initialized."));
        return true;
    }
    // Construct the recorder before entering the realtime callback thread.
    auto& audioTelemetry = fs_utl::AudioTelemetry::instance( );
    audioTelemetry.setAvailable( false );
    audioTelemetry.take( );

    if (SDL_InitSubSystem(SDL_INIT_AUDIO) < 0) {
        FSERR(Log::k_FLG_SND, "SdlMixerAudio", "init", ("Failed initialize SDL Audio module."));
        return false;
    }

    // Choosing the frequency
    int frequency;
    switch (freq) {
        case FRQ_11025:
            frequency = 11025;
            break;
        case FRQ_22050:
            frequency = 22050;
            break;
        case FRQ_44100:
            frequency = 44100;
            break;
        default:
            frequency = MIX_DEFAULT_FREQUENCY;
    }

    // Choosing the format
    Uint16 format = MIX_DEFAULT_FORMAT;

    // Choosing the channel
    int channel;
    switch (chan) {
        case MONO :
            channel = 1;
            break;
        case STEREO:
            channel = 2;
            break;
        default:
            channel = MIX_DEFAULT_CHANNELS;
            break;
    }

    // initialize the player
    pMidiPlayer = adl_init(frequency);
    if (!pMidiPlayer) {
        FSERR(Log::k_FLG_SND, "SdlMixerAudio", "init", ("Couldn't initialize ADLMIDI: %s\n", adl_errorString()));
        return false;
    }

    adl_switchEmulator(pMidiPlayer, ADLMIDI_EMU_NUKED);

    if (Mix_OpenAudio(frequency, format, channel, chunksize) < 0) {
        FSERR(Log::k_FLG_SND, "SdlMixerAudio", "init", ("Failed to initialize SDL Mixer."));
        adl_close( pMidiPlayer );
        pMidiPlayer = nullptr;
        return false;
    }

    // We set a hook so that we don't use SDL_Mixer built-in music playback but libADLMidi
    if ( !Mix_RegisterEffect( MIX_CHANNEL_POST, silenceUnfocusedOutput, nullptr, &windowFocused_ ) )
    {
        FSERR( Log::k_FLG_SND, "SdlMixerAudio", "init",
               ("Cannot register focus muting: %s", Mix_GetError( )) );
        Mix_CloseAudio( );
        adl_close( pMidiPlayer );
        pMidiPlayer = nullptr;
        return false;
    }

    initObtainedAudioFormat();
    adl_setNumChips(pMidiPlayer, 1);
    // We are using the Bank 19 which is the one for syndicate
    adl_setBank(pMidiPlayer, 19);

    LOG(Log::k_FLG_SND, "Audio", "init", ("Sound system initialized"));

    is_playing = 0;
    Mix_HookMusic( fs_audio_callback, pMidiPlayer );
    initialized_ = true;
    audioTelemetry.setAvailable( true );
    return true;
}

/*!
 * This initializes the final audioFormat for libAdlMidi with
 * the real format that SDL Mixer has been able to confirm.
 */
void SdlMixerAudio::initObtainedAudioFormat() {
    static Uint16 obtainedFormat; /* Format of the audio device */

    Mix_QuerySpec(NULL, &obtainedFormat, NULL);

    switch(obtainedFormat)
    {
    case AUDIO_S8:
        s_audioFormat.type = ADLMIDI_SampleType_S8;
        s_audioFormat.containerSize = sizeof(int8_t);
        s_audioFormat.sampleOffset = sizeof(int8_t) * 2;
        break;
    case AUDIO_U8:
        s_audioFormat.type = ADLMIDI_SampleType_U8;
        s_audioFormat.containerSize = sizeof(uint8_t);
        s_audioFormat.sampleOffset = sizeof(uint8_t) * 2;
        break;
    case AUDIO_S16:
        s_audioFormat.type = ADLMIDI_SampleType_S16;
        s_audioFormat.containerSize = sizeof(int16_t);
        s_audioFormat.sampleOffset = sizeof(int16_t) * 2;
        break;
    case AUDIO_U16:
        s_audioFormat.type = ADLMIDI_SampleType_U16;
        s_audioFormat.containerSize = sizeof(uint16_t);
        s_audioFormat.sampleOffset = sizeof(uint16_t) * 2;
        break;
    case AUDIO_S32:
        s_audioFormat.type = ADLMIDI_SampleType_S32;
        s_audioFormat.containerSize = sizeof(int32_t);
        s_audioFormat.sampleOffset = sizeof(int32_t) * 2;
        break;
    case AUDIO_F32:
        s_audioFormat.type = ADLMIDI_SampleType_F32;
        s_audioFormat.containerSize = sizeof(float);
        s_audioFormat.sampleOffset = sizeof(float) * 2;
        break;
    }
}

/*!
 * Destroy the audio system.
 * \return True if ok.
 */
bool SdlMixerAudio::quit(void) {
    if ( initialized_ )
    {
        // Detach and wait for the running callback before releasing its player.
        Mix_HookMusic( nullptr, nullptr );
        Mix_HaltChannel(-1);
        Mix_UnregisterEffect( MIX_CHANNEL_POST, silenceUnfocusedOutput );
        Mix_CloseAudio();
    }
    std::lock_guard<std::mutex> lock( musicMutex );
    is_playing = 0;
    if ( pMidiPlayer )
    {
        adl_close( pMidiPlayer );
    }
    pMidiPlayer = nullptr;
    initialized_ = false;
    fs_utl::AudioTelemetry::instance( ).setAvailable( false );
    return true;
}

/*!
 * Sets the music volume.
 * \param volume The volume level. If greater than the maximum
 * volume, then the maximum is set.
 */
void SdlMixerAudio::setMusicVolume(int volume)
{
    if (initialized_) {
        Mix_VolumeMusic(volume);
    }
}

/*!
 * Returns the music volume.
 * \return -1 if the system has not been initialized.
 */
int SdlMixerAudio::getMusicVolume() {
    if (initialized_) {
        // Using -1 as argument does not change
        // the volume but returns its level
        return Mix_VolumeMusic(-1);
    } else {
        return -1;
    }
}

/*!
 * Sets the music volume.
 * \param volume The volume level. If greater than the maximum
 * volume, then the maximum is set.
 * \param channel The channel on which the volume is set. if -1, then it's all channels
 */
void SdlMixerAudio::setSoundVolume(int volume, int channel)
{
    if (initialized_) {
        Mix_Volume(channel, volume);
    }
}

/*!
 * Returns the music volume.
 * \return -1 if the system has not been initialized.
 */
int SdlMixerAudio::getSoundVolume(int channel) {
    if (initialized_) {
        return Mix_Volume(channel, -1);
    } else {
        return -1;
    }
}

void SdlMixerAudio::stopSound(int channel) {
    if (initialized_){
        Mix_HaltChannel(channel);
    }
}

/*!
 * Returns the maximum volume possible
 * \return The maximum for the underneath system.
 */
int SdlMixerAudio::getMaxVolume() {
    return MIX_MAX_VOLUME;
}

/*!
 * Returns an instance of Sound for this implementation of Audio
 * \return Returns an instance of SdlMixerSound.
 */
std::unique_ptr<Sound> SdlMixerAudio::createSound() {
    return std::make_unique<SdlMixerSound>();
}

bool SdlMixerAudio::openFile(std::string path) {
    std::lock_guard<std::mutex> lock( musicMutex );
    is_playing = 0;
    if ( !initialized_ || !pMidiPlayer )
    {
        return false;
    }
    if (adl_openFile(pMidiPlayer, path.c_str()) < 0) {
        FSERR( Log::k_FLG_SND, "SdlMixerAudio", "openFile",
               ("Couldn't open music file: %s", adl_errorInfo( pMidiPlayer )) );
        return false;
    }
    return true;
}

void SdlMixerAudio::playMusic(int songNb, bool loop) {
    std::lock_guard<std::mutex> lock( musicMutex );
    if ( !initialized_ || !pMidiPlayer )
    {
        return;
    }
    is_playing = 0;
    adl_setLoopEnabled(pMidiPlayer, loop ? 1 : 0);
    adl_selectSongNum(pMidiPlayer, songNb);
    is_playing = 1;
}

void SdlMixerAudio::pauseMusic() {
    std::lock_guard<std::mutex> lock( musicMutex );
    is_playing = 0;
}

void SdlMixerAudio::resumeMusic() {
    std::lock_guard<std::mutex> lock( musicMutex );
    if ( initialized_ && pMidiPlayer )
    {
        is_playing = 1;
    }
}

void SdlMixerAudio::stopMusic() {
    std::lock_guard<std::mutex> lock( musicMutex );
    is_playing = 0;
}

}
