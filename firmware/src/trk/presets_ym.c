/* SPDX-License-Identifier: GPL-3.0-only */
/* FM1-CPC-Tracker: the factory instruments and tables (presets_ym.h).
 *
 * Every envelope is a string parsed when the preset is asked for:
 *   "15 14 12 | 10 9"   values separated by spaces; '|' is the loop point (none: the envelope holds its
 *                       last value, a volume envelope ends the instrument)
 *   "0*8"               a value repeated 8 times
 *   "15>4"              a ramp in steps of one, both ends included (15 14 ... 4, or 0 -1 ... -32)
 * Values are those of ins.h: volume 0..15, pitch in period units (positive = higher), arpeggio in
 * semitones, noise 0..31 (0: no noise on that tick; the smaller, the higher the hiss).
 *
 * The hardware envelope's pitch (AY: tone = clk / 16 TP, saw envelope = clk / 256 EP, triangle
 * envelope = clk / 512 EP): in LINK_SOFT_TO_HARD, EP = TP >> ratio, so a saw (shape 8, 12) at ratio 4
 * and a triangle (10, 14) at ratio 5 sound at the pitch of the tone, each step more an octave higher.
 * In LINK_HARD the envelope's period is that of the note + hwArp: 48 (saw) or 60 (triangle) gives the
 * pitch of the note. In LINK_HARD_TO_SOFT the tone's period is the envelope's << ratio, so hwArp = 12 *
 * ratio keeps the tone on the note. */
#include "presets_ym.h"

const char *const GROUP_YM[NGROUP_YM] = {"LEAD", "BASS", "ARP", "PLUCK", "DRUMS", "BUZZ", "FX", "PAD"};

typedef struct {
    const char *name;
    const char *vol, *pit, *arp, *noi;
    uint8_t sv, sp, sa, sn;            /* the speeds of the four envelopes */
    uint8_t mode;                      /* LINK_*: LINK_HARD and up make a hardware instrument */
    uint8_t shape, ratio, retrig;
    int8_t hwArp;
    int16_t hwPitch;
    uint16_t hwPeriod;
} yp_t;

#define SOFT .mode = LINK_SOFT
#define NOISE .mode = LINK_NOSOFT

