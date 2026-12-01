#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Build the song tool for the computer (host/fm1cpc_tool.c): the firmware's own song, player and YM6
# export code, to turn a song saved from the FM-1 (.fm1c) into a .ym for Arkos Tracker 3. -> build/host/fm1cpc_tool
set -e
cd "$(dirname "$0")/.."
CC="${CC:-cc}"
mkdir -p build/host
$CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra ${HOST_CFLAGS:-} -DOM_HOST -Ifirmware/src \
    -o build/host/fm1cpc_tool host/fm1cpc_tool.c \
    firmware/src/dsp/ym2149.c firmware/src/trk/ins.c firmware/src/trk/song.c firmware/src/trk/presets_ym.c \
    firmware/src/trk/ymstate.c firmware/src/trk/player.c firmware/src/trk/demo_song.c firmware/src/trk/ym6.c -lm
echo "host: build/host/fm1cpc_tool"
