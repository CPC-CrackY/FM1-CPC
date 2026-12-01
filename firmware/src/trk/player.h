/* SPDX-License-Identifier: GPL-3.0-only */
/* FM1-CPC-Tracker: the sound driver. It plays the song (song.h) on the emulated YM2149 as a CPC /
 * Atari ST / ZX player routine would: once a tick (the replay frequency, 50 Hz on a CPC, the song's
 * "tempo") it reads the rows, runs the effects and the instruments, builds the registers R0-R13
 * (ymstate.h) and gives them to the chip.
 *
 * The channels follow Arkos Tracker 3's ChannelPlayer: the same state, the same order of work, the
 * same arithmetic (8.8 fixed point slides, the glide, the arpeggio and pitch tables, the instrument's
 * periods), so that a song plays here as AT3 plays it; docs/AT3-MAPPING.md lists what differs.
 *
 * Threads (as FM1-TRAX's driver): player_render() runs in the audio interrupt and owns the chip and
 * the play state. The main loop changes them through player_post() (a command ring) and reads the
 * state below for the screen. It edits the song's cells directly (a cell is read once a row);
 * anything that moves patterns or instruments around waits for player.lock. */
#pragma once
#include <stdint.h>
#include "../dsp/ym2149.h"
#include "ymstate.h"
#include "song.h"

typedef struct {
    uint8_t ins;                       /* the instrument playing (INS_NONE: none) */
    uint8_t note;                      /* the note now, arpeggio included (cell notation, 0: none yet) */
    uint8_t level;                     /* 0..15: how loud it is now (the mixer view's bar) */
    uint8_t vol;                       /* the volume register: 0..15, 16 = the hardware envelope */
    uint8_t noise;                     /* the noise period this channel asks for (0: no noise) */
    uint8_t tone;                      /* the tone is open */
    uint8_t link;                      /* LINK_* of the instrument's current tick */
    uint8_t track_vol;                 /* the track's volume, 0..15 */
    uint8_t jam;                       /* played from the keys, not from the song */
    uint16_t period;                   /* the tone's period (R0..R5) */
    uint16_t hw_period;                /* the envelope's period the channel asks for */
} chan_t;

typedef struct {
    ym_t chip;
    ymstate_t st;                      /* R0..R13 as the last tick built them */
    volatile uint8_t lock;             /* set by the main loop: the render leaves the song alone */
    uint8_t playing, loop_pat;         /* loop_pat: play the one order position */
    uint8_t filter;                    /* the chip's output low-pass, kept across resets */
    uint16_t ord, row;                 /* the row playing (or last played) */
    uint8_t tick, speed;               /* the tick in the row, ticks per row now */
    uint32_t tick_left;                /* output samples to the next tick, Q16 */
    uint32_t tick_len;                 /* Q16, from the song's tempo */
    uint32_t mute;                     /* bit per channel */
    uint32_t frames;                   /* ticks since play started */
    uint32_t loops;                    /* times the song has looped */
    uint8_t stop_at_end;               /* stop when the song loops (the YM6 export) */
    void (*row_hook)(void);            /* called as each row starts (the export notes the loop point) */
    void (*frame_hook)(const uint8_t reg[16]);   /* called with each tick's registers, R13 = 0xFF if not written */
    chan_t ch[NCH];
} player_t;

extern player_t player;

void player_init(uint32_t out_hz);
void player_reset_chips(void);         /* the song's clock, stereo; the registers, the channels: silence */

/* commands from the main loop */
enum {
    PC_PLAY,        /* a: order, b: row, c: 1 = loop that order position */
    PC_STOP,
    PC_JAM_ON,      /* a: channel, b: note, c: instrument */
    PC_JAM_OFF,     /* a: channel */
    PC_MUTE,        /* a | b << 8 | c << 16: the mask */
    PC_RESET,       /* the song changed: the chip to its settings */
    PC_INS,         /* a: an instrument that was edited */
};
int player_post(uint8_t cmd, uint16_t a, uint8_t b, uint8_t c);   /* 0 = queued */

void player_render(int32_t *out, uint32_t n);   /* the audio interrupt: n stereo frames into out (zeroed) */
/* the safety net in player_render: samples clipped to PLAYER_CLIP; a level over PLAYER_GUARD drops the
 * block and resets the player and the chip (player_guard_trips counts it) */
#define PLAYER_CLIP 32767
#define PLAYER_GUARD 262144
extern volatile uint32_t player_guard_trips;
extern volatile int32_t player_raw_peak;   /* the last block's peak before the clip */
#ifdef OM_HOST
void player_test_poison(void);
uint32_t player_hanging(void);
#endif

/* for exports and tests: run the commands now; run one tick (no audio) */
void player_run_commands(void);
void player_step(void);
void player_set_filter(int on);
/* the period of a note (cell notation 1..128) in the song's clock and tuning, as of the last reset */
uint16_t player_period(int note);

/* note names: "C-4", "C#4", "RST", "---" (octave 10 is "A") */
void note_name(uint8_t note, char out[4]);
