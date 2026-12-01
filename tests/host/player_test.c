/* SPDX-License-Identifier: GPL-3.0-only */
/* The player: what each tick writes into R0..R13, against what Arkos Tracker 3's ChannelPlayer gives
 * (worked out by hand from its source), the song structure, the commands, the audio, and fuzzing. */
#include <math.h>
#include <string.h>
#include "check.h"
#include "../../firmware/src/trk/player.h"

song_t song;

#define NT 1200
static uint8_t R[NT][16];
static int nf;
static void hook(const uint8_t reg[16])
{
    if (nf < NT)
        memcpy(R[nf], reg, 16);
    nf++;
}

static uint32_t rs = 99;
static uint32_t rnd(void)
{
    rs ^= rs << 13;
    rs ^= rs >> 17;
    rs ^= rs << 5;
    return rs;
}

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

static void setenv(env_t *e, int kind, int loop, int speed, int n, const int *v)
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
    do { static const int v_[] = {__VA_ARGS__}; setenv(e, kind, loop, speed, (int)(sizeof(v_) / sizeof(v_[0])), v_); } while (0)

static void cell(int pat, int ch, int row, int note, int ins, int fx0, int fx1)
{
    cell_t *c = song_cell_w(&song, pat, ch, row);
    c->note = (uint8_t)note;
    c->ins = (uint8_t)ins;
    c->fx[0] = (uint16_t)fx0;
    c->fx[1] = (uint16_t)fx1;
}
#define FX(t, v) fx_make(t, v)

static void play_from(int ord, int row, int loop_pat, int ticks)
{
    nf = 0;
    memset(R, 0, sizeof(R));
    player_init(48000);
    player.frame_hook = hook;
    player.row_hook = 0;
    player.stop_at_end = 0;
    player_post(PC_PLAY, (uint16_t)ord, (uint8_t)row, (uint8_t)loop_pat);
    player_run_commands();
    while (ticks--)
        player_step();
}
static void play(int ticks) { play_from(0, 0, 0, ticks); }

static int tone(int t, int ch) { return R[t][2 * ch] | R[t][2 * ch + 1] << 8; }
static int P(int note) { return player_period(note); }

/* R as a string of values, to compare a whole sequence at once */
static int seq_eq(int ch, int reg_kind, int from, int n, const int *want)
{
    int k, ok = 1;
    for (k = 0; k < n; k++) {
        int v = reg_kind == 0 ? tone(from + k, ch) : R[from + k][8 + ch];
        if (v != want[k]) {
            ok = 0;
            if (check_bad < 30)
                printf("    tick %d: got %d, want %d\n", from + k, v, want[k]);
        }
    }
    return ok;
}
#define CHECK_TONE(ch, from, ...) \
    do { const int w_[] = {__VA_ARGS__}; CHECK(seq_eq(ch, 0, from, (int)(sizeof(w_) / sizeof(w_[0])), w_)); } while (0)
#define CHECK_VOL(ch, from, ...) \
    do { const int w_[] = {__VA_ARGS__}; CHECK(seq_eq(ch, 1, from, (int)(sizeof(w_) / sizeof(w_[0])), w_)); } while (0)

/* ------------------------------------------------------------------------------------------- */
static void test_basic(void)
{
    new_song(16, 3);
    mk(50, LINK_SOFT);
    cell(0, 0, 0, 58, 50, 0, 0);
    cell(0, 0, 2, NOTE_RST, INS_NONE, 0, 0);
    play(12);
    CHECK_EQ(P(58), 142);
    CHECK_EQ(tone(0, 0), 142);
    CHECK_EQ(R[0][7], 0x3E);
    CHECK_EQ(R[0][8], 15);
    CHECK_EQ(R[0][9], 0);
    CHECK_EQ(R[0][13], 0xFF);                    /* R13 not written */
    CHECK_EQ(R[0][14], 0);
    CHECK_EQ(R[5][8], 15);
    CHECK_EQ(R[6][8], 0);                        /* the RST at row 2 */
    CHECK_EQ(R[6][7], 0x3F);
    CHECK_EQ(tone(6, 0), 142);                   /* the period is held */
    CHECK_EQ(player.chip.reg[8], 0);
    /* the chip has what the state has */
    play(3);
    CHECK_EQ(player.chip.reg[0], 142);
    CHECK_EQ(player.chip.reg[8], 15);
    CHECK_EQ(player.chip.reg[7], 0x3E);
    CHECK_EQ(player.ch[0].vol, 15);
    CHECK_EQ(player.ch[0].period, 142);
    CHECK_EQ(player.ch[0].ins, 50);
    /* note, instrument: nothing without a note */
    new_song(16, 3);
    mk(50, LINK_SOFT);
    cell(0, 0, 0, 0, 50, 0, 0);
    play(3);
    CHECK_EQ(R[0][8], 0);
    /* a note with no instrument: the empty one */
    new_song(16, 3);
    cell(0, 0, 0, 58, INS_NONE, 0, 0);
    play(3);
    CHECK_EQ(R[0][8], 0);
    /* instrument 0 is the empty one, the default instruments are in 1.. */
    new_song(16, 3);
    cell(0, 0, 0, 58, 1, 0, 0);
    cell(0, 1, 0, 58, INS_EMPTY, 0, 0);
    play(3);
    CHECK(R[0][8] > 0);
    CHECK_EQ(R[0][9], 0);
    /* the three channels */
    new_song(16, 3);
    mk(50, LINK_SOFT);
    cell(0, 0, 0, 58, 50, 0, 0);
    cell(0, 1, 0, 62, 50, FX(FX_VOL, 9), 0);
    cell(0, 2, 0, 66, 50, FX(FX_VOL, 4), 0);
    play(2);
    CHECK_EQ(tone(0, 0), P(58));
    CHECK_EQ(tone(0, 1), P(62));
    CHECK_EQ(tone(0, 2), P(66));
    CHECK_EQ(R[0][7], 0x38);
    CHECK_EQ(R[0][8], 15);
    CHECK_EQ(R[0][9], 9);
    CHECK_EQ(R[0][10], 4);
}

