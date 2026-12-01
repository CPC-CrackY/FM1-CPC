/* SPDX-License-Identifier: GPL-3.0-only */
/* FM1-CPC-Tracker: the YM2149's registers as the player builds them, frame by frame (YM2149State).
 *
 * The player never writes to the chip: it sets this state, which is what a CPC / Atari ST / ZX player
 * routine would have in its register buffer. At the end of the tick the player pushes it to the
 * emulated chip (ymstate_commit) and the YM6 exporter reads the very same frames (ymstate_frame), so
 * what you hear and what the file holds cannot differ.
 *
 *   R0/R1 R2/R3 R4/R5   tone periods of A, B, C (12 bits)
 *   R6                  noise period (5 bits)
 *   R7                  mixer: bit n = 1 tone n off, bit n+3 = 1 noise n off (bits 6, 7: I/O ports)
 *   R8 R9 R10           volumes (4 bits), bit 4: the hardware envelope instead
 *   R11/R12             envelope period (16 bits)
 *   R13                 envelope shape (4 bits); a write restarts the envelope
 *
 * R13 is special on the chip: writing it again, even with the same value, restarts the envelope, so
 * a frame says whether it was written (YM files hold 0xFF for "not written"). */
#pragma once
#include <stdint.h>
#include "../dsp/ym2149.h"

#define YM_NREG 14                     /* R0..R13: what a YM file keeps (R14, R15 are 0) */

typedef struct {
    uint8_t reg[16];                   /* R0..R13 (R14/R15 stay 0) */
    uint8_t r13w;                      /* R13 was written since the last frame */
    uint8_t last[16];                  /* what ymstate_commit last gave the chip */
    uint8_t fresh;                     /* the chip was reset: the next commit writes every register */
} ymstate_t;

void ymstate_reset(ymstate_t *s);      /* all registers 0, the mixer 0x3F (every tone and noise off) */
void ymstate_tone(ymstate_t *s, int ch, uint32_t period);          /* the 12-bit period of channel ch */
void ymstate_noise(ymstate_t *s, uint32_t period);                 /* R6, 5 bits */
void ymstate_mix(ymstate_t *s, int ch, int tone, int noise);       /* open (1) / close (0) a channel's tone and noise */
void ymstate_volume(ymstate_t *s, int ch, uint32_t vol);           /* 0..15; 16: the hardware envelope */
void ymstate_env_period(ymstate_t *s, uint32_t period);            /* R11 / R12 */
void ymstate_env_shape(ymstate_t *s, uint32_t shape, int retrig);  /* R13 (0..15); retrig: write it now */
/* the registers of a frame, in the YM file's way: out[13] is 0xFF when R13 was not written */
void ymstate_frame(const ymstate_t *s, uint8_t out[16]);
void ymstate_end_frame(ymstate_t *s);                              /* the next frame starts: R13 not written */
/* push what changed to the emulated chip (every register after a reset, R13 when written) */
void ymstate_commit(ymstate_t *s, ym_t *chip);
void ymstate_invalidate(ymstate_t *s); /* the chip was reset: the next commit writes everything */
uint8_t ymstate_volume_of(const ymstate_t *s, int ch);
uint16_t ymstate_tone_of(const ymstate_t *s, int ch);
