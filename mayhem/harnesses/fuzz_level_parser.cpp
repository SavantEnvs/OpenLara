// Fuzz OpenLara's level-file parser for every supported game version: TR::Level(Stream&)
// (src/format.h) detects the format from the magic (TR1 PC/PSX/Saturn, TR2 PC, TR3 PC/PSX,
// TR4 PC with zlib chunks via tinf) and reads rooms, meshes, animations, models, boxes, sound
// maps and textures. The software-renderer build used by the other targets accepts TR1 PC
// only, so this target is built for the default Linux renderer (_GAPI_GL), as upstream's
// desktop Linux build is. Only the parser runs: no window or GL context is ever created.
#include <stdint.h>
#include <string.h>
#include "game.h"
#include "ol_tmpfile.h"

int osGetTimeMS() { static int t = 0; return t += 33; }
void osJoyVibrate(int, float, float) {}
bool osJoyReady(int) { return false; }
const char *osFixFileName(const char *fileName) { return fileName; }  // nix main.cpp resolves case; identity here

extern "C" int LLVMFuzzerInitialize(int *, char ***) {
    strcpy(cacheDir, "/nonexistent-openlara-fuzz/");
    strcpy(saveDir, "/nonexistent-openlara-fuzz/");
    contentDir[0] = 0;
#ifdef USE_INFLATE
    tinf_init();
#endif
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (size > (1 << 24)) return -1;
    FuzzTmpFile tmp(data, size, ".PHD");  // the version comes from the magic and the file size
    if (!tmp.ok) return 0;

    Stream s(tmp.path);
    TR::Level *level = new TR::Level(s);
    delete level;
    return 0;
}