static void test_volume(void)
{
    ins_t *in;
    new_song(16, 4);
    in = mk(50, LINK_SOFT);
    ENVS(&in->volumeEnv, ENV_VOL, MACRO_NONE, 0, 15, 10, 5, 0);
    cell(0, 0, 0, 58, 50, 0, 0);
    play(8);
    CHECK_VOL(0, 0, 15, 10, 5, 0, 0, 0, 0, 0);   /* it ends after its last value */
    CHECK_EQ(R[3][7], 0x3E);
    CHECK_EQ(R[4][7], 0x3F);
    in = mk(51, LINK_SOFT);
    ENVS(&in->volumeEnv, ENV_VOL, 0, 1, 15, 8);
    cell(0, 0, 0, 58, 51, 0, 0);
    play(8);
    CHECK_VOL(0, 0, 15, 15, 8, 8, 15, 15, 8, 8);
    in = mk(52, LINK_SOFT);
    ENVS(&in->volumeEnv, ENV_VOL, 1, 0, 0, 12, 6);
    cell(0, 0, 0, 58, 52, 0, 0);
    play(8);
    CHECK_VOL(0, 0, 0, 12, 6, 12, 6, 12, 6, 12);
    /* the instrument's own speed replaces the envelope's */
    in->speed = 2;
    play(8);
    CHECK_VOL(0, 0, 0, 0, 0, 12, 12, 12, 6, 6);
    /* effect s: force the speed (a value lasts 1 + x ticks) */
    in->speed = 0;
    cell(0, 0, 0, 58, 52, FX(FX_SPEED_INS, 1), 0);
    play(8);
    CHECK_VOL(0, 0, 0, 0, 12, 12, 6, 6, 12, 12);
    /* the track volume: v and the reset */
    new_song(16, 4);
    in = mk(50, LINK_SOFT);
    ENVS(&in->volumeEnv, ENV_VOL, 0, 0, 10);
    cell(0, 0, 0, 58, 50, FX(FX_VOL, 8), 0);
    cell(0, 0, 1, 58, 50, FX(FX_RESET, 3), 0);
    cell(0, 0, 2, 58, 50, FX(FX_VOL, 15), 0);
    cell(0, 0, 3, 58, 50, 0, 0);
    play(16);
    CHECK_EQ(R[0][8], 3);                        /* 10 - (15 - 8) */
    CHECK_EQ(R[4][8], 7);                        /* 10 - (15 - 12): r 3 = volume 12 */
    CHECK_EQ(R[8][8], 10);
    CHECK_EQ(R[12][8], 10);                      /* the track volume stays */
    /* volume slides: 8.8 fixed point, the volume read before the slide is added */
    new_song(16, 16);
    in = mk(50, LINK_SOFT);
    cell(0, 0, 0, 58, 50, FX(FX_VOL_OUT, 0x100), 0);
    cell(0, 1, 0, 58, 50, FX(FX_VOL_OUT, 0x080), 0);
    cell(0, 2, 0, 58, 50, FX(FX_VOL, 4), FX(FX_VOL_IN, 0x100));
    play(16);
    CHECK_VOL(0, 0, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0);
    CHECK_VOL(1, 0, 14, 14, 13, 13, 12, 12, 11, 11, 10, 10);
    CHECK_VOL(2, 0, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 15, 15);
    CHECK_EQ(song_pos_height(&song, 0), 16);
    /* a new note with an instrument stops the slide, the track volume it reached stays */
    new_song(16, 4);
    mk(50, LINK_SOFT);
    cell(0, 0, 0, 58, 50, FX(FX_VOL_OUT, 0x100), 0);
    cell(0, 0, 1, 58, 50, 0, 0);
    play(8);
    CHECK_VOL(0, 0, 14, 13, 12, 11, 11, 11, 11, 11);
}

