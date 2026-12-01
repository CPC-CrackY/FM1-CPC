/* SPDX-License-Identifier: GPL-3.0-only */
/* FM1-CPC-Tracker: the YM6 export. A YM6 file is the song's register dump, frame by frame, as a CPC /
 * Atari ST / ZX player routine would have written it to the chip: Arkos Tracker 3 reads it back, and so
 * do ST-Sound, the Atari and Amstrad players, and the YM tools (uncompressed: the "LHA" packing is left
 * to them).
 *
 *   "YM6!" "LeOnArD!"                         the ID and the check string
 *   nbFrames  LWORD                           one frame per tick of the player
 *   attributes LWORD                          bit 0: interleaved
 *   nbDigidrums WORD (0)   master clock LWORD (Hz)   player frequency WORD (Hz)
 *   loop frame LWORD       additional data WORD (0)
 *   song name, author, comment                three NT strings
 *   the frames: 16 bytes each, R0..R15 (R14 and R15 are 0), frame after frame; interleaved: every
 *               frame's R0, then every frame's R1 ... R15
 *   "End!"
 *
 * Everything is big endian. R13 holds 0xFF in a frame that does not write the envelope shape (writing
 * it, even with the same value, restarts the envelope). The registers are exactly what the player
 * builds (ymstate.h): what you hear and what the file holds are the same frames.
 *
 * The file is made as a stream for a device with no file system and little free RAM. The header holds
 * the number of frames and the loop frame, and the interleaved layout is register-major, so the song
 * is played again (player_step(), no audio, deterministic): once to count, then once for each register
 * (R0..R13; R14 and R15 are zeros), or, when the caller gives a scratch buffer, once for as many
 * registers as it holds. The memory used is a 256-byte staging buffer and a few counters.
 *
 * What it plays is the song once from its first position to its last, which is how Arkos Tracker
 * exports; the loop frame is where the loop position starts the first time. "extra_loops" plays the
 * loop part again, as the player would, so that a tune lasts longer in a player that ignores loops.
 *
 * The export uses the player's global state and the global `song`: it is not reentrant and the caller
 * must not play, jam or edit the song meanwhile (player.lock is set while it runs). It leaves the
 * player stopped and the chip reset, with the song untouched. */
#pragma once
#include <stdint.h>

#define YM6_STR_MAX 127                /* characters kept of the name, author, comment */
#define YM6_CHUNK 256                  /* the most bytes the sink is given at once */
#define YM6_MAX_FRAMES 1000000u        /* the default limit: about 5 hours at 50 Hz */
#define YM6_HEADER 34                  /* the fixed part of the header, before the three strings */

enum {
    YM6_OK = 0,
    YM6_E_ARG = -1,                    /* no sink */
    YM6_E_SINK = -2,                   /* the sink refused the data */
    YM6_E_TOO_LONG = -3,               /* the song has more frames than max_frames */
    YM6_E_REPLAY = -4,                 /* the song did not play the same twice (something disturbed the player) */
    YM6_E_CANCEL = -5                  /* poll asked to stop */
};

/* a byte sink: 0 = taken, anything else aborts the export; n is 1..YM6_CHUNK */
typedef int (*ym6_sink_fn)(void *ctx, const uint8_t *data, uint32_t n);
/* called now and then (about every 1024 frames played) with the frames played so far in all passes and
 * the total of them (0 while still counting); non-zero cancels the export */
typedef int (*ym6_poll_fn)(void *ctx, uint32_t done, uint32_t total);

typedef struct {
    uint8_t interleaved;               /* 1: register after register (what AT3 writes); 0: frame after frame */
    uint16_t extra_loops;              /* times the loop part is played again after the first pass (default 0) */
    uint32_t max_frames;               /* an error beyond this; 0: YM6_MAX_FRAMES */
    const char *name, *author, *comment;   /* NT strings; NULL: the song's title, author, comment */
    uint8_t *work;                     /* optional scratch: one pass fills as many registers as it holds */
    uint32_t work_size;                /* frames * registers per pass: at least one byte for each frame to be of use */
    ym6_poll_fn poll;
    void *poll_ctx;
} ym6_opts_t;

typedef struct {
    uint32_t frames;                   /* frames in the file */
    uint32_t loop_frame;               /* the frame the loop goes back to */
    uint32_t bytes;                    /* the file's size */
    uint32_t clock;                    /* master clock, Hz */
    uint16_t rate;                     /* player frequency, Hz */
    uint8_t interleaved;
    uint8_t passes;                    /* times the song was played, counting included */
} ym6_info_t;

void ym6_opts_default(ym6_opts_t *o);  /* interleaved, no extra loops, the song's strings, no scratch */

/* what the file would be: its frames, loop frame and size, without writing it (one pass).
 * opts may be NULL (the defaults). 0 = done, else YM6_E_* */
int ym6_measure(const ym6_opts_t *opts, ym6_info_t *info);

/* the file, in pieces, to the sink. info (optional) is filled with what was found, also on failure as
 * far as it went. 0 = done, else YM6_E_*: the output is then incomplete. opts may be NULL. */
int ym6_export(ym6_sink_fn sink, void *ctx, const ym6_opts_t *opts, ym6_info_t *info);

/* a sink into memory (host, tests): it refuses the byte that would not fit */
typedef struct {
    uint8_t *data;
    uint32_t cap, len;
} ym6_mem_t;
int ym6_mem_sink(void *ctx, const uint8_t *data, uint32_t n);
