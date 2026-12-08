// Known-answer tests for OpenLara's data decoders (OpenLara ships no test suite). Each check feeds
// a known input through the same engine entry point a fuzz target uses and compares the decoded
// result with values recorded from upstream: image size + FNV-1a of the decoded pixels for the
// glyph sheets the game ships (src/lang), and mixer output for synthetic PCM WAVs.
// Prints "PASS <name>" / "FAIL <name> ..." per check; run with "dump" to print the actual values.
#include "../harnesses/ol_common.h"

static bool dump = false;
static int failures = 0;

static uint32 fnv(const void *p, size_t n) {
    const uint8 *b = (const uint8*)p;
    uint32 h = 2166136261u;
    for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 16777619u; }
    return h;
}

static void check(const char *name, uint32 got, uint32 want) {
    if (dump) { printf("VALUE %s 0x%08x\n", name, got); return; }
    if (got == want) printf("PASS %s\n", name);
    else { printf("FAIL %s got=0x%08x want=0x%08x\n", name, got, want); failures++; }
}

static char *readFile(const char *path, int &size) {
    FILE *f = fopen(path, "rb");
    if (!f) { size = -1; return NULL; }
    fseek(f, 0, SEEK_END); size = (int)ftell(f); fseek(f, 0, SEEK_SET);
    char *d = new char[size];
    size = (int)fread(d, 1, size, f);
    fclose(f);
    return d;
}

static void imageTest(const char *tag, const char *path, uint32 wantSize, uint32 wantPixels) {
    int size;
    char *d = readFile(path, size);
    if (!d) { printf("FAIL %s missing %s\n", tag, path); failures++; return; }
    Stream s(path, d, size);
    Texture *t = Texture::Load(s);
    char n[64];
    snprintf(n, sizeof n, "%s_size", tag);
    check(n, (t->origWidth << 16) | t->origHeight, wantSize);
    snprintf(n, sizeof n, "%s_pixels", tag);
    check(n, fnv(t->memory, t->width * t->height * 4), wantPixels);
    delete t;
    delete[] d;
}

// mono 16-bit PCM RIFF/WAV with a square wave of the given amplitude
static char *makeWav(int rate, int samples, int16 amp, int &size) {
    size = 44 + samples * 2;
    char *w = new char[size];
    uint8 *p = (uint8*)w;
    #define LE32(o, v) do { uint32 _v = (v); p[o] = _v; p[o+1] = _v >> 8; p[o+2] = _v >> 16; p[o+3] = _v >> 24; } while (0)
    #define LE16(o, v) do { uint32 _v = (v); p[o] = _v; p[o+1] = _v >> 8; } while (0)
    memcpy(p, "RIFF", 4); LE32(4, size - 8); memcpy(p + 8, "WAVE", 4);
    memcpy(p + 12, "fmt ", 4); LE32(16, 16); LE16(20, 1); LE16(22, 1);
    LE32(24, rate); LE32(28, rate * 2); LE16(32, 2); LE16(34, 16);
    memcpy(p + 36, "data", 4); LE32(40, samples * 2);
    for (int i = 0; i < samples; i++) {
        int16 v = ((i / 50) & 1) ? amp : (int16)-amp;
        LE16(44 + i * 2, (uint16)v);
    }
    return w;
}

static void soundTest(const char *tag, int16 amp, uint32 wantMix) {
    int size;
    char *w = makeWav(44100, 44100 / 4, amp, size);
    static Sound::Frame frames[1024];
    Sound::Sample *s = Sound::play(new Stream("test.wav", w, size), NULL, 1.0f, 1.0f);
    uint32 h = 2166136261u;
    long energy = 0;
    for (int i = 0; i < 8 && s; i++) {
        memset(frames, 0, sizeof(frames));
        Sound::fill(frames, 1024);
        h ^= fnv(frames, sizeof(frames)); h *= 16777619u;
        for (int j = 0; j < 1024; j++) energy += abs(frames[j].L) + abs(frames[j].R);
    }
    Sound::stopAll();
    delete[] w;
    char n[64];
    snprintf(n, sizeof n, "%s_mix", tag);
    check(n, h, wantMix);
    snprintf(n, sizeof n, "%s_audible", tag);
    check(n, energy > 0, amp != 0);
}

int main(int argc, char **argv) {
    dump = argc > 1 && !strcmp(argv[1], "dump");
    fuzz_platform_init();
    fuzz_core_init();
    imageTest("png_glyph_ru", "src/lang/glyph_ru.png", 0x01000030, 0xf31cb3ea);
    imageTest("bmp_glyph_ko", "src/lang/glyph_ko.bmp", 0x01000200, 0xb482c9d8);
    imageTest("bmp_glyph_gr", "src/lang/glyph_gr.bmp", 0x01000040, 0xdd81ab68);
    soundTest("wav_square", 8000, 0x0b94f5b8);
    soundTest("wav_silence", 0, 0x0d113eed);
    printf("DONE failures=%d\n", failures);
    return failures ? 1 : 0;
}