static void test_arp_and_pitch(void)
{
    ins_t *in;
    new_song(16, 8);
    mk(50, LINK_SOFT);
    ENVS(&song.arp[3].e, ENV_ARP, 0, 0, 0, 4, 7);
    cell(0, 0, 0, 58, 50, FX(FX_ARPTAB, 3), 0);
    cell(0, 1, 0, 58, 50, FX(FX_ARP3, 0x47), 0);
    cell(0, 2, 0, 58, 50, FX(FX_ARP4, 0x3C7), 0);
    play(8);
    CHECK_TONE(0, 0, P(58), P(62), P(65), P(58), P(62), P(65), P(58), P(62));
    CHECK_TONE(1, 0, P(58), P(62), P(65), P(58), P(62), P(65), P(58), P(62));
    CHECK_TONE(2, 0, P(58), P(61), P(70), P(65), P(58), P(61), P(70), P(65));
    /* the table's speed, its loop point and the forced speed */
    ENVS(&song.arp[4].e, ENV_ARP, 1, 1, 0, 12, -12);
    song.arp[4].e.speed = 1;
    cell(0, 0, 0, 58, 50, FX(FX_ARPTAB, 4), 0);
    cell(0, 1, 0, 58, 50, FX(FX_ARPTAB, 4), FX(FX_SPEED_ARP, 0));
    cell(0, 2, 0, 58, 50, FX(FX_ARPTAB, 4), FX(FX_SPEED_ARP, 2));
    play(10);
    CHECK_TONE(0, 0, P(58), P(58), P(70), P(70), P(46), P(46), P(70), P(70), P(46), P(46));
    CHECK_TONE(1, 0, P(58), P(70), P(46), P(70), P(46), P(70));
    CHECK_TONE(2, 0, P(58), P(58), P(58), P(70), P(70), P(70), P(46), P(46), P(46), P(70));
    /* the arpeggio and a held note: the next row without a note goes on */
    cell(0, 0, 1, 0, INS_NONE, 0, 0);
    /* effect r clears it */
    new_song(16, 4);
    mk(50, LINK_SOFT);
    cell(0, 0, 0, 58, 50, FX(FX_ARP3, 0x47), 0);
    cell(0, 0, 1, 58, 50, FX(FX_RESET, 0), 0);
    play(8);
    CHECK_TONE(0, 0, P(58), P(62), P(65), P(58), P(58), P(58), P(58), P(58));
    /* the instrument's arpeggio envelope, with the table: the notes add up */
    new_song(16, 8);
    in = mk(53, LINK_SOFT);
    ENVS(&in->arpEnv, ENV_ARP, 0, 0, 0, 12);
    ENVS(&song.arp[1].e, ENV_ARP, 0, 0, 0, 0, 7);
    cell(0, 0, 0, 58, 53, 0, 0);
    cell(0, 1, 0, 58, 53, FX(FX_ARPTAB, 1), 0);
    play(6);
    CHECK_TONE(0, 0, P(58), P(70), P(58), P(70));
    /* the table is 0 0 7: the sums with the instrument's 0 12 are 0 12 7 12 0 19 */
    CHECK_TONE(1, 0, P(58), P(70), P(65), P(70), P(58), P(77));
    /* a note near the top wraps (AT3's restrictWithLoop over 0..127) */
    new_song(16, 8);
    in = mk(53, LINK_SOFT);
    ENVS(&in->arpEnv, ENV_ARP, 0, 0, 12);
    cell(0, 0, 0, 128, 53, 0, 0);
    play(1);
    CHECK_EQ(tone(0, 0), P(12));                 /* 127 + 12 = 139 -> 11 (cell note 12) */
    /* pitch slides: u, d, e, f in 8.8 periods a tick */
    new_song(16, 16);
    mk(50, LINK_SOFT);
    cell(0, 0, 0, 58, 50, FX(FX_PITCH_UP, 0x100), 0);
    cell(0, 1, 0, 58, 50, FX(FX_PITCH_DN, 0x080), 0);
    cell(0, 2, 0, 58, 50, FX(FX_FAST_UP, 0x010), 0);
    play(6);
    CHECK_TONE(0, 0, 141, 140, 139, 138, 137, 136);
    CHECK_TONE(1, 0, 142, 143, 143, 144, 144, 145);
    CHECK_TONE(2, 0, 141, 140, 139, 138, 137, 136);
    cell(0, 0, 0, 58, 50, FX(FX_FAST_DN, 0x008), 0);
    play(6);
    CHECK_TONE(0, 0, 142, 143, 143, 144, 144, 145);
    /* a slide goes on over the rows and a new note ends it */
    new_song(16, 2);
    mk(50, LINK_SOFT);
    cell(0, 0, 0, 58, 50, FX(FX_PITCH_DN, 0x100), 0);
    cell(0, 0, 2, 58, 50, 0, 0);
    play(8);
    CHECK_TONE(0, 0, 143, 144, 145, 146, 142, 142, 142, 142);
    /* the pitch table: positive = higher */
    new_song(16, 8);
    mk(50, LINK_SOFT);
    ENVS(&song.pit[2].e, ENV_PITCH, 0, 0, 4, 0);
    ENVS(&song.pit[3].e, ENV_PITCH, 0, 0, 4, -4);
    cell(0, 0, 0, 58, 50, FX(FX_PTAB, 2), 0);
    cell(0, 1, 0, 58, 50, FX(FX_PTAB, 2), FX(FX_SPEED_PIT, 1));
    cell(0, 2, 0, 58, 50, FX(FX_PTAB, 3), 0);
    play(6);
    CHECK_TONE(0, 0, 138, 142, 138, 142, 138, 142);
    CHECK_TONE(1, 0, 138, 138, 142, 142, 138, 138);
    CHECK_TONE(2, 0, 138, 146, 138, 146, 138, 146);
    /* the instrument's pitch envelope */
    new_song(16, 8);
    in = mk(50, LINK_SOFT);
    ENVS(&in->pitchEnv, ENV_PITCH, 0, 0, 3, 6, -2);
    cell(0, 0, 0, 58, 50, 0, 0);
    play(6);
    CHECK_TONE(0, 0, 139, 136, 144, 139, 136, 144);
    /* the period wraps in 12 bits: a deep pitch envelope goes round */
    new_song(16, 8);
    in = mk(50, LINK_SOFT);
    ENVS(&in->pitchEnv, ENV_PITCH, 0, 0, -2048);
    cell(0, 0, 0, 1, 50, FX(FX_PITCH_DN, 0xFFF), 0);   /* the lowest note, a period of 3822 */
    play(30);
    {
        int k;
        for (k = 0; k < 30; k++)
            CHECK(tone(k, 0) <= 0xFFF);
    }
}

