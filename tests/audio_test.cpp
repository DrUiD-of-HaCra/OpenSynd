#include "fs-engine/sound/voc.h"
#include "fs-engine/sound/soundmanager.h"
#include "mixer/sdlmixeraudio.h"
#include "mixer/sdlmixersound.h"
#include "fs-engine/enginecommon.h"

#include "fs-utils/io/file.h"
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

namespace {
void check(bool ok, const char *message) {
    if (!ok) { fprintf(stderr, "FAIL: %s\n", message); exit(1); }
}
std::vector<uint8> sample() {
    std::vector<uint8> data(26, 0);
    memcpy(data.data(), "Creative Voice File\x1a", 20);
    data[20] = 26;
    // Type 1, three PCM bytes at 10 kHz, then terminator.
    const uint8 block[] = {1, 5, 0, 0, 156, 0, 0, 128, 255, 0};
    data.insert(data.end(), block, block + sizeof(block));
    return data;
}
class TestSounds : public SoundManager {
public:
    explicit TestSounds(Audio *audio) { audio_ = audio; }
    void loadAll() { loadSounds(SAMPLES_GAME); loadSounds(SAMPLES_INTRO); }
    void loadSynthetic() { loadSounds("synthetic.tab", "synthetic.dat", sounds_); }
};
std::atomic<unsigned> audibleBytes(0);
void SDLCALL observeAudio(void *, Uint8 *stream, int len) {
    unsigned count = 0;
    for (int i = 0; i < len; ++i) if (stream[i]) ++count;
    audibleBytes.fetch_add(count);
}
}

int main(int argc, char **argv) {
    std::vector<uint8> voc = sample(), wav;
    check(convertVocToWav(voc.data(), voc.size(), wav), "valid VOC");
    check(wav.size() == 48 && READ_LE_UINT32(wav.data() + 24) == 10000 &&
          READ_LE_UINT32(wav.data() + 40) == 3 && wav.back() == 0,
          "PCM size and sample rate preserved");
    check(memcmp(wav.data() + 44, voc.data() + 32, 3) == 0, "PCM bytes preserved");
    for (size_t n = 0; n < voc.size(); ++n) {
        check(!convertVocToWav(voc.data(), n, wav), "every truncated prefix rejected");
        check(wav.empty(), "failed conversion publishes no partial WAV");
    }
    check(!convertVocToWav(NULL, 26, wav), "null input rejected");
    std::vector<uint8> bad = voc;
    bad[20] = 255;
    check(!convertVocToWav(bad.data(), bad.size(), wav), "bad header offset");
    bad = voc; bad[27] = 255;
    check(!convertVocToWav(bad.data(), bad.size(), wav), "block overrun");
    bad = voc; bad[31] = 1;
    check(!convertVocToWav(bad.data(), bad.size(), wav), "compressed VOC rejected");
    bad = voc; bad[26] = 9;
    check(!convertVocToWav(bad.data(), bad.size(), wav), "unsupported block rejected");
    std::vector<uint8> loop = voc;
    const uint8 start[] = {6, 2, 0, 0, 99, 0};
    const uint8 end[] = {7, 0, 0, 0};
    loop.insert(loop.begin() + 26, start, start + sizeof(start));
    loop.insert(loop.end() - 1, end, end + sizeof(end));
    check(convertVocToWav(loop.data(), loop.size(), wav) && wav.size() == 48,
          "VOC loop markers do not duplicate game-controlled audio");
    loop.erase(loop.end() - 5, loop.end() - 1);
    check(!convertVocToWav(loop.data(), loop.size(), wav), "unclosed repeat rejected");
    bad = voc;
    const uint8 continuation[] = {2, 1, 0, 0, 42};
    bad.insert(bad.end() - 1, continuation, continuation + sizeof(continuation));
    check(convertVocToWav(bad.data(), bad.size(), wav) && wav.size() == 48 && wav.back() == 42,
          "PCM continuation preserved");

    SdlMixerAudio audio;
    check(audio.init(), "SDL2 mixer initialization");
    {
        SdlMixerSound truncated;
        check(!truncated.loadSound(voc.data(), 4), "truncated VOC cannot enter old decoder");
        SoundManager muted;
        muted.initialize(nullptr, true, true);
        check(muted.getNumberOfGameSounds() == 0, "no-sound mode skips resources");
    }
    {
        auto folder = std::filesystem::current_path() / "audio-test-data";
        std::filesystem::create_directories(folder);
        File::setOriginalDataFolder(folder.string());
        TestSounds invalid(&audio);
        std::vector<uint8> tab(64, 0), data(200, 0);
        auto reject = [&](size_t tabSize, uint8 sampleSize) {
            tab[58] = sampleSize;
            { std::ofstream f(folder / "synthetic.tab", std::ios::binary); f.write(reinterpret_cast<char*>(tab.data()), tabSize); }
            { std::ofstream f(folder / "synthetic.dat", std::ios::binary); f.write(reinterpret_cast<char*>(data.data()), data.size()); }
            bool rejected = false;
            try { invalid.loadSynthetic(); } catch (const InitializationFailedException &) { rejected = true; }
            check(rejected && invalid.getNumberOfGameSounds() == 0, "invalid bank rejected without empty sound index");
        };
        reject(64, 201); // sample beyond DAT
        reject(61, 200); // short TAB
        reject(64, 200); // decoder failure
        std::filesystem::remove(folder / "synthetic.tab");
        std::filesystem::remove(folder / "synthetic.dat");
        std::filesystem::remove(folder);
    }
    if (argc > 1) {
        File::setOriginalDataFolder(argv[1]);
        TestSounds sounds(&audio);
        sounds.loadAll();
        check(sounds.getNumberOfGameSounds() == 33 && sounds.getNumberOfIntroSounds() == 34,
              "all 67 original VOC samples decoded on SDL2");
        Mix_SetPostMix(observeAudio, nullptr);
        const size_t selected[] = {EXPLOSION, SPEECH_SELECTED, MENU_UP};
        for (auto effect : selected) {
            audibleBytes.store(0);
            sounds.play(effect);
            SDL_Delay(250);
            Mix_HaltChannel(-1);
            check(audibleBytes.load() > 0, "effect/speech/menu output");
        }
        const char *musicFiles[] = {"INTRO.XMI", "SYNGAME.XMI"};
        for (auto musicFile : musicFiles) {
            check(audio.openFile((std::filesystem::path(argv[1]) / musicFile).string()), "original XMI loads");
            audibleBytes.store(0);
            audio.playMusic(0, false);
            SDL_Delay(2000);
            check(audibleBytes.load() > 0, "ADLMIDI XMI music emits non-silent PCM");
            audio.stopMusic();
        }
        Mix_SetPostMix(nullptr, nullptr);
        puts("PASS: 67 VOC samples, RNC bank, effect/speech/menu output and original XMI music");
    }
    audio.quit();
    SDL_Quit();
    puts("PASS: SDL2 audio regression tests");
    return 0;
}
