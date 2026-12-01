/* SPDX-License-Identifier: GPL-3.0-only */
/* The Arkos Tracker 3 view of a song (trk/at3_compat.c, docs/AT3-MAPPING.md): every instrument
 * unrolled into AT3's cells and compared, tick by tick, with the player's own stepping (ins_cell)
 * and with ChannelPlayer's arithmetic on those cells (rewritten here from its source), then the
 * expressions, effects, speed track, positions, patterns, tracks, limits and the report.
 * With a directory as argument it also writes fixtures (a stream and the view as text) for
 * tests/at3_aks_test.py, which compares them with what tools/fm1c2aks.py writes. */
#include <string.h>
#include "check.h"
#include "../../firmware/src/trk/at3_compat.h"
#include "../../firmware/src/trk/demo_song.h"
#include "../../firmware/src/trk/player.h"
#include "../../firmware/src/trk/presets_ym.h"

song_t song;

static uint32_t rs = 4242;
static uint32_t rnd(void)
{
    rs ^= rs << 13;
    rs ^= rs >> 17;
    rs ^= rs << 5;
    return rs;
}
static int rnd_n(int n) { return (int)(rnd() % (uint32_t)n); }
static int rnd_r(int lo, int hi) { return lo + rnd_n(hi - lo + 1); }

static void new_song(int rows, int speed)
{
    song_init(&song);
    song.rows = (uint8_t)rows;
    song.speed = (uint8_t)speed;
}

static ins_t *mk(int i, int mode)
{
    ins_t *in = &song.ins[i];
    ins_init(in);
    strcpy(in->name, "T");
    in->mode = (uint8_t)mode;
    if (mode >= LINK_HARD) {
        in->useHardwareEnvelope = 1;
        in->hwEnvelopeShape = 10;
    }
    return in;
}

static void setenv_(env_t *e, int kind, int loop, int speed, int n, const int *v)
{
    int k;
    memset(e, 0, sizeof(*e));
    e->len = (uint8_t)n;
    e->loop = (uint8_t)loop;
    e->speed = (uint8_t)speed;
    for (k = 0; k < n; k++)
        e->v[k] = (int16_t)v[k];
    env_clamp(e, kind);
}
#define ENVS(e, kind, loop, speed, ...) \
    do { static const int v_[] = {__VA_ARGS__}; setenv_(e, kind, loop, speed, (int)(sizeof(v_) / sizeof(v_[0])), v_); } while (0)

#define FX(t, v) fx_make(t, v)
static void cellx(int pat, int ch, int row, int note, int ins, int f0, int f1, int f2, int f3)
{
    cell_t *c = song_cell_w(&song, pat, ch, row);
    c->note = (uint8_t)note;
    c->ins = (uint8_t)ins;
    c->fx[0] = (uint16_t)f0;
    c->fx[1] = (uint16_t)f1;
    c->fx[2] = (uint16_t)f2;
    c->fx[3] = (uint16_t)f3;
}
static void cell(int pat, int ch, int row, int note, int ins, int f0, int f1) { cellx(pat, ch, row, note, ins, f0, f1, 0, 0); }

static void play_from(int ticks_before_check)
{
    player_init(48000);
    player.frame_hook = 0;
    player.row_hook = 0;
    player.stop_at_end = 0;
    player_post(PC_PLAY, 0, 0, 0);
    player_run_commands();
    (void)ticks_before_check;
}

/* ------------------------------------------------------------------------------------------- */
/* Arkos Tracker 3's side, from the serialized names and ChannelPlayer.cpp                        */
static const char *const AT3_LINK_STR[AT3_NLINK] = {"softwareOnly", "hardwareOnly", "softwareToHardware",
                                                    "hardwareToSoftware", "softwareAndHardware", "noSoftwareNoHardware"};
static const int AT3_TO_FM[AT3_NLINK] = {LINK_SOFT, LINK_HARD, LINK_SOFT_TO_HARD, LINK_HARD_TO_SOFT, LINK_SOFT_AND_HARD, LINK_NOSOFT};

static int arp_of(int note_in_octave, int octave) { return note_in_octave + 12 * octave; }
static int wrap(int x, int max)
{
    int m = max + 1;
    x %= m;
    return x < 0 ? x + m : x;
}

typedef struct {
    int link, vol, noise, tone, sw, hw;
} at3_out_t;

/* ChannelPlayer::playPsgInstrumentFrame on an AT3 cell, for a track note 0..127 with no slide or table */
static void at3_eval(const at3_psg_cell_t *a, int note, at3_out_t *o)
{
    int l = a->link;
    int soft_basis = l != AT3_LINK_HARD && l != AT3_LINK_HARD_TO_SOFT;   /* SpreadPsgInstrumentCell::buildLowLevelCell */
    int sper = soft_basis ? a->primary_period : a->secondary_period;
    int sarp = soft_basis ? arp_of(a->primary_arp_note, a->primary_arp_octave) : arp_of(a->secondary_arp_note, a->secondary_arp_octave);
    int spit = soft_basis ? a->primary_pitch : a->secondary_pitch;
    int hper = soft_basis ? a->secondary_period : a->primary_period;
    int harp = soft_basis ? arp_of(a->secondary_arp_note, a->secondary_arp_octave) : arp_of(a->primary_arp_note, a->primary_arp_octave);
    int hpit = soft_basis ? a->secondary_pitch : a->primary_pitch;
    int sw = 0, hw = 0;
    memset(o, 0, sizeof(*o));
    o->link = l;
    o->noise = a->noise;
    o->tone = l != AT3_LINK_HARD && l != AT3_LINK_NOSOFT;
    o->vol = l == AT3_LINK_SOFT || l == AT3_LINK_NOSOFT ? a->volume : 16;
    if (l == AT3_LINK_SOFT || l == AT3_LINK_SOFT_TO_HARD || l == AT3_LINK_SOFT_AND_HARD)
        sw = sper ? sper : player_period(note + sarp + 1) - spit;
    if (l == AT3_LINK_SOFT_TO_HARD) {
        hw = sw >> a->ratio;
        if (a->ratio > 0 && ((sw >> (a->ratio - 1)) & 1))
            hw++;
        hw -= hpit;
    } else if (l == AT3_LINK_HARD || l == AT3_LINK_HARD_TO_SOFT || l == AT3_LINK_SOFT_AND_HARD) {
        hw = hper ? hper : player_period(note + harp + 1) - hpit;
    }
    if (l == AT3_LINK_HARD_TO_SOFT)
        sw = hw * (1 << a->ratio) - spit;
    o->sw = wrap(sw, 0xFFF);
    o->hw = wrap(hw, 0xFFFF);
}

/* the cell ins_cell() gives, built the other way round from at3_compat.c: the expected AT3 cell */
static void expect_cell(const ins_cell_t *c, at3_psg_cell_t *e)
{
    memset(e, 0, sizeof(*e));
    e->link = AT3_LINK_NOSOFT;
    e->ratio = 4;
    e->hardware_envelope = 8;
    e->noise = c->noise;
#define SET_ARP(pn, po, v) \
    do { int o_ = ((v) + 120) / 12 - 10; (po) = (int8_t)o_; (pn) = (uint8_t)((v) - 12 * o_); } while (0)
    switch (c->link) {
    case LINK_NOSOFT:
        e->volume = c->vol;
        break;
    case LINK_SOFT:
        e->link = AT3_LINK_SOFT;
        e->volume = c->vol;
        SET_ARP(e->primary_arp_note, e->primary_arp_octave, c->sw_arp);
        e->primary_pitch = c->sw_pitch;
        break;
    case LINK_SOFT_TO_HARD:
        e->link = AT3_LINK_SOFT_TO_HARD;
        SET_ARP(e->primary_arp_note, e->primary_arp_octave, c->sw_arp);
        e->primary_pitch = c->sw_pitch;
        e->ratio = c->ratio;
        e->hardware_envelope = c->shape;
        e->secondary_pitch = c->hw_pitch;
        break;
    case LINK_SOFT_AND_HARD:
        e->link = AT3_LINK_SOFT_AND_HARD;
        SET_ARP(e->primary_arp_note, e->primary_arp_octave, c->sw_arp);
        e->primary_pitch = c->sw_pitch;
        e->hardware_envelope = c->shape;
        e->secondary_period = c->force_hw ? c->hw_period : 0;
        SET_ARP(e->secondary_arp_note, e->secondary_arp_octave, c->hw_arp);
        e->secondary_pitch = c->hw_pitch;
        break;
    default:
        e->link = c->link == LINK_HARD ? AT3_LINK_HARD : AT3_LINK_HARD_TO_SOFT;
        if (c->link == LINK_HARD_TO_SOFT)
            e->ratio = c->ratio;
        e->hardware_envelope = c->shape;
        e->primary_period = c->force_hw ? c->hw_period : 0;
        SET_ARP(e->primary_arp_note, e->primary_arp_octave, c->hw_arp);
        e->primary_pitch = c->hw_pitch;
        break;
    }
#undef SET_ARP
}

static int same(const at3_psg_cell_t *a, const at3_psg_cell_t *b) { return memcmp(a, b, sizeof(*a)) == 0; }

static at3_psg_cell_t cells[AT3_MAX_CELLS];

/* ------------------------------------------------------------------------------------------- */
/* An instrument, stepped as the player steps it and as ChannelPlayer steps AT3's. Returns 1 if all alike */
static int walk(const ins_t *in, int slot, int max_ticks, int *length_out)
{
    at3_ins_info_t ii;
    at3_psg_cell_t past;
    uint8_t pos[NENV] = {0, 0, 0, 0};
    uint16_t tk[NENV] = {0, 0, 0, 0};
    int t, k, line = 0, atick = 0, aended = 0, pended = 0, ok = 1, limit;
    song.ins[slot] = *in;
    ok &= at3_ins_info(&song, slot, &ii) == 0;
    ok &= !ii.hole && ii.length >= 1 && ii.length <= AT3_MAX_CELLS && ii.end == ii.length - 1u;
    for (k = 0; k < ii.length; k++)
        ok &= at3_psg_instrument_cell(&song, slot, k, &cells[k]) >= 0;
    ok &= at3_psg_instrument_cell(&song, slot, ii.length, &past) == -1;
    limit = (ii.flags & AT3_IF_TRUNCATED) ? ii.length * (ii.speed + 1) : max_ticks;
    for (t = 0; t < max_ticks && t < limit && ok; t++) {
        if (pended != aended) {
            ok = 0;
            break;
        }
        if (!pended) {
            ins_cell_t c;
            at3_psg_cell_t e;
            ins_cell(in, pos[ENV_VOL], pos[ENV_ARP], pos[ENV_PITCH], pos[ENV_NOISE], &c);
            expect_cell(&c, &e);
            if (!same(&e, &cells[line])) {
                printf("    slot %d tick %d line %d: link %d/%d vol %d/%d\n", slot, t, line, e.link, cells[line].link, e.volume,
                       cells[line].volume);
                ok = 0;
            }
            for (k = 0; k < NENV; k++)
                if (env_step(ins_env_ro(in, k), ins_env_speed(in, k, -1), &pos[k], &tk[k]) && k == ENV_VOL) {
                    pended = 1;
                    break;
                }
        }
        if (!aended && ++atick > ii.speed) {
            atick = 0;
            if (++line > ii.end) {
                if (ii.looping)
                    line = ii.loop_start;
                else
                    aended = 1;
            }
        }
    }
    *length_out = ii.length;
    return ok;
}

