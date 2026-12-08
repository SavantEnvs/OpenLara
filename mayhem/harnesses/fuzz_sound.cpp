// Fuzz OpenLara's audio decoders and mixer. Sound::play(Stream*) picks a decoder by magic
// (RIFF/WAV PCM and MS-ADPCM, OGG via stb_vorbis, MP3 via minimp3, Saturn 'SEGA' PCM, else PSX VAG)
// and Sound::fill() pulls decoded, resampled frames of every playing channel through the mixer, as
// the engine's audio thread does while a level plays several sounds and a music track at once.
//
// Input: up to MAX_SOUNDS records, each
//     u16 len (little endian) | u8 flags | u8 pitch | len bytes of sound file
// played together. `flags` are Sound::Flags (PAN, UNIQUE, REPLAY, MUSIC, FLIPPED, UNFLIPPED);
// LOOP is left out because Sample::render replays a looping decoder until it fills the buffer, so
// any looping sound that decodes to nothing spins forever and the target would only find that.
// `pitch` maps to 0.5 .. 1.5 (byte / 256 + 0.5): Level::playSound (src/level.h) plays samples at 1 +- 0.5 * b.pitch
// with b.pitch = byte / 255 (src/format.h), and the mixer sizes its render buffer for that +50%
// (Sound::renderChannels, src/sound.h). Parsing stops at the first
// record whose length is 0 or runs past the end of the input. Each sound file is written to a
// scratch file and opened by name, like a music track.
#include "ol_common.h"

#define MAX_SOUNDS 8

extern "C" int LLVMFuzzerInitialize(int *, char ***) {
    fuzz_platform_init();
    fuzz_core_init();
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (size > (1 << 22)) return -1;  // Stream sizes are int

    static Sound::Frame frames[1024];
    static vec3 positions[MAX_SOUNDS];  // a Sample keeps a pointer to its position
    FuzzTmpFile *files[MAX_SOUNDS];
    int nfiles = 0;
    int played = 0;

    size_t off = 0;
    while (nfiles < MAX_SOUNDS && size - off >= 4) {
        size_t len = data[off] | (data[off + 1] << 8);
        int flags = data[off + 2] & 0x7E;  // every Sound::Flags bit but LOOP (1)
        float pitch = 0.5f + data[off + 3] / 256.0f;  // 128 is exactly 1.0, the mixer's no-pitch path
        off += 4;
        if (len == 0 || len > size - off) break;

        FuzzTmpFile *tmp = new FuzzTmpFile(data + off, len, ".ogg");  // the decoder is chosen by magic
        files[nfiles++] = tmp;
        off += len;
        if (!tmp->ok) break;

        int i = nfiles - 1;
        positions[i] = vec3(float(i * 256), 0.0f, 0.0f);
        // the Sample owns the Stream; UNIQUE/REPLAY records with the same id share a channel
        if (Sound::play(new Stream(tmp->path), (flags & Sound::PAN) ? &positions[i] : NULL, 1.0f, pitch, flags, i & 1))
            played++;
    }

    for (int i = 0; i < 64 && played && Sound::channelsCount; i++)
        Sound::fill(frames, 1024);
    Sound::stopAll();  // deletes every channel, so no input leaves one behind

    for (int i = 0; i < nfiles; i++)
        delete files[i];
    return 0;
}