static const yp_t YM[NPRESET_YM] = {
    /* LEAD */
    {"SQUARE LEAD", "15 15 14 13 | 12", 0, 0, 0, SOFT},
    {"VIB LEAD", "15 15 14 | 13", "0*10 | 1 2 2 1 0 -1 -2 -2 -1 0", 0, 0, SOFT},
    {"OCT WARBLE", "15 | 14", 0, "| 0 12", 0, SOFT},
    {"STAB LEAD", "15 13 11 9 8 7 6 5 | 5", 0, 0, 0, SOFT},
    {"CHIFF LEAD", "15 | 13", 0, 0, "6 9 12 0", SOFT},
    {"SWELL LEAD", "5 7 9 11 13 | 15", "0*12 | 0 1 2 1 0 -1 -2 -1", 0, 0, SOFT, .sv = 1},
    {"SCOOP LEAD", "15 | 14", "-24 -16 -10 -5 -2 0 | 0 0 0 0 1 2 1 0 -1 -2 -1 0", 0, 0, SOFT},
    {"TREMOLO LEAD", "15 15 15 | 14 12 9 7 9 12", 0, 0, 0, SOFT},
    /* BASS */
    {"SQUARE BASS", "15 15 14 | 13", 0, 0, 0, SOFT},
    {"PUNCH BASS", "15 15 14 13 12 | 11", "120 60 28 12 4 0", 0, 0, SOFT},
    {"OCT BASS", "15 14 | 13", 0, "| 0 12", 0, SOFT, .sa = 2},
    {"SUB BASS", 0, 0, "-12", 0, SOFT},
    {"WOBBLE BASS", "| 15 15 14 12 9 6 3 6 9 12 14", 0, 0, 0, SOFT},
    {"FIFTH BASS", "15 15 14 | 13", 0, "| 0 7", 0, SOFT},
    {"PLUCK BASS", "15>1", "40 20 8 0", 0, 0, SOFT},
    {"SLIDE BASS", "15 15 15 14 | 13", "-160 -110 -70 -40 -20 -8 0", 0, 0, SOFT},
    /* ARP: chords played by the arpeggio envelope, a note per tick */
    {"ARP MAJOR", "15 14 | 13", 0, "| 0 4 7", 0, SOFT},
    {"ARP MINOR", "15 14 | 13", 0, "| 0 3 7", 0, SOFT},
    {"ARP MAJ7", "15 14 | 13", 0, "| 0 4 7 11", 0, SOFT},
    {"ARP MIN7", "15 14 | 13", 0, "| 0 3 7 10", 0, SOFT},
    {"ARP SUS4", "15 14 | 13", 0, "| 0 5 7", 0, SOFT},
    {"ARP POWER", "15 14 | 13", 0, "| 0 7 12", 0, SOFT},
    {"ARP UP-DOWN", "15 14 | 13", 0, "| 0 4 7 12 7 4", 0, SOFT},
    {"ARP PLUCK", "15>1", 0, "| 0 4 7 12", 0, SOFT, .sv = 1},
    /* PLUCK: no loop in the volume envelope, the instrument ends */
    {"PLUCK", "15>4 3*2 2*2 1*2", 0, 0, 0, SOFT},
    {"SHORT PLUCK", "15 12 9 7 5 3 2 1", 0, 0, 0, SOFT},
    {"LONG PLUCK", "15>1", 0, 0, 0, SOFT, .sv = 1},
    {"HARP", "15>1", 0, "| 0 4 7 12 16 12 7 4", 0, SOFT, .sv = 2, .sa = 1},
    {"BELL", "15>1", 0, "| 0 12 19 12", 0, SOFT, .sv = 1},
    {"PIANO", "15>10 9*2 8*2 7*2 6*2 5*2 4*2 3*2 2*2 1*2", 0, "12 7 0", 0, SOFT},
    {"XYLO", "15 12 9 6 4 2 1", 0, "12 0", 0, SOFT},
    {"ECHO", "15 12 9 6 3 0 10 8 6 4 2 0 6 5 4 3 2 1", 0, 0, 0, SOFT},
    /* DRUMS: the tone's sweep is in semitones, so they go with any note (kick C-2, toms C-2..C-3) */
    {"KICK", "15 15 14 12 9 6 3 1", 0, "22 15 10 6 3 1 0", "5 0", SOFT},
    {"KICK HARD", "15 15 15 15 15 15 15 15", 0, "24 16 10 6 3 1 0", "4 0", .mode = LINK_SOFT_TO_HARD,
     .shape = 9, .ratio = 4, .retrig = 1, .hwPeriod = 400},
    {"SNARE", "15 14 12 10 8 6 5 4 3 2 1", 0, 0, "7 7 8 9 10 12 14 16 18 20 22", NOISE},
    {"HAT CLOSED", "13 9 4 1", 0, 0, "2", NOISE},
    {"HAT OPEN", "14>1", 0, 0, "2", NOISE},
    {"CRASH", "15>1", 0, 0, "1 1 2 2 3 3 4 4 5 5 6 6", NOISE, .sv = 2, .sn = 3},
    {"TOM", "15 15 14 13 11 9 7 5 3 1", 0, "7 5 3 2 1 0", "6 0", SOFT},
    {"CLAP", "14 0 12 0 15 13 11 9 7 5 4 3 2 1", 0, 0, "9", NOISE},
    /* BUZZ: the hardware envelope, as the sync buzzers of CPC and ST music */
    {"BUZZ BASS", 0, 0, 0, 0, .mode = LINK_SOFT_TO_HARD, .shape = 8, .ratio = 4, .retrig = 1},
    {"BUZZ OCT", 0, 0, 0, 0, .mode = LINK_SOFT_TO_HARD, .shape = 12, .ratio = 5, .retrig = 1},
    {"BUZZ TRI", 0, 0, 0, 0, .mode = LINK_SOFT_TO_HARD, .shape = 10, .ratio = 5, .retrig = 1},
    {"BUZZ GROWL", 0, 0, 0, 0, .mode = LINK_HARD_TO_SOFT, .shape = 8, .ratio = 3, .retrig = 1, .hwArp = 36},
    {"BUZZ DETUNE", 0, 0, 0, 0, .mode = LINK_SOFT_AND_HARD, .shape = 8, .retrig = 1, .hwArp = 48,
     .hwPitch = 1},
    {"HARD SAW", 0, 0, 0, 0, .mode = LINK_HARD, .shape = 8, .retrig = 1, .hwArp = 48},
    {"HARD TRI", 0, 0, 0, 0, .mode = LINK_HARD, .shape = 10, .retrig = 1, .hwArp = 60},
    {"BUZZ LEAD", "15 | 14", "0*8 | 1 2 2 1 0 -1 -2 -2 -1 0", 0, 0, .mode = LINK_SOFT_TO_HARD, .shape = 12,
     .ratio = 4, .retrig = 1},
    /* FX */
    {"LASER", "15 15 14 13 12 11 10 9 8 7 6 5 4 3 2 1", 0, "36 32 28 24 21 18 15 12 10 8 6 4 2 0", 0, SOFT},
    {"COIN", "15 15 15 15 15 14 13 12 11 10 9 8 7 6 5 4 3 2 1", 0, "0 0 0 5", 0, SOFT},
    {"JUMP", "15 15 14 14 13 12 11 10 9 7 5 3 1", 0, "0 2 4 6 8 10 12 14 16 18 19 20", 0, SOFT},
    {"EXPLOSION", "15>1", 0, 0, "6 8 10 12 14 16 18 20 22 24 26 28 30 31", NOISE, .sv = 2, .sn = 3},
    {"POWER-UP", "15*14 12 9 6 3 1", 0, "0 4 7 12 16 19 24", 0, SOFT, .sa = 1},
    {"SIREN", "| 13", "| 0 8 16 24 32 40 48 56 64 56 48 40 32 24 16 8", 0, 0, SOFT},
    {"RETRO ZAP", "15*13 12 9 6 3", 0, "48 44 40 36 32 28 24 20 16 12 8 4 0", 0, .mode = LINK_SOFT_TO_HARD,
     .shape = 12, .ratio = 3, .retrig = 1},
    {"ALARM", "| 14", 0, "| 0*8 5*8", 0, SOFT, .sa = 1},
    /* PAD */
    {"SOFT PAD", "2 4 6 8 10 12 | 12", "0*16 | 0 1 1 0 -1 -1", 0, 0, SOFT, .sv = 1, .sp = 2},
    {"CHORD PAD", "2 4 6 8 10 12 | 13", 0, "| 0 4 7", 0, SOFT, .sv = 1},
    {"MINOR PAD", "2 4 6 8 10 12 | 13", 0, "| 0 3 7", 0, SOFT, .sv = 1},
    {"STRINGS", "4 7 10 12 | 13", "0*14 | 1 2 3 2 1 0 -1 -2 -3 -2 -1 0", 0, 0, SOFT, .sv = 1},
    {"ORGAN", "| 13", 0, "| 0 0 12", 0, SOFT},
    {"WIND", "2 4 6 8 10 | 12", 0, 0, "| 14 16 18 20 22 20 18 16", NOISE, .sv = 2, .sn = 3},
    {"GHOST", "1 2 3 4 5 6 7 8 9 10 11 12 | 12", "| 0 2 4 6 4 2 0 -2 -4 -6 -4 -2", 0, 0, SOFT, .sv = 1,
     .sp = 1},
    {"OPEN PAD", "2 4 6 8 10 12 | 13", 0, "| 0 7 12 7", 0, SOFT, .sv = 1},
};