static void test_glide(void)
{
    int k, p;
    new_song(16, 3);
    mk(50, LINK_SOFT);
    cell(0, 0, 0, 58, 50, 0, 0);
    cell(0, 0, 1, 63, INS_NONE, FX(FX_GLIDE, 0x200), 0);
    play(30);
    p = P(63);
    CHECK_EQ(p, 106);
    CHECK_TONE(0, 0, 142, 142, 142, 140, 138, 136);
    for (k = 3; k < 30; k++) {
        int want = 142 - 2 * (k - 2);
        CHECK_EQ(tone(k, 0), want < p ? p : want);
    }
    CHECK_EQ(player.ch[0].ins, 50);              /* the instrument goes on: the glide takes no new note */
    /* upwards in period (a lower note), at 4 a tick */
    new_song(16, 3);
    mk(50, LINK_SOFT);
    cell(0, 0, 0, 58, 50, 0, 0);
    cell(0, 0, 1, 53, INS_NONE, FX(FX_GLIDE, 0x400), 0);
    play(30);
    p = P(53);
    CHECK(p > 142);
    for (k = 3; k < 30; k++) {
        int want = 142 + 4 * (k - 2);
        CHECK_EQ(tone(k, 0), want > p ? p : want);
    }
    /* a step that does not land on the goal: it ends on it */
    new_song(16, 3);
    mk(50, LINK_SOFT);
    cell(0, 0, 0, 58, 50, 0, 0);
    cell(0, 0, 1, 63, INS_NONE, FX(FX_GLIDE, 0x500), 0);
    play(24);
    CHECK_TONE(0, 3, 137, 132, 127, 122, 117, 112, 107, 106, 106, 106);
    /* an instrument with a note and a glide: the instrument is ignored */
    new_song(16, 3);
    mk(50, LINK_SOFT);
    mk(51, LINK_SOFT);
    song.ins[51].volumeEnv.len = 1;
    song.ins[51].volumeEnv.v[0] = 3;
    cell(0, 0, 0, 58, 50, 0, 0);
    cell(0, 0, 1, 63, 51, FX(FX_GLIDE, 0x200), 0);
    play(6);
    CHECK_EQ(R[3][8], 15);
    CHECK_EQ(player.ch[0].ins, 50);
    /* the next note after a glide starts from the note, not from the goal */
    new_song(16, 3);
    mk(50, LINK_SOFT);
    cell(0, 0, 0, 58, 50, 0, 0);
    cell(0, 0, 1, 63, INS_NONE, FX(FX_GLIDE, 0xFFF), 0);
    cell(0, 0, 3, 58, 50, 0, 0);
    play(12);
    CHECK_EQ(tone(3, 0), 126);                   /* one step of 15.99 periods on the row's first tick */
    CHECK_EQ(tone(4, 0), 110);
    CHECK_EQ(tone(5, 0), 106);                   /* and it stops on the goal */
    CHECK_EQ(tone(8, 0), 106);
    CHECK_EQ(tone(9, 0), 142);
}

static void test_noise(void)
{
    ins_t *in;
    new_song(16, 4);
    in = mk(50, LINK_NOSOFT);
    ENVS(&in->noiseEnv, ENV_NOISE, 0, 0, 10, 5);
    ENVS(&in->volumeEnv, ENV_VOL, 0, 0, 15, 12);
    cell(0, 0, 0, 58, 50, 0, 0);
    play(4);
    CHECK_EQ(R[0][6], 10);
    CHECK_EQ(R[1][6], 5);
    CHECK_EQ(R[2][6], 10);
    CHECK_EQ(R[0][7], 0x37);                     /* noise only on A */
    CHECK_EQ(R[0][8], 15);
    CHECK_EQ(R[1][8], 12);
    /* tone and noise */
    in = mk(51, LINK_SOFT);
    ENVS(&in->noiseEnv, ENV_NOISE, 0, 0, 7);
    cell(0, 0, 0, 58, 51, 0, 0);
    cell(0, 2, 0, 58, 51, 0, 0);
    play(2);
    CHECK_EQ(R[0][7], 0x12);                     /* tone and noise on A and C, B is silent */
    CHECK_EQ(R[0][6], 7);
    /* the last channel with noise sets R6 */
    in = mk(52, LINK_SOFT);
    ENVS(&in->noiseEnv, ENV_NOISE, 0, 0, 3);
    in = mk(53, LINK_SOFT);
    ENVS(&in->noiseEnv, ENV_NOISE, 0, 0, 9);
    cell(0, 0, 0, 58, 52, 0, 0);
    cell(0, 1, 0, 58, 53, 0, 0);
    cell(0, 2, 0, 0, INS_NONE, 0, 0);
    play(2);
    CHECK_EQ(R[0][6], 9);
    /* a noise value of 0 in the envelope: no noise that tick, R6 kept */
    in = mk(54, LINK_SOFT);
    ENVS(&in->noiseEnv, ENV_NOISE, 0, 0, 12, 0);
    cell(0, 0, 0, 58, 54, 0, 0);
    cell(0, 1, 0, 0, INS_NONE, 0, 0);
    cell(0, 2, 0, 0, INS_NONE, 0, 0);
    play(4);
    CHECK_EQ(R[0][7], 0x36);
    CHECK_EQ(R[1][7], 0x3E);
    CHECK_EQ(R[1][6], 12);
    CHECK_EQ(R[2][6], 12);
}

