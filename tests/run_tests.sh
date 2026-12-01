#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# FM1-CPC-Tracker host tests: the YM2149 chip, the song model, the player (against Arkos Tracker 3's
# ChannelPlayer), the example song, the YM6 export (and the C++ facade, and the independent reader
# tools/ym6tool.py), the Arkos Tracker 3 bridge, the flash store, the installer, and the whole firmware
# app in the simulator (tests/scenarios/*.fd), with screenshots and audio in build/scenarios/. With a built
# package (./build.sh) the update path is tested too.
#   tests/run_tests.sh [WAVDIR]
set -u
cd "$(dirname "$0")/.."
CC="${CC:-cc}"
CXX="${CXX:-c++}"
B=build/host
FAIL=0
mkdir -p "$B" build/gen build/scenarios build/songs ${1:+"$1"}
run() {
    name="$1"; shift
    if "$@" > "$B/$name.log" 2>&1; then
        echo "  ok   $name"
    else
        echo "  FAIL $name (see $B/$name.log)"
        tail -15 "$B/$name.log" | sed 's/^/       /'
        FAIL=1
    fi
}
DSP="firmware/src/dsp/ym2149.c"
TRK="firmware/src/trk/ins.c firmware/src/trk/song.c firmware/src/trk/presets_ym.c firmware/src/trk/ymstate.c firmware/src/trk/player.c"
python3 tools/gen_font.py build/gen/felucca_font.h >/dev/null
# the FM-1 has no fused multiply-add; the host build must compute the same samples
CFLAGS="-std=c99 -O2 -g -Wall -Wextra -Wshadow -Wconversion -ffp-contract=off -DOM_HOST -Ifirmware/src"
SAN="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined"
HAVE_SAN=0
if echo 'int main(void){return 0;}' | $CC -fsanitize=address,undefined -x c -o $B/asan_probe - >/dev/null 2>&1; then HAVE_SAN=1; fi

# the core: each test is built from the firmware's own sources, plain and (when the compiler has them)
# under AddressSanitizer + UBSan: the fuzzing inside the tests then also watches every buffer
# shellcheck disable=SC2086
unit() {   # unit NAME SOURCES...
    n="$1"; shift
    run "$n" sh -c "$CC $CFLAGS -o $B/${n}_test tests/host/${n}_test.c $* -lm && $B/${n}_test"
    if [ $HAVE_SAN = 1 ]; then
        run "$n-asan" sh -c "$CC $CFLAGS $SAN -o $B/${n}_asan tests/host/${n}_test.c $* -lm && $B/${n}_asan"
    fi
}
unit ym $DSP
unit song $DSP $TRK
unit player $DSP $TRK
unit demo $DSP $TRK firmware/src/trk/demo_song.c
unit ym6 $DSP $TRK firmware/src/trk/ym6.c
if [ -f tests/host/at3_test.c ]; then
    AT3SRC="$DSP $TRK firmware/src/trk/demo_song.c firmware/src/trk/at3_compat.c"
    # the plain run writes the fixtures that tests/at3_aks_test.py reads back
    # shellcheck disable=SC2086
    run at3 sh -c "$CC $CFLAGS -o $B/at3_test tests/host/at3_test.c $AT3SRC -lm && $B/at3_test $B"
    if [ $HAVE_SAN = 1 ]; then
        # shellcheck disable=SC2086
        run at3-asan sh -c "$CC $CFLAGS $SAN -o $B/at3_asan tests/host/at3_test.c $AT3SRC -lm && $B/at3_asan"
    fi
