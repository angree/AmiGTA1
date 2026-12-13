#!/bin/sh
# Build every host-side tool.
#
#   tools/bin/build_host.sh          release + AddressSanitizer builds
#   tools/bin/build_host.sh release  release only (faster)
#
# Run it from WSL, or let it re-enter WSL itself:
#   wsl sh /mnt/i/GITHUB/Amiga_GTA/tools/bin/build_host.sh
#
# TWO BINARIES, ALWAYS. The ASan build is not optional politeness: the very
# first bug in native/gta_map.c was a heap overrun that could only ever happen
# on the host, because `unsigned long` is 4 bytes on m68k-amigaos and 8 here.
# ASan found it in seconds; on the Amiga it would have been silent corruption.
# Cheaper still, the second lesson from that morning: after fixing it only the
# ASan binary was rebuilt, so the release build kept crashing on stale code.
# Building both, every time, removes that whole class of confusion.
#
# -std=c89 -pedantic on purpose: everything under native/ has to compile with
# bebbo's m68k-amigaos GCC 6.5, which is far stricter about C89 aggregates than
# the host compiler. Catching that here costs nothing; catching it after a
# 20-minute cross-build costs an afternoon.
set -e

# /mnt/i drops out of WSL regularly.
ls /mnt/i/GITHUB >/dev/null 2>&1 || sudo -n mount -t drvfs I: /mnt/i

# THE REPOSITORY ROOT. This script lives in <root>/tools/bin, so it can
# find its own tree; the fallback is the author's own path, so the
# established way of calling this by absolute path still works.
ROOT=$(cd "$(dirname "$0")/../.." 2>/dev/null && pwd)
[ -d "$ROOT/native" ] || ROOT=/mnt/i/GITHUB/Amiga_GTA
cd "$ROOT"
mkdir -p build/host out

WARN="-Wall -Wextra -std=c89 -pedantic -Wno-overlength-strings"
SRC_COMMON="native/gta_style.c native/gta_map.c native/gta_tiles.c native/gta_render.c native/gta_marks.c native/gta_career.c native/gta_hud.c native/gta_trig.c native/gta_player.c native/gta_car.c native/gta_nav.c native/gta_route.c native/gta_traffic.c native/gta_train.c native/gta_service.c native/gta_hash.c native/gta_vehphys.c native/gta_peds.c native/gta_weapon.c native/gta_pickup.c native/gta_arena.c native/gta_script.c native/gta_script_run.c native/gta_front.c native/gta_font.c native/gta_mphud.c native/gta_text.c native/gta_score.c native/gta_sfx.c"

echo "--- gtadump (release) ---"
gcc -O2 $WARN -o build/host/gtadump tools/gtadump.c $SRC_COMMON

echo "--- vehruler (release) ---"
gcc -O2 $WARN -o build/host/vehruler tools/vehruler.c $SRC_COMMON

echo "--- gtabake (release) ---"
gcc -O2 $WARN -o build/host/gtabake tools/gtabake.c $SRC_COMMON

# The soundtrack converter. It shares nothing with the game: it reads a
# PCM WAV and writes the IMA-ADPCM one native/amiga_adpcm.c streams.
echo "--- gtamusic ---"
gcc -O2 $WARN -o build/host/gtamusic tools/gtamusic.c

# THE MUSIC EXTRACTOR, and it is the SAME SOURCE the game runs on the Amiga -
# native/gta_iff.c - with a main() around it. Built here so a conversion can
# be checked in a second instead of a two-minute emulator round trip, which is
# the same reason the renderer has no Amiga headers.
echo "--- gtaiff ---"
gcc -O2 $WARN -o build/host/gtaiff tools/gtaiff.c native/gta_iff.c

# THE SETTINGS FILE'S REGRESSION TEST, and it earned its place the same day it
# was written. The first version of the reader used fscanf("%s %s"), which does
# not know what a line is, so the multi-word comment header that the WRITER
# emits shifted every following pair out of phase and the file came back as all
# defaults - silently, because a misaligned pair is just an unrecognised key.
# That cost a two-minute emulator round trip to notice and would have shipped
# as "the settings program does nothing".
echo "--- prefstest ---"
gcc -O2 $WARN -o build/host/prefstest tools/prefstest.c native/gta_prefs.c
( cd build/host && ./prefstest ) || { echo "prefstest FAILED"; exit 1; }

# THE MULTIPLAYER LINK (native/gta_net.c, MULTIPLAYER_PLAN.md 5b): wire format,
# the serial framer under noise, UDP over localhost, the serial back end over a
# socketpair. Not part of the game yet, so not in SRC_COMMON.
echo "--- nettest ---"
gcc -O2 $WARN -o build/host/nettest tools/nettest.c native/gta_net.c
./build/host/nettest || { echo "nettest FAILED"; exit 1; }

if [ "$1" != "release" ]; then
    echo "--- gtadump (asan) ---"
    gcc -g -O0 -fsanitize=address -std=c89 \
        -o build/host/gtadump_asan tools/gtadump.c $SRC_COMMON
    echo "--- gtabake (asan) ---"
    gcc -g -O0 -fsanitize=address -std=c89 \
        -o build/host/gtabake_asan tools/gtabake.c $SRC_COMMON
fi

echo "--- built ---"
ls -la build/host/
