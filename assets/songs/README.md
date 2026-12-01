# Songs

- **neon_cpc.fm1c**: "NEON CPC", the example song and the one every FM-1 starts with (A minor, 50 Hz,
  CPC clock, 8 positions of 64 rows, 59 s). It is a song as the firmware saves it (the `FM1C` stream)
  and is written by `firmware/src/trk/demo_song.c`: the tracks are text there, one token a row.
- **neon_cpc.ym**: the same song exported to YM6 (uncompressed, interleaved, 2960 frames, loop at
  frame 384). ST-Sound, Atari ST and Amstrad YM players read it. Arkos Tracker 3 has no YM song
  importer: its "Streamed music analyzer" tool reads a YM and turns one channel into an instrument.
- **neon_cpc.aks**: the same song as an Arkos Tracker 3 song, written by `tools/fm1c2aks.py` (experimental,
  see `docs/AT3-MAPPING.md`). This is the faithful route into AT3.

Everything here is generated, and `tests/run_tests.sh` checks that the files match what the sources give:

    sh host/build_tool.sh
    build/host/fm1cpc_tool demo assets/songs/neon_cpc.fm1c
    build/host/fm1cpc_tool ym assets/songs/neon_cpc.fm1c assets/songs/neon_cpc.ym
    python3 tools/ym6tool.py validate --strict assets/songs/neon_cpc.ym
    python3 tools/fm1c2aks.py assets/songs/neon_cpc.fm1c assets/songs/neon_cpc.aks --strict

The song is original to this project and under the project's licence (GPL-3.0-only).
