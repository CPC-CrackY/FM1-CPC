/* SPDX-License-Identifier: GPL-3.0-only */
/* FM1-CPC-Tracker: YM2149F / AY-3-8910 (ym2149.h). Behaviour after the AY-3-8910 / YM2149 datasheets
 * and the usual emulators (MAME's ay8910, the Atari ST ones): tone and noise counters at clock / 8,
 * a 17-bit noise LFSR shifted every second noise-counter expiry, the envelope a ramp of 32 steps. */
#include "ym2149.h"
#include "dsp_hot.h"

/* 1.5 dB a step, 8192 full scale; level 0 is silent */
static const uint16_t DAC[32] DSP_HOT_DATA = {
    0, 46, 55, 65, 77, 92, 109, 130, 154, 183, 218, 259, 308, 366, 435, 517,
    614, 730, 868, 1031, 1226, 1457, 1731, 2058, 2446, 2907, 3455, 4106, 4880, 5799, 6893, 8192};

uint16_t ym_dac(uint32_t level) { return DAC[level & 31u]; }

/* (n << 16) / d without 64-bit arithmetic; n < d << 15 */
uint32_t q16_div(uint32_t n, uint32_t d)
{
    uint32_t q = n / d, r = n % d, i;
    for (i = 0; i < 16u; i++) {          /* long division, a bit at a time: r < d < 2^31 */
        r <<= 1;
        q <<= 1;
        if (r >= d) {
            r -= d;
            q |= 1u;
        }
    }
    return q;
}

static float exp_neg(float x)            /* e^-x for 0 <= x < 4, single precision (no libm on the FM-1) */
{
    float t = 1.0f, s = 1.0f;
    int k;
    for (k = 1; k < 24; k++) {
        t *= -x / (float)k;
        s += t;
    }
    return s;
}

/* ---- the envelope generator ---------------------------------------------------------------- */

/* R13's write: the shape's flags. Shapes 0-7 are shapes 9 and 15 (one ramp, then silence). */
static void env_start(ym_t *y, uint32_t shape)
{
    y->eup = (shape & 4u) ? 1 : 0;
    if (!(shape & 8u)) {
        y->ehold = 1;
        y->ehold_alt = y->eup;
    } else {
        y->ehold = (uint8_t)(shape & 1u);
        y->ehold_alt = (uint8_t)((shape >> 1) & 1u);
    }
    y->epos = 0;
    y->ehold_on = 0;
    y->ecnt = 0;
    y->elevel = y->eup ? 0 : 31;
}

DSP_INLINE void env_advance(ym_t *y)
{
    if (y->ehold_on)
        return;
    if (++y->epos > 31u) {
        if (y->ehold) {                  /* the ramp ends: hold at its end, or the other end if alternating */
            y->ehold_on = 1;
            y->elevel = (uint8_t)((y->eup ^ y->ehold_alt) ? 31 : 0);
            return;
        }
        if (y->ehold_alt)
            y->eup ^= 1u;
        y->epos = 0;
    }
    y->elevel = y->eup ? y->epos : (uint8_t)(31u - y->epos);
}

uint8_t ym_env_level(uint8_t shape, uint32_t step_no)
{
    ym_t y;
    uint32_t i;
    uint8_t *b = (uint8_t *)&y;
    for (i = 0; i < sizeof(y); i++)
        b[i] = 0;
    env_start(&y, shape & 15u);
    for (i = 0; i < step_no; i++)
        env_advance(&y);
    return y.elevel;
}

/* ---- the chip ------------------------------------------------------------------------------ */

DSP_INLINE void update_amp(ym_t *y)
{
    uint32_t c, r7 = y->reg[7];
    for (c = 0; c < YM_NCH; c++) {
        uint32_t v = y->reg[8 + c], lvl, t, n;
        lvl = (v & 0x10u) ? y->elevel : ((v & 15u) ? (v & 15u) * 2u + 1u : 0u);
        t = y->tout[c] | ((r7 >> c) & 1u);
        n = y->nout | ((r7 >> (3u + c)) & 1u);
        y->amp[c] = (t & n) ? DAC[lvl] : 0;
    }
}

void ym_set_stereo(ym_t *y, int mode)
{
    static const int16_t G[YM_NSTEREO][YM_NCH][2] = {
        {{140, 140}, {140, 140}, {140, 140}},        /* mono */
        {{200, 60}, {130, 130}, {60, 200}},          /* A left, B centre, C right */
        {{200, 60}, {60, 200}, {130, 130}},          /* A left, C centre, B right */
    };
    uint32_t c;
    if (mode < 0 || mode >= YM_NSTEREO)
        mode = YM_STEREO_ABC;
    y->stereo = (uint8_t)mode;
    for (c = 0; c < YM_NCH; c++) {
        y->gl[c] = G[mode][c][0];
        y->gr[c] = G[mode][c][1];
    }
}

