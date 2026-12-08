// The engine reads level, music, video and image files from disk through Stream(path), whose
// buffered file reader is what bounds its reads; a Stream over a memory buffer trusts every length
// it is given. To feed inputs the way the game reads them, each input is written to a scratch file
// in $TMPDIR (default /tmp) with the extension the engine dispatches on, opened by name, and
// removed afterwards.
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

struct FuzzTmpFile {
    char path[256];
    bool ok;
    FuzzTmpFile(const uint8_t *data, size_t size, const char *suffix) : ok(false) {
        const char *dir = getenv("TMPDIR");
        if (!dir || !*dir) dir = "/tmp";
        snprintf(path, sizeof(path), "%s/olfuzz-XXXXXX%s", dir, suffix);
        int fd = mkstemps(path, (int)strlen(suffix));
        if (fd < 0) return;
        size_t off = 0;
        while (off < size) {
            ssize_t n = write(fd, data + off, size - off);
            if (n <= 0) break;
            off += (size_t)n;
        }
        close(fd);
        ok = off == size;
    }
    ~FuzzTmpFile() { unlink(path); }
};
