#!/usr/bin/env bash
# mayhem/build.sh — build OpenLara's fuzz harnesses and its functional oracle.
#
# OpenLara has no build system: each platform main.cpp includes src/game.h (a header-only engine)
# and links three bundled C libraries (stb_vorbis, minimp3, tinf). The harnesses do the same with
# -D__SDL3__, which selects the software rasterizer (_GAPI_SW) so the engine runs headless with no
# SDL/GL/X11 (none of those headers is even included). Upstream's flags: -std=c++11 -fno-exceptions
# -fno-rtti -I src (src/platform/nix/build.sh).
set -euo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH
: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
export SANITIZER_FLAGS DEBUG_FLAGS CC CXX LIB_FUZZING_ENGINE MAYHEM_JOBS COVERAGE_FLAGS

cd "$SRC"
OBJ="$SRC/mayhem/obj"          # gitignored (mayhem/.gitignore)
mkdir -p "$OBJ/fuzz" "$OBJ/test"

CXXSTD="-std=c++11 -fno-exceptions -fno-rtti -w -D__SDL3__ -I$SRC/src"
# fuzz_level_parser is built for the default Linux renderer (_GAPI_GL, no -D__SDL3__): the software
# renderer's level loader refuses everything but TR1 PC. It needs the GL/X11 headers and libGL
# (libgl-dev, libx11-dev from the Dockerfile) but never opens a display or GL context.
CXXSTD_GL="-std=c++11 -fno-exceptions -fno-rtti -w -I$SRC/src"
LIBS_C="src/libs/stb_vorbis/stb_vorbis.c src/libs/tinf/tinflate.c"
LIBS_CXX="src/libs/minimp3/minimp3.cpp"
HARNESSES="fuzz_level fuzz_sound fuzz_video fuzz_texture"

# 1) the bundled libraries, sanitized (they parse the input too: OGG, MP3, zlib in PNG). Two object
#    sets: with SanCov for the libFuzzer binaries, without for the -standalone reproducers (which
#    must also link when SANITIZER_FLAGS is empty).
# UBSan relaxation: -fno-sanitize=null,object-size only. Upstream computes member offsets as
# &((Core::Settings*)0)->field (OFFSETOF in src/utils.h, used by SETTINGS() in src/inventory.h),
# which UBSan reports as "member access within null pointer" during static initialization, before
# any input is read; at -O1 both the null and the object-size checks emit that report. A real null
# dereference still faults (SEGV) and out-of-bounds accesses are still caught by ASan; every other
# UBSan check stays on and halting.
# Also -fno-sanitize=enum: TR::Level allocates MAX_RESERVED_ENTITIES spare entities past the file's
# own (src/format.h, `new Entity[entitiesCount]`) and never sets their `type`, yet
# Level::Level -> initModelIndices() (format.h:5056) reads `type` for every entity. UBSan's enum
# check reports that uninitialized load on EVERY valid level, so without this fuzz_level could never
# get past the level constructor.
FLAGS="$SANITIZER_FLAGS $DEBUG_FLAGS -O1"
case "$SANITIZER_FLAGS" in *undefined*) FLAGS="$FLAGS -fno-sanitize=null,object-size,enum" ;; esac
build_libs() {  # <dir> <extra flags>
  local d="$1" x="$2" f
  for f in $LIBS_C; do $CC $FLAGS $x -w -c "$f" -o "$d/$(basename "$f" .c).o"; done
  # minimp3's one-time table setup (mp3_decode_init, run from Sound::init() at start-up, before any
  # input) shifts by a negative amount (build_table) and casts an out-of-range float to unsigned;
  # -fno-sanitize=shift,float-cast-overflow on this one bundled third-party file only.
  for f in $LIBS_CXX; do $CXX $FLAGS $x -fno-sanitize=shift,float-cast-overflow $CXXSTD -c "$f" -o "$d/$(basename "$f" .cpp).o"; done
  $CXX $FLAGS -c mayhem/lsan_off.cc -o "$d/lsan_off.o"
}
mkdir -p "$OBJ/fuzz/lib" "$OBJ/sa/lib"
build_libs "$OBJ/fuzz/lib" "-fsanitize=fuzzer-no-link"
build_libs "$OBJ/sa/lib" ""
$CC $FLAGS -c "$STANDALONE_FUZZ_MAIN" -o "$OBJ/sa/standalone_main.o"

# 2) each harness is one translation unit holding the whole engine (~30 s to compile each)
build_one() {  # <harness> <c++ flags> <extra libs>
  local h="$1" cxx="$2" libs="$3"
  $CXX $FLAGS $cxx -fsanitize=fuzzer-no-link -c "mayhem/harnesses/$h.cpp" -o "$OBJ/fuzz/$h.o"
  $CXX $FLAGS $LIB_FUZZING_ENGINE "$OBJ/fuzz/$h.o" "$OBJ"/fuzz/lib/*.o $libs -lpthread -lm -o "/mayhem/$h"
  $CXX $FLAGS $cxx -c "mayhem/harnesses/$h.cpp" -o "$OBJ/sa/$h.o"
  $CXX $FLAGS "$OBJ/sa/standalone_main.o" "$OBJ/sa/$h.o" "$OBJ"/sa/lib/*.o $libs -lpthread -lm -o "/mayhem/$h-standalone"
}
pids=""
for h in $HARNESSES; do build_one "$h" "$CXXSTD" "" & pids="$pids $!"; done
build_one fuzz_level_parser "$CXXSTD_GL" "-lGL -lX11" & pids="$pids $!"
for p in $pids; do wait "$p"; done

# 3) the functional oracle, with normal flags: mayhem/tests/ol_selftest.cpp drives the same engine
#    entry points (image and sound decoders) on known inputs and checks the decoded values.
TFLAGS="-O1 $COVERAGE_FLAGS"
TOBJS=""
for f in $LIBS_C; do o="$OBJ/test/$(basename "$f" .c).o"; $CC $TFLAGS -w -c "$f" -o "$o"; TOBJS="$TOBJS $o"; done
for f in $LIBS_CXX; do o="$OBJ/test/$(basename "$f" .cpp).o"; $CXX $TFLAGS $CXXSTD -c "$f" -o "$o"; TOBJS="$TOBJS $o"; done
$CXX $TFLAGS $CXXSTD mayhem/tests/ol_selftest.cpp $TOBJS -lpthread -lm -o "$OBJ/ol_selftest"