/* the same instrument played by the player on a held note, against ChannelPlayer's arithmetic on the AT3 cells */
static int e2e(const ins_t *in, int max_ticks)
{
    at3_ins_info_t ii;
    int t, k, line = 0, atick = 0, ended = 0, ok = 1, limit;
    new_song(128, 16);
    song.ins[1] = *in;
    ok &= at3_ins_info(&song, 1, &ii) == 0;
    for (k = 0; k < ii.length; k++)
        ok &= at3_psg_instrument_cell(&song, 1, k, &cells[k]) >= 0;
    cell(0, 0, 0, 61, 1, 0, 0);
    play_from(0);
    limit = (ii.flags & AT3_IF_TRUNCATED) ? ii.length * (ii.speed + 1) : max_ticks;
    for (t = 0; t < max_ticks && t < limit && ok; t++) {
        at3_out_t o;
        const chan_t *ch;
        int soft, hard;
        player_step();
        ch = &player.ch[0];
        if (ended) {
            memset(&o, 0, sizeof(o));
            o.link = AT3_LINK_NOSOFT;
        } else {
            at3_eval(&cells[line], 60, &o);
        }
        soft = o.link == AT3_LINK_SOFT || o.link == AT3_LINK_SOFT_TO_HARD || o.link == AT3_LINK_SOFT_AND_HARD ||
               o.link == AT3_LINK_HARD_TO_SOFT;
        hard = o.link == AT3_LINK_HARD || o.link == AT3_LINK_SOFT_TO_HARD || o.link == AT3_LINK_SOFT_AND_HARD ||
               o.link == AT3_LINK_HARD_TO_SOFT;
        if (ch->link != AT3_TO_FM[o.link] || ch->vol != o.vol || ch->noise != o.noise || ch->tone != o.tone ||
            (soft && ch->period != o.sw) || (hard && ch->hw_period != o.hw)) {
            printf("    tick %d line %d: link %d/%d vol %d/%d noise %d/%d tone %d/%d period %d/%d hw %d/%d\n", t, line, ch->link,
                   AT3_TO_FM[o.link], ch->vol, o.vol, ch->noise, o.noise, ch->tone, o.tone, ch->period, o.sw, ch->hw_period, o.hw);
            ok = 0;
        }
        if (!ended && ++atick > ii.speed) {
            atick = 0;
            if (++line > ii.end) {
                if (ii.looping)
                    line = ii.loop_start;
                else
                    ended = 1;
            }
        }
    }
    return ok;
}

static int ticks_for(const at3_ins_info_t *ii, int cap)
{
    uint32_t n = ii->full_length * ((uint32_t)ii->speed + 1u) * 2u + 3u;
    return n > (uint32_t)cap ? cap : (int)n;
}

static void test_link_names(void)
{
    int l;
    for (l = 0; l < AT3_NLINK; l++)
        CHECK(at3_link_name(l) && strcmp(at3_link_name(l), AT3_LINK_STR[l]) == 0);
    CHECK(at3_link_name(AT3_NLINK) == 0);
    CHECK(at3_link_name(-1) == 0);
    for (l = 0; l < NLINK; l++)
        CHECK_EQ(AT3_TO_FM[at3_link_from(l)], l);
    CHECK_EQ(at3_link_from(NLINK), AT3_LINK_NOSOFT);
}

static void test_presets(void)
{
    int i, longest = 0, shapes = 0;
    for (i = 0; i < NPRESET_YM; i++) {
        ins_t in;
        at3_ins_info_t ii;
        int len;
        preset_ym(i, &in);
        song_init(&song);
        song.ins[1] = in;
        CHECK(walk(&in, 1, 6000, &len));
        CHECK_EQ(at3_ins_info(&song, 1, &ii), 0);
        CHECK(ii.flags == 0 || ii.flags == AT3_IF_SHAPE_REMAPPED || ii.flags == AT3_IF_SPEED_MIXED ||
              ii.flags == (AT3_IF_SHAPE_REMAPPED | AT3_IF_SPEED_MIXED));
        CHECK((ii.flags & (AT3_IF_TRUNCATED | AT3_IF_ARP_CLAMPED | AT3_IF_PITCH_CLAMPED)) == 0);
        CHECK_EQ(ii.retrig, in.retrig != 0);
        CHECK(strcmp(ii.name, in.name) == 0);
        if (ii.full_length > (uint32_t)longest)
            longest = (int)ii.full_length;
        shapes += (ii.flags & AT3_IF_SHAPE_REMAPPED) != 0;
        if (!e2e(&in, ticks_for(&ii, 1900))) {
            printf("  preset %d (%s)\n", i, in.name);
            CHECK(0);
        }
    }
    CHECK(longest <= AT3_MAX_CELLS);
    printf("  longest preset unrolled: %d cells; presets with shape 0..7: %d\n", longest, shapes);
}

static void rand_env(env_t *e, int lo, int hi)
{
    static const int SPEEDS[8] = {0, 0, 1, 1, 2, 3, 5, 7};
    static const int LENS[10] = {0, 1, 2, 3, 4, 5, 6, 8, 12, 48};
    int k, n = LENS[rnd_n(10)];
    memset(e, 0, sizeof(*e));
    e->len = (uint8_t)n;
    e->loop = (uint8_t)(n == 0 || rnd_n(3) == 0 ? MACRO_NONE : rnd_n(n));
    e->speed = (uint8_t)SPEEDS[rnd_n(8)];
    for (k = 0; k < n; k++)
        e->v[k] = (int16_t)rnd_r(lo, hi);
}

static void rand_ins(ins_t *in, int calm)
{
    ins_init(in);
    strcpy(in->name, "R");
    rand_env(&in->volumeEnv, calm ? 1 : 0, 15);
    rand_env(&in->pitchEnv, -2047, 2047);
    rand_env(&in->arpEnv, calm ? -40 : -64, calm ? 40 : 63);
    rand_env(&in->noiseEnv, 0, 31);
    in->useHardwareEnvelope = (uint8_t)rnd_n(2);
    in->mode = (uint8_t)rnd_n(NLINK);
    in->hwRatio = (uint8_t)rnd_n(8);
    in->hwArp = (int8_t)rnd_r(-20, 20);
    in->hwPitch = (int16_t)rnd_r(-2000, 2000);
    in->hwEnvelopeShape = (uint8_t)rnd_n(16);
    in->hwEnvelopePeriod = rnd_n(3) == 0 ? (uint16_t)rnd_r(1, 0xFFFF) : 0;
    in->retrig = (uint8_t)rnd_n(2);
    in->speed = rnd_n(4) == 0 ? (uint8_t)rnd_r(1, 4) : 0;
}

static void test_random(void)
{
    int i, len, truncated = 0, mixed = 0, ended = 0, retrig_bad = 0;
    for (i = 0; i < 4000; i++) {
        ins_t in;
        at3_ins_info_t ii;
        rand_ins(&in, 0);
        song_init(&song);
        if (!walk(&in, 7, 3000, &len)) {
            printf("  random instrument %d\n", i);
            CHECK(0);
            break;
        }
        at3_ins_info(&song, 7, &ii);
        truncated += (ii.flags & AT3_IF_TRUNCATED) != 0;
        mixed += (ii.flags & AT3_IF_SPEED_MIXED) != 0;
        retrig_bad += (ii.flags & AT3_IF_RETRIG_LEGATO) != 0;
        ended += !ii.looping;
        CHECK((ii.flags & (AT3_IF_ARP_CLAMPED | AT3_IF_PITCH_CLAMPED)) == 0);
    }
    CHECK(truncated > 0 && mixed > 100 && ended > 100 && retrig_bad > 10);
    printf("  random: %d truncated, %d mixed speeds, %d ending, %d retrig/legato\n", truncated, mixed, ended, retrig_bad);
    for (i = 0; i < 150; i++) {
        ins_t in;
        at3_ins_info_t ii;
        rand_ins(&in, 1);
        song_init(&song);
        song.ins[1] = in;
        at3_ins_info(&song, 1, &ii);
        if (!e2e(&in, ticks_for(&ii, 1900))) {
            printf("  random instrument (played) %d\n", i);
            CHECK(0);
            break;
        }
    }
}

