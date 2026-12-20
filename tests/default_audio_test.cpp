#include "fs-engine/sound/audio.h"

// Run the default audio regression checks.
int main( )
{
    fs_eng::DefaultAudio audio;
    if ( !audio.init( fs_eng::Audio::FRQ_22050, fs_eng::Audio::FMT_DEFAULT, fs_eng::Audio::STEREO, 1024 ) )
    {
        return 1;
    }
    if ( !audio.isInitialized( ) || !audio.openFile( "unused.xmi" ) )
    {
        return 2;
    }
    audio.playMusic( 0, true );
    audio.pauseMusic( );
    audio.resumeMusic( );
    audio.stopMusic( );
    audio.stopSound( -1 );
    if ( !audio.createSound( ) || !audio.quit( ) )
    {
        return 3;
    }
    return 0;
}
