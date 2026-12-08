// Shared setup for the OpenLara fuzz harnesses (headless software renderer build).
//
// OpenLara is a header-only "unity build": a platform main.cpp includes game.h and supplies a few
// os* callbacks. Built with -D__SDL3__, core.h selects the software rasterizer (_GAPI_SW), so the
// engine needs no window, GL, X11 or audio device. This header plays the platform's part.
//
// fuzz_core_init() mirrors Core::init() (src/core.h) for this configuration with one difference:
// upstream builds the 8x8 dither texture from a 64-byte stack array, but the software backend's
// Texture::update() (src/gapi/sw.h) always copies width*height*4 = 256 bytes. That stack overread
// fires on every start-up, before any input is read, and would make every target crash on its
// first execution. Here the same 64 dither values are handed over in a 256-byte buffer. Everything
// else Core::init() does for a Linux software build is done in the same order.
#pragma once
#include <stdint.h>
#include <string.h>
#include "game.h"
#include "ol_tmpfile.h"

int osGetTimeMS() { static int t = 0; return t += 33; }  // deterministic 30 fps clock
void osJoyVibrate(int, float, float) {}
bool osJoyReady(int) { return false; }

static uint32 fuzz_framebuffer[320 * 240];

// cacheDir/saveDir point at a directory that does not exist, so settings, save slots and cache
// reads always miss and writes always fail: no input can leave state on disk for the next one.
static void fuzz_platform_init() {
    strcpy(cacheDir, "/nonexistent-openlara-fuzz/");
    strcpy(saveDir, "/nonexistent-openlara-fuzz/");
    contentDir[0] = 0;
    Core::width  = 320;
    Core::height = 240;
    GAPI::swColor = (GAPI::ColorSW*)fuzz_framebuffer;
    GAPI::resize();
}

static void fuzz_core_init() {
    using namespace Core;
    x = y = 0;
    eyeTex[0] = eyeTex[1] = NULL;
    lightStackCount = 0;

    memset(&support, 0, sizeof(support));
    support.texMinSize  = 1;
    support.texMaxLevel = true;
    support.derivatives = true;

#ifdef USE_INFLATE
    tinf_init();
#endif
    isQuit = false;

    Input::init();
    Sound::init();
    NAPI::init();
    GAPI::init();

    defaultTarget = NULL;
    for (int i = 0; i < MAX_LIGHTS; i++) {
        lightPos[i]   = vec3(0.0);
        lightColor[i] = vec4(0, 0, 0, 1);
    }
    eye = 0.0f;

    {
        int size = SQR(support.texMinSize) * 6;
        uint32 *data = new uint32[size];
        memset(data, 0xFF, size * sizeof(data[0]));
        whiteTex  = new Texture(support.texMinSize, support.texMinSize, 1, FMT_RGBA, OPT_NEAREST, data);
        whiteCube = new Texture(support.texMinSize, support.texMinSize, 1, FMT_RGBA, OPT_CUBEMAP, data);
        memset(data, 0x00, size * sizeof(data[0]));
        blackTex  = new Texture(support.texMinSize, support.texMinSize, 1, FMT_RGBA, OPT_NEAREST, data);
        delete[] data;
    }

    {
        static const uint8 dither[64] = {
            0x00, 0x7F, 0x1F, 0x9F, 0x07, 0x87, 0x27, 0xA7,
            0xBF, 0x3F, 0xDF, 0x5F, 0xC7, 0x47, 0xE7, 0x67,
            0x2F, 0xAF, 0x0F, 0x8F, 0x37, 0xB7, 0x17, 0x97,
            0xEF, 0x6F, 0xCF, 0x4F, 0xF7, 0x77, 0xD7, 0x57,
            0x0B, 0x8B, 0x2B, 0xAB, 0x03, 0x83, 0x23, 0xA3,
            0xCB, 0x4B, 0xEB, 0x6B, 0xC3, 0x43, 0xE3, 0x63,
            0x3B, 0xBB, 0x1B, 0x9B, 0x33, 0xB3, 0x13, 0x93,
            0xFB, 0x7B, 0xDB, 0x5B, 0xF3, 0x73, 0xD3, 0x53,
        };
        uint8 ditherData[8 * 8 * 4];
        memset(ditherData, 0, sizeof(ditherData));
        memcpy(ditherData, dither, sizeof(dither));
        ditherTex = new Texture(8, 8, 1, FMT_LUMINANCE, OPT_REPEAT | OPT_NEAREST, ditherData);
    }

    {
        srand(0);  // fixed noise so every run starts from the same state
        uint8 *noiseData = new uint8[SQR(NOISE_TEX_SIZE) * 4];
        for (int i = 0; i < SQR(NOISE_TEX_SIZE) * 4; i++)
            noiseData[i] = rand() % 255;
        noiseTex = new Texture(NOISE_TEX_SIZE, NOISE_TEX_SIZE, 1, FMT_RGBA, OPT_REPEAT, noiseData);
        delete[] noiseData;
    }

    perlinTex = NULL;  // only built when support.tex3D, which the software backend lacks

    settings.version = SETTINGS_VERSION;
    settings.detail.setFilter  (Core::Settings::HIGH);
    settings.detail.setLighting(Core::Settings::HIGH);
    settings.detail.setShadows (Core::Settings::HIGH);
    settings.detail.setWater   (Core::Settings::HIGH);
    settings.detail.simple       = false;
    settings.detail.vsync        = true;
    settings.detail.stereo       = Settings::STEREO_OFF;
    settings.detail.scale        = Settings::SCALE_100;
    settings.audio.music         = SND_MAX_VOLUME;
    settings.audio.sound         = SND_MAX_VOLUME;
    settings.audio.reverb        = true;
    settings.audio.subtitles     = true;
    settings.audio.language      = defLang;
    for (int p = 0; p < 2; p++) {
        Settings::Controls &ctrl = settings.controls[p];
        ctrl.joyIndex  = p;
        ctrl.vibration = true;
        ctrl.retarget  = true;
        ctrl.multiaim  = true;
    }

    memset(&active, 0, sizeof(active));
    renderState = 0;
    resetTime();
}