/* the starter kit of a new song: instruments 1..16 */
#define NKIT 16
static const uint8_t KIT[NKIT] = {
    0,  /* 1  SQUARE LEAD */
    8,  /* 2  SQUARE BASS */
    16, /* 3  ARP MAJOR */
    24, /* 4  PLUCK */
    32, /* 5  KICK */
    34, /* 6  SNARE */
    35, /* 7  HAT CLOSED */
    36, /* 8  HAT OPEN */
    40, /* 9  BUZZ BASS */
    56, /* 10 SOFT PAD */
    1,  /* 11 VIB LEAD */
    17, /* 12 ARP MINOR */
    38, /* 13 TOM */
    37, /* 14 CRASH */
    47, /* 15 BUZZ LEAD */
    48, /* 16 LASER */
};

typedef struct {
    const char *name, *s;
    uint8_t speed;
} tb_t;

/* arpeggio tables 1..19: the chords of the cell effects and of the retro players */
static const tb_t ARP[NPRESET_ARP - 1] = {
    {"MAJOR", "| 0 4 7", 0},
    {"MINOR", "| 0 3 7", 0},
    {"MAJ7", "| 0 4 7 11", 0},
    {"MIN7", "| 0 3 7 10", 0},
    {"SUS4", "| 0 5 7", 0},
    {"DIM", "| 0 3 6", 0},
    {"AUG", "| 0 4 8", 0},
    {"OCTAVE", "| 0 12", 0},
    {"POWER", "| 0 7 12", 0},
    {"UP-DOWN", "| 0 4 7 12 7 4", 0},
    {"MAJ 6/4", "| 0 5 9", 0},
    {"MIN7 ASC", "| 0 3 7 10 12 15 19 22", 0},
    {"5TH+OCT", "| 0 7 12 19", 0},
    {"VIB-OCT", "| 0 0 12 12", 0},
    {"MAJOR SLOW", "| 0 4 7", 1},
    {"MINOR SLOW", "| 0 3 7", 1},
    {"UPDOWN SLOW", "| 0 4 7 12 7 4", 1},
    {"CPC MAJ 4", "| 0 4 7 12", 0},
    {"CPC MIN 4", "| 0 3 7 12", 0},
};