/* ------------------------------------------------------------------------------------------- */
static void test_unrolling(void)
{
    ins_t *in;
    at3_ins_info_t ii;
    at3_psg_cell_t c;
    int k;

    /* a plain tone: one cell, speed 0, looping on itself */
    new_song(16, 6);
    in = mk(30, LINK_SOFT);
    CHECK_EQ(at3_ins_info(&song, 30, &ii), 0);
    CHECK_EQ(ii.hole, 0);
    CHECK_EQ(ii.speed, 0);
    CHECK_EQ(ii.looping, 1);
    CHECK_EQ(ii.length, 1);
    CHECK_EQ(ii.loop_start, 0);
    CHECK_EQ(ii.end, 0);
    CHECK_EQ(at3_psg_instrument_cell(&song, 30, 0, &c), 0);
    CHECK_EQ(c.link, AT3_LINK_SOFT);
    CHECK_EQ(c.volume, 15);
    CHECK_EQ(c.noise, 0);
    CHECK_EQ(c.ratio, 4);
    CHECK_EQ(c.hardware_envelope, 8);
    CHECK_EQ(at3_psg_instrument_cell(&song, 30, 1, &c), -1);

    /* volume 15 10 5 0, no loop, speed 2: ends after four values of three ticks */
    ENVS(&in->volumeEnv, ENV_VOL, MACRO_NONE, 2, 15, 10, 5, 0);
    at3_ins_info(&song, 30, &ii);
    CHECK_EQ(ii.speed, 2);
    CHECK_EQ(ii.looping, 0);
    CHECK_EQ(ii.length, 4);
    CHECK_EQ(ii.loop_start, 0);
    CHECK_EQ(ii.end, 3);
    for (k = 0; k < 4; k++) {
        at3_psg_instrument_cell(&song, 30, k, &c);
        CHECK_EQ(c.volume, 15 - 5 * k);
    }

    /* volume 3 values speed 1, arpeggio 2 values speed 3: steps of 2 and 4 ticks, 3 and 2 cells... */
    in = mk(30, LINK_SOFT);
    ENVS(&in->volumeEnv, ENV_VOL, 0, 1, 15, 9, 3);
    ENVS(&in->arpEnv, ENV_ARP, 0, 3, 0, 12);
    at3_ins_info(&song, 30, &ii);
    CHECK_EQ(ii.speed, 1);                       /* gcd(2, 4) = 2 ticks per cell */
    CHECK_EQ(ii.length, 12);                     /* lcm(3 * 1, 2 * 2) cells */
    CHECK_EQ(ii.looping, 1);
    CHECK_EQ(ii.loop_start, 0);
    CHECK_EQ(ii.flags, AT3_IF_SPEED_MIXED);
    for (k = 0; k < 12; k++) {
        at3_psg_instrument_cell(&song, 30, k, &c);
        CHECK_EQ(c.volume, k % 3 == 0 ? 15 : k % 3 == 1 ? 9 : 3);
        CHECK_EQ(arp_of(c.primary_arp_note, c.primary_arp_octave), (k / 2) % 2 ? 12 : 0);
    }
    CHECK_EQ(c.primary_arp_octave, 1);
    CHECK_EQ(c.primary_arp_note, 0);

    /* a prelude before the loop: volume 15 9 3 looping on 1; pitch 5 values without a loop */
    in = mk(30, LINK_SOFT);
    ENVS(&in->volumeEnv, ENV_VOL, 1, 0, 15, 9, 3);
    ENVS(&in->pitchEnv, ENV_PITCH, MACRO_NONE, 0, 1, 2, 3, 4, 5);
    at3_ins_info(&song, 30, &ii);
    CHECK_EQ(ii.speed, 0);
    CHECK_EQ(ii.loop_start, 4);                  /* the pitch stays on its last value from cell 4 */
    CHECK_EQ(ii.length, 6);                      /* 4 + lcm(2) */
    CHECK_EQ(ii.end, 5);
    at3_psg_instrument_cell(&song, 30, 0, &c);
    CHECK_EQ(c.primary_pitch, 1);
    at3_psg_instrument_cell(&song, 30, 4, &c);
    CHECK_EQ(c.primary_pitch, 5);
    CHECK_EQ(c.volume, 3);
    at3_psg_instrument_cell(&song, 30, 5, &c);
    CHECK_EQ(c.primary_pitch, 5);
    CHECK_EQ(c.volume, 9);

    /* a negative arpeggio is floored: -1 = octave -1, note 11 */
    in = mk(30, LINK_SOFT);
    ENVS(&in->arpEnv, ENV_ARP, MACRO_NONE, 0, -1, -12, -13, 0, 25, -64);
    for (k = 0; k < 6; k++) {
        static const int N[6] = {11, 0, 11, 0, 1, 8}, O[6] = {-1, -1, -2, 0, 2, -6};
        at3_psg_instrument_cell(&song, 30, k, &c);
        CHECK_EQ(c.primary_arp_note, N[k]);
        CHECK_EQ(c.primary_arp_octave, O[k]);
    }

    /* the instrument's own speed replaces every envelope's */
    in = mk(30, LINK_SOFT);
    ENVS(&in->volumeEnv, ENV_VOL, 0, 1, 15, 8);
    ENVS(&in->arpEnv, ENV_ARP, 0, 2, 0, 3);
    in->speed = 3;
    at3_ins_info(&song, 30, &ii);
    CHECK_EQ(ii.speed, 3);
    CHECK_EQ(ii.length, 2);
    CHECK_EQ(ii.flags, 0);

    /* too long once unrolled: 47 and 46 values, coprime */
    in = mk(30, LINK_SOFT);
    {
        int v[48];
        for (k = 0; k < 48; k++)
            v[k] = k % 16;
        setenv_(&in->volumeEnv, ENV_VOL, 0, 0, 47, v);
        setenv_(&in->arpEnv, ENV_ARP, 0, 0, 46, v);
    }
    at3_ins_info(&song, 30, &ii);
    CHECK_EQ(ii.full_length, 2162);
    CHECK_EQ(ii.length, AT3_MAX_CELLS);
    CHECK(ii.flags & AT3_IF_TRUNCATED);
    CHECK_EQ(ii.loop_start, 0);
    CHECK_EQ(ii.end, AT3_MAX_CELLS - 1);
    CHECK_EQ(at3_psg_instrument_cell(&song, 30, AT3_MAX_CELLS, &c), -1);

    /* retrig on legato notes: exact only when the volume's step is the cell's */
    in = mk(30, LINK_SOFT);
    in->retrig = 1;
    at3_ins_info(&song, 30, &ii);
    CHECK_EQ(ii.retrig, 1);
    CHECK_EQ(ii.flags, 0);
    ENVS(&in->volumeEnv, ENV_VOL, 0, 1, 15, 8);
    at3_ins_info(&song, 30, &ii);
    CHECK_EQ(ii.flags, 0);
    ENVS(&in->arpEnv, ENV_ARP, 0, 0, 0, 3, 5);
    at3_ins_info(&song, 30, &ii);
    CHECK_EQ(ii.speed, 0);
    CHECK(ii.flags & AT3_IF_RETRIG_LEGATO);

    /* the hardware shapes 0..7 act as 9 and 15, the cell says what the chip does */
    in = mk(30, LINK_HARD);
    in->hwEnvelopeShape = 3;
    at3_ins_info(&song, 30, &ii);
    CHECK(ii.flags & AT3_IF_SHAPE_REMAPPED);
    at3_psg_instrument_cell(&song, 30, 0, &c);
    CHECK_EQ(c.hardware_envelope, 9);
    in->hwEnvelopeShape = 6;
    at3_psg_instrument_cell(&song, 30, 0, &c);
    CHECK_EQ(c.hardware_envelope, 15);
    in->hwEnvelopeShape = 12;
    at3_ins_info(&song, 30, &ii);
    CHECK_EQ(ii.flags, 0);
    at3_psg_instrument_cell(&song, 30, 0, &c);
    CHECK_EQ(c.hardware_envelope, 12);
}

static void test_links(void)
{
    ins_t *in;
    at3_psg_cell_t c;

    new_song(16, 6);
    in = mk(31, LINK_HARD);                       /* buzz: the primary side is the envelope */
    in->hwArp = 7;
    in->hwPitch = -5;
    in->hwEnvelopePeriod = 0x234;
    in->hwEnvelopeShape = 14;
    in->hwRatio = 5;
    ENVS(&in->arpEnv, ENV_ARP, MACRO_NONE, 0, 5);
    ENVS(&in->pitchEnv, ENV_PITCH, MACRO_NONE, 0, 100);
    at3_psg_instrument_cell(&song, 31, 0, &c);
    CHECK_EQ(c.link, AT3_LINK_HARD);
    CHECK_EQ(c.volume, 0);
    CHECK_EQ(c.primary_period, 0x234);
    CHECK_EQ(arp_of(c.primary_arp_note, c.primary_arp_octave), 12);
    CHECK_EQ(c.primary_pitch, 95);
    CHECK_EQ(c.hardware_envelope, 14);
    CHECK_EQ(c.ratio, 4);
    CHECK_EQ(c.secondary_period, 0);
    CHECK_EQ(c.secondary_pitch, 0);

    in = mk(31, LINK_HARD_TO_SOFT);
    in->hwRatio = 3;
    in->hwPitch = 9;
    at3_psg_instrument_cell(&song, 31, 0, &c);
    CHECK_EQ(c.link, AT3_LINK_HARD_TO_SOFT);
    CHECK_EQ(c.ratio, 3);
    CHECK_EQ(c.primary_period, 0);
    CHECK_EQ(c.primary_pitch, 9);
    CHECK_EQ(c.secondary_pitch, 0);

    in = mk(31, LINK_SOFT_TO_HARD);
    in->hwRatio = 2;
    in->hwPitch = -7;
    in->hwArp = 12;                               /* unused by this link */
    in->hwEnvelopePeriod = 99;                    /* unused by this link */
    ENVS(&in->arpEnv, ENV_ARP, MACRO_NONE, 0, -3);
    at3_psg_instrument_cell(&song, 31, 0, &c);
    CHECK_EQ(c.link, AT3_LINK_SOFT_TO_HARD);
    CHECK_EQ(c.volume, 0);
    CHECK_EQ(arp_of(c.primary_arp_note, c.primary_arp_octave), -3);
    CHECK_EQ(c.secondary_pitch, -7);
    CHECK_EQ(c.secondary_period, 0);
    CHECK_EQ(c.secondary_arp_note, 0);
    CHECK_EQ(c.secondary_arp_octave, 0);
    CHECK_EQ(c.ratio, 2);

    in = mk(31, LINK_SOFT_AND_HARD);
    in->hwArp = -14;
    in->hwPitch = 11;
    in->hwEnvelopePeriod = 0x1000;
    in->hwRatio = 6;
    ENVS(&in->arpEnv, ENV_ARP, MACRO_NONE, 0, 4);
    at3_psg_instrument_cell(&song, 31, 0, &c);
    CHECK_EQ(c.link, AT3_LINK_SOFT_AND_HARD);
    CHECK_EQ(arp_of(c.primary_arp_note, c.primary_arp_octave), 4);
    CHECK_EQ(c.secondary_period, 0x1000);
    CHECK_EQ(arp_of(c.secondary_arp_note, c.secondary_arp_octave), -14);
    CHECK_EQ(c.secondary_pitch, 11);
    CHECK_EQ(c.ratio, 4);

    /* the gate: a hardware instrument whose volume is 0 is silent, with its noise */
    in = mk(31, LINK_HARD);
    ENVS(&in->volumeEnv, ENV_VOL, 0, 0, 15, 0);
    ENVS(&in->noiseEnv, ENV_NOISE, 0, 0, 3, 9);
    at3_psg_instrument_cell(&song, 31, 0, &c);
    CHECK_EQ(c.link, AT3_LINK_HARD);
    at3_psg_instrument_cell(&song, 31, 1, &c);
    CHECK_EQ(c.link, AT3_LINK_NOSOFT);
    CHECK_EQ(c.volume, 0);
    CHECK_EQ(c.noise, 9);
    CHECK_EQ(c.hardware_envelope, 8);

    /* noise only */
    in = mk(31, LINK_NOSOFT);
    ENVS(&in->volumeEnv, ENV_VOL, MACRO_NONE, 0, 12, 4);
    ENVS(&in->noiseEnv, ENV_NOISE, MACRO_NONE, 0, 20);
    at3_psg_instrument_cell(&song, 31, 0, &c);
    CHECK_EQ(c.link, AT3_LINK_NOSOFT);
    CHECK_EQ(c.volume, 12);
    CHECK_EQ(c.noise, 20);
    CHECK_EQ(c.primary_arp_note, 0);
}

static void test_clamps(void)
{
    ins_t *in;
    at3_ins_info_t ii;
    at3_psg_cell_t c;

    new_song(16, 6);
    in = mk(31, LINK_HARD);                       /* hwArp 100 + arpeggio 63: past +-119 */
    in->hwArp = 100;
    ENVS(&in->arpEnv, ENV_ARP, MACRO_NONE, 0, 63);
    at3_ins_info(&song, 31, &ii);
    CHECK(ii.flags & AT3_IF_ARP_CLAMPED);
    CHECK_EQ(at3_psg_instrument_cell(&song, 31, 0, &c), AT3_IF_ARP_CLAMPED);
    CHECK_EQ(arp_of(c.primary_arp_note, c.primary_arp_octave), 119);
    CHECK_EQ(c.primary_arp_octave, 9);
    CHECK_EQ(c.primary_arp_note, 11);

    in = mk(32, LINK_SOFT_AND_HARD);
    in->hwPitch = -5000;
    at3_ins_info(&song, 32, &ii);
    CHECK(ii.flags & AT3_IF_PITCH_CLAMPED);
    CHECK_EQ(at3_psg_instrument_cell(&song, 32, 0, &c), AT3_IF_PITCH_CLAMPED);
    CHECK_EQ(c.secondary_pitch, -AT3_PITCH_MAX);

    in = mk(33, LINK_HARD);
    in->hwPitch = 32000;                          /* with the pitch envelope this wraps in int16 in the player */
    ENVS(&in->pitchEnv, ENV_PITCH, MACRO_NONE, 0, 2000);
    at3_ins_info(&song, 33, &ii);
    CHECK(ii.flags & AT3_IF_PITCH_CLAMPED);
}

