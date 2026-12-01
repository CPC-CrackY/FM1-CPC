/* SPDX-License-Identifier: GPL-3.0-only */
/* FM1-CPC-Tracker: the register state of the YM2149 (ymstate.h). */
#include "ymstate.h"

void ymstate_invalidate(ymstate_t *s) { s->fresh = 1; }

void ymstate_reset(ymstate_t *s)
{
    int i;
    for (i = 0; i < 16; i++)
        s->reg[i] = 0;
    s->reg[7] = 0x3F;
    s->r13w = 0;
    ymstate_invalidate(s);
}

void ymstate_tone(ymstate_t *s, int ch, uint32_t period)
{
    if (ch < 0 || ch >= YM_NCH)
        return;
    s->reg[ch * 2] = (uint8_t)period;
    s->reg[ch * 2 + 1] = (uint8_t)((period >> 8) & 0x0Fu);
}

void ymstate_noise(ymstate_t *s, uint32_t period) { s->reg[6] = (uint8_t)(period & 0x1Fu); }

void ymstate_mix(ymstate_t *s, int ch, int tone, int noise)
{
    uint8_t m = s->reg[7];
    if (ch < 0 || ch >= YM_NCH)
        return;
    m = (uint8_t)(m & ~(1u << ch));
    m = (uint8_t)(m & ~(1u << (ch + 3)));
    if (!tone)
        m |= (uint8_t)(1u << ch);
    if (!noise)
        m |= (uint8_t)(1u << (ch + 3));
    s->reg[7] = (uint8_t)((m & 0x3Fu) | (s->reg[7] & 0xC0u));
}

void ymstate_volume(ymstate_t *s, int ch, uint32_t vol)
{
    if (ch < 0 || ch >= YM_NCH)
        return;
    s->reg[8 + ch] = vol > 15 ? 0x10u : (uint8_t)vol;
}

void ymstate_env_period(ymstate_t *s, uint32_t period)
{
    s->reg[11] = (uint8_t)period;
    s->reg[12] = (uint8_t)(period >> 8);
}

void ymstate_env_shape(ymstate_t *s, uint32_t shape, int retrig)
{
    s->reg[13] = (uint8_t)(shape & 0x0Fu);
    if (retrig)
        s->r13w = 1;
}

void ymstate_frame(const ymstate_t *s, uint8_t out[16])
{
    int i;
    for (i = 0; i < YM_NREG; i++)
        out[i] = s->reg[i];
    out[13] = s->r13w ? (uint8_t)(s->reg[13] & 0x0Fu) : 0xFFu;
    out[14] = out[15] = 0;
}

void ymstate_end_frame(ymstate_t *s) { s->r13w = 0; }

void ymstate_commit(ymstate_t *s, ym_t *chip)
{
    int r;
    for (r = 0; r < 13; r++)
        if (s->fresh || s->reg[r] != s->last[r]) {
            ym_write(chip, (uint8_t)r, s->reg[r]);
            s->last[r] = s->reg[r];
        }
    s->fresh = 0;
    if (s->r13w)
        ym_write(chip, 13, s->reg[13]);
}

uint8_t ymstate_volume_of(const ymstate_t *s, int ch) { return s->reg[8 + ch]; }

uint16_t ymstate_tone_of(const ymstate_t *s, int ch)
{
    return (uint16_t)(s->reg[ch * 2] | (uint16_t)(s->reg[ch * 2 + 1] & 0x0Fu) << 8);
}