static void test_hardware(void)
{
    ins_t *in;
    int k;
    /* the envelope alone: its period follows the note, R13 is written on the first tick only */
    new_song(16, 4);
    in = mk(50, LINK_HARD);
    in->hwEnvelopeShape = 10;
    cell(0, 0, 0, 58, 50, 0, 0);
    cell(0, 0, 2, 70, 50, 0, 0);
    play(12);
    CHECK_EQ(R[0][8], 0x10);
    CHECK_EQ(R[0][7], 0x3F);                     /* no tone */
    CHECK_EQ(R[0][11] | R[0][12] << 8, 142);
    CHECK_EQ(R[0][13], 10);
    for (k = 1; k < 12; k++)
        CHECK_EQ(R[k][13], 0xFF);
    CHECK_EQ(R[8][11] | R[8][12] << 8, 71);
    CHECK_EQ(player.chip.reg[13], 10);
    CHECK_EQ(player.chip.reg[11], 71);
    /* retrig: the envelope restarts at each note */
    in->retrig = 1;
    play(12);
    CHECK_EQ(R[0][13], 10);
    CHECK_EQ(R[1][13], 0xFF);
    CHECK_EQ(R[8][13], 10);
    CHECK_EQ(R[9][13], 0xFF);
    /* a fixed period and every shape (0-3 act as 9 and 4-7 as 15 on the chip: R13 gets the equivalent) */
    for (k = 0; k < 16; k++) {
        in->hwEnvelopeShape = (uint8_t)k;
        in->hwEnvelopePeriod = 400;
        in->retrig = 0;
        play(1);
        CHECK_EQ(R[0][13], ins_hw_shape(k));
        CHECK_EQ(R[0][11] | R[0][12] << 8, 400);
    }
    in->hwEnvelopePeriod = 0;
    /* a different shape writes R13 again on its own */
    new_song(16, 4);
    in = mk(50, LINK_HARD);
    in->hwEnvelopeShape = 10;
    in = mk(51, LINK_HARD);
    in->hwEnvelopeShape = 14;
    cell(0, 0, 0, 58, 50, 0, 0);
    cell(0, 0, 1, 58, 51, 0, 0);
    cell(0, 0, 2, 58, 51, 0, 0);
    play(12);
    CHECK_EQ(R[0][13], 10);
    CHECK_EQ(R[1][13], 0xFF);
    CHECK_EQ(R[4][13], 14);
    CHECK_EQ(R[8][13], 0xFF);
    /* tone to hardware: the envelope's period = the tone's >> ratio, rounded (142 >> 3 = 17, bit 2 set: 18) */
    new_song(16, 4);
    in = mk(50, LINK_SOFT_TO_HARD);
    in->hwRatio = 3;
    cell(0, 0, 0, 58, 50, 0, 0);
    play(2);
    CHECK_EQ(tone(0, 0), 142);
    CHECK_EQ(R[0][11] | R[0][12] << 8, 18);
    CHECK_EQ(R[0][8], 0x10);
    CHECK_EQ(R[0][7], 0x3E);                     /* the tone sounds too */
    in->hwPitch = 5;
    play(2);
    CHECK_EQ(R[0][11] | R[0][12] << 8, 13);
    in->hwRatio = 0;
    in->hwPitch = 0;
    play(2);
    CHECK_EQ(R[0][11] | R[0][12] << 8, 142);
    /* hardware to tone: the tone = the envelope's << ratio */
    new_song(16, 4);
    in = mk(50, LINK_HARD_TO_SOFT);
    in->hwRatio = 2;
    cell(0, 0, 0, 58, 50, 0, 0);
    play(2);
    CHECK_EQ(R[0][11] | R[0][12] << 8, 142);
    CHECK_EQ(tone(0, 0), 568);
    CHECK_EQ(R[0][7], 0x3E);
    /* both: the tone from the soft arpeggio, the envelope from hwArp */
    new_song(16, 4);
    in = mk(50, LINK_SOFT_AND_HARD);
    in->hwArp = 12;
    ENVS(&in->arpEnv, ENV_ARP, 0, 0, 0, 7);
    cell(0, 0, 0, 58, 50, 0, 0);
    play(4);
    CHECK_EQ(tone(0, 0), P(58));
    CHECK_EQ(tone(1, 0), P(65));
    CHECK_EQ(R[0][11] | R[0][12] << 8, P(70));
    CHECK_EQ(R[1][11] | R[1][12] << 8, P(70));
    CHECK_EQ(R[0][8], 0x10);
    /* the volume envelope only gates a hardware sound */
    new_song(16, 4);
    in = mk(50, LINK_HARD);
    ENVS(&in->volumeEnv, ENV_VOL, 0, 0, 15, 0);
    cell(0, 0, 0, 58, 50, 0, 0);
    play(4);
    CHECK_EQ(R[0][8], 0x10);
    CHECK_EQ(R[1][8], 0);
    CHECK_EQ(R[2][8], 0x10);
    /* two channels: the envelope comes from the last with a hardware volume */
    new_song(16, 4);
    in = mk(50, LINK_HARD);
    in->hwEnvelopeShape = 8;
    in = mk(51, LINK_HARD);
    in->hwEnvelopeShape = 12;
    cell(0, 0, 0, 58, 50, 0, 0);
    cell(0, 2, 0, 70, 51, 0, 0);
    play(2);
    CHECK_EQ(R[0][13], 12);
    CHECK_EQ(R[0][11] | R[0][12] << 8, 71);
    CHECK_EQ(R[0][8], 0x10);
    CHECK_EQ(R[0][10], 0x10);
    /* the envelope held when no channel uses it */
    new_song(16, 4);
    in = mk(50, LINK_HARD);
    mk(51, LINK_SOFT);
    cell(0, 0, 0, 58, 50, 0, 0);
    cell(0, 0, 1, 58, 51, 0, 0);
    play(8);
    CHECK_EQ(R[5][11] | R[5][12] << 8, 142);
    CHECK_EQ(R[5][13], 0xFF);
}