static void test_ins_numbering(void)
{
    at3_ins_info_t ii;
    at3_psg_cell_t c;
    int base;

    new_song(16, 6);
    CHECK_EQ(at3_ins_count(&song), 17);           /* the factory kit is 1..16 */
    /* AT3's empty instrument: index 0 */
    CHECK_EQ(at3_ins_info(&song, 0, &ii), 0);
    CHECK(strcmp(ii.name, "Empty") == 0);
    CHECK_EQ(ii.speed, AT3_EMPTY_INS_SPEED);
    CHECK_EQ(ii.length, 1);
    CHECK_EQ(ii.looping, 1);
    CHECK_EQ(ii.hole, 1);
    CHECK_EQ(at3_psg_instrument_cell(&song, 0, 0, &c), 0);
    CHECK_EQ(c.link, AT3_LINK_NOSOFT);
    CHECK_EQ(c.volume, 0);
    CHECK_EQ(c.noise, 0);
    CHECK_EQ(at3_psg_instrument_cell(&song, 0, 1, &c), -1);
    CHECK_EQ(at3_ins_info(&song, MAX_INS, &ii), -1);
    CHECK_EQ(at3_ins_info(&song, -1, &ii), -1);
    /* a free slot is the empty instrument too */
    CHECK_EQ(at3_ins_info(&song, 40, &ii), 0);
    CHECK_EQ(ii.hole, 1);
    CHECK_EQ(ii.speed, AT3_EMPTY_INS_SPEED);
    /* a blank instrument that a cell uses is a plain tone */
    cell(0, 0, 0, 61, 41, 0, 0);
    CHECK_EQ(at3_ins_count(&song), 42);
    CHECK_EQ(at3_ins_info(&song, 41, &ii), 0);
    CHECK_EQ(ii.hole, 0);
    CHECK_EQ(ii.speed, 0);
    CHECK_EQ(at3_psg_instrument_cell(&song, 41, 0, &c), 0);
    CHECK_EQ(c.link, AT3_LINK_SOFT);
    CHECK_EQ(c.volume, 15);
    /* a named one is exported where nobody uses it, the count goes past the holes */
    base = at3_ins_count(&song);
    strcpy(song.ins[50].name, "FAR");
    CHECK_EQ(at3_ins_count(&song), 51);
    CHECK(base < 51);
    CHECK_EQ(at3_ins_info(&song, 45, &ii), 0);
    CHECK_EQ(ii.hole, 1);
    /* a note's instrument 0 is the empty one */
    cell(0, 1, 0, 61, 0, 0, 0);
    {
        at3_cell_t a;
        CHECK_EQ(at3_cell(&song, song.pat[0].trk[1], 0, &a), 1);
        CHECK_EQ(a.note, 60);
        CHECK_EQ(a.instrument, 0);
    }
}

/* ------------------------------------------------------------------------------------------- */
static void test_expressions(void)
{
    int i, k, is_arp;
    at3_expr_info_t ei;

    new_song(16, 6);
    for (is_arp = 0; is_arp < 2; is_arp++) {
        int n = is_arp ? NARP : NPIT, last = 0;
        for (i = 1; i < n; i++) {
            const tab_t *t = is_arp ? &song.arp[i] : &song.pit[i];
            if (t->e.len)
                last = i;
        }
        CHECK_EQ(at3_expression_count(&song, is_arp), last + 1);
        CHECK(last + 1 >= (is_arp ? NPRESET_ARP : NPRESET_PIT) - 1);
        for (i = 0; i < n; i++) {
            const tab_t *t = is_arp ? &song.arp[i] : &song.pit[i];
            CHECK_EQ(at3_expression_info(&song, is_arp, i, &ei), 0);
            if (i == 0 || !t->e.len) {            /* AT3's empty expression: one 0 */
                CHECK(strcmp(ei.name, "Empty") == 0);
                CHECK_EQ(ei.hole, 1);
                CHECK_EQ(ei.length, 1);
                CHECK_EQ(ei.loop_start, 0);
                CHECK_EQ(ei.end, 0);
                CHECK_EQ(at3_expression_value(&song, is_arp, i, 0), 0);
                continue;
            }
            CHECK_EQ(ei.hole, 0);
            CHECK(strcmp(ei.name, t->name) == 0);
            CHECK_EQ(ei.speed, t->e.speed);
            CHECK_EQ(ei.shift, 0);
            CHECK_EQ(ei.length, t->e.len);
            CHECK_EQ(ei.end, t->e.len - 1);
            CHECK_EQ(ei.loop_start, t->e.loop != MACRO_NONE && t->e.loop < t->e.len ? t->e.loop : t->e.len - 1);
            CHECK_EQ(ei.clamped, 0);
            for (k = 0; k < t->e.len; k++)
                CHECK_EQ(at3_expression_value(&song, is_arp, i, k), t->e.v[k]);
            CHECK_EQ(at3_expression_value(&song, is_arp, i, t->e.len), 0);
        }
        CHECK_EQ(at3_expression_info(&song, is_arp, n, &ei), -1);
        CHECK_EQ(at3_expression_info(&song, is_arp, -1, &ei), -1);
    }

    /* no loop: it stays on its last value (AT3's expressions always loop) */
    song.arp[25].e.len = 3;
    song.arp[25].e.loop = MACRO_NONE;
    song.arp[25].e.speed = 4;
    song.arp[25].e.v[0] = 0;
    song.arp[25].e.v[1] = 5;
    song.arp[25].e.v[2] = -7;
    strcpy(song.arp[25].name, "NOLOOP");
    CHECK_EQ(at3_expression_count(&song, 1), 26);
    at3_expression_info(&song, 1, 25, &ei);
    CHECK_EQ(ei.loop_start, 2);
    CHECK_EQ(ei.end, 2);
    CHECK_EQ(ei.speed, 4);
    song.arp[25].e.loop = 1;
    at3_expression_info(&song, 1, 25, &ei);
    CHECK_EQ(ei.loop_start, 1);

    /* out of range values are clamped and flagged */
    song.arp[26].e.len = 1;
    song.arp[26].e.v[0] = 127;
    song.pit[14].e.len = 2;
    song.pit[14].e.v[0] = 5000;
    song.pit[14].e.v[1] = -4096;
    at3_expression_info(&song, 1, 26, &ei);
    CHECK_EQ(ei.clamped, 1);
    CHECK_EQ(at3_expression_value(&song, 1, 26, 0), 119);
    at3_expression_info(&song, 0, 14, &ei);
    CHECK_EQ(ei.clamped, 1);
    CHECK_EQ(at3_expression_value(&song, 0, 14, 0), 4095);
    CHECK_EQ(at3_expression_value(&song, 0, 14, 1), -4095);
}

/* the tables played by the player, against AT3's reading of the expression (value, then advance) */
static void test_expressions_played(void)
{
    int i, is_arp, bad = 0;
    for (is_arp = 1; is_arp >= 0; is_arp--) {
        int n = is_arp ? NPRESET_ARP : NPRESET_PIT;
        for (i = 1; i < n; i++) {
            at3_expr_info_t ei;
            int t, pos = 0, tick = 0;
            new_song(128, 16);
            mk(1, LINK_SOFT);
            cell(0, 0, 0, 61, 1, FX(is_arp ? FX_ARPTAB : FX_PTAB, i), 0);
            play_from(0);
            at3_expression_info(&song, is_arp, i, &ei);
            for (t = 0; t < 300; t++) {
                int v = at3_expression_value(&song, is_arp, i, pos), want;
                player_step();
                if (is_arp) {
                    want = wrap(60 + v, 127) + 1;
                    if (player.ch[0].note != want)
                        bad++;
                } else {
                    want = wrap(player_period(61) - v, 0xFFF);
                    if (player.ch[0].period != want)
                        bad++;
                }
                if (++tick > ei.speed) {
                    tick = 0;
                    if (++pos > ei.end)
                        pos = ei.loop_start;
                }
            }
        }
    }
    CHECK_EQ(bad, 0);
}

/* ------------------------------------------------------------------------------------------- */
static void test_effects(void)
{
    static const struct {
        char letter;
        const char *name;
    } AT3_FX[16] = {{'a', "arpeggioTable"},     {'b', "arpeggio3Notes"},      {'c', "arpeggio4Notes"}, {'d', "pitchDown"},
                    {'e', "fastPitchUp"},       {'f', "fastPitchDown"},       {'g', "pitchGlide"},     {'i', "volumeIn"},
                    {'o', "volumeOut"},         {'p', "pitchTable"},          {'r', "reset"},          {'s', "forceInstrumentSpeed"},
                    {'u', "pitchUp"},           {'v', "volume"},              {'w', "forceArpeggioSpeed"},
                    {'x', "forcePitchTableSpeed"}};
    int t, k, f;
    at3_cell_t a;

    CHECK(at3_effect_name(FX_NONE) == 0);
    CHECK(at3_effect_name(FX_SPEED) == 0);
    CHECK(at3_effect_name(FX_NTYPES) == 0);
    for (t = FX_ARPTAB; t <= FX_RESET; t++) {
        int found = 0;
        for (k = 0; k < 16; k++)
            if (AT3_FX[k].letter == fx_letter(t)) {
                found++;
                CHECK(at3_effect_name(t) && strcmp(at3_effect_name(t), AT3_FX[k].name) == 0);
            }
        CHECK_EQ(found, 1);
        CHECK_EQ(fx_max(t), (1 << (4 * fx_digits(t))) - 1);
    }

    /* every effect, with some values, in every slot */
    new_song(16, 6);
    for (t = FX_ARPTAB; t <= FX_RESET; t++) {
        int vals[4], nv = 0;
        vals[nv++] = 0;
        vals[nv++] = 1;
        vals[nv++] = fx_max(t) / 2 + 1;
        vals[nv++] = fx_max(t);
        for (k = 0; k < nv; k++)
            for (f = 0; f < FX_SLOTS; f++) {
                cell_t *c = song_cell_w(&song, 0, 0, 0);
                memset(c->fx, 0, sizeof(c->fx));
                c->note = 0;
                c->ins = INS_NONE;
                c->fx[f] = FX(t, vals[k]);
                CHECK_EQ(at3_cell(&song, song.pat[0].trk[0], 0, &a), 1);
                CHECK_EQ(a.note, -1);
                CHECK_EQ(a.instrument, -1);
                CHECK_EQ(a.n_effects, 1);
                CHECK_EQ(a.effect[0].slot, f);
                CHECK_EQ(a.effect[0].type, t);
                CHECK_EQ(a.effect[0].value, vals[k]);
            }
    }

    /* all four slots, with the T effect and a gap in between: T leaves the cell, the slots keep their number */
    cellx(0, 0, 1, 61, 3, FX(FX_PITCH_UP, 0x123), FX(FX_SPEED, 7), FX(FX_VOL, 9), FX(FX_RESET, 2));
    CHECK_EQ(at3_cell(&song, song.pat[0].trk[0], 1, &a), 1);
    CHECK_EQ(a.note, 60);
    CHECK_EQ(a.instrument, 3);
    CHECK_EQ(a.n_effects, 3);
    CHECK_EQ(a.effect[0].slot, 0);
    CHECK_EQ(a.effect[0].type, FX_PITCH_UP);
    CHECK_EQ(a.effect[0].value, 0x123);
    CHECK_EQ(a.effect[1].slot, 2);
    CHECK_EQ(a.effect[1].type, FX_VOL);
    CHECK_EQ(a.effect[1].value, 9);
    CHECK_EQ(a.effect[2].slot, 3);
    CHECK_EQ(a.effect[2].type, FX_RESET);
    CHECK_EQ(a.effect[2].value, 2);
    /* T alone: nothing in the cell */
    cellx(0, 0, 2, 0, INS_NONE, FX(FX_SPEED, 5), 0, 0, 0);
    CHECK_EQ(at3_cell(&song, song.pat[0].trk[0], 2, &a), 0);
    CHECK_EQ(a.n_effects, 0);
    CHECK_EQ(at3_speed(&song, 0, 2), 5);

    /* a value with more digits than AT3's effect is masked as AT3's loader does, and reported */
    cellx(0, 0, 3, 0, INS_NONE, FX(FX_PTAB, 0xE07), FX(FX_VOL, 0xF5), FX(FX_PITCH_UP, 0xFFF), FX(FX_RESET, 0x17));
    CHECK_EQ(at3_cell(&song, song.pat[0].trk[0], 3, &a), 1);
    CHECK_EQ(a.n_effects, 4);
    CHECK_EQ(a.effect[0].value, 0x07);
    CHECK_EQ(a.effect[1].value, 0x5);
    CHECK_EQ(a.effect[2].value, 0xFFF);
    CHECK_EQ(a.effect[3].value, 0x7);
}

/* AT3 clears some effects when it reads a cell (CellEffectsChecker::checkEffects). The expected sets below were
 * worked out from the rules of that function, one case per rule. */
