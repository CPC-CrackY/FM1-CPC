/* SPDX-License-Identifier: GPL-3.0-only */
/* FM1-CPC-Tracker: instruments (ins.h). */
#include "ins.h"

static void mem0(void *p, uint32_t n)
{
    uint8_t *b = p;
    while (n--)
        *b++ = 0;
}

void ins_init(ins_t *i)
{
    mem0(i, sizeof(*i));
    i->volumeEnv.loop = i->pitchEnv.loop = i->arpEnv.loop = i->noiseEnv.loop = MACRO_NONE;
    i->mode = LINK_SOFT;
    i->hwEnvelopeShape = 8;
}

env_t *ins_env(ins_t *i, int kind)
{
    switch (kind) {
    case ENV_PITCH: return &i->pitchEnv;
    case ENV_ARP: return &i->arpEnv;
    case ENV_NOISE: return &i->noiseEnv;
    default: return &i->volumeEnv;
    }
}

const env_t *ins_env_ro(const ins_t *i, int kind) { return ins_env((ins_t *)i, kind); }

int ins_link(const ins_t *i)
{
    if (!i->useHardwareEnvelope)
        return i->mode == LINK_NOSOFT ? LINK_NOSOFT : LINK_SOFT;
    return i->mode >= LINK_HARD && i->mode < NLINK ? i->mode : LINK_SOFT_TO_HARD;
}

int ins_hw_shape(int shape)
{
    shape &= 15;
    return shape < 4 ? 9 : shape < 8 ? 15 : shape;
}

void env_range(int kind, int *lo, int *hi)
{
    switch (kind) {
    case ENV_PITCH: *lo = -2048; *hi = 2047; break;
    case ENV_ARP: *lo = -64; *hi = 63; break;
    case ENV_NOISE: *lo = 0; *hi = 31; break;
    default: *lo = 0; *hi = 15; break;
    }
}

int env_value(const env_t *e, int kind, int idx)
{
    int lo, hi, v;
    env_range(kind, &lo, &hi);
    if (!e || e->len == 0)
        return kind == ENV_VOL ? 15 : 0;
    if (idx < 0)
        idx = 0;
    if (idx >= e->len)
        idx = e->len - 1;
    v = e->v[idx];
    return v < lo ? lo : v > hi ? hi : v;
}

void env_clamp(env_t *e, int kind)
{
    int k, lo, hi;
    env_range(kind, &lo, &hi);
    if (e->len > MACRO_LEN)
        e->len = MACRO_LEN;
    if (e->len == 0 || (e->loop != MACRO_NONE && e->loop >= e->len))
        e->loop = MACRO_NONE;
    for (k = 0; k < MACRO_LEN; k++)
        e->v[k] = (int16_t)(e->v[k] < lo ? lo : e->v[k] > hi ? hi : e->v[k]);
}

int ins_env_speed(const ins_t *in, int kind, int forced)
{
    if (forced >= 0)
        return forced > 255 ? 255 : forced;
    return in->speed ? in->speed : ins_env_ro(in, kind)->speed;
}

int env_step(const env_t *e, int speed, uint8_t *pos, uint16_t *tick)
{
    if (e->len == 0)
        return 0;
    if (++*tick > (uint16_t)speed) {
        *tick = 0;
        if (++*pos >= e->len) {
            if (e->loop != MACRO_NONE && e->loop < e->len) {
                *pos = e->loop;
            } else {
                *pos = (uint8_t)(e->len - 1);
                return 1;
            }
        }
    }
    return 0;
}

void ins_cell(const ins_t *in, int vpos, int apos, int ppos, int npos, ins_cell_t *c)
{
    int link = ins_link(in);
    int vol = env_value(&in->volumeEnv, ENV_VOL, vpos);
    int arp = env_value(&in->arpEnv, ENV_ARP, apos);
    int pit = env_value(&in->pitchEnv, ENV_PITCH, ppos);
    mem0(c, sizeof(*c));
    c->noise = (uint8_t)env_value(&in->noiseEnv, ENV_NOISE, npos);
    c->shape = (uint8_t)ins_hw_shape(in->hwEnvelopeShape);
    c->ratio = in->hwRatio & 7u;
    c->retrig = in->retrig != 0;
    switch (link) {
    case LINK_NOSOFT:
    case LINK_SOFT:
        c->vol = (uint8_t)vol;
        c->sw_arp = (int16_t)arp;
        c->sw_pitch = (int16_t)pit;
        break;
    case LINK_SOFT_TO_HARD:
        c->sw_arp = (int16_t)arp;
        c->sw_pitch = (int16_t)pit;
        c->hw_pitch = in->hwPitch;
        break;
    case LINK_SOFT_AND_HARD:
        c->sw_arp = (int16_t)arp;
        c->sw_pitch = (int16_t)pit;
        c->hw_arp = in->hwArp;
        c->hw_pitch = in->hwPitch;
        break;
    default:                           /* LINK_HARD, LINK_HARD_TO_SOFT */
        c->hw_arp = (int16_t)(in->hwArp + arp);
        c->hw_pitch = (int16_t)(in->hwPitch + pit);
        break;
    }
    if (link >= LINK_HARD) {
        c->vol = 16;
        if (vol == 0) {                /* the gate */
            link = LINK_NOSOFT;
            c->vol = 0;
        } else if (in->hwEnvelopePeriod && link != LINK_SOFT_TO_HARD) {
            c->force_hw = 1;
            c->hw_period = in->hwEnvelopePeriod;
        }
    }
    c->link = (uint8_t)link;
}

int ins_has_noise(const ins_t *i)
{
    int k;
    for (k = 0; k < i->noiseEnv.len; k++)
        if (i->noiseEnv.v[k] > 0)
            return 1;
    return 0;
}