static void test_speed_and_structure(void)
{
    int k, n;
    static struct { int ord, row, frame; } rows[100];
    /* effect T: ticks per row from now on */
    new_song(8, 3);
    mk(50, LINK_SOFT);
    cell(0, 0, 0, 58, 50, FX(FX_SPEED, 2), 0);
    cell(0, 0, 1, 60, 50, 0, 0);
    cell(0, 1, 2, 60, 50, FX(FX_SPEED, 5), 0);
    cell(0, 0, 3, 62, 50, 0, 0);
    cell(0, 0, 4, 64, 50, 0, 0);
    play(24);
    CHECK_EQ(tone(0, 0), P(58));
    CHECK_EQ(tone(1, 0), P(58));
    CHECK_EQ(tone(2, 0), P(60));                 /* row 1 at tick 2 */
    CHECK_EQ(tone(5, 0), P(60));
    CHECK_EQ(tone(6, 0), P(60));                 /* row 3 (62) at tick 4 + 5 = 9 */
    CHECK_EQ(tone(8, 0), P(60));
    CHECK_EQ(tone(9, 0), P(62));
    CHECK_EQ(tone(13, 0), P(62));
    CHECK_EQ(tone(14, 0), P(64));
    /* position structure: heights, loop, stop at the end, the loop counter */
    new_song(4, 2);
    mk(50, LINK_SOFT);
    song.nord = 3;
    song.ord[0].pat = 0;
    song.ord[1].pat = 1;
    song.ord[1].height = 2;
    song.ord[2].pat = 0;
    song.ord[2].height = 3;
    song.ord[2].transpose[0] = 2;
    song.loop = 1;
    cell(0, 0, 0, 58, 50, 0, 0);
    cell(1, 0, 0, 60, 50, 0, 0);
    nf = 0;
    memset(R, 0, sizeof(R));
    player_init(48000);
    player.frame_hook = hook;
    player.row_hook = NULL;
    player_post(PC_PLAY, 0, 0, 0);
    player_run_commands();
    n = 0;
    for (k = 0; k < 40; k++) {
        if (player.tick == 0 && n < 100) {
            rows[n].ord = player.ord;
            rows[n].row = player.row;
            rows[n].frame = k;
            n++;
        }
        player_step();
    }
    /* positions 0 (4 rows), 1 (2 rows), 2 (3 rows), then 1, 2, 1... */
    {
        static const int WO[] = {0, 0, 0, 0, 1, 1, 2, 2, 2, 1, 1, 2, 2, 2, 1, 1, 2, 2, 2, 1};
        static const int WR[] = {0, 1, 2, 3, 0, 1, 0, 1, 2, 0, 1, 0, 1, 2, 0, 1, 0, 1, 2, 0};
        for (k = 0; k < 20; k++) {
            CHECK_EQ(rows[k].ord, WO[k]);
            CHECK_EQ(rows[k].row, WR[k]);
            CHECK_EQ(rows[k].frame, 2 * k);
        }
    }
    CHECK_EQ(player.loops, 3);
    CHECK_EQ(tone(0, 0), P(58));
    CHECK_EQ(tone(8, 0), P(60));
    CHECK_EQ(tone(12, 0), P(58 + 2));            /* position 2 transposes channel A by 2 semitones */
    /* stop at the end of the song */
    song.loop = 0;
    play_from(0, 0, 0, 0);
    player.stop_at_end = 1;
    k = 0;
    while (player.playing && k < 1000) {
        player_step();
        k++;
    }
    CHECK_EQ(k, 2 * (4 + 2 + 3));
    CHECK_EQ(player.loops, 1);
    /* start in the middle, loop one position */
    play_from(1, 1, 1, 40);
    CHECK_EQ(player.ord, 1);
    CHECK_EQ(player.loops, 0);
    CHECK(player.playing);
    /* the height 0 means the whole pattern; a position beyond the song restarts */
    play_from(9, 9, 0, 3);
    CHECK_EQ(player.ord, 0);
}

static int jam_hook_calls;
static void count_rows(void) { jam_hook_calls++; }

static void test_commands(void)
{
    ins_t *in;
    new_song(16, 4);
    mk(50, LINK_SOFT);
    cell(0, 1, 0, 70, 50, 0, 0);
    play(2);
    player_post(PC_STOP, 0, 0, 0);
    player_run_commands();
    CHECK(!player.playing);
    /* the keys: a jam note sounds at once, a release silences it */
    player_post(PC_JAM_ON, 0, 58, 50);
    player_run_commands();
    nf = 0;
    player_step();
    CHECK_EQ(tone(0, 0), 142);
    CHECK_EQ(R[0][8], 15);
    CHECK_EQ(R[0][7], 0x3E);
    CHECK_EQ(player.ch[0].jam, 1);
    player_post(PC_JAM_OFF, 0, 0, 0);
    player_run_commands();
    player_step();
    CHECK_EQ(R[1][8], 0);
    CHECK_EQ(player.ch[0].jam, 0);
    /* a jam note sounds as the instrument is, with its volume envelope */
    in = mk(51, LINK_SOFT);
    ENVS(&in->volumeEnv, ENV_VOL, 0, 0, 12, 9);
    player_post(PC_JAM_ON, 2, 60, 51);
    player_run_commands();
    nf = 0;
    player_step();
    player_step();
    CHECK_EQ(R[0][10], 12);
    CHECK_EQ(R[1][10], 9);
    /* while the song plays, the jam channel is the keys' */
    player_post(PC_PLAY, 0, 0, 0);
    player_run_commands();
    player_post(PC_JAM_ON, 1, 64, 50);
    player_run_commands();
    nf = 0;
    player_step();
    CHECK_EQ(tone(0, 1), P(64));
    /* the mute mask reaches the chip */
    player_post(PC_MUTE, 0x5, 0, 0);
    player_run_commands();
    CHECK_EQ(player.chip.mute, 5);
    CHECK_EQ(player.mute, 5);
    player_post(PC_MUTE, 0, 0, 0);
    player_run_commands();
    /* the ring takes 64 commands, the 65th is refused */
    {
        int k, refused = 0;
        for (k = 0; k < 70; k++)
            refused += player_post(PC_MUTE, 0, 0, 0) != 0;
        CHECK_EQ(refused, 6);
        player_run_commands();
        CHECK_EQ(player_post(PC_MUTE, 0, 0, 0), 0);
        player_run_commands();
    }
    /* editing an instrument that shrank: positions stay inside */
    new_song(16, 4);
    in = mk(50, LINK_SOFT);
    ENVS(&in->volumeEnv, ENV_VOL, 0, 0, 15, 14, 13, 12, 11, 10);
    cell(0, 0, 0, 58, 50, 0, 0);
    play(4);
    in->volumeEnv.len = 2;
    player_post(PC_INS, 50, 0, 0);
    player_run_commands();
    player_step();
    CHECK(R[0][8] <= 15);
    /* the row hook */
    jam_hook_calls = 0;
    new_song(4, 2);
    play_from(0, 0, 0, 0);
    player.row_hook = count_rows;
    {
        int k;
        for (k = 0; k < 8; k++)
            player_step();
    }
    CHECK_EQ(jam_hook_calls, 4);
    player.row_hook = NULL;
    /* the tune goes on after a reset */
    player_post(PC_RESET, 0, 0, 0);
    player_run_commands();
    CHECK(!player.playing);
    CHECK_EQ(player.chip.reg[7], 0x3F);
}