static void test_effect_checker(void)
{
    enum { N = 60, NONE = -1 };
    static const struct {
        int note, ins, n;
        at3_effect_t e[4];
        unsigned want;
    } K[] = {
        /* nothing, or all fine */
        {NONE, NONE, 0, {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}}, 0},
        {NONE, NONE, 1, {{0, FX_RESET, 3}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}}, 0},
        {N, 3, 4, {{0, FX_VOL, 5}, {1, FX_VOL_IN, 16}, {2, FX_ARPTAB, 1}, {3, FX_PTAB, 1}}, 0},
        /* a second effect of a family: the later one goes (volume, slide, pitch, arpeggio, table, speeds) */
        {NONE, NONE, 2, {{0, FX_VOL, 5}, {1, FX_VOL, 6}, {0, 0, 0}, {0, 0, 0}}, 2},
        {NONE, NONE, 3, {{0, FX_VOL, 1}, {1, FX_VOL, 2}, {2, FX_VOL, 3}, {0, 0, 0}}, 6},
        {NONE, NONE, 2, {{0, FX_VOL_IN, 16}, {3, FX_VOL_OUT, 16}, {0, 0, 0}, {0, 0, 0}}, 8},
        {NONE, NONE, 2, {{0, FX_PITCH_UP, 5}, {1, FX_GLIDE, 5}, {0, 0, 0}, {0, 0, 0}}, 2},
        {NONE, NONE, 3, {{0, FX_FAST_DN, 5}, {1, FX_PITCH_DN, 5}, {2, FX_FAST_UP, 5}, {0, 0, 0}}, 6},
        {NONE, NONE, 3, {{0, FX_ARP3, 0x12}, {1, FX_ARPTAB, 1}, {2, FX_ARP4, 0x123}, {0, 0, 0}}, 6},
        {NONE, NONE, 2, {{1, FX_PTAB, 1}, {2, FX_PTAB, 2}, {0, 0, 0}, {0, 0, 0}}, 4},
        {NONE, NONE, 2, {{0, FX_SPEED_INS, 3}, {1, FX_SPEED_INS, 4}, {0, 0, 0}, {0, 0, 0}}, 2},
        {NONE, NONE, 2, {{0, FX_SPEED_ARP, 3}, {1, FX_SPEED_ARP, 4}, {0, 0, 0}, {0, 0, 0}}, 2},
        {NONE, NONE, 2, {{0, FX_SPEED_PIT, 3}, {1, FX_SPEED_PIT, 4}, {0, 0, 0}, {0, 0, 0}}, 2},
        {NONE, NONE, 2, {{0, FX_SPEED_ARP, 3}, {1, FX_SPEED_PIT, 4}, {0, 0, 0}, {0, 0, 0}}, 0},
        {NONE, NONE, 2, {{0, FX_RESET, 3}, {1, FX_RESET, 4}, {0, 0, 0}, {0, 0, 0}}, 2},
        /* a volume after a slide, an arpeggio after a forced arpeggio speed, a table after a forced table speed */
        {NONE, NONE, 2, {{0, FX_VOL_IN, 16}, {1, FX_VOL, 5}, {0, 0, 0}, {0, 0, 0}}, 2},
        {NONE, NONE, 2, {{0, FX_SPEED_ARP, 3}, {1, FX_ARPTAB, 1}, {0, 0, 0}, {0, 0, 0}}, 2},
        {NONE, NONE, 2, {{0, FX_ARPTAB, 1}, {1, FX_SPEED_ARP, 3}, {0, 0, 0}, {0, 0, 0}}, 0},
        {NONE, NONE, 2, {{0, FX_SPEED_PIT, 3}, {1, FX_PTAB, 1}, {0, 0, 0}, {0, 0, 0}}, 2},
        {NONE, NONE, 2, {{0, FX_PTAB, 1}, {1, FX_SPEED_PIT, 3}, {0, 0, 0}, {0, 0, 0}}, 0},
        /* anything before a reset */
        {NONE, NONE, 2, {{0, FX_PITCH_UP, 5}, {1, FX_RESET, 3}, {0, 0, 0}, {0, 0, 0}}, 1},
        {NONE, NONE, 3, {{0, FX_VOL, 1}, {1, FX_VOL, 2}, {2, FX_RESET, 3}, {0, 0, 0}}, 3},
        {NONE, NONE, 2, {{0, FX_VOL, 5}, {3, FX_RESET, 3}, {0, 0, 0}, {0, 0, 0}}, 1},
        /* after a reset: a volume goes (it belongs in the reset), a zero is useless, a glide is meaningless */
        {NONE, NONE, 2, {{0, FX_RESET, 3}, {1, FX_VOL, 5}, {0, 0, 0}, {0, 0, 0}}, 2},
        {NONE, NONE, 2, {{0, FX_RESET, 3}, {1, FX_VOL_IN, 0}, {0, 0, 0}, {0, 0, 0}}, 2},
        {NONE, NONE, 2, {{0, FX_RESET, 3}, {1, FX_VOL_OUT, 16}, {0, 0, 0}, {0, 0, 0}}, 0},
        {NONE, NONE, 2, {{0, FX_RESET, 3}, {1, FX_ARPTAB, 0}, {0, 0, 0}, {0, 0, 0}}, 2},
        {NONE, NONE, 2, {{0, FX_RESET, 3}, {1, FX_ARPTAB, 2}, {0, 0, 0}, {0, 0, 0}}, 0},
        {NONE, NONE, 2, {{0, FX_RESET, 3}, {1, FX_ARP3, 0}, {0, 0, 0}, {0, 0, 0}}, 2},
        {NONE, NONE, 2, {{0, FX_RESET, 3}, {1, FX_PTAB, 0}, {0, 0, 0}, {0, 0, 0}}, 2},
        {NONE, NONE, 2, {{0, FX_RESET, 3}, {1, FX_PITCH_UP, 0}, {0, 0, 0}, {0, 0, 0}}, 2},
        {NONE, NONE, 2, {{0, FX_RESET, 3}, {1, FX_PITCH_UP, 5}, {0, 0, 0}, {0, 0, 0}}, 0},
        {NONE, NONE, 2, {{0, FX_RESET, 3}, {1, FX_GLIDE, 5}, {0, 0, 0}, {0, 0, 0}}, 2},
        {NONE, NONE, 2, {{0, FX_RESET, 0}, {1, FX_SPEED_ARP, 0}, {0, 0, 0}, {0, 0, 0}}, 2},
        {NONE, NONE, 2, {{0, FX_RESET, 0}, {1, FX_SPEED_INS, 0}, {0, 0, 0}, {0, 0, 0}}, 2},
        {NONE, NONE, 2, {{0, FX_RESET, 0}, {1, FX_SPEED_PIT, 0}, {0, 0, 0}, {0, 0, 0}}, 2},
        {NONE, NONE, 2, {{0, FX_RESET, 0}, {1, FX_SPEED_PIT, 1}, {0, 0, 0}, {0, 0, 0}}, 0},
        /* a pitch effect next to a note: with an instrument a glide is forbidden and a zero is useless;
         * without, only a zero glide is useless; with no note nothing is */
        {N, 3, 1, {{0, FX_GLIDE, 5}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}}, 1},
        {N, 3, 1, {{0, FX_PITCH_UP, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}}, 1},
        {N, 3, 1, {{0, FX_FAST_DN, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}}, 1},
        {N, 3, 1, {{0, FX_PITCH_UP, 5}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}}, 0},
        {N, NONE, 1, {{0, FX_GLIDE, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}}, 1},
        {N, NONE, 1, {{0, FX_GLIDE, 5}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}}, 0},
        {N, NONE, 1, {{0, FX_PITCH_UP, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}}, 0},
        {NONE, NONE, 1, {{0, FX_GLIDE, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}}, 0},
        {NONE, NONE, 1, {{0, FX_GLIDE, 5}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}}, 0},
        {AT3_RST_NOTE, AT3_RST_INSTRUMENT, 1, {{0, FX_GLIDE, 5}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}}, 1},
    };
    int i, k;
    for (i = 0; i < (int)(sizeof(K) / sizeof(K[0])); i++) {
        at3_cell_t a;
        memset(&a, 0, sizeof(a));
        a.note = (int16_t)K[i].note;
        a.instrument = (int16_t)K[i].ins;
        a.n_effects = (uint8_t)K[i].n;
        for (k = 0; k < K[i].n; k++)
            a.effect[k] = K[i].e[k];
        if (at3_cell_ignored(&a) != K[i].want)
            printf("  checker case %d: got %u, want %u\n", i, at3_cell_ignored(&a), K[i].want);
        CHECK_EQ(at3_cell_ignored(&a), K[i].want);
    }

    /* the report counts the effects once per shared track, with the pattern of the first */
    new_song(32, 6);
    cellx(1, 0, 4, NOTE_NONE, INS_NONE, FX(FX_VOL, 5), FX(FX_VOL, 6), FX(FX_VOL, 7), 0);
    cellx(1, 1, 4, 61, 3, FX(FX_GLIDE, 4), 0, 0, 0);
    cellx(1, 2, 4, 61, INS_NONE, FX(FX_GLIDE, 4), 0, 0, 0);
    {
        at3_report_t r;
        at3_report(&song, &r);
        CHECK_EQ(r.count[AT3_L_FX_IGNORED], 3);
        CHECK_EQ(r.first[AT3_L_FX_IGNORED], 1);
        song_pat_link(&song, 1, 2, 0);                  /* a shared track counts once */
        song.nord = 3;
        song.ord[1].pat = 1;
        song.ord[2].pat = 2;
        at3_report(&song, &r);
        CHECK_EQ(r.count[AT3_L_FX_IGNORED], 3);
    }
}

static void test_cells(void)
{
    at3_cell_t a;
    int trk;
    new_song(16, 6);
    cellx(0, 0, 0, 1, INS_NONE, 0, 0, 0, 0);                  /* the lowest note: C-0 = 0 */
    cellx(0, 0, 1, NOTE_MAX, 5, 0, 0, 0, 0);                  /* the highest: 127 */
    cellx(0, 0, 2, NOTE_RST, INS_NONE, 0, 0, 0, 0);
    cellx(0, 0, 3, NOTE_RST, 9, 0, 0, 0, 0);                  /* an RST names no instrument in AT3 */
    cellx(0, 0, 4, NOTE_NONE, 7, 0, 0, 0, 0);                 /* an instrument alone is not in AT3's cell */
    cellx(0, 0, 5, 49, INS_EMPTY, 0, 0, 0, 0);
    trk = song.pat[0].trk[0];
    CHECK_EQ(at3_cell(&song, trk, 0, &a), 1);
    CHECK_EQ(a.note, 0);
    CHECK_EQ(a.instrument, -1);
    CHECK_EQ(at3_cell(&song, trk, 1, &a), 1);
    CHECK_EQ(a.note, 127);
    CHECK_EQ(a.instrument, 5);
    CHECK_EQ(at3_cell(&song, trk, 2, &a), 1);
    CHECK_EQ(a.note, AT3_RST_NOTE);
    CHECK_EQ(a.instrument, AT3_RST_INSTRUMENT);
    CHECK_EQ(at3_cell(&song, trk, 3, &a), 1);
    CHECK_EQ(a.note, AT3_RST_NOTE);
    CHECK_EQ(a.instrument, AT3_RST_INSTRUMENT);
    CHECK_EQ(at3_cell(&song, trk, 4, &a), 0);
    CHECK_EQ(a.note, -1);
    CHECK_EQ(a.instrument, -1);
    CHECK_EQ(at3_cell(&song, trk, 5, &a), 1);
    CHECK_EQ(a.note, 48);
    CHECK_EQ(a.instrument, 0);
    CHECK_EQ(at3_cell(&song, trk, 6, &a), 0);                 /* an empty row */
    CHECK_EQ(at3_cell(&song, trk, 16, &a), 0);                /* past the track */
    CHECK_EQ(at3_cell(&song, trk, -1, &a), 0);
    CHECK_EQ(at3_cell(&song, MAX_TRK, 0, &a), 0);
    CHECK_EQ(at3_cell(&song, song.pat[0].trk[1], 0, &a), 0);  /* a track with no rows */
    CHECK_EQ(at3_track_used(&song, trk), 1);
    CHECK_EQ(at3_track_used(&song, song.pat[0].trk[1]), 0);
    cellx(0, 2, 3, NOTE_NONE, 7, 0, 0, 0, 0);                 /* a track of only an instrument alone: nothing to write */
    CHECK_EQ(at3_track_used(&song, song.pat[0].trk[2]), 0);
    cellx(0, 2, 4, NOTE_NONE, INS_NONE, 0, 0, 0, FX(FX_GLIDE, 0x40));
    CHECK_EQ(at3_track_used(&song, song.pat[0].trk[2]), 1);
    CHECK_EQ(at3_cell(&song, song.pat[0].trk[2], 4, &a), 1);
    CHECK_EQ(a.effect[0].slot, 3);
    CHECK_EQ(a.effect[0].type, FX_GLIDE);
}

