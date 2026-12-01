/* SPDX-License-Identifier: GPL-3.0-only */
/* FM1-CPC-Tracker: the song as Arkos Tracker 3 describes it (at3_compat.h, docs/AT3-MAPPING.md). */
#include "at3_compat.h"
#include "../dsp/ym2149.h"

static void mem0(void *p, uint32_t n)
{
    uint8_t *b = p;
    while (n--)
        *b++ = 0;
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* ----------------------------------------------------------------------- names --- */
const char *at3_link_name(int link)
{
    switch (link) {
    case AT3_LINK_SOFT: return "softwareOnly";
    case AT3_LINK_HARD: return "hardwareOnly";
    case AT3_LINK_SOFT_TO_HARD: return "softwareToHardware";
    case AT3_LINK_HARD_TO_SOFT: return "hardwareToSoftware";
    case AT3_LINK_SOFT_AND_HARD: return "softwareAndHardware";
    case AT3_LINK_NOSOFT: return "noSoftwareNoHardware";
    default: return 0;
    }
}

int at3_link_from(int link)
{
    switch (link) {
    case LINK_SOFT: return AT3_LINK_SOFT;
    case LINK_HARD: return AT3_LINK_HARD;
    case LINK_SOFT_TO_HARD: return AT3_LINK_SOFT_TO_HARD;
    case LINK_HARD_TO_SOFT: return AT3_LINK_HARD_TO_SOFT;
    case LINK_SOFT_AND_HARD: return AT3_LINK_SOFT_AND_HARD;
    default: return AT3_LINK_NOSOFT;
    }
}

const char *at3_effect_name(int fx_type)
{
    switch (fx_type) {
    case FX_ARPTAB: return "arpeggioTable";
    case FX_ARP3: return "arpeggio3Notes";
    case FX_ARP4: return "arpeggio4Notes";
    case FX_PITCH_DN: return "pitchDown";
    case FX_FAST_UP: return "fastPitchUp";
    case FX_FAST_DN: return "fastPitchDown";
    case FX_GLIDE: return "pitchGlide";
    case FX_VOL_IN: return "volumeIn";
    case FX_VOL_OUT: return "volumeOut";
    case FX_PTAB: return "pitchTable";
    case FX_SPEED_INS: return "forceInstrumentSpeed";
    case FX_PITCH_UP: return "pitchUp";
    case FX_VOL: return "volume";
    case FX_SPEED_ARP: return "forceArpeggioSpeed";
    case FX_SPEED_PIT: return "forcePitchTableSpeed";
    case FX_RESET: return "reset";
    default: return 0;                     /* FX_NONE; FX_SPEED has no AT3 effect: the speed track */
    }
}

/* ------------------------------------------------------------------ the expressions --- */
static const tab_t *expr_tab(const song_t *s, int is_arp, int index)
{
    if (index < 1 || index >= (is_arp ? NARP : NPIT))
        return 0;
    {
        const tab_t *t = is_arp ? &s->arp[index] : &s->pit[index];
        return t->e.len ? t : 0;
    }
}

static int expr_limit(int is_arp) { return is_arp ? AT3_ARP_MAX : AT3_PITCH_MAX; }

int at3_expression_count(const song_t *s, int is_arp)
{
    int i;
    for (i = (is_arp ? NARP : NPIT) - 1; i >= 1; i--)
        if (expr_tab(s, is_arp, i))
            return i + 1;
    return 1;
}

int at3_expression_info(const song_t *s, int is_arp, int index, at3_expr_info_t *out)
{
    const tab_t *t;
    int k, lim = expr_limit(is_arp);
    mem0(out, sizeof(*out));
    if (index < 0 || index >= (is_arp ? NARP : NPIT))
        return -1;
    t = expr_tab(s, is_arp, index);
    if (!t) {                              /* index 0, or a free slot */
        out->name = "Empty";
        out->hole = 1;
        out->length = 1;
        return 0;
    }
    out->name = t->name;
    out->speed = t->e.speed;
    out->length = t->e.len;
    out->end = (uint8_t)(t->e.len - 1);
    out->loop_start = t->e.loop != MACRO_NONE && t->e.loop < t->e.len ? t->e.loop : out->end;
    for (k = 0; k < t->e.len; k++)
        if (t->e.v[k] < -lim || t->e.v[k] > lim)
            out->clamped = 1;
    return 0;
}

int at3_expression_value(const song_t *s, int is_arp, int index, int pos)
{
    const tab_t *t = expr_tab(s, is_arp, index);
    if (!t || pos < 0 || pos >= t->e.len)
        return 0;
    return clampi(t->e.v[pos], -expr_limit(is_arp), expr_limit(is_arp));
}

/* ------------------------------------------------------------------ the instruments --- */
static int loop_ok(const env_t *e) { return e->len != 0 && e->loop != MACRO_NONE && e->loop < e->len; }

static int ins_blank(const ins_t *in)
{
    int k;
    if (in->name[0] || in->useHardwareEnvelope || in->mode != LINK_SOFT)
        return 0;
    for (k = 0; k < NENV; k++)
        if (ins_env_ro(in, k)->len)
            return 0;
    return 1;
}

static int ins_exported(const song_t *s, int i)
{
    return i >= 1 && i < MAX_INS && (song_ins_used(s, i) || !ins_blank(&s->ins[i]));
}

int at3_ins_count(const song_t *s)
{
    int i;
    for (i = MAX_INS - 1; i >= 1; i--)
        if (ins_exported(s, i))
            return i + 1;
    return 1;
}

/* How the four envelopes become one list of cells.
 * A cell lasts g ticks, g the gcd of the lengths in ticks of the steps of the envelopes that change
 * (an envelope with one value or none does not). Envelope k then holds each value for d[k] cells and
 * its position at cell i is a closed form of i / d[k], the very walk of env_step(). The cells repeat
 * from loop_start, once every envelope that loops has come round (the lcm of their periods); a volume
 * envelope without a loop ends the instrument, as it ends the player's sound. */
typedef struct {
    uint32_t d[NENV];
    uint32_t g, full, loop_start;
    uint8_t ends, mixed, retrig_ok;
} plan_t;

#define SAT 0x100000u

static uint32_t gcd(uint32_t a, uint32_t b)
{
    while (b) {
        uint32_t t = a % b;
        a = b;
        b = t;
    }
    return a;
}

static uint32_t lcm_sat(uint32_t a, uint32_t b)
{
    uint32_t q = a / gcd(a, b);
    return q > SAT / b ? SAT : q * b;
}

static void plan(const ins_t *in, plan_t *p)
{
    uint32_t sp[NENV], g = 0, pre = 0, per = 1;
    int k, rel[NENV];
    const env_t *vol = ins_env_ro(in, ENV_VOL);
    for (k = 0; k < NENV; k++) {
        const env_t *e = ins_env_ro(in, k);
        sp[k] = (uint32_t)ins_env_speed(in, k, -1) + 1u;
        rel[k] = e->len > 1 || (k == ENV_VOL && e->len == 1 && !loop_ok(e));
        if (rel[k])
            g = g ? gcd(g, sp[k]) : sp[k];
    }
    if (!g)
        g = vol->len ? sp[ENV_VOL] : 1u;
    p->g = g;
    p->mixed = 0;
    for (k = 0; k < NENV; k++) {
        p->d[k] = rel[k] ? sp[k] / g : 1u;
        if (p->d[k] != 1u)
            p->mixed = 1;
    }
    p->ends = vol->len && !loop_ok(vol);
    if (p->ends) {
        p->full = p->d[ENV_VOL] * vol->len;
        p->loop_start = 0;
    } else {
        for (k = 0; k < NENV; k++) {
            const env_t *e = ins_env_ro(in, k);
            if (!rel[k])
                continue;
            if (loop_ok(e)) {
                uint32_t a = p->d[k] * e->loop, b = p->d[k] * (uint32_t)(e->len - e->loop);
                pre = a > pre ? a : pre;
                per = lcm_sat(per, b);
            } else {
                uint32_t a = p->d[k] * (uint32_t)(e->len - 1);
                pre = a > pre ? a : pre;
            }
        }
        p->loop_start = pre;
        p->full = pre + per;
    }
    /* retrig starts when the volume envelope's step does: only the same tick as the cell's, if a step is a cell */
    p->retrig_ok = !in->retrig || (vol->len ? sp[ENV_VOL] == g : g == 1u);
}

static int env_pos(const env_t *e, uint32_t d, uint32_t i)
{
    uint32_t s, len = e->len;
    if (len < 2)
        return 0;
    s = i / d;
    if (loop_ok(e)) {
        uint32_t lp = e->loop;
        return (int)(s < lp ? s : lp + (s - lp) % (len - lp));
    }
    return (int)(s < len ? s : len - 1u);
}

/* an arpeggio as AT3's <...ArpeggioNoteInOctave> 0..11 and <...ArpeggioOctave> -10..10 (floor division) */
static void split_arp(int v, uint8_t *note, int8_t *octave, int *fl)
{
    int o;
    if (v > AT3_ARP_MAX || v < -AT3_ARP_MAX) {
        v = clampi(v, -AT3_ARP_MAX, AT3_ARP_MAX);
        *fl |= AT3_IF_ARP_CLAMPED;
    }
    o = v >= 0 ? v / 12 : -((-v + 11) / 12);
    *octave = (int8_t)o;
    *note = (uint8_t)(v - 12 * o);
}

static int16_t pitch_of(int v, int *fl)
{
    if (v > AT3_PITCH_MAX || v < -AT3_PITCH_MAX) {
        v = clampi(v, -AT3_PITCH_MAX, AT3_PITCH_MAX);
        *fl |= AT3_IF_PITCH_CLAMPED;
    }
    return (int16_t)v;
}

static void empty_cell(at3_psg_cell_t *o)
{
    mem0(o, sizeof(*o));
    o->link = AT3_LINK_NOSOFT;
    o->ratio = 4;
    o->hardware_envelope = 8;
}

/* what AT3 holds in a cell for what ins_cell() gives the player; returns AT3_IF_*_CLAMPED bits */
static int convert(const ins_cell_t *c, at3_psg_cell_t *o)
{
    int fl = 0;
    empty_cell(o);
    o->noise = c->noise;
    switch (c->link) {
    case LINK_SOFT:
    case LINK_NOSOFT:
        o->link = c->link == LINK_SOFT ? AT3_LINK_SOFT : AT3_LINK_NOSOFT;
        o->volume = c->vol;
        if (c->link == LINK_SOFT) {
            split_arp(c->sw_arp, &o->primary_arp_note, &o->primary_arp_octave, &fl);
            o->primary_pitch = pitch_of(c->sw_pitch, &fl);
        }
        break;
    case LINK_SOFT_TO_HARD:
        o->link = AT3_LINK_SOFT_TO_HARD;
        split_arp(c->sw_arp, &o->primary_arp_note, &o->primary_arp_octave, &fl);
        o->primary_pitch = pitch_of(c->sw_pitch, &fl);
        o->secondary_pitch = pitch_of(c->hw_pitch, &fl);
        o->ratio = c->ratio;
        o->hardware_envelope = c->shape;
        break;
    case LINK_SOFT_AND_HARD:
        o->link = AT3_LINK_SOFT_AND_HARD;
        split_arp(c->sw_arp, &o->primary_arp_note, &o->primary_arp_octave, &fl);
        o->primary_pitch = pitch_of(c->sw_pitch, &fl);
        o->secondary_period = c->force_hw ? c->hw_period : 0;
        split_arp(c->hw_arp, &o->secondary_arp_note, &o->secondary_arp_octave, &fl);
        o->secondary_pitch = pitch_of(c->hw_pitch, &fl);
        o->hardware_envelope = c->shape;
        break;
    default:                               /* LINK_HARD, LINK_HARD_TO_SOFT: the primary side is the envelope */
        o->link = c->link == LINK_HARD ? AT3_LINK_HARD : AT3_LINK_HARD_TO_SOFT;
        o->primary_period = c->force_hw ? c->hw_period : 0;
        split_arp(c->hw_arp, &o->primary_arp_note, &o->primary_arp_octave, &fl);
        o->primary_pitch = pitch_of(c->hw_pitch, &fl);
        if (c->link == LINK_HARD_TO_SOFT)
            o->ratio = c->ratio;
        o->hardware_envelope = c->shape;
        break;
    }
    return fl;
}

/* the cell at a tick of the unrolled instrument: the player's ins_cell() at the envelopes' positions */
static int cell_at(const ins_t *in, const plan_t *p, uint32_t i, at3_psg_cell_t *o)
{
    ins_cell_t c;
    ins_cell(in, env_pos(&in->volumeEnv, p->d[ENV_VOL], i), env_pos(&in->arpEnv, p->d[ENV_ARP], i),
             env_pos(&in->pitchEnv, p->d[ENV_PITCH], i), env_pos(&in->noiseEnv, p->d[ENV_NOISE], i), &c);
    return convert(&c, o);
}

int at3_ins_info(const song_t *s, int ins, at3_ins_info_t *out)
{
    const ins_t *in;
    plan_t p;
    uint32_t i;
    at3_psg_cell_t cell;
    mem0(out, sizeof(*out));
    if (ins < 0 || ins >= MAX_INS)
        return -1;
    out->name = "Empty";
    out->hole = 1;
    out->speed = AT3_EMPTY_INS_SPEED;
    out->looping = 1;
    out->length = 1;
    out->full_length = 1;
    if (ins == INS_EMPTY || !ins_exported(s, ins))
        return 0;
    in = &s->ins[ins];
    plan(in, &p);
    out->name = in->name;
    out->hole = 0;
    out->speed = (uint8_t)(p.g - 1u);
    out->retrig = in->retrig != 0;
    out->full_length = p.full;
    out->length = (uint16_t)(p.full > AT3_MAX_CELLS ? AT3_MAX_CELLS : p.full);
    out->end = (uint16_t)(out->length - 1u);
    out->looping = !p.ends;
    if (p.ends)
        out->loop_start = 0;
    else
        out->loop_start = (uint16_t)(p.loop_start < out->end ? p.loop_start : out->end);
    if (p.full > AT3_MAX_CELLS)
        out->flags |= AT3_IF_TRUNCATED;
    if (p.mixed)
        out->flags |= AT3_IF_SPEED_MIXED;
    if (!p.retrig_ok)
        out->flags |= AT3_IF_RETRIG_LEGATO;
    if (ins_link(in) >= LINK_HARD && (in->hwEnvelopeShape & 15u) < 8u)
        out->flags |= AT3_IF_SHAPE_REMAPPED;
    for (i = 0; i < out->length; i++)
        out->flags = (uint16_t)(out->flags | cell_at(in, &p, i, &cell));
    return 0;
}

int at3_psg_instrument_cell(const song_t *s, int ins, int index, at3_psg_cell_t *out)
{
    plan_t p;
    uint32_t len;
    if (ins < 0 || ins >= MAX_INS || index < 0) {
        empty_cell(out);
        return -1;
    }
    if (ins == INS_EMPTY || !ins_exported(s, ins)) {
        empty_cell(out);
        return index == 0 ? 0 : -1;
    }
    plan(&s->ins[ins], &p);
    len = p.full > AT3_MAX_CELLS ? AT3_MAX_CELLS : p.full;
    if ((uint32_t)index >= len) {
        empty_cell(out);
        return -1;
    }
    return cell_at(&s->ins[ins], &p, (uint32_t)index, out);
}

/* ---------------------------------------------------------------- the cells, tracks --- */
int at3_cell(const song_t *s, int trk, int row, at3_cell_t *out)
{
    const cell_t *c;
    int f;
    mem0(out, sizeof(*out));
    out->note = -1;
    out->instrument = -1;
    if (trk < 0 || trk >= MAX_TRK || row < 0 || row >= s->rows || s->trk[trk] == TRK_NONE)
        return 0;
    c = &s->pool[s->trk[trk] + row];
    if (c->note == NOTE_RST) {
        out->note = AT3_RST_NOTE;
        out->instrument = AT3_RST_INSTRUMENT;
    } else if (c->note >= 1 && c->note <= NOTE_MAX) {
        out->note = (int16_t)(c->note - 1);
        out->instrument = c->ins < MAX_INS ? (int16_t)c->ins : (int16_t)-1;
    }
    for (f = 0; f < FX_SLOTS; f++) {
        int t = fx_type(c->fx[f]);
        if (t == FX_NONE || t == FX_SPEED || t >= FX_NTYPES)
            continue;
        out->effect[out->n_effects].slot = (uint8_t)f;
        out->effect[out->n_effects].type = (uint8_t)t;
        out->effect[out->n_effects].value = (uint16_t)(fx_value(c->fx[f]) & fx_max(t));
        out->n_effects++;
    }
    return out->note >= 0 || out->n_effects > 0;
}

/* CellEffectsChecker::checkEffects (business/song/cells/CellEffectsChecker.cpp), rule for rule */
unsigned at3_cell_ignored(const at3_cell_t *c)
{
    int i, reset_slot = -1, vol = 0, vslide = 0, pitch = 0, ptab = 0, arp = 0, resets = 0, fs_arp = 0, fs_ins = 0, fs_pit = 0;
    int has_note = c->note >= 0, has_ins = c->instrument >= 0;
    unsigned mask = 0;
    for (i = 0; i < c->n_effects; i++)
        if (c->effect[i].type == FX_RESET) {
            reset_slot = c->effect[i].slot;
            break;
        }
    for (i = 0; i < c->n_effects; i++)
        if (c->effect[i].slot < reset_slot)
            mask |= 1u << c->effect[i].slot;
    for (i = 0; i < c->n_effects; i++) {
        int zero = c->effect[i].value == 0, rf = resets > 0, glide = c->effect[i].type == FX_GLIDE, bad = 0;
        switch (c->effect[i].type) {
        case FX_RESET:
            bad = resets++ > 0;
            break;
        case FX_VOL:
            bad = vol++ > 0 || vslide > 0 || resets > 0;
            break;
        case FX_VOL_IN:
        case FX_VOL_OUT:
            bad = vslide++ > 0 || (zero && rf);
            break;
        case FX_ARPTAB:
        case FX_ARP3:
        case FX_ARP4:
            bad = arp++ > 0 || fs_arp > 0 || (zero && rf);
            break;
        case FX_PITCH_UP:
        case FX_PITCH_DN:
        case FX_FAST_UP:
        case FX_FAST_DN:
        case FX_GLIDE:
            bad = pitch++ > 0 || (zero && rf) || (rf && glide) || (has_note && has_ins && glide) ||
                  (has_note && has_ins && zero) || (has_note && !has_ins && zero && glide);
            break;
        case FX_PTAB:
            bad = ptab++ > 0 || fs_pit > 0 || (zero && rf);
            break;
        case FX_SPEED_ARP:
            bad = fs_arp++ > 0 || (zero && rf);
            break;
        case FX_SPEED_INS:
            bad = fs_ins++ > 0 || (zero && rf);
            break;
        case FX_SPEED_PIT:
            bad = fs_pit++ > 0 || (zero && rf);
            break;
        default:
            break;
        }
        if (bad)
            mask |= 1u << c->effect[i].slot;
    }
    return mask;
}

int at3_track_used(const song_t *s, int trk)
{
    int r;
    at3_cell_t c;
    for (r = 0; r < s->rows; r++)
        if (at3_cell(s, trk, r, &c))
            return 1;
    return 0;
}

int at3_speed(const song_t *s, int pat, int row)
{
    int ch, f, v = 0;
    for (ch = 0; ch < NCH; ch++) {
        const cell_t *c = song_cell_ro(s, pat, ch, row);
        if (!c)
            continue;
        for (f = 0; f < FX_SLOTS; f++)
            if (fx_type(c->fx[f]) == FX_SPEED && fx_value(c->fx[f]) >= 1)
                v = fx_value(c->fx[f]);
    }
    return v;
}

/* ------------------------------------------------------- positions, patterns, the song --- */
int at3_position(const song_t *s, int pos, at3_position_t *out)
{
    int ch;
    mem0(out, sizeof(*out));
    if (pos < 0 || pos >= s->nord)
        return -1;
    out->pattern = s->ord[pos].pat;
    out->height = (uint16_t)song_pos_height(s, pos);
    for (ch = 0; ch < NCH; ch++)
        out->transpose[ch] = s->ord[pos].transpose[ch];
    out->marker = s->ord[pos].marker;
    return 0;
}

int at3_marker_name(uint8_t marker, char out[4])
{
    int n = 0;
    if (marker >= 100)
        out[n++] = (char)('0' + marker / 100);
    if (marker >= 10)
        out[n++] = (char)('0' + marker / 10 % 10);
    if (marker)
        out[n++] = (char)('0' + marker % 10);
    out[n] = 0;
    return n;
}

int at3_pattern(const song_t *s, int pat, at3_pattern_t *out)
{
    int ch;
    mem0(out, sizeof(*out));
    if (pat < 0 || pat >= MAX_PAT)
        return -1;
    for (ch = 0; ch < NCH; ch++) {
        int own = pat * NCH + ch;
        out->track[ch] = (uint16_t)own;
        out->linked[ch] = s->pat[pat].trk[ch] != own ? (int32_t)s->pat[pat].trk[ch] : -1;
    }
    out->speed_track = (uint16_t)pat;
    out->event_track = (uint16_t)pat;
    return 0;
}

static int pattern_count(const song_t *s)
{
    int i, p, n = 1;
    for (i = 0; i < s->nord; i++)
        if (s->ord[i].pat + 1 > n)
            n = s->ord[i].pat + 1;
    for (p = n; p < MAX_PAT; p++)
        if (!song_pat_empty(s, p))
            n = p + 1;
    return n;
}

/* the row highlights in AT3's units: rows, then a multiple of them; exact = 1 when nothing was bent */
static int highlights(const song_t *s, uint8_t *primary, uint8_t *secondary)
{
    int exact = 1, h0 = s->hl[0], h1 = s->hl[1];
    if (h0 < 1) {
        h0 = 4;
        exact = 0;
    }
    if (h1 >= 2 * h0) {
        *secondary = (uint8_t)(h1 / h0);
        exact = exact && h1 % h0 == 0;
    } else {
        *secondary = 4;
        exact = 0;
    }
    *primary = (uint8_t)h0;
    return exact;
}

void at3_song(const song_t *s, at3_song_t *out)
{
    int p, ch, n;
    mem0(out, sizeof(*out));
    out->psg_type = s->clock == CLK_ST ? "ym" : "ay";
    out->psg_frequency_hz = song_clock(s);
    out->reference_hz = (uint16_t)clampi(s->ref_hz, AT3_MIN_REF_HZ, AT3_MAX_REF_HZ);
    out->replay_hz = (uint16_t)clampi(s->tempo, AT3_MIN_REPLAY_HZ, AT3_MAX_REPLAY_HZ);
    out->mixing_output = s->stereo == YM_STEREO_ABC ? "ABC" : s->stereo == YM_STEREO_ACB ? "ACB" : "center";
    out->initial_speed = s->speed;
    highlights(s, &out->highlight, &out->secondary_highlight);
    out->loop_start = s->loop < s->nord ? s->loop : 0;
    out->end_position = (uint16_t)(s->nord - 1);
    out->positions = s->nord;
    out->patterns = (uint16_t)pattern_count(s);
    n = out->patterns * NCH;
    for (p = 0; p < out->patterns; p++)
        for (ch = 0; ch < NCH; ch++)
            if (s->pat[p].trk[ch] + 1 > n)
                n = s->pat[p].trk[ch] + 1;
    out->tracks = (uint16_t)n;
    out->instruments = (uint16_t)at3_ins_count(s);
    out->arpeggios = (uint16_t)at3_expression_count(s, 1);
    out->pitches = (uint16_t)at3_expression_count(s, 0);
}

/* ------------------------------------------------------------------------ the report --- */
const char *at3_report_name(int cat)
{
    switch (cat) {
    case AT3_L_INS_ARP: return "instrument arpeggio past +-119, clamped";
    case AT3_L_INS_PITCH: return "instrument pitch past +-4095, clamped";
    case AT3_L_INS_TRUNCATED: return "instrument too long once unrolled, truncated";
    case AT3_L_INS_SPEED_FX: return "effect s on envelopes with different speeds";
    case AT3_L_INS_RETRIG: return "retrig on a legato note starts at another tick";
    case AT3_L_INS_ALONE: return "instrument without a note, dropped";
    case AT3_L_SPEED_CONFLICT: return "two different T effects on one row, the last wins";
    case AT3_L_TABLE: return "table value out of range, clamped";
    case AT3_L_REF_HZ: return "reference frequency out of 100..1000, clamped";
    case AT3_L_TEMPO: return "replay frequency below 5 Hz, raised to 5";
    case AT3_L_HIGHLIGHT: return "row highlights changed to AT3's";
    case AT3_L_FX_VALUE: return "effect value past its AT3 digits, masked";
    case AT3_L_FX_IGNORED: return "effect that AT3's player clears (CellEffectsChecker)";
    case AT3_I_SPEED_MOVED: return "speed track cells made from T effects";
    case AT3_I_RST_INS: return "RST with an instrument: instrument 0";
    case AT3_I_MARKER: return "markers written as names";
    case AT3_I_SHAPE: return "instruments with hardware shape 0..7 (9 or 15)";
    default: return 0;
    }
}

static void note(at3_report_t *r, int cat, int where)
{
    if (!r->count[cat]++)
        r->first[cat] = where;
}

void at3_report(const song_t *s, at3_report_t *r)
{
    int i, p, ch, row, f, np, uses_s = 0, is_arp;
    uint8_t seen[MAX_TRK];
    uint8_t h0, h1;
    at3_ins_info_t ii;
    at3_expr_info_t ei;
    mem0(r, sizeof(*r));
    for (i = 0; i < AT3_NREPORT; i++)
        r->first[i] = -1;
    mem0(seen, sizeof(seen));

    if (s->ref_hz < AT3_MIN_REF_HZ || s->ref_hz > AT3_MAX_REF_HZ)
        note(r, AT3_L_REF_HZ, 0);
    if (s->tempo < AT3_MIN_REPLAY_HZ)
        note(r, AT3_L_TEMPO, 0);
    if (!highlights(s, &h0, &h1))
        note(r, AT3_L_HIGHLIGHT, 0);
    for (i = 0; i < s->nord; i++)
        if (s->ord[i].marker)
            note(r, AT3_I_MARKER, i);

    np = pattern_count(s);
    for (p = 0; p < np; p++) {
        for (row = 0; row < s->rows; row++) {
            int speed = 0, conflict = 0;
            for (ch = 0; ch < NCH; ch++) {
                const cell_t *c = song_cell_ro(s, p, ch, row);
                if (!c)
                    continue;
                for (f = 0; f < FX_SLOTS; f++)
                    if (fx_type(c->fx[f]) == FX_SPEED && fx_value(c->fx[f]) >= 1) {
                        conflict = conflict || (speed && speed != fx_value(c->fx[f]));
                        speed = fx_value(c->fx[f]);
                    }
            }
            if (speed)
                note(r, AT3_I_SPEED_MOVED, p);
            if (conflict)
                note(r, AT3_L_SPEED_CONFLICT, p);
        }
        for (ch = 0; ch < NCH; ch++) {      /* each track once, wherever it is shared */
            int k = s->pat[p].trk[ch];
            if (seen[k]++ || s->trk[k] == TRK_NONE)
                continue;
            for (row = 0; row < s->rows; row++) {
                const cell_t *c = &s->pool[s->trk[k] + row];
                at3_cell_t ac;
                unsigned ign;
                at3_cell(s, k, row, &ac);
                for (ign = at3_cell_ignored(&ac); ign; ign &= ign - 1)
                    note(r, AT3_L_FX_IGNORED, p);
                if (c->note == NOTE_NONE && c->ins != INS_NONE)
                    note(r, AT3_L_INS_ALONE, p);
                if (c->note == NOTE_RST && c->ins != INS_NONE)
                    note(r, AT3_I_RST_INS, p);
                for (f = 0; f < FX_SLOTS; f++) {
                    int t = fx_type(c->fx[f]);
                    if (t == FX_SPEED_INS)
                        uses_s = 1;
                    if (t != FX_NONE && fx_value(c->fx[f]) > fx_max(t))
                        note(r, AT3_L_FX_VALUE, p);
                }
            }
        }
    }

    for (i = 1; i < MAX_INS; i++) {
        if (!ins_exported(s, i) || at3_ins_info(s, i, &ii))
            continue;
        if (ii.flags & AT3_IF_ARP_CLAMPED)
            note(r, AT3_L_INS_ARP, i);
        if (ii.flags & AT3_IF_PITCH_CLAMPED)
            note(r, AT3_L_INS_PITCH, i);
        if (ii.flags & AT3_IF_TRUNCATED)
            note(r, AT3_L_INS_TRUNCATED, i);
        if ((ii.flags & AT3_IF_SPEED_MIXED) && uses_s)
            note(r, AT3_L_INS_SPEED_FX, i);
        if (ii.flags & AT3_IF_RETRIG_LEGATO)
            note(r, AT3_L_INS_RETRIG, i);
        if (ii.flags & AT3_IF_SHAPE_REMAPPED)
            note(r, AT3_I_SHAPE, i);
    }
    for (is_arp = 0; is_arp < 2; is_arp++)
        for (i = 1; i < (is_arp ? NARP : NPIT); i++)
            if (!at3_expression_info(s, is_arp, i, &ei) && ei.clamped)
                note(r, AT3_L_TABLE, is_arp ? i : 100 + i);
}

