// Fuzz OpenLara's FMV decoders: Video(Stream*) picks by magic ('FILM' -> Saturn Cinepak,
// 'ARMo' -> PC Escape/RPL with IMA audio, else PSX STR sectors with MDEC VLC/IDCT and XA ADPCM),
// then Video::update() decodes frames and Sound::fill() pulls the movie's audio track.
#include "ol_common.h"

extern "C" int LLVMFuzzerInitialize(int *, char ***) {
    fuzz_platform_init();
    fuzz_core_init();
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (size > (1 << 22)) return -1;
    // Video() starts by reading a 4-byte magic, and the STR decoder rejects a stream with nothing
    // in it ("Can't load STR format", ASSERT(false) in src/video.h) without setting up its frame
    // size: a movie file holds at least its magic.
    if (size < 4) return -1;
    FuzzTmpFile tmp(data, size, ".FMV");  // the decoder is chosen by magic
    if (!tmp.ok) return 0;

    static Sound::Frame frames[1024];
    // LVL_CUSTOM has no video track of its own, so the decoder's audio goes to the mixer
    Video *v = new Video(new Stream(tmp.path), TR::LVL_CUSTOM);
    Core::deltaTime = 1.0f / 30.0f;
    for (int i = 0; i < 30 && v->isPlaying; i++) {
        v->update();
        Sound::fill(frames, 1024);
    }
    delete v;
    Sound::stopAll();

    return 0;
}