static int crossings(const int32_t *buf, int from, int n)
{
    int i, c = 0, prev = 0;
    for (i = from; i < n; i++) {
        int v = buf[2 * i] > 0;
        if (v && !prev)
            c++;
        prev = v;
    }
    return c;
}

static void test_audio(void)
{
    static int32_t out[2 * 48000];
    int blk, c;
    new_song(16, 6);
    mk(50, LINK_SOFT);
    cell(0, 0, 0, 58, 50, 0, 0);
    song.stereo = YM_STEREO_MONO;
    song.nord = 1;
    song.ord[0].height = 16;
    song.loop = 0;
    player_init(48000);
    player.frame_hook = NULL;
    player.row_hook = NULL;
    player_post(PC_PLAY, 0, 0, 0);
    memset(out, 0, sizeof(out));
    for (blk = 0; blk < 100; blk++)             /* 480-sample blocks, as the device's */
        player_render(out + 2 * 480 * blk, 480);
    CHECK_EQ(player.frames, 50);                 /* 50 Hz: 50 ticks in a second */
    c = crossings(out, 2000, 48000);
    CHECK(c >= 418 && c <= 426);                 /* 1 MHz / (16 * 142) = 440 Hz over 46000 samples: 421.7 periods */
    CHECK(player_raw_peak > 1000);
    /* the tempo is the tick's rate */
    song.tempo = 60;
    player_init(48000);
    player_post(PC_PLAY, 0, 0, 0);
    for (blk = 0; blk < 100; blk++)
        player_render(out, 480);
    CHECK_EQ(player.frames, 60);
    song.tempo = 300;
    player_init(48000);
    player_post(PC_PLAY, 0, 0, 0);
    for (blk = 0; blk < 100; blk++)
        player_render(out, 480);
    CHECK_EQ(player.frames, 300);
    song.tempo = 50;
    /* the audio and the registers agree: stop at the end returns at once */
    new_song(4, 2);
    mk(50, LINK_SOFT);
    cell(0, 0, 0, 58, 50, 0, 0);
    player_init(48000);
    player_post(PC_PLAY, 0, 0, 0);
    player.stop_at_end = 1;
    memset(out, 0, sizeof(out));
    for (blk = 0; blk < 20 && player.playing; blk++)
        player_render(out, 480);
    CHECK(!player.playing);
    CHECK_EQ(player.frames, 8);
    player.stop_at_end = 0;
    /* the safety net: a broken filter state is caught */
    player_init(48000);
    player_guard_trips = 0;
    player_test_poison();
    memset(out, 0, sizeof(out));
    player_render(out, 480);
    CHECK_EQ(player_guard_trips, 1);
    {
        int i, nz = 0;
        for (i = 0; i < 960; i++)
            nz += out[i] != 0;
        CHECK_EQ(nz, 0);
    }
    player_render(out, 480);
    CHECK_EQ(player_guard_trips, 1);             /* and it recovered */
    /* a channel at full volume is loud but nowhere near the clip */
    new_song(16, 6);
    mk(50, LINK_SOFT);
    cell(0, 0, 0, 58, 50, 0, 0);
    cell(0, 1, 0, 62, 50, 0, 0);
    cell(0, 2, 0, 65, 50, 0, 0);
    song.stereo = YM_STEREO_ABC;
    player_init(48000);
    player_post(PC_PLAY, 0, 0, 0);
    for (blk = 0; blk < 20; blk++) {
        memset(out, 0, sizeof(out));
        player_render(out, 480);
    }
    CHECK(player_raw_peak > 2000 && player_raw_peak < 20000);
}

/* the clocks and the reference: the same note, the same pitch */
static void test_clocks(void)
{
    int clk;
    for (clk = 0; clk < NCLK; clk++) {
        double f;
        new_song(16, 6);
        song.clock = (uint8_t)clk;
        mk(50, LINK_SOFT);
        cell(0, 0, 0, 58, 50, 0, 0);
        play(1);
        f = (double)clock_hz(clk) / 16.0 / tone(0, 0);
        CHECK(fabs(f - 440.0) < 2.5 + (clk == CLK_ST ? 1.0 : 0.0));
        CHECK_EQ(player.chip.clock, clock_hz(clk));
    }
    new_song(16, 6);
    song.clock = CLK_ZX;
    mk(50, LINK_SOFT);
    cell(0, 0, 0, 58, 50, 0, 0);
    play(1);
    song.ref_hz = 432;
    play(1);
    CHECK_EQ(tone(0, 0), 257);                   /* 1773400 / (16 * 432) = 256.6 */
}