/* the speed track against the ticks the player gives each row */
static void test_speed(void)
{
    int r, bad = 0, ticks[16], speed, row_of_pat = 0;
    new_song(16, 3);
    cellx(0, 0, 2, 0, INS_NONE, 0, FX(FX_SPEED, 5), 0, 0);
    cellx(0, 1, 4, 0, INS_NONE, 0, 0, 0, FX(FX_SPEED, 7));
    cellx(0, 2, 4, 0, INS_NONE, FX(FX_SPEED, 2), 0, 0, 0);    /* the same row: the last channel wins */
    cellx(0, 0, 8, 0, INS_NONE, FX(FX_SPEED, 0), 0, 0, 0);    /* 0 sets nothing */
    cellx(0, 1, 10, 0, INS_NONE, FX(FX_SPEED, 255), 0, 0, 0);
    cellx(0, 0, 11, 0, INS_NONE, FX(FX_SPEED, 1), 0, 0, 0);
    CHECK_EQ(at3_speed(&song, 0, 0), 0);
    CHECK_EQ(at3_speed(&song, 0, 2), 5);
    CHECK_EQ(at3_speed(&song, 0, 4), 2);
    CHECK_EQ(at3_speed(&song, 0, 8), 0);
    CHECK_EQ(at3_speed(&song, 0, 10), 255);
    CHECK_EQ(at3_speed(&song, 0, 11), 1);
    CHECK_EQ(at3_speed(&song, 0, 16), 0);
    CHECK_EQ(at3_speed(&song, 1, 2), 0);
    CHECK_EQ(at3_speed(&song, MAX_PAT, 2), 0);
    {
        at3_report_t rep;
        at3_report(&song, &rep);
        CHECK_EQ(rep.count[AT3_L_SPEED_CONFLICT], 1);
        CHECK_EQ(rep.first[AT3_L_SPEED_CONFLICT], 0);
        CHECK_EQ(rep.count[AT3_I_SPEED_MOVED], 4);    /* the T 0 on row 8 sets nothing */
    }
    memset(ticks, 0, sizeof(ticks));
    play_from(0);
    while (player.loops == 0 && player.frames < 2000) {
        int row = player.row;
        player_step();
        if (player.loops == 0 || row == 15)
            ticks[row]++;
        if (player.frames > 1500)
            break;
    }
    speed = song.speed;
    for (r = 0; r < 16; r++) {
        int s = at3_speed(&song, row_of_pat, r);
        if (s)
            speed = s;
        if (ticks[r] != speed) {
            printf("    row %d: %d ticks, AT3 speed %d\n", r, ticks[r], speed);
            bad++;
        }
    }
    CHECK_EQ(bad, 0);
}

/* ------------------------------------------------------------------------------------------- */
static void test_structure(void)
{
    at3_song_t a;
    at3_position_t p;
    at3_pattern_t pt;
    at3_cell_t c;
    char name[4];

    new_song(32, 5);
    song.nord = 4;
    song.loop = 1;
    song.ord[0].pat = 0;
    song.ord[1].pat = 2;
    song.ord[1].height = 16;
    song.ord[1].transpose[0] = 2;
    song.ord[1].transpose[1] = -3;
    song.ord[1].transpose[2] = 12;
    song.ord[1].marker = 5;
    song.ord[2].pat = 1;
    song.ord[2].height = 200;                     /* more than the rows: the whole pattern */
    song.ord[2].marker = 12;
    song.ord[3].pat = 0;
    song.ord[3].height = 7;
    song.ord[3].marker = 200;
    cell(0, 1, 0, 61, 1, 0, 0);
    cell(2, 0, 0, 62, 1, 0, 0);
    cell(2, 2, 3, 63, 2, 0, 0);
    cell(5, 0, 0, 64, 3, 0, 0);                   /* played by no position, but there */
    CHECK_EQ(song_pat_link(&song, 0, 1, 1), 0);   /* pattern 1's channel B plays pattern 0's */

    at3_song(&song, &a);
    CHECK_EQ(a.positions, 4);
    CHECK_EQ(a.end_position, 3);
    CHECK_EQ(a.loop_start, 1);
    CHECK_EQ(a.patterns, 6);
    CHECK_EQ(a.tracks, 18);
    CHECK_EQ(a.initial_speed, 5);
    CHECK_EQ(at3_position(&song, 0, &p), 0);
    CHECK_EQ(p.pattern, 0);
    CHECK_EQ(p.height, 32);
    CHECK_EQ(p.marker, 0);
    CHECK_EQ(at3_position(&song, 1, &p), 0);
    CHECK_EQ(p.pattern, 2);
    CHECK_EQ(p.height, 16);
    CHECK_EQ(p.transpose[0], 2);
    CHECK_EQ(p.transpose[1], -3);
    CHECK_EQ(p.transpose[2], 12);
    CHECK_EQ(p.marker, 5);
    CHECK_EQ(at3_position(&song, 2, &p), 0);
    CHECK_EQ(p.height, 32);
    CHECK_EQ(at3_position(&song, 3, &p), 0);
    CHECK_EQ(p.height, 7);
    CHECK_EQ(at3_position(&song, 4, &p), -1);
    CHECK_EQ(at3_position(&song, -1, &p), -1);
    CHECK_EQ(at3_marker_name(0, name), 0);
    CHECK(strcmp(name, "") == 0);
    CHECK_EQ(at3_marker_name(5, name), 1);
    CHECK(strcmp(name, "5") == 0);
    CHECK_EQ(at3_marker_name(12, name), 2);
    CHECK(strcmp(name, "12") == 0);
    CHECK_EQ(at3_marker_name(200, name), 3);
    CHECK(strcmp(name, "200") == 0);
    CHECK_EQ(at3_marker_name(255, name), 3);
    CHECK(strcmp(name, "255") == 0);
    CHECK_EQ(at3_marker_name(100, name), 3);
    CHECK(strcmp(name, "100") == 0);

    CHECK_EQ(at3_pattern(&song, 0, &pt), 0);
    CHECK_EQ(pt.track[0], 0);
    CHECK_EQ(pt.track[1], 1);
    CHECK_EQ(pt.track[2], 2);
    CHECK_EQ(pt.linked[0], -1);
    CHECK_EQ(pt.linked[1], -1);
    CHECK_EQ(pt.speed_track, 0);
    CHECK_EQ(pt.event_track, 0);
    CHECK_EQ(at3_pattern(&song, 1, &pt), 0);
    CHECK_EQ(pt.track[0], 3);
    CHECK_EQ(pt.track[1], 4);
    CHECK_EQ(pt.track[2], 5);
    CHECK_EQ(pt.linked[0], -1);
    CHECK_EQ(pt.linked[1], 1);                    /* the track of pattern 0, channel B */
    CHECK_EQ(pt.linked[2], -1);
    CHECK_EQ(pt.speed_track, 1);
    CHECK_EQ(at3_cell(&song, pt.linked[1], 0, &c), 1);
    CHECK_EQ(c.note, 60);
    CHECK_EQ(at3_cell(&song, pt.track[1], 0, &c), 0);   /* its own track is gone */
    CHECK_EQ(at3_pattern(&song, MAX_PAT, &pt), -1);

    /* a link to a track of a pattern past the last one: the track count follows */
    song_pat_link(&song, 5, 0, 0);
    at3_song(&song, &a);
    CHECK_EQ(a.patterns, 6);
    CHECK_EQ(a.tracks, 18);
    song.pat[0].trk[2] = 40;
    at3_song(&song, &a);
    CHECK_EQ(a.tracks, 41);

    /* header: clock, tuning, tempo, mixing */
    new_song(64, 6);
    at3_song(&song, &a);
    CHECK(strcmp(a.psg_type, "ay") == 0);
    CHECK_EQ(a.psg_frequency_hz, 1000000);
    CHECK_EQ(a.reference_hz, 440);
    CHECK_EQ(a.replay_hz, 50);
    CHECK(strcmp(a.mixing_output, "ABC") == 0);
    CHECK_EQ(a.highlight, 4);
    CHECK_EQ(a.secondary_highlight, 4);
    CHECK_EQ(a.patterns, 1);
    CHECK_EQ(a.tracks, 3);
    CHECK_EQ(a.loop_start, 0);
    CHECK_EQ(a.end_position, 0);
    CHECK_EQ(a.arpeggios, NPRESET_ARP);
    CHECK_EQ(a.pitches, NPRESET_PIT);
    song.clock = CLK_ST;
    song.stereo = YM_STEREO_ACB;
    song.tempo = 60;
    song.ref_hz = 432;
    song.hl[0] = 3;
    song.hl[1] = 12;
    at3_song(&song, &a);
    CHECK(strcmp(a.psg_type, "ym") == 0);
    CHECK_EQ(a.psg_frequency_hz, 2000000);
    CHECK(strcmp(a.mixing_output, "ACB") == 0);
    CHECK_EQ(a.replay_hz, 60);
    CHECK_EQ(a.reference_hz, 432);
    CHECK_EQ(a.highlight, 3);
    CHECK_EQ(a.secondary_highlight, 4);
    song.clock = CLK_ZX;
    song.stereo = YM_STEREO_MONO;
    at3_song(&song, &a);
    CHECK(strcmp(a.psg_type, "ay") == 0);
    CHECK_EQ(a.psg_frequency_hz, 1773400);
    CHECK(strcmp(a.mixing_output, "center") == 0);
    CHECK_EQ(clock_hz(CLK_MSX), 1789773u);
    /* what AT3 cannot hold is clamped */
    song.ref_hz = 50;
    song.tempo = 3;
    at3_song(&song, &a);
    CHECK_EQ(a.reference_hz, AT3_MIN_REF_HZ);
    CHECK_EQ(a.replay_hz, AT3_MIN_REPLAY_HZ);
    song.ref_hz = 2000;
    at3_song(&song, &a);
    CHECK_EQ(a.reference_hz, AT3_MAX_REF_HZ);
}

