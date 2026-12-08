// Fuzz the whole OpenLara engine on a level file, the path `OpenLara <level>` takes:
// Game::init -> TR::Level parser (src/format.h) -> Level construction (level.h, mesh.h, enemies,
// lara, UI/lang glyphs) -> Game::update()/Game::render() frames on the software rasterizer.
// The software renderer accepts TR1 PC levels (magic 0x20). Each input runs a fresh game and
// Game::deinit() tears it down, as the engine does when it exits.
#include "ol_common.h"

static bool platform_ready = false;

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (size > (1 << 24)) return -1;
    // Precondition from the engine's own contract: TR::Level (src/format.h) ASSERTs on a file whose
    // format it does not recognise, and in a _GAPI_SW build on anything but a TR1 PC level, then
    // returns an empty level that Level() is not written to handle. The version comes from the
    // retail file-size table (TR::getLevelID) or else the magic at offset 0 (or 4), as there.
    {
        TR::Version ver = TR::VER_UNKNOWN;
        bool demo;
        TR::getLevelID((int)size, "FUZZ.PHD", ver, demo);
        uint32 m0 = size >= 4 ? data[0] | data[1] << 8 | data[2] << 16 | (uint32)data[3] << 24 : 0;
        uint32 m4 = size >= 8 ? data[4] | data[5] << 8 | data[6] << 16 | (uint32)data[7] << 24 : 0;
        bool tr1pc = (ver == TR::VER_UNKNOWN || ver == TR::VER_TR1_PC) && (m0 == 0x20 || m4 == 0x20);
        if (!tr1pc) return -1;
    }
    if (!platform_ready) { fuzz_platform_init(); platform_ready = true; }

    FuzzTmpFile tmp(data, size, ".PHD");
    if (!tmp.ok) return 0;

    // Level() (src/level.h) asserts that a playable level holds a Lara entity and dereferences
    // players[0] unchecked; only the title level (picked by file name, TR::getLevelID) runs without
    // one. So a level with no Lara is opened the way the engine opens a title: as TITLE.PHD, which
    // renders the rooms behind the title inventory instead of starting gameplay.
    // The title, in turn, opens the option ring (Inventory::reset adds the passport, detail, sound
    // and controls items, each only if the level has its model) and Inventory::renderUI indexes
    // items[0] without checking that the ring is non-empty: a level with neither Lara nor any
    // option-ring model is not one the engine can open at all: for it only the parse above runs.
    bool hasLara = false, hasRing = false;
    {
        Stream probe(tmp.path);
        TR::Level lvl(probe);
        for (int i = 0; i < lvl.entitiesBaseCount && !hasLara; i++)
            hasLara = lvl.entities[i].isLara();
        const TR::Level::Extra::Inventory &inv = lvl.extra.inv;
        hasRing = inv.passport != -1 || inv.detail != -1 || inv.sound != -1 || inv.controls != -1;
    }
    if (!hasLara && !hasRing) return 0;
    char titleDir[256], titlePath[300];
    titlePath[0] = 0;
    if (!hasLara) {
        const char *dir = getenv("TMPDIR");
        snprintf(titleDir, sizeof(titleDir), "%s/olfuzz-XXXXXX", (dir && *dir) ? dir : "/tmp");
        if (!mkdtemp(titleDir)) return 0;
        snprintf(titlePath, sizeof(titlePath), "%s/TITLE.PHD", titleDir);
        if (rename(tmp.path, titlePath) != 0) { rmdir(titleDir); return 0; }
    }
    const char *levelPath = hasLara ? tmp.path : titlePath;

    // Game::init(const char*), then Game::init(Stream*) with fuzz_core_init()
    // standing in for Core::init() (see ol_common.h)
    TR::isGameEnded = false;
    inventory = new Inventory();
    loadSlot        = -1;
    Game::nextLevel = NULL;
    shaderCache     = NULL;
    Game::level     = NULL;
    memset(Game::cheatSeq, 0, sizeof(Game::cheatSeq));
    fuzz_core_init();
    Sound::callback = Game::stopChannel;
    Core::settings.version = SETTINGS_READING;
    // the settings file never exists (ol_common.h), so loadSettings(NULL, lvl) starts the level
    Stream::cacheRead("settings", loadSettings, new Stream(levelPath));
    readSlots();

    for (int i = 0; i < 30 && !Core::isQuit && Game::level; i++) {
        if (Game::update()) Game::render();
    }

    Game::deinit();
    if (!hasLara) { unlink(titlePath); rmdir(titleDir); }
    return 0;
}
