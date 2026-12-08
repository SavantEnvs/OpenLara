// Fuzz OpenLara's image loaders through Texture::Load(Stream&) (src/texture.h). It dispatches on
// magic (PNG -> own chunk parser + tinf inflate + unfilter, 'BM' -> BMP, else PCX) and on the file
// name (*.RAW -> RNC ProPack decompressor, *.BIN -> PSX BIN). The name is part of the input the
// engine sees, so the first input byte chooses it; the rest is the file content.
#include "ol_common.h"

extern "C" int LLVMFuzzerInitialize(int *, char ***) {
    fuzz_platform_init();
    fuzz_core_init();
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (size < 1 || size > (1 << 22)) return -1;
    // Texture::LoadDATA (src/texture.h) starts by reading a 4-byte magic from every file it is
    // given, so an image file holds at least that much.
    if (size - 1 < 4) return -1;
    static const char *suffixes[] = { ".PNG", ".RAW", ".BIN", ".PCX", ".BMP" };
    FuzzTmpFile tmp(data + 1, size - 1, suffixes[data[0] % 5]);
    if (!tmp.ok) return 0;

    Stream s(tmp.path);
    Texture *t = Texture::Load(s);
    delete t;
    return 0;
}