static void test_report(void)
{
    at3_report_t r;
    ins_t *in;
    int c;

    /* a new song loses nothing */
    new_song(32, 6);
    at3_report(&song, &r);
    for (c = 0; c < AT3_NLOSS; c++)
        CHECK_EQ(r.count[c], 0);
    for (c = 0; c < AT3_NREPORT; c++)
        CHECK(at3_report_name(c) != 0);
    CHECK(at3_report_name(AT3_NREPORT) == 0);
    CHECK(at3_report_name(-1) == 0);

    new_song(32, 6);
    in = mk(30, LINK_HARD);
    in->hwArp = 100;
    ENVS(&in->arpEnv, ENV_ARP, MACRO_NONE, 0, 63);
    in = mk(31, LINK_SOFT_AND_HARD);
    in->hwPitch = -5000;
    at3_report(&song, &r);
    CHECK_EQ(r.count[AT3_L_INS_ARP], 1);
    CHECK_EQ(r.first[AT3_L_INS_ARP], 30);
    CHECK_EQ(r.count[AT3_L_INS_PITCH], 1);
    CHECK_EQ(r.first[AT3_L_INS_PITCH], 31);

    new_song(32, 6);
    in = mk(30, LINK_SOFT);
    {
        int v[48], k;
        for (k = 0; k < 48; k++)
            v[k] = k % 16;
        setenv_(&in->volumeEnv, ENV_VOL, 0, 0, 47, v);
        setenv_(&in->arpEnv, ENV_ARP, 0, 0, 46, v);
    }
    at3_report(&song, &r);
    CHECK_EQ(r.count[AT3_L_INS_TRUNCATED], 1);
    CHECK_EQ(r.first[AT3_L_INS_TRUNCATED], 30);

    /* mixed speeds only matter if a track uses effect s */
    new_song(32, 6);
    in = mk(30, LINK_SOFT);
    ENVS(&in->volumeEnv, ENV_VOL, 0, 0, 15, 8);
    ENVS(&in->arpEnv, ENV_ARP, 0, 1, 0, 3);
    at3_report(&song, &r);
    CHECK_EQ(r.count[AT3_L_INS_SPEED_FX], 0);
    cell(0, 0, 0, 61, 30, FX(FX_SPEED_INS, 2), 0);
    cell(1, 0, 0, 61, 30, FX(FX_SPEED_INS, 2), 0);
    song.nord = 2;
    song.ord[1].pat = 1;
    at3_report(&song, &r);
    {
        at3_ins_info_t ii;
        uint32_t mixed = 0;                       /* the factory kit has some too */
        for (c = 1; c < MAX_INS; c++)
            if (!at3_ins_info(&song, c, &ii) && !ii.hole && (ii.flags & AT3_IF_SPEED_MIXED))
                mixed++;
        CHECK(mixed >= 1);
        CHECK_EQ(r.count[AT3_L_INS_SPEED_FX], mixed);
        CHECK(r.first[AT3_L_INS_SPEED_FX] >= 1 && r.first[AT3_L_INS_SPEED_FX] <= 30);
        at3_ins_info(&song, 30, &ii);
        CHECK(ii.flags & AT3_IF_SPEED_MIXED);
    }

    new_song(32, 6);
    in = mk(30, LINK_SOFT);
    in->retrig = 1;
    ENVS(&in->volumeEnv, ENV_VOL, 0, 1, 15, 8, 4);
    ENVS(&in->arpEnv, ENV_ARP, 0, 0, 0, 3, 5);
    at3_report(&song, &r);
    CHECK_EQ(r.count[AT3_L_INS_RETRIG], 1);
    CHECK_EQ(r.first[AT3_L_INS_RETRIG], 30);

    new_song(32, 6);
    cell(0, 0, 3, NOTE_NONE, 3, 0, 0);
    cell(0, 1, 3, NOTE_RST, 4, 0, 0);
    cell(0, 2, 3, NOTE_RST, INS_NONE, 0, 0);
    song.ord[0].marker = 9;
    at3_report(&song, &r);
    CHECK_EQ(r.count[AT3_L_INS_ALONE], 1);
    CHECK_EQ(r.count[AT3_I_RST_INS], 1);
    CHECK_EQ(r.count[AT3_I_MARKER], 1);
    CHECK_EQ(r.first[AT3_I_MARKER], 0);

    /* a shared track counts once */
    new_song(32, 6);
    cell(0, 0, 3, NOTE_NONE, 3, 0, 0);
    song_pat_link(&song, 0, 1, 0);
    song.nord = 2;
    song.ord[1].pat = 1;
    at3_report(&song, &r);
    CHECK_EQ(r.count[AT3_L_INS_ALONE], 1);

    new_song(32, 6);
    song.arp[25].e.len = 1;
    song.arp[25].e.v[0] = 127;
    at3_report(&song, &r);
    CHECK_EQ(r.count[AT3_L_TABLE], 1);
    CHECK_EQ(r.first[AT3_L_TABLE], 25);
    song.pit[3].e.v[0] = 5000;
    at3_report(&song, &r);
    CHECK_EQ(r.count[AT3_L_TABLE], 2);

    new_song(32, 6);
    song.ref_hz = 50;
    song.tempo = 3;
    at3_report(&song, &r);
    CHECK_EQ(r.count[AT3_L_REF_HZ], 1);
    CHECK_EQ(r.count[AT3_L_TEMPO], 1);

    new_song(32, 6);
    cellx(0, 0, 2, NOTE_NONE, INS_NONE, FX(FX_PTAB, 0xFF), FX(FX_VOL, 0xF), FX(FX_PITCH_UP, 0xFFF), FX(FX_RESET, 0xF));
    at3_report(&song, &r);
    CHECK_EQ(r.count[AT3_L_FX_VALUE], 0);
    cellx(0, 0, 3, NOTE_NONE, INS_NONE, FX(FX_PTAB, 0x100), 0, 0, 0);
    cellx(0, 0, 4, NOTE_NONE, INS_NONE, 0, FX(FX_VOL, 0x10), 0, 0);
    at3_report(&song, &r);
    CHECK_EQ(r.count[AT3_L_FX_VALUE], 2);
    CHECK_EQ(r.first[AT3_L_FX_VALUE], 0);

    new_song(32, 6);
    song.hl[0] = 4;
    song.hl[1] = 10;
    at3_report(&song, &r);
    CHECK_EQ(r.count[AT3_L_HIGHLIGHT], 1);
    song.hl[1] = 12;
    at3_report(&song, &r);
    CHECK_EQ(r.count[AT3_L_HIGHLIGHT], 0);
    song.hl[0] = 0;
    song.hl[1] = 0;
    at3_report(&song, &r);
    CHECK_EQ(r.count[AT3_L_HIGHLIGHT], 1);
    song.hl[0] = 4;
    song.hl[1] = 4;
    at3_report(&song, &r);
    CHECK_EQ(r.count[AT3_L_HIGHLIGHT], 1);

    new_song(32, 6);
    in = mk(30, LINK_HARD);
    in->hwEnvelopeShape = 2;
    at3_report(&song, &r);
    CHECK_EQ(r.count[AT3_I_SHAPE], 1);
    CHECK_EQ(r.first[AT3_I_SHAPE], 30);
}

/* the demo song and a song of every preset: nothing in them may be lost */
static void test_songs(void)
{
    at3_report_t r;
    at3_song_t a;
    int c, i;
    demo_song(&song);
    at3_report(&song, &r);
    for (c = 0; c < AT3_NLOSS; c++) {
        if (r.count[c])
            printf("  demo song: %s (%u, first %d)\n", at3_report_name(c), (unsigned)r.count[c], (int)r.first[c]);
        CHECK_EQ(r.count[c], 0);
    }
    at3_song(&song, &a);
    CHECK(a.patterns >= 1 && a.patterns <= MAX_PAT);
    CHECK(a.tracks >= a.patterns * 3);
    for (i = 0; i < a.instruments; i++) {
        at3_ins_info_t ii;
        CHECK_EQ(at3_ins_info(&song, i, &ii), 0);
        CHECK(ii.length >= 1 && ii.length <= AT3_MAX_CELLS);
    }
}

/* ------------------------------------------------------------------------------------------- */
/* Fixtures for tests/at3_aks_test.py: a stream and the view of it as text */
static void put_file(void *ctx, const uint8_t *b, uint32_t n)
{
    if (fwrite(b, 1, n, (FILE *)ctx) != n)
        check_bad++;
}

static void dump_view(FILE *f, const song_t *s)
{
    at3_song_t a;
    at3_report_t rep;
    int i, k, r, e, cat;
    at3_song(s, &a);
    fprintf(f, "song %s %u %d %d %s %d %d %d %d %d %d %d %d %d %d %d\n", a.psg_type, (unsigned)a.psg_frequency_hz, a.reference_hz,
            a.replay_hz, a.mixing_output, a.initial_speed, a.highlight, a.secondary_highlight, a.loop_start, a.end_position,
            a.positions, a.patterns, a.tracks, a.instruments, a.arpeggios, a.pitches);
    for (i = 0; i < a.instruments; i++) {
        at3_ins_info_t ii;
        at3_ins_info(s, i, &ii);
        fprintf(f, "ins %d %d %d %d %d %d %d %d %u %d %s\n", i, ii.hole, ii.speed, ii.looping, ii.retrig, ii.length, ii.loop_start,
                ii.end, (unsigned)ii.full_length, ii.flags, ii.name);
        for (k = 0; k < ii.length; k++) {
            at3_psg_cell_t c;
            at3_psg_instrument_cell(s, i, k, &c);
            fprintf(f, "c %s %d %d %d %d %d %d %d %d %d %d %d %d %d\n", at3_link_name(c.link), c.volume, c.noise, c.primary_period,
                    c.primary_arp_note, c.primary_arp_octave, c.primary_pitch, c.ratio, c.hardware_envelope, c.secondary_period,
                    c.secondary_arp_note, c.secondary_arp_octave, c.secondary_pitch, c.retrig);
        }
    }
    for (e = 1; e >= 0; e--) {
        int n = at3_expression_count(s, e);
        for (i = 0; i < n; i++) {
            at3_expr_info_t ei;
            at3_expression_info(s, e, i, &ei);
            fprintf(f, "expr %c %d %d %d %d %d %d %d %d %s\nv", e ? 'a' : 'p', i, ei.hole, ei.speed, ei.shift, ei.length, ei.loop_start,
                    ei.end, ei.clamped, ei.name);
            for (k = 0; k < ei.length; k++)
                fprintf(f, " %d", at3_expression_value(s, e, i, k));
            fprintf(f, "\n");
        }
    }
    for (i = 0; i < a.positions; i++) {
        at3_position_t p;
        at3_position(s, i, &p);
        fprintf(f, "pos %d %d %d %d %d %d %d\n", i, p.pattern, p.height, p.transpose[0], p.transpose[1], p.transpose[2], p.marker);
    }
    for (i = 0; i < a.patterns; i++) {
        at3_pattern_t p;
        at3_pattern(s, i, &p);
        fprintf(f, "pat %d %d %d %d %d %d %d %d %d\n", i, p.track[0], p.track[1], p.track[2], (int)p.linked[0], (int)p.linked[1],
                (int)p.linked[2], p.speed_track, p.event_track);
    }
    for (i = 0; i < a.tracks; i++) {
        if (!at3_track_used(s, i))
            continue;
        fprintf(f, "trk %d\n", i);
        for (r = 0; r < s->rows; r++) {
            at3_cell_t c;
            if (!at3_cell(s, i, r, &c))
                continue;
            fprintf(f, "r %d %d %d %d", r, c.note, c.instrument, c.n_effects);
            for (k = 0; k < c.n_effects; k++)
                fprintf(f, " %d:%s:%d", c.effect[k].slot, at3_effect_name(c.effect[k].type), c.effect[k].value);
            if (at3_cell_ignored(&c))
                fprintf(f, " ign:%u", at3_cell_ignored(&c));
            fprintf(f, "\n");
        }
    }
    for (i = 0; i < a.patterns; i++) {
        int any = 0;
        for (r = 0; r < s->rows; r++)
            if (at3_speed(s, i, r)) {
                fprintf(f, any ? " %d:%d" : "spd %d %d:%d", any ? r : i, any ? at3_speed(s, i, r) : r, any ? 0 : at3_speed(s, i, r));
                any = 1;
            }
        if (any)
            fprintf(f, "\n");
    }
    at3_report(s, &rep);
    fprintf(f, "report");
    for (cat = 0; cat < AT3_NREPORT; cat++)
        fprintf(f, " %u", (unsigned)rep.count[cat]);
    fprintf(f, "\n");
}

