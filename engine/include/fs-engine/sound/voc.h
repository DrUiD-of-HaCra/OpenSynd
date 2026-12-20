#ifndef FREESYND_SOUND_VOC_H
#define FREESYND_SOUND_VOC_H

#include <cstddef>
#include <vector>
#include "fs-utils/common.h"
namespace fs_eng
{

// Convert the unsigned 8-bit mono VOC samples used by Syndicate to PCM WAV.
// Loop markers are metadata: repetition is controlled by Sound::play(loops).
bool convertVocToWav( const uint8* data, size_t size, std::vector<uint8>& wav );

}
#endif
