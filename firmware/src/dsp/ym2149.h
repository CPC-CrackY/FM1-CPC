/* SPDX-License-Identifier: GPL-3.0-only */
/* FM1-CPC-Tracker: the YM2149F / AY-3-8910, the chip of the Amstrad CPC, the Atari ST and the ZX
 * Spectrum 128.
 *
 * Three square tone channels (12-bit periods, f = clock / (16 P)), one noise generator shared by the
 * channels (5-bit period, a 17-bit LFSR tapped at bits 0 and 3), one envelope generator (16-bit
 * period, the 16 shapes of R13, 32 steps as on the YM2149) and a 32-level logarithmic DAC (1.5 dB a
 * step; the fixed volumes 1..15 use every second level, as on the real chip). R7 is the mixer:
 * bit n = 1 turns the tone of channel n off, bit n+3 = 1 turns its noise off; tone and noise are
 * ANDed, so a channel with both off holds its output high (the digidrum trick).
 *
 * The chip steps at clock / 8. It is rendered with an exact box filter (as FM1-TRAX's psg.c did): each output
 * sample is the average of the chip's steps it covers, so there is no aliasing from the chip's
 * square waves. Everything is integer (no libm, no float in the sample loop). */
#pragma once
#include <stdint.h>

#define YM_NCH 3
#define YM_SCOPE 128                   /* samples kept per channel for the scopes */
#define YM_CLOCK_CPC 1000000u
#define YM_CLOCK_ST 2000000u
#define YM_CLOCK_ZX 1773400u

enum { YM_STEREO_MONO, YM_STEREO_ABC, YM_STEREO_ACB, YM_NSTEREO };

typedef struct {
    uint8_t reg[16];                   /* R0..R15 as written (masked as the chip does) */
    /* generators */
    uint16_t tcnt[YM_NCH];             /* tone counters, in steps */
    uint8_t tout[YM_NCH];              /* tone outputs, 0 / 1 */
    uint8_t ncnt, nflip, nout;         /* noise counter, its prescaler flip-flop, the LFSR's output bit */
    uint32_t lfsr;                     /* 17 bits, never 0 */
    uint16_t ecnt;                     /* envelope counter, in steps */
    uint8_t epos;                      /* 0..31: the position in the current ramp */
    uint8_t eup;                       /* the ramp goes up */
    uint8_t ehold, ehold_alt, ehold_on;/* the shape: hold at the end, alternate, holding now */
    uint8_t elevel;                    /* 0..31: the envelope's DAC level now */
    /* rendering */
    uint32_t step;                     /* chip steps per output sample, Q16 */
    uint32_t frac;                     /* how far into the current step, Q16 */
    uint16_t amp[YM_NCH];              /* each channel's output now (0..8192) */
    uint8_t mute;                      /* channels left out (bit per channel; not the chip's) */
    uint8_t stereo;                    /* YM_STEREO_* */
    int32_t gl[YM_NCH], gr[YM_NCH];    /* channel gains to the left / right output, Q8 */
    int32_t lp[2], lp_a;               /* output low-pass: state, coefficient Q14 */
    int32_t dc[2], dc_x[2];            /* DC blocker: state (x256), last input */
    uint32_t clock, out_hz;
    int8_t scope[YM_NCH][YM_SCOPE];
    uint8_t scope_pos, scope_div;
    uint16_t peak[YM_NCH];             /* per channel, decays; for meters */
    int16_t level[YM_NCH];             /* each channel's last output sample */
} ym_t;

/* (n << 16) / d without 64-bit arithmetic; n < d << 15 */
uint32_t q16_div(uint32_t n, uint32_t d);

/* the chip as it powers up: all registers 0, the mixer closed (R7 = 0x3F), the noise LFSR at 1 */
void ym_reset(ym_t *y, uint32_t clock_hz, uint32_t out_hz);
void ym_set_stereo(ym_t *y, int mode);
void ym_set_filter(ym_t *y, int on);   /* 1: a gentle low-pass (about 9 kHz), 0: none */
void ym_mute(ym_t *y, uint32_t mask);  /* bit per channel */
/* a register write (R13 restarts the envelope, as on the chip) */
void ym_write(ym_t *y, uint8_t reg, uint8_t val);
/* n stereo frames, interleaved, added to out[]; one channel at full level is about 4,800 */
void ym_render(ym_t *y, int32_t *out, uint32_t n);

/* the DAC: the amplitude (0..8192) of a 5-bit level; fixed volume v (0..15) is level 2v+1 (0 for v = 0) */
uint16_t ym_dac(uint32_t level);
/* the envelope's level after n steps from R13's write: the shape's definition, for tests and the editor */
uint8_t ym_env_level(uint8_t shape, uint32_t step_no);

/* like md_render_far: on the FM-1 the hot code runs from RAM, out of a direct call's reach */
static inline void ym_render_far(ym_t *y, int32_t *out, uint32_t n)
{
#ifdef __PI32V2__
    void (*volatile f)(ym_t *, int32_t *, uint32_t) = ym_render;
    f(y, out, n);
#else
    ym_render(y, out, n);
#endif
}