static void fixture_rich(void)
{
    ins_t *in;
    int k, v[48];
    song_init(&song);
    strcpy(song.title, "AT3 FIXTURE <&> \"1\"");
    strcpy(song.author, "FM1");
    strcpy(song.comment, "every link and effect");
    song.rows = 32;
    song.speed = 5;
    song.tempo = 60;
    song.clock = CLK_ST;
    song.stereo = YM_STEREO_ACB;
    song.ref_hz = 432;
    song.hl[0] = 4;
    song.hl[1] = 12;

    in = mk(17, LINK_SOFT);
    strcpy(in->name, "ARP SPEEDS");
    ENVS(&in->volumeEnv, ENV_VOL, 1, 1, 15, 12, 9, 6);
    ENVS(&in->arpEnv, ENV_ARP, 0, 3, 0, 12, -12);
    ENVS(&in->pitchEnv, ENV_PITCH, MACRO_NONE, 0, 0, 1, 2, 3, 4);
    in = mk(18, LINK_HARD);
    strcpy(in->name, "BUZZ");
    in->hwArp = -12;
    in->hwPitch = 5;
    in->retrig = 1;
    ENVS(&in->volumeEnv, ENV_VOL, 0, 0, 15);
    ENVS(&in->arpEnv, ENV_ARP, 0, 2, 0, 7);
    in = mk(19, LINK_HARD_TO_SOFT);
    strcpy(in->name, "H2S");
    in->hwRatio = 3;
    in->hwEnvelopeShape = 14;
    in->hwEnvelopePeriod = 0x123;
    ENVS(&in->pitchEnv, ENV_PITCH, 0, 1, 0, -4);
    in = mk(20, LINK_SOFT_AND_HARD);
    strcpy(in->name, "S&H");
    in->hwEnvelopeShape = 12;
    in->hwArp = 7;
    in->hwPitch = -3;
    in->hwEnvelopePeriod = 0x400;
    ENVS(&in->volumeEnv, ENV_VOL, MACRO_NONE, 1, 15, 15, 0);
    ENVS(&in->noiseEnv, ENV_NOISE, 0, 0, 0, 5, 9);
    in = mk(21, LINK_SOFT_TO_HARD);
    strcpy(in->name, "S2H");
    in->hwRatio = 2;
    in->hwEnvelopeShape = 8;
    in->hwPitch = 7;
    ENVS(&in->arpEnv, ENV_ARP, 0, 0, 0, 0, 12);
    in = mk(22, LINK_NOSOFT);
    strcpy(in->name, "NOISE");
    ENVS(&in->volumeEnv, ENV_VOL, MACRO_NONE, 0, 15, 10, 5, 0);
    ENVS(&in->noiseEnv, ENV_NOISE, 0, 1, 7, 12);
    in = mk(23, LINK_SOFT);
    strcpy(in->name, "TRUNCATED");
    for (k = 0; k < 48; k++)
        v[k] = k % 16;
    setenv_(&in->volumeEnv, ENV_VOL, 0, 0, 47, v);
    setenv_(&in->arpEnv, ENV_ARP, 0, 0, 46, v);
    in = mk(24, LINK_SOFT);
    strcpy(in->name, "FORCED SPEED");
    in->speed = 3;
    ENVS(&in->volumeEnv, ENV_VOL, 0, 1, 15, 8);
    ENVS(&in->arpEnv, ENV_ARP, 0, 2, 0, 3);
    in = mk(27, LINK_HARD);
    strcpy(in->name, "AFTER A HOLE");
    in->hwEnvelopeShape = 3;
    ENVS(&in->volumeEnv, ENV_VOL, MACRO_NONE, 0, 15, 15, 15);

    memset(&song.arp[20], 0, sizeof(tab_t));
    strcpy(song.arp[25].name, "MAJ+");
    ENVS(&song.arp[25].e, ENV_ARP, 0, 1, 0, 4, 7, 12);
    ENVS(&song.arp[28].e, ENV_ARP, MACRO_NONE, 0, 0, -5);
    strcpy(song.arp[28].name, "DOWN");
    strcpy(song.pit[12].name, "WOBBLE");
    ENVS(&song.pit[12].e, ENV_PITCH, 1, 2, 0, -2, 2);

    song.nord = 4;
    song.loop = 1;
    song.ord[0].pat = 0;
    song.ord[1].pat = 2;
    song.ord[1].height = 16;
    song.ord[1].transpose[0] = 2;
    song.ord[1].transpose[1] = -3;
    song.ord[1].transpose[2] = 12;
    song.ord[1].marker = 5;
    song.ord[2].pat = 1;
    song.ord[2].marker = 12;
    song.ord[3].pat = 0;
    song.ord[3].height = 7;
    song.ord[3].marker = 200;

    cellx(0, 0, 0, 61, 17, 0, 0, 0, 0);
    cellx(0, 0, 4, 65, 18, FX(FX_ARPTAB, 3), 0, 0, FX(FX_SPEED, 6));
    cellx(0, 0, 8, 70, 19, FX(FX_PITCH_UP, 0x120), FX(FX_SPEED_ARP, 2), 0, 0);
    cellx(0, 0, 12, NOTE_RST, INS_NONE, 0, 0, 0, 0);
    cellx(0, 0, 14, 49, INS_NONE, FX(FX_GLIDE, 0x80), 0, 0, 0);
    cellx(0, 0, 20, NOTE_RST, 9, 0, 0, 0, 0);
    cellx(0, 1, 0, 37, 22, 0, 0, 0, 0);
    cellx(0, 1, 2, 37, 22, FX(FX_VOL, 9), 0, 0, 0);
    cellx(0, 1, 5, NOTE_NONE, 3, 0, 0, 0, 0);
    cellx(0, 1, 6, 49, 25, 0, 0, 0, 0);
    cellx(0, 2, 1, 73, 20, FX(FX_PITCH_DN, 0x7FF), FX(FX_FAST_UP, 0x010), FX(FX_VOL_IN, 0x040), FX(FX_VOL_OUT, 0x020));
    cellx(0, 2, 0, 0, INS_NONE, 0, 0, 0, FX(FX_SPEED, 4));
    cellx(0, 2, 10, 0, INS_NONE, FX(FX_SPEED, 7), 0, 0, 0);
    cellx(0, 0, 10, 0, INS_NONE, 0, FX(FX_SPEED, 5), 0, 0);
    for (k = 0; k < 15; k++)
        cellx(2, 1, k, k % 2 ? NOTE_NONE : 48 + k, k % 2 ? INS_NONE : 21 + k % 4, FX(FX_ARPTAB + k, (k * 37) % (fx_max(FX_ARPTAB + k) + 1)), 0, 0,
              0);
    cellx(2, 0, 0, 1, 24, 0, 0, 0, 0);
    cellx(2, 0, 1, NOTE_MAX, 27, 0, 0, 0, 0);
    cellx(2, 2, 3, 63, 23, FX(FX_ARP3, 0x47), FX(FX_ARP4, 0x37C), FX(FX_PTAB, 12), FX(FX_SPEED_INS, 3));
    cellx(2, 2, 4, NOTE_NONE, INS_NONE, FX(FX_SPEED_PIT, 2), FX(FX_RESET, 5), 0, 0);
    cellx(5, 0, 0, 64, 3, 0, 0, 0, 0);
    cellx(1, 0, 0, 50, 17, 0, 0, 0, 0);
    cellx(1, 2, 31, 52, 18, 0, 0, 0, 0);
    song_pat_link(&song, 0, 1, 1);
}

static void fixture_default(void)
{
    int r;
    song_init(&song);
    strcpy(song.title, "DEFAULT");
    for (r = 0; r < 32; r += 4) {
        cell(0, 0, r, 49 + r / 2, 1 + r / 4, 0, 0);
        cell(0, 1, r, 37 + r / 2, 9 + r / 4, FX(FX_VOL, 12), 0);
    }
}

/* everything random: the instruments (all the links, speeds, loops), the tables, every effect */
static void fixture_random(void)
{
    int i, p, ch, r, f;
    new_song(48, 3);
    strcpy(song.title, "RANDOM");
    song.clock = CLK_MSX;
    song.stereo = YM_STEREO_MONO;
    song.tempo = 4;
    song.hl[0] = 0;
    song.hl[1] = 5;
    for (i = 1; i < MAX_INS; i++)
        if (i != 40 && i != 41)
            rand_ins(&song.ins[i], 0);
    for (i = 1; i < NARP; i++) {
        memset(&song.arp[i], 0, sizeof(tab_t));
        if (i % 5) {
            sprintf(song.arp[i].name, "A%d", i);
            rand_env(&song.arp[i].e, -64, 63);
        }
    }
    for (i = 1; i < NPIT; i++) {
        memset(&song.pit[i], 0, sizeof(tab_t));
        if (i % 4) {
            sprintf(song.pit[i].name, "P%d", i);
            rand_env(&song.pit[i].e, -2048, 2047);
        }
    }
    song.nord = 12;
    song.loop = 3;
    for (i = 0; i < song.nord; i++) {
        song.ord[i].pat = (uint8_t)rnd_n(6);
        song.ord[i].height = (uint8_t)(rnd_n(3) ? 0 : rnd_r(1, 48));
        for (ch = 0; ch < NCH; ch++)
            song.ord[i].transpose[ch] = (int8_t)(rnd_n(3) ? 0 : rnd_r(-12, 12));
        song.ord[i].marker = (uint8_t)(rnd_n(3) ? 0 : rnd_r(1, 255));
    }
    for (p = 0; p < 6; p++)
        for (ch = 0; ch < NCH; ch++)
            for (r = 0; r < 48; r++) {
                cell_t *c;
                if (rnd_n(3))
                    continue;
                c = song_cell_w(&song, p, ch, r);
                c->note = (uint8_t)(rnd_n(6) == 0 ? NOTE_RST : rnd_n(8) == 0 ? NOTE_NONE : rnd_r(1, NOTE_MAX));
                c->ins = (uint8_t)(rnd_n(3) ? rnd_r(0, MAX_INS - 1) : INS_NONE);
                for (f = 0; f < FX_SLOTS; f++) {
                    int t = rnd_n(2) ? 0 : rnd_r(1, FX_NTYPES - 1);
                    c->fx[f] = t ? fx_make(t, rnd_n(fx_max(t) + 1)) : 0;
                }
            }
    cellx(0, 0, 47, 40, 41, 0, 0, 0, 0);
}

static int write_fixture(const char *dir, const char *name)
{
    char path[512];
    FILE *f;
    snprintf(path, sizeof(path), "%s/%s.fm1c", dir, name);
    f = fopen(path, "wb");
    if (!f)
        return -1;
    song_write(&song, put_file, f);
    fclose(f);
    snprintf(path, sizeof(path), "%s/%s.txt", dir, name);
    f = fopen(path, "w");
    if (!f)
        return -1;
    dump_view(f, &song);
    fclose(f);
    return 0;
}

int main(int argc, char **argv)
{
    test_link_names();
    test_unrolling();
    test_links();
    test_clamps();
    test_ins_numbering();
    test_presets();
    test_random();
    test_expressions();
    test_expressions_played();
    test_effects();
    test_effect_checker();
    test_cells();
    test_speed();
    test_structure();
    test_report();
    test_songs();
    if (argc > 1) {
        int bad = 0;
        fixture_rich();
        bad |= write_fixture(argv[1], "at3_fixture") != 0;
        demo_song(&song);
        bad |= write_fixture(argv[1], "at3_demo") != 0;
        fixture_default();
        bad |= write_fixture(argv[1], "at3_default") != 0;
        fixture_random();
        bad |= write_fixture(argv[1], "at3_random") != 0;
        CHECK_EQ(bad, 0);
    }
    return check_done("at3");
}