/* random songs and random commands: no value out of range, no stuck state, no loud output */
static void random_ins(ins_t *in)
{
    int k;
    ins_init(in);
    in->mode = (uint8_t)(rnd() % NLINK);
    in->useHardwareEnvelope = (uint8_t)(rnd() & 1);
    in->hwEnvelopeShape = (uint8_t)(rnd() & 15);
    in->hwEnvelopePeriod = (uint16_t)(rnd() % 3 ? 0 : rnd());
    in->hwRatio = (uint8_t)(rnd() & 7);
    in->retrig = (uint8_t)(rnd() & 1);
    in->hwArp = (int8_t)rnd();
    in->hwPitch = (int16_t)rnd();
    in->speed = (uint8_t)(rnd() % 4 == 0 ? rnd() % 6 : 0);
    for (k = 0; k < NENV; k++) {
        env_t *e = ins_env(in, k);
        int j;
        e->len = (uint8_t)(rnd() % (MACRO_LEN + 1));
        e->loop = (uint8_t)(rnd() % 3 ? rnd() % (e->len + 1u) : MACRO_NONE);
        e->speed = (uint8_t)(rnd() % 5 == 0 ? rnd() : rnd() % 3);
        for (j = 0; j < MACRO_LEN; j++)
            e->v[j] = (int16_t)rnd();
        env_clamp(e, k);
    }
}

static int bad_regs;
static void check_hook(const uint8_t reg[16])
{
    if (reg[1] > 15 || reg[3] > 15 || reg[5] > 15 || reg[6] > 31 || (reg[7] & 0xC0) || reg[8] > 31 || reg[9] > 31 ||
        reg[10] > 31 || (reg[8] > 15 && reg[8] != 0x10) || (reg[9] > 15 && reg[9] != 0x10) ||
        (reg[10] > 15 && reg[10] != 0x10) || (reg[13] > 15 && reg[13] != 0xFF) || reg[14] || reg[15])
        bad_regs++;
}

static void test_fuzz(void)
{
    static int32_t out[2 * 480];
    int seed, k, trips = 0;
    for (seed = 0; seed < 300; seed++) {
        int i, ch, p, r, f;
        rs = 1000u + (uint32_t)seed * 7919u;
        song_init(&song);
        song.rows = (uint8_t)(1 + rnd() % 64);
        song.speed = (uint8_t)(1 + rnd() % 8);
        song.tempo = (uint16_t)(1 + rnd() % 300);
        song.clock = (uint8_t)(rnd() % NCLK);
        song.stereo = (uint8_t)(rnd() % YM_NSTEREO);
        song.ref_hz = (uint16_t)(100 + rnd() % 901);
        for (i = 1; i < MAX_INS; i++)
            if (rnd() % 2)
                random_ins(&song.ins[i]);
        for (i = 1; i < NARP; i++) {
            ins_t tmp;
            random_ins(&tmp);
            song.arp[i].e = tmp.arpEnv;
        }
        for (i = 1; i < NPIT; i++) {
            ins_t tmp;
            random_ins(&tmp);
            song.pit[i].e = tmp.pitchEnv;
        }
        song.nord = (uint16_t)(1 + rnd() % 6);
        for (i = 0; i < song.nord; i++) {
            song.ord[i].pat = (uint8_t)(rnd() % 3);
            song.ord[i].height = (uint8_t)(rnd() % 3 ? 0 : rnd() % (song.rows + 1u));
            for (ch = 0; ch < NCH; ch++)
                song.ord[i].transpose[ch] = (int8_t)rnd();
        }
        song.loop = (uint16_t)(rnd() % song.nord);
        for (p = 0; p < 3; p++)
            for (ch = 0; ch < NCH; ch++)
                for (r = 0; r < song.rows; r++)
                    if (rnd() % 2) {
                        cell_t *c = song_cell_w(&song, p, ch, r);
                        c->note = (uint8_t)(rnd() % 5 == 0 ? NOTE_RST : rnd() % 3 ? 1 + rnd() % 128 : 0);
                        c->ins = (uint8_t)(rnd() % 4 ? rnd() % MAX_INS : INS_NONE);
                        for (f = 0; f < FX_SLOTS; f++)
                            if (rnd() % 2) {
                                int t = 1 + (int)(rnd() % (FX_NTYPES - 1));
                                c->fx[f] = fx_make(t, (int)(rnd() % 0x1000u));
                            }
                    }
        player_init(48000);
        player.frame_hook = check_hook;
        player.row_hook = NULL;
        player.stop_at_end = 0;
        player_guard_trips = 0;
        player_post(PC_PLAY, 0, 0, 0);
        for (k = 0; k < 60; k++) {
            int blk;
            if (rnd() % 7 == 0) {
                switch (rnd() % 5) {
                case 0: player_post(PC_JAM_ON, (uint16_t)(rnd() % 3), (uint8_t)(1 + rnd() % 128), (uint8_t)(rnd() % MAX_INS)); break;
                case 1: player_post(PC_JAM_OFF, (uint16_t)(rnd() % 3), 0, 0); break;
                case 2: player_post(PC_MUTE, (uint16_t)(rnd() % 8), 0, 0); break;
                case 3: player_post(PC_INS, (uint16_t)(rnd() % MAX_INS), 0, 0); break;
                default: player_post(PC_PLAY, (uint16_t)(rnd() % 8), (uint8_t)(rnd() % 80), (uint8_t)(rnd() & 1)); break;
                }
            }
            for (blk = 0; blk < 4; blk++) {
                memset(out, 0, sizeof(out));
                player_render(out, 480);
            }
        }
        trips += (int)player_guard_trips;
    }
    CHECK_EQ(bad_regs, 0);
    CHECK_EQ(trips, 0);
    printf("  fuzz: 300 random songs, %d bad registers, %d guard trips\n", bad_regs, trips);
}

int main(void)
{
    test_basic();
    test_volume();
    test_arp_and_pitch();
    test_glide();
    test_noise();
    test_hardware();
    test_speed_and_structure();
    test_commands();
    test_audio();
    test_clocks();
    test_fuzz();
    return check_done("player");
}
