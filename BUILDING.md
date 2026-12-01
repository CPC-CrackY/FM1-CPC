# Building FM1-CPC-Tracker

## Host tests and the simulator

Any machine with a C compiler (clang or gcc), a C++17 compiler, Python 3 with Pillow (for the font header)
and, for the web tests, Node 18 or later:

```
tests/run_tests.sh [WAVDIR]
```

(`CC=clang tests/run_tests.sh` picks the compiler; on Windows use WSL.) M-VAVE's official packages are not in
the repository. With them in a folder, `FM1_STOCK_DIR=folder tests/run_tests.sh` also checks the updater's
pins (`firmware/src/ota.c` OTA_STOCK, the installers' OFFICIAL) against the real V15 / V16 files, the return
to stock over each boot area (`tests/ota_test.c`, `tests/rescue_test.py`), and the update loader over V16's
boot area (`tests/ldr_test.c`). These steps, and the loader test, run only when a package has been built
(`./build.sh`, below).

This builds and runs, each unit test from the firmware's own sources, plain and under AddressSanitizer and
UBSan when the compiler has them:

- `tests/host/ym_test.c`: the YM2149 chip (tone timing and frequency, noise, the envelope shapes, the mixer,
  the registers, stereo and mute, the scope and level meters, determinism).
- `tests/host/song_test.c`: the song model (cells and effects, positions, patterns and shared tracks, the
  pool, the `FM1C` byte stream and damaged files).
- `tests/host/player_test.c`: the player against Arkos Tracker 3's `ChannelPlayer` (the effects, the
  instruments' envelopes, the hardware envelope, glide, speed, clocks), the live commands, 300 fuzzed
  songs, and the safety net.
- `tests/host/demo_test.c`: the example song.
- `tests/host/ym6_test.c` and `tests/ym6_check.sh`: the YM6 export (frames, loop frame, interleaving, the
  streaming passes, errors) and its files read back by `tools/ym6tool.py`, written separately from the file
  format.
- `tests/host/fm1cpc_test.cpp`: the C++ facade, `class YM2149State` and `ExportYM6(const Song&, const char*)`.
- `tests/host/at3_test.c` and `tests/at3_aks_test.py`: the Arkos Tracker 3 bridge (`at3_compat.c`) and the
  `.aks` converter `tools/fm1c2aks.py`, including the example song's `.aks`.
- The example song: the committed `assets/songs/neon_cpc.fm1c`, `.ym` and `.aks` are what the sources give,
  and the `.ym` is a valid YM6.
- `tests/storage_test.c`, `tests/host/lz4_test.c` and `tests/host/battery_test.c`: the flash chunk store, the
  compressor and the battery meter.
- `tests/install_test.py` and `tests/rescue_test.py`: the installers.
- `tests/link_test.py`: `tools/fm1cpc_link.py` against the firmware's own `link.c`, run in the simulator by its
  `serve` command: the codec, songs in and out, and the YM6 export read back over the link, which must be
  byte for byte the file the exporter writes. Not run against a real FM-1.
- The scenarios in `tests/scenarios/*.fd`, run against the whole app in the simulator
  (`build/host/drive_host`, built by `host/build_host.sh`). They run twice, the second time under
  AddressSanitizer and UBSan. Screenshots and audio go to `build/scenarios/`.
- `tests/ui_fuzz_test.mjs` drives the whole app in the simulator with random sessions (panel keys and MIDI
  in any order, notes entered and changed, play and stop, views changed; 150 seeds, `UI_FUZZ_SEEDS`), and
  checks that nothing is left hanging. It runs again with the sanitizers.
- `tests/web_install_test.mjs` (the installer, against a simulated FM-1) and `tests/web_wasm_test.mjs` (the
  emulator's WebAssembly module: boot, song round trip, PLAY, and a YM6 export identical to the native one).
  The latter needs clang with the wasm32 target and `wasm-ld`; it is skipped without them.
- `tools/fmhub_check.py`: the card on The Firmware Hub (`fmhub.json` and `docs/card.png`).

With `WAVDIR`, the tests that render audio also write WAV files there.

A scenario is a script of button presses, knob turns, key presses, waits, screenshots and
expectations. `export_ym6 FILE` writes the song's YM6 from the exporter, `linkexport FILE` does it through
the SysEx link, `linkcopy SRC DST` moves an object through the link, `serve` puts the link on stdin and
stdout (what `tools/fm1cpc_link.py --sim` talks to), and `reboot` restarts the app with
only the flash kept. See the top of `host/drive_host.c`.

## Tools for the computer

`sh host/build_tool.sh` builds `build/host/fm1cpc_tool`, the firmware's own song, player and YM6 export code
for the host:

```
build/host/fm1cpc_tool demo OUT.fm1c               # the example song
build/host/fm1cpc_tool info IN.fm1c
build/host/fm1cpc_tool ym IN.fm1c OUT.ym           # YM6; --flat, --loops N
build/host/fm1cpc_tool dump IN.fm1c [N]            # the first N frames' registers
python3 tools/ym6tool.py validate --strict OUT.ym  # info, validate, dump, wav
python3 tools/fm1c2aks.py IN.fm1c OUT.aks          # an Arkos Tracker 3 song (--strict, --dump, -q)
```

## The device package

Needs Linux x86-64 (or Docker on macOS: set `JIELI_DOCKER=1`).

1. The JieLi toolchain (clang 4.0.1 for pi32v2):
   ```
   tools/get_toolchain.sh ~/.jieli
   export JIELI_TOOLCHAIN=~/.jieli/toolchain
   ```
2. The JieLi AC79 SDK, release AC79NN_SDK_V1.2.1_2023-12-13 (commit d179b448). The package builder
   takes the SPL and the config tool from it:
   ```
   git clone --depth 1 --branch AC79NN_SDK_V1.2.1_2023-12-13 https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK.git ~/ac79-sdk
   export AC79_SDK=~/ac79-sdk
   ```
3. Build:
   ```
   ./build.sh                    # build/fm1cpc.fwsc, identity FM-1_601
   ./build.sh --release 0.1      # build/fm1cpc-0.1.fwsc, identity FM-1_601000100
   ```

**The device package has been built under WSL with the JieLi toolchain**, passing the image and memory
checks: image 115896 bytes, RAM `.data` + `.bss` 32788 of 98304 bytes, pool 291024 of 344064 bytes.
This does not validate operation on a real FM-1, which remains untested.

Helpers called by RAM audio code must use `DSP_INLINE` (small helpers) or reside in RAM with `DSP_HOT`.
In particular, `env_advance` and `update_amp` use `DSP_INLINE`: ordinary `static` functions may be left in
XIP flash by the device compiler, causing an out-of-range `R_PI32V2_LONG_JUMP_23M2` relocation from
`ym_render`. Host builds cannot detect this; run the device build after changing the hot audio path.

Every package carries a revision number, shown on the boot screen: the number of commits in
`git rev-list --count HEAD`, with a "+" when `firmware/`, `assets/` or `tools/` has uncommitted changes.

The build checks the image before packaging: the entry point, no calls from RAM code into flash, no
soft-double routines (the FPU is single precision), the RAM and pool budgets, and that hardware
registers are touched only from `firmware/hal/`. There is no libgcc, so a 64-bit division does not
link: use 32-bit arithmetic.

`.github/workflows/build.yml` runs the host tests and the device build on every push and uploads the
package as an artifact.

## The web page

`web/` is a static site: `index.html` and `app.js` (the emulator, with the FM-1's panel, and the
installer), `emu.js` (runs the emulator), `worklet.js` (the audio out) and `fm1ota.js` (the installer, as
`tools/fm1_install.py`). `web/package.json` only marks the folder as ES modules for Node. Two built files
are meant to be kept with it, so the site needs no build step to serve:

- `web/fm1cpc.wasm`: `sh host/build_web.sh`. Needs clang and wasm-ld (LLVM 13 or later,
  `--target=wasm32`); no Emscripten and no libc. The emulator runs it.
- `web/fm1cpc.fwsc`: the device package, copied from `build/fm1cpc.fwsc` after `./build.sh`, which the page's
  installer sends to an FM-1 (without it, the page asks for a `.fwsc` file).

Try it with `python3 -m http.server -d web 8000`.

## Layout

- `firmware/hal/`, `firmware/loader/`, `firmware/crt0.S`, `firmware/app.ld`: the FM-1 platform and
  update loader from FM1-GM (Felucca's), unchanged.
- `firmware/src/main.c`: the unity build (everything that touches the HAL).
- `firmware/src/dsp/`: the sound chip. `ym2149.c` emulates the YM2149 (three tones, noise, the envelope, the
  mixer and the output stage).
- `firmware/src/trk/`: the tracker. `ins.c` the instruments and their envelopes, `song.c` the song model and
  its byte format, `ymstate.c` the registers R0 to R13 (`YM2149State`), `player.c` the playback and the
  effects (run from the audio render, driven through a command ring), `presets_ym.c` the factory instruments
  and tables, `demo_song.c` the example song, `ym6.c` the YM6 export, `at3_compat.c` the Arkos Tracker 3
  bridge (host tools and tests; not in the firmware image), `fm1cpc.hpp`/`.cpp` the C++ facade (host only).
- `firmware/src/app/`: the app. `settings.c` the settings, the song slots and the library; `ui.c`,
  `ui_pat.c`, `ui_ord.c`, `ui_ins.c`, `ui_mix.c`, `ui_views.c`, `ui_nav.c` the screens and controls;
  `link.c` the songs, the library and the YM6 export over SysEx.
- `firmware/src/storage.c`: the flash. The A/B objects for the settings and panel calibration, and the
  chunk store for the songs and the library.
- `firmware/src/lz4.c`: LZ4 block compression for the songs.
- `host/drive_host.c`: the app on the host, driven by scenario scripts.
- `host/drive_web.c`: the app as WebAssembly for the web page, driven by `web/emu.js`.
- `host/fm1cpc_tool.c`: the song tool for the computer.
- `tools/`: the build (`build.py`), the font generator, the YM6 reader (`ym6tool.py`), the Arkos Tracker 3
  converter (`fm1c2aks.py`), the link client (`fm1cpc_link.py`: songs and the YM6 export over USB MIDI), the
  installer and the rescue tools.
- `assets/songs/`: the example song in three formats.
- `docs/`: the analysis, the design, the Arkos Tracker 3 mapping, the user guide and the developer guide.