fi
# the YM6 files the export test writes, read back by tools/ym6tool.py (written from the file format, not
# from the firmware), and the C++ facade (class YM2149State, bool ExportYM6(const Song&, const char*))
mkdir -p "$B/ym6out"
rm -f "$B"/ym6out/*
run ym6-files sh -c "$B/ym6_test $B/ym6out && sh tests/ym6_check.sh $B/ym6out"
mkdir -p "$B/cobj"
# shellcheck disable=SC2086
run fm1cpc-cpp sh -c "for f in $DSP $TRK firmware/src/trk/ym6.c; do $CC $CFLAGS -c \$f -o $B/cobj/\$(basename \$f .c).o || exit 1; done && \
    $CXX -std=c++17 -O2 -g -Wall -Wextra -Wshadow -ffp-contract=off -DOM_HOST -Ifirmware/src -pthread \
    -o $B/fm1cpc_test tests/host/fm1cpc_test.cpp firmware/src/trk/fm1cpc.cpp $B/cobj/*.o -lm && $B/fm1cpc_test"
# the example song: the committed .fm1c and .ym are what the sources give, and the .ym is a valid YM6
run tool-build sh host/build_tool.sh
run example-song sh -c "$B/fm1cpc_tool demo build/songs/neon_cpc.fm1c >/dev/null && cmp build/songs/neon_cpc.fm1c assets/songs/neon_cpc.fm1c && \
    $B/fm1cpc_tool ym assets/songs/neon_cpc.fm1c build/songs/neon_cpc.ym >/dev/null && cmp build/songs/neon_cpc.ym assets/songs/neon_cpc.ym && \
    $B/fm1cpc_tool ym assets/songs/neon_cpc.fm1c build/songs/neon_flat.ym --flat >/dev/null && \
    python3 tools/ym6tool.py validate --strict assets/songs/neon_cpc.ym && python3 tools/ym6tool.py validate --strict build/songs/neon_flat.ym && \
    python3 tools/ym6tool.py wav assets/songs/neon_cpc.ym build/songs/neon_cpc.wav && \
    python3 tools/fm1c2aks.py assets/songs/neon_cpc.fm1c build/songs/neon_cpc.aks --strict -q && cmp build/songs/neon_cpc.aks assets/songs/neon_cpc.aks"
[ -f tests/at3_aks_test.py ] && run at3-aks python3 tests/at3_aks_test.py "$B"

run storage sh -c "$CC -O2 -Wall -Werror -o $B/storage_test tests/storage_test.c && $B/storage_test"
run lz4 sh -c "$CC -O2 -Wall -Werror -o $B/lz4_test tests/host/lz4_test.c && $B/lz4_test"
run battery sh -c "$CC -O2 -Wall -Wextra -Werror -o $B/battery_test tests/host/battery_test.c && $B/battery_test"
# the update path, against the firmware package (Felucca's tests; needs ./build.sh)
if [ -f build/fm1cpc.fwsc ]; then
    # FM1_STOCK_DIR: a folder with M-VAVE's official packages (FM-1.fwsc V15 / V16), to check the pins
    STOCK=""
    V16=""
    if [ -n "${FM1_STOCK_DIR:-}" ]; then
        STOCK=$(ls "$FM1_STOCK_DIR"/*.fwsc 2>/dev/null | tr '\n' ' ')
        for f in $STOCK; do   # the loader test takes V16 (its flash.bin is 0xA9000)
            if [ "$(sha256sum "$f" | cut -c1-16)" = d017fb65e70aca97 ]; then V16="$f"; fi
        done
    fi
    run ota-entry sh -c "$CC -o $B/ota_test tests/ota_test.c && $B/ota_test build/fm1cpc.fwsc $STOCK"
    if [ -z "${AC79_SDK:-}" ]; then
        echo "  skip update-loader (needs AC79_SDK, as the build)"
    else
        run update-loader sh -c "head -c 100000 build/fm1cpc.bin > $B/old_app.bin && \
            python3 tools/fm1pkg_make.py $B/old_app.bin build/loader/ota.bin $B/old.fwsc >/dev/null && \
            $CC -o $B/ldr_test tests/ldr_test.c && $B/ldr_test $B/old.fwsc build/fm1cpc.fwsc $V16"
    fi
else
    echo "  skip update-path tests (no build/fm1cpc.fwsc: run ./build.sh)"
fi
run installer python3 tests/install_test.py
run rescue python3 tests/rescue_test.py
run host-build sh host/build_host.sh
# tools/fm1cpc_link.py against link.c itself, in the simulator: songs in and out, the YM6 export read back
run link-client python3 tests/link_test.py build/host/drive_host
for s in tests/scenarios/*.fd; do
    n=$(basename "$s" .fd)
    mkdir -p "build/scenarios/$n"
    run "scenario-$n" build/host/drive_host "$s" "build/scenarios/$n"
done
# the whole app again under AddressSanitizer / UBSan: a write past a buffer in the UI is silent otherwise
if [ $HAVE_SAN = 1 ]; then
    run host-build-asan sh -c "HOST_CFLAGS='-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-sanitize=shift' \
        sh host/build_host.sh && mv build/host/drive_host $B/drive_host_asan && sh host/build_host.sh"
    for s in tests/scenarios/*.fd; do
        n=$(basename "$s" .fd)
        mkdir -p "build/scenarios-asan/$n"
        run "scenario-$n-asan" "$B/drive_host_asan" "$s" "build/scenarios-asan/$n"
    done
    command -v node >/dev/null 2>&1 && run ui-fuzz-asan env DRIVE_HOST="$B/drive_host_asan" node tests/ui_fuzz_test.mjs 40 5000
fi
# the web pages (the emulator page and the installer), under Node
if command -v node >/dev/null 2>&1; then
    run web-install node tests/web_install_test.mjs
    # the whole app, random sessions on the panel and over MIDI: no hanging notes
    run ui-fuzz node tests/ui_fuzz_test.mjs ${UI_FUZZ_SEEDS:-150}
    # the app as WebAssembly, the module the emulator page runs (needs clang with wasm32 and wasm-ld)
    if echo 'void f(void){}' | clang --target=wasm32 -nostdlib -Wl,--no-entry -x c -o "$B/wasm_probe" - >/dev/null 2>&1; then
        run web-build sh host/build_web.sh
        run web-wasm node tests/web_wasm_test.mjs
    else
        echo "  skip web-wasm (no clang with wasm32 and wasm-ld)"
    fi
else
    echo "  skip web tests (no node)"
fi
# the card on The Firmware Hub (fmhub.json and its picture)
run fmhub python3 tools/fmhub_check.py
[ $FAIL -eq 0 ] && echo "all tests passed" || echo "TESTS FAILED"
exit $FAIL
