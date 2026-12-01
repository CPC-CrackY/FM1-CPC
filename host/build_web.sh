#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Build FM1-CPC-Tracker for the web pages: the app (host/drive_web.c), the YM2149 and the tracker as
# one freestanding WebAssembly module, web/fm1cpc.wasm, which the emulator runs.
# Needs clang and wasm-ld (LLVM 13 or later; Debian/Ubuntu: clang lld, or CC=clang-18 with wasm-ld-18
# on the PATH); no libc, no Emscripten. Same sources and -ffp-contract=off as the firmware.
set -e
cd "$(dirname "$0")/.."
CC="${CC:-clang}"
mkdir -p build/gen build/web
[ -f build/gen/felucca_font.h ] || python3 tools/gen_font.py build/gen/felucca_font.h >/dev/null
O=""
for f in host/drive_web.c firmware/src/dsp/ym2149.c firmware/src/trk/ins.c firmware/src/trk/song.c \
         firmware/src/trk/presets_ym.c firmware/src/trk/ymstate.c firmware/src/trk/player.c \
         firmware/src/trk/demo_song.c firmware/src/trk/ym6.c; do
    o="build/web/$(basename "$f" .c).o"
    $CC --target=wasm32 -O2 -ffp-contract=off -std=c99 -ffreestanding -nostdlib \
        -Wall -Wextra -Wno-unused-function -Wno-unused-parameter \
        -DOM_HOST -Ifirmware/src -Ifirmware/src/dsp -Ibuild/gen -c "$f" -o "$o"
    O="$O $o"
done
# shellcheck disable=SC2086
$CC --target=wasm32 -nostdlib -Wl,--no-entry -Wl,--export-dynamic -Wl,--initial-memory=16777216 \
    -Wl,-z,stack-size=262144 -Wl,--strip-all -o web/fm1cpc.wasm $O
echo "web: web/fm1cpc.wasm ($(wc -c < web/fm1cpc.wasm) bytes)"