/* pitch tables 1..9, in period units */
static const tb_t PIT[NPRESET_PIT - 1] = {
    {"VIBRATO", "| 0 1 2 1 0 -1 -2 -1", 0},
    {"SLOW VIB", "| 0 1 2 3 2 1 0 -1 -2 -3 -2 -1", 1},
    {"DEEP VIB", "| 0 2 4 6 4 2 0 -2 -4 -6 -4 -2", 0},
    {"FALL", "0>-31 | -32", 0},
    {"RISE", "0>31 | 32", 0},
    {"DETUNE +1", "| 1", 0},
    {"DETUNE -1", "| -1", 0},
    {"DRIFT", "| 0 1 1 2 3 3 2 1 0 -1 -2 -2 -3 -2 -1 0", 2},
    {"WARBLE", "| 0 3 0 -3", 0},
};

typedef char presets_fit_arp[NPRESET_ARP <= NARP ? 1 : -1];
typedef char presets_fit_pit[NPRESET_PIT <= NPIT ? 1 : -1];

static void mem0(void *p, uint32_t n)
{
    uint8_t *b = p;
    while (n--)
        *b++ = 0;
}

static void copy_name(char *d, const char *s, int size)
{
    int i;
    for (i = 0; i < size - 1 && s[i]; i++)
        d[i] = s[i];
    for (; i < size; i++)
        d[i] = 0;
}

static void put(env_t *e, int v, int n)
{
    while (n-- > 0 && e->len < MACRO_LEN)
        e->v[e->len++] = (int16_t)v;
}

/* a number with its sign; returns what follows it */
static const char *num(const char *s, int *out)
{
    int neg = 0, v = 0;
    if (*s == '-') {
        neg = 1;
        s++;
    }
    while (*s >= '0' && *s <= '9')
        v = v * 10 + (*s++ - '0');
    *out = neg ? -v : v;
    return s;
}

static void parse_env(const char *s, env_t *e, uint8_t speed, int kind)
{
    mem0(e, sizeof(*e));
    e->loop = MACRO_NONE;
    e->speed = speed;
    while (s && *s) {
        int a, b;
        if (*s == '|') {
            if (e->loop == MACRO_NONE)
                e->loop = e->len;
            s++;
        } else if (*s == '-' || (*s >= '0' && *s <= '9')) {
            s = num(s, &a);
            if (*s == '*') {
                s = num(s + 1, &b);
                put(e, a, b);
            } else if (*s == '>') {
                s = num(s + 1, &b);
                for (;;) {
                    put(e, a, 1);
                    if (a == b)
                        break;
                    a += a < b ? 1 : -1;
                }
            } else {
                put(e, a, 1);
            }
        } else {
            s++;
        }
    }
    env_clamp(e, kind);
}

static const yp_t *preset_at(int i) { return &YM[(unsigned)i % NPRESET_YM]; }

void preset_ym(int i, ins_t *out)
{
    const yp_t *p = preset_at(i);
    ins_init(out);
    copy_name(out->name, p->name, INS_NAME_LEN);
    parse_env(p->vol, &out->volumeEnv, p->sv, ENV_VOL);
    parse_env(p->pit, &out->pitchEnv, p->sp, ENV_PITCH);
    parse_env(p->arp, &out->arpEnv, p->sa, ENV_ARP);
    parse_env(p->noi, &out->noiseEnv, p->sn, ENV_NOISE);
    out->mode = p->mode;
    out->useHardwareEnvelope = p->mode >= LINK_HARD;
    if (out->useHardwareEnvelope) {
        out->hwEnvelopeShape = p->shape;
        out->hwEnvelopePeriod = p->hwPeriod;
        out->hwRatio = p->ratio;
        out->retrig = p->retrig;
        out->hwArp = p->hwArp;
        out->hwPitch = p->hwPitch;
    }
}

const char *preset_ym_name(int i) { return preset_at(i)->name; }

int preset_ym_noise(int i)
{
    int k = (int)((unsigned)i % NPRESET_YM);
    return k / 8 == 4 || YM[k].mode == LINK_NOSOFT;
}

static void tab_fill(const tb_t *t, tab_t *out, int kind)
{
    mem0(out, sizeof(*out));
    out->e.loop = MACRO_NONE;
    if (!t)
        return;
    copy_name(out->name, t->name, TAB_NAME_LEN);
    parse_env(t->s, &out->e, t->speed, kind);
}

void preset_arp_table(int i, tab_t *out)
{
    tab_fill(i >= 1 && i < NPRESET_ARP ? &ARP[i - 1] : 0, out, ENV_ARP);
}

void preset_pit_table(int i, tab_t *out)
{
    tab_fill(i >= 1 && i < NPRESET_PIT ? &PIT[i - 1] : 0, out, ENV_PITCH);
}

void presets_default_song(song_t *s)
{
    int i;
    for (i = 0; i < NKIT; i++)
        preset_ym(KIT[i], &s->ins[1 + i]);
    for (i = 1; i < NPRESET_ARP; i++)
        preset_arp_table(i, &s->arp[i]);
    for (i = 1; i < NPRESET_PIT; i++)
        preset_pit_table(i, &s->pit[i]);
}