void ym_set_filter(ym_t *y, int on)
{
    if (!on)
        y->lp_a = 16384;
    else
        y->lp_a = (int32_t)((1.0f - exp_neg(6.2831853f * 9000.0f / (float)y->out_hz)) * 16384.0f);
}

void ym_mute(ym_t *y, uint32_t mask) { y->mute = (uint8_t)(mask & 7u); }

void ym_reset(ym_t *y, uint32_t clock_hz, uint32_t out_hz)
{
    uint8_t *b = (uint8_t *)y;
    uint32_t i;
    for (i = 0; i < sizeof(*y); i++)
        b[i] = 0;
    y->clock = clock_hz;
    y->out_hz = out_hz;
    y->reg[7] = 0x3F;
    y->lfsr = 1;
    y->step = q16_div(clock_hz / 8u, out_hz);
    y->scope_div = 2;
    ym_set_stereo(y, YM_STEREO_ABC);
    ym_set_filter(y, 0);
    env_start(y, 0);
    update_amp(y);
}

void ym_write(ym_t *y, uint8_t reg, uint8_t val)
{
    static const uint8_t MASK[16] = {0xFF, 0x0F, 0xFF, 0x0F, 0xFF, 0x0F, 0x1F, 0xFF,
                                     0x1F, 0x1F, 0x1F, 0xFF, 0xFF, 0x0F, 0xFF, 0xFF};
    if (reg > 15u)
        return;
    val &= MASK[reg];
    y->reg[reg] = val;
    if (reg == 13u)
        env_start(y, val);
    update_amp(y);
}

DSP_INLINE void chip_step(ym_t *y)             /* one step of the chip: clock / 8 */
{
    uint32_t c, p, np, ep;
    for (c = 0; c < YM_NCH; c++) {
        p = y->reg[2u * c] | ((uint32_t)y->reg[2u * c + 1u] << 8);
        if (++y->tcnt[c] >= (p ? p : 1u)) {
            y->tcnt[c] = 0;
            y->tout[c] ^= 1u;
        }
    }
    np = y->reg[6];
    if (++y->ncnt >= (np ? np : 1u)) {
        y->ncnt = 0;
        y->nflip ^= 1u;
        if (y->nflip) {                         /* every second expiry shifts the LFSR */
            uint32_t fb = (y->lfsr ^ (y->lfsr >> 3)) & 1u;
            y->lfsr = (y->lfsr >> 1) | (fb << 16);
            y->nout = (uint8_t)(y->lfsr & 1u);
        }
    }
    ep = y->reg[11] | ((uint32_t)y->reg[12] << 8);
    if (++y->ecnt >= (ep ? ep : 1u)) {
        y->ecnt = 0;
        env_advance(y);
    }
    update_amp(y);
}

DSP_HOT void ym_render(ym_t *y, int32_t *out, uint32_t n)
{
    uint32_t s, c;
    for (s = 0; s < n; s++) {
        int32_t acc[YM_NCH] = {0, 0, 0}, den = 0, l = 0, r = 0, x[2], k;
        uint32_t need = y->step;
        while (need) {
            uint32_t left = (1u << 16) - y->frac, take = need < left ? need : left;
            int32_t w = (int32_t)(take >> 4);
            for (c = 0; c < YM_NCH; c++)
                acc[c] += (int32_t)y->amp[c] * w;
            den += w;
            y->frac += take;
            need -= take;
            if (y->frac >= (1u << 16)) {
                y->frac = 0;
                chip_step(y);
            }
        }
        for (c = 0; c < YM_NCH; c++) {
            int32_t v = acc[c] / den;           /* |acc| <= 8192 * den: below 2^31 */
            if (y->mute & (1u << c))
                v = 0;
            y->level[c] = (int16_t)v;
            if ((uint32_t)v > y->peak[c])
                y->peak[c] = (uint16_t)v;
            l += v * y->gl[c];
            r += v * y->gr[c];
        }
        x[0] = l >> 8;
        x[1] = r >> 8;
        for (k = 0; k < 2; k++) {
            int32_t f;
            y->lp[k] += ((x[k] - y->lp[k]) * y->lp_a) >> 14;
            /* DC blocker, as md_render's: the constant-high outputs (tone and noise both off) go away */
            y->dc[k] += (y->lp[k] - y->dc_x[k]) * 256 - y->dc[k] / 2048;
            y->dc_x[k] = y->lp[k];
            f = y->dc[k] / 256;
            out[2u * s + (uint32_t)k] += f;
        }
        if (++y->scope_div >= 2u) {
            y->scope_div = 0;
            for (c = 0; c < YM_NCH; c++) {
                int32_t v = y->level[c] >> 6;
                y->scope[c][y->scope_pos] = (int8_t)(v > 127 ? 127 : v);
            }
            y->scope_pos = (uint8_t)((y->scope_pos + 1u) % YM_SCOPE);
        }
    }
    for (c = 0; c < YM_NCH; c++)
        y->peak[c] = (uint16_t)(y->peak[c] - (y->peak[c] >> 4));
}
