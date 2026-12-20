#include "fs-engine/sound/voc.h"
using fs_utl::READ_LE_UINT16;
namespace fs_eng
{

namespace
{

// Write the integer in little-endian byte order.
void writeLE( std::vector<uint8>& data, size_t offset, uint32_t value, int bytes )
{
    for ( int i = 0; i < bytes; ++i )
    {
        data[offset + i] = (value >> (8*i)) & 255;
    }
}
}

// Wrap decoded VOC samples in a WAV stream for playback.
bool convertVocToWav( const uint8* data, size_t size, std::vector<uint8>& wav )
{
    wav.clear( );
    if ( !data || size < 26 || memcmp( data, "Creative Voice File\x1a", 20 ) != 0 )
    {
        return false;
    }
    size_t offset = READ_LE_UINT16( data + 20 );
    if ( offset < 26 || offset >= size )
    {
        return false;
    }

    std::vector<uint8> pcm;
    uint32_t rate = 0;
    bool loop = false;
    bool terminated = false;
    // Bound allocations for invalid input; original samples are much smaller.
    const size_t maxPcmSize = 16 * 1024 * 1024;
    while ( offset < size )
    {
        uint8 type = data[offset++];
        if ( type == 0 )
        {
            terminated = true;
            break;
        }
        if ( size - offset < 3 )
        {
            return false;
        }
        size_t length = data[offset] | (data[offset + 1] << 8) | (data[offset + 2] << 16);
        offset += 3;
        if ( length > size - offset )
        {
            return false;
        }
        const uint8* block = data + offset;
        offset += length;
        switch ( type )
        {
            case 1:
            { // Unsigned 8-bit mono PCM, preceded by time constant and codec.
                if ( length < 2 || block[1] != 0 )
                {
                    return false;
                }
                uint32_t blockRate = 1000000 / (256 - block[0]);
                if ( rate && rate != blockRate )
                {
                    return false;
                }
                rate = blockRate;
                block += 2;
                length -= 2;
                break;
            }
            case 2: // Continuation of the preceding PCM block.
                if ( !rate )
                {
                    return false;
                }
                break;
            case 6: // Repeat start; the game controls playback repetition.
                if ( length != 2 || loop )
                {
                    return false;
                }
                loop = true;
                continue;
            case 7: // Repeat end.
                if ( length != 0 || !loop )
                {
                    return false;
                }
                loop = false;
                continue;
            default:
                return false; // Never pass an unsupported VOC to the old decoder.
        }
        if ( length > maxPcmSize - pcm.size( ) )
        {
            return false;
        }
        pcm.insert( pcm.end( ), block, block + length );
    }
    if ( !terminated || loop || !rate || pcm.empty( ) )
    {
        return false;
    }

    wav.resize( 44 + pcm.size( ) + (pcm.size( ) & 1), 0 ); // RIFF chunks are word aligned.
    memcpy( wav.data( ), "RIFF", 4 );
    writeLE( wav, 4, static_cast<uint32_t>( wav.size( ) - 8 ), 4 );
    memcpy( wav.data( ) + 8, "WAVEfmt ", 8 );
    writeLE( wav, 16, 16, 4 );
    writeLE( wav, 20, 1, 2 ); // PCM
    writeLE( wav, 22, 1, 2 ); // mono
    writeLE( wav, 24, rate, 4 );
    writeLE( wav, 28, rate, 4 ); // bytes per second
    writeLE( wav, 32, 1, 2 );    // block alignment
    writeLE( wav, 34, 8, 2 );
    memcpy( wav.data( ) + 36, "data", 4 );
    writeLE( wav, 40, static_cast<uint32_t>( pcm.size( ) ), 4 );
    memcpy( wav.data( ) + 44, pcm.data( ), pcm.size( ) );
    return true;
}

}
