/* SPDX-License-Identifier: GPL-3.0-only */
/* The YM6 export: the file's bytes against a replay of the song (player_step with a frame hook, the
 * way player_test.c drives the player), then the loop frame, the two layouts, the scratch buffer, R13,
 * the limits, a failing sink, the state the player is left in, and fuzzing. A directory given as an
 * argument (or in YM6_OUT_DIR) gets the files and their reference frames, for tests/ym6_check.sh. */
#include <string.h>
#include "check.h"
#include "../../firmware/src/trk/player.h"
#include "../../firmware/src/trk/ym6.h"

song_t song;
static song_t snap;

static uint32_t rs = 4242;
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

static void fill_env(env_t *e, int kind, int loop, int speed, int n, const int *v)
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
    do { static const int v_[] = {__VA_ARGS__}; fill_env(e, kind, loop, speed, (int)(sizeof(v_) / sizeof(v_[0])), v_); } while (0)

static void cell(int pat, int ch, int row, int note, int ins, int fx0, int fx1)
{
    cell_t *c = song_cell_w(&song, pat, ch, row);
    c->note = (uint8_t)note;
    c->ins = (uint8_t)ins;
    c->fx[0] = (uint16_t)fx0;
    c->fx[1] = (uint16_t)fx1;
}
#define FX(t, v) fx_make(t, v)

/* ------------------------------------------------------------------- the reference --- */
/* the song played the way player_test.c does it, apart from the export: the frames the hook gets */
typedef struct {
    uint8_t (*f)[16];
    uint32_t n, cap;
} frames_t;
static frames_t ref;
static uint32_t ref_loop;

static void ref_hook(const uint8_t reg[16])
{
    if (ref.n == ref.cap) {
        ref.cap = ref.cap ? ref.cap * 2 : 1024;
        ref.f = realloc(ref.f, (size_t)ref.cap * 16);
    }
    memcpy(ref.f[ref.n++], reg, 16);
}

/* extra = 0: until the song ends (stop_at_end); else until it has looped extra + 1 times. The loop frame is
 * where the loop position's first row starts, seen from outside, before the tick that reads it */
static void reference(uint32_t extra)
{
    uint32_t loop_pos = song.loop < song.nord ? song.loop : 0;
    int seen = 0;
    ref.n = 0;
    ref_loop = 0;
    player_init(48000);
    player.frame_hook = ref_hook;
    player.row_hook = 0;
    player.stop_at_end = extra == 0;
    player_post(PC_PLAY, 0, 0, 0);
    player_run_commands();
    while (ref.n < 3000000u) {
        if (!seen && player.tick == 0 && player.ord == loop_pos && player.row == 0) {
            seen = 1;
            ref_loop = ref.n;
        }
        player_step();
        if (extra == 0 ? !player.playing : player.loops > extra)
            break;
    }
    player.frame_hook = 0;
    player.stop_at_end = 0;
    player_post(PC_STOP, 0, 0, 0);
    player_run_commands();
}

/* ------------------------------------------------------------------- the parser --- */
/* a YM5/YM6 reader written from the format's description, nothing of the export in it */
typedef struct {
    const char *err;
    uint32_t frames, attr, clock, loop, drums, skip, data;
    uint32_t rate;
    char name[300], author[300], comment[300];
    uint8_t (*f)[16];
} ymf_t;

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint32_t be16(const uint8_t *p) { return (uint32_t)p[0] << 8 | p[1]; }

static int nt(const uint8_t *b, uint32_t len, uint32_t *pos, char *out, uint32_t cap)
{
    uint32_t i = *pos, n = 0;
    while (i < len && b[i]) {
        if (n + 1 < cap)
            out[n++] = (char)b[i];
        i++;
    }
    if (i >= len)
        return 0;
    out[n] = 0;
    *pos = i + 1;
    return 1;
}

static int parse(const uint8_t *b, uint32_t len, ymf_t *y)
{
    uint32_t pos, i, r;
    memset(y, 0, sizeof(*y));
    y->err = "too short";
    if (len < 34 + 3 + 4)
        return 0;
    y->err = "ID";
    if (memcmp(b, "YM6!LeOnArD!", 12) != 0)
        return 0;
    y->frames = be32(b + 12);
    y->attr = be32(b + 16);
    y->drums = be16(b + 20);
    y->clock = be32(b + 22);
    y->rate = be16(b + 26);
    y->loop = be32(b + 28);
    y->skip = be16(b + 32);
    pos = 34 + y->skip;
    for (i = 0; i < y->drums; i++) {
        if (pos + 4 > len)
            return y->err = "drum size", 0;
        pos += 4 + be32(b + pos);
    }
    y->err = "strings";
    if (pos > len || !nt(b, len, &pos, y->name, sizeof(y->name)) || !nt(b, len, &pos, y->author, sizeof(y->author)) ||
        !nt(b, len, &pos, y->comment, sizeof(y->comment)))
        return 0;
    y->data = pos;
    y->err = "size";
    if (y->frames == 0 || (uint64_t)y->frames * 16 + 4 + pos != len)
        return 0;
    y->err = "End!";
    if (memcmp(b + len - 4, "End!", 4) != 0)
        return 0;
    y->err = "loop";
    if (y->loop >= y->frames)
        return 0;
    y->f = malloc((size_t)y->frames * 16);
    for (i = 0; i < y->frames; i++)
        for (r = 0; r < 16; r++)
            y->f[i][r] = (y->attr & 1u) ? b[pos + r * y->frames + i] : b[pos + i * 16 + r];
    y->err = 0;
    return 1;
}

static void ymf_free(ymf_t *y) { free(y->f); y->f = 0; }

/* ------------------------------------------------------------------- the helpers --- */
typedef struct {
    uint8_t *p;
    uint32_t n, cap;
} vec_t;

static int vec_sink(void *ctx, const uint8_t *d, uint32_t n)
{
    vec_t *v = ctx;
    if (n == 0 || n > YM6_CHUNK)
        return 99;                             /* the contract: 1..YM6_CHUNK */
    if (v->n + n > v->cap) {
        v->cap = (v->n + n) * 2;
        v->p = realloc(v->p, v->cap);
    }
    memcpy(v->p + v->n, d, n);
    v->n += n;
    return 0;
}

static const char *cur = "";
static int differs(const ymf_t *y)
{
    uint32_t i, r, bad = 0;
    if (y->frames != ref.n)
        return 1;
    for (i = 0; i < y->frames; i++)
        for (r = 0; r < 16; r++)
            if (y->f[i][r] != ref.f[i][r]) {
                if (!bad && check_bad < 30)
                    printf("    %s: frame %u R%u: file %02X, replay %02X\n", cur, (unsigned)i, (unsigned)r, y->f[i][r], ref.f[i][r]);
                bad++;
            }
    return (int)bad;
}

static void compare(const ymf_t *y, int interleaved)
{
    CHECK_EQ(y->frames, ref.n);
    if (y->frames == ref.n)
        CHECK_EQ(differs(y), 0);
    CHECK_EQ(y->loop, ref_loop);
    CHECK_EQ(y->attr, interleaved ? 1 : 0);
    CHECK_EQ(y->drums, 0);
    CHECK_EQ(y->skip, 0);
    CHECK_EQ(y->clock, song_clock(&song));
    CHECK_EQ(y->rate, song.tempo ? song.tempo : 50);
    CHECK(strcmp(y->name, song.title) == 0);
    CHECK(strcmp(y->author, song.author) == 0);
    CHECK(strcmp(y->comment, song.comment) == 0);
}

static void player_is_clean(void)
{
    int r;
    CHECK(!player.playing);
    CHECK_EQ(player.chip.reg[7], 0x3F);
    for (r = 0; r < 14; r++)
        if (r != 7)
            CHECK_EQ(player.chip.reg[r], 0);
    CHECK_EQ(player.st.reg[7], 0x3F);
}

static uint32_t exp_passes(int interleaved, uint32_t work_frames_per_pass)
{
    if (!interleaved)
        return 2;
    return 1 + (work_frames_per_pass ? (14 + work_frames_per_pass - 1) / work_frames_per_pass : 14);
}

/* the current song, exported every way: the registers, loop frame and header must be the replay's */
static void check_all(const char *label, uint16_t extra)
{
    ym6_info_t mi;
    ym6_opts_t o;
    uint32_t base = 0;
    int v;
    cur = label;
    memcpy(&snap, &song, sizeof(song));
    reference(extra);
    ym6_opts_default(&o);
    o.extra_loops = extra;
    o.max_frames = 3000000;
    CHECK_EQ(ym6_measure(&o, &mi), 0);
    CHECK_EQ(mi.frames, ref.n);
    CHECK_EQ(mi.loop_frame, ref_loop);
    CHECK_EQ(mi.passes, 1);
    CHECK_EQ(mi.clock, song_clock(&song));
    player_is_clean();
    for (v = 0; v < 4; v++) {
        vec_t out = {0, 0, 0};
        ym6_info_t in;
        ymf_t y;
        uint32_t per = 0;
        int rc;
        o.interleaved = v != 1;
        o.work = 0;
        o.work_size = 0;
        if (v == 2) {
            o.work_size = 3 * ref.n + 1;           /* three registers a pass (a one-frame song: four) */
            o.work = malloc(o.work_size);
            per = o.work_size / ref.n;
        } else if (v == 3) {
            o.work_size = 20 * ref.n;              /* all in one pass */
            o.work = malloc(o.work_size);
            per = 14;
        }
        rc = ym6_export(vec_sink, &out, &o, &in);
        CHECK_EQ(rc, 0);
        CHECK_EQ(in.bytes, out.n);
        CHECK_EQ(in.bytes, mi.bytes);
        CHECK_EQ(in.frames, ref.n);
        CHECK_EQ(in.loop_frame, ref_loop);
        CHECK_EQ(in.interleaved, o.interleaved);
        CHECK_EQ(in.passes, exp_passes(o.interleaved, per));
        if (parse(out.p, out.n, &y)) {
            compare(&y, o.interleaved);
            ymf_free(&y);
        } else {
            printf("    %s: variant %d does not parse: %s\n", label, v, y.err);
            CHECK(0);
        }
        if (v == 0)
            base = out.n;
        else
            CHECK_EQ(out.n, base);
        free(out.p);
        free(o.work);
    }
    CHECK(memcmp(&snap, &song, sizeof(song)) == 0);   /* the song untouched */
    player_is_clean();
}

static void check_all0(const char *label) { check_all(label, 0); }

/* ------------------------------------------------------------------- hand-built songs --- */
static void song_tiny(void)
{
    new_song(1, 2);
    mk(50, LINK_SOFT);
    cell(0, 0, 0, 58, 50, 0, 0);
    strcpy(song.title, "T");
    strcpy(song.author, "A");
    strcpy(song.comment, "C");
}

static void song_speed(void)
{
    new_song(6, 3);
    mk(50, LINK_SOFT);
    song.nord = 2;
    song.ord[1].pat = 1;
    cell(0, 0, 0, 58, 50, FX(FX_SPEED, 2), 0);
    cell(0, 1, 3, 60, 50, FX(FX_SPEED, 5), 0);
    cell(0, 0, 4, 62, 50, 0, 0);
    cell(1, 2, 0, 58, 50, 0, 0);
    cell(1, 0, 2, 64, 50, FX(FX_SPEED, 4), 0);
}

static void song_hw(void)
{
    ins_t *in;
    new_song(8, 2);
    in = mk(20, LINK_HARD);
    in->hwEnvelopeShape = 10;
    in = mk(21, LINK_HARD);
    in->hwEnvelopeShape = 14;
    in = mk(22, LINK_HARD);
    in->hwEnvelopeShape = 10;
    in->retrig = 1;
    cell(0, 0, 0, 58, 20, 0, 0);
    cell(0, 0, 1, 60, 20, 0, 0);
    cell(0, 0, 2, 58, 21, 0, 0);
    cell(0, 0, 3, 60, 21, 0, 0);
    cell(0, 0, 4, 58, 22, 0, 0);
    cell(0, 0, 5, 60, 22, 0, 0);
    cell(0, 0, 6, 58, 20, 0, 0);
}

/* every shape, each note retriggering or not, the five links, a fixed period */
static void song_shapes(int retrig)
{
    int k;
    new_song(16, 2);
    for (k = 0; k < 16; k++) {
        ins_t *in = mk(30 + k, LINK_HARD + k % 3);
        in->hwEnvelopeShape = (uint8_t)k;
        in->retrig = (uint8_t)retrig;
        in->hwRatio = (uint8_t)(k % 5);
        if (k % 4 == 3)
            in->hwEnvelopePeriod = (uint16_t)(100 + 37 * k);
        cell(0, 0, k, 40 + 2 * k, 30 + k, 0, 0);
        cell(0, 2, k, 80 - 2 * k, 30 + (15 - k), 0, 0);
    }
}

static void song_glide(void)
{
    new_song(16, 3);
    mk(50, LINK_SOFT);
    cell(0, 0, 0, 58, 50, 0, 0);
    cell(0, 0, 1, 63, INS_NONE, FX(FX_GLIDE, 0x200), 0);
    cell(0, 0, 8, 58, 50, FX(FX_PITCH_DN, 0x100), 0);
    cell(0, 0, 11, 70, 50, FX(FX_FAST_UP, 0x010), 0);
    cell(0, 1, 0, 58, 50, FX(FX_PITCH_UP, 0x180), 0);
    cell(0, 1, 6, NOTE_RST, INS_NONE, 0, 0);
    cell(0, 2, 2, 50, 50, FX(FX_VOL_OUT, 0x180), 0);
    cell(0, 2, 9, 52, 50, FX(FX_VOL, 9), FX(FX_VOL_IN, 0x090));
}

static void song_noise(void)
{
    ins_t *in;
    new_song(16, 3);
    in = mk(50, LINK_NOSOFT);
    ENVS(&in->noiseEnv, ENV_NOISE, 0, 0, 10, 5, 0, 31);
    ENVS(&in->volumeEnv, ENV_VOL, 0, 0, 15, 12, 8);
    in = mk(51, LINK_SOFT);
    ENVS(&in->noiseEnv, ENV_NOISE, 1, 1, 7, 3);
    ENVS(&in->arpEnv, ENV_ARP, 0, 0, 0, 12, 7);
    cell(0, 0, 0, 58, 50, 0, 0);
    cell(0, 1, 0, 58, 51, 0, 0);
    cell(0, 2, 4, 40, 51, FX(FX_ARP3, 0x47), 0);
    cell(0, 0, 8, 60, 50, 0, 0);
    cell(0, 2, 12, 44, 51, FX(FX_ARPTAB, 1), FX(FX_SPEED_ARP, 2));
}

static void song_tune(void)
{
    ins_t *in;
    int r;
    new_song(16, 4);
    song.tempo = 60;
    song.clock = CLK_ST;
    strcpy(song.title, "Test tune");
    strcpy(song.author, "FM1");
    strcpy(song.comment, "an export test\nsecond line");
    in = mk(50, LINK_SOFT);
    ENVS(&in->volumeEnv, ENV_VOL, 3, 0, 15, 14, 12, 10, 9, 8);
    in = mk(51, LINK_NOSOFT);
    ENVS(&in->noiseEnv, ENV_NOISE, 0, 0, 9, 14, 20);
    ENVS(&in->volumeEnv, ENV_VOL, MACRO_NONE, 0, 15, 11, 6, 2);
    in = mk(52, LINK_SOFT_TO_HARD);
    in->hwRatio = 2;
    in->hwEnvelopeShape = 12;
    in = mk(53, LINK_SOFT);
    ENVS(&in->arpEnv, ENV_ARP, 0, 0, 0, 4, 7);
    ENVS(&in->pitchEnv, ENV_PITCH, 0, 1, 0, 2, 0, -2);
    ENVS(&song.arp[2].e, ENV_ARP, 0, 1, 0, 3, 7, 12);
    ENVS(&song.pit[1].e, ENV_PITCH, 0, 0, 0, 1, 2, 1);
    song.nord = 4;
    song.ord[1].pat = 1;
    song.ord[2].pat = 0;
    song.ord[2].height = 8;
    song.ord[2].transpose[0] = 5;
    song.ord[3].pat = 1;
    song.ord[3].transpose[0] = -2;
    song.ord[3].transpose[2] = 12;
    song.loop = 1;
    for (r = 0; r < 16; r += 4)
        cell(0, 0, r, 50 + (r / 4) * 3, 50, 0, 0);
    for (r = 0; r < 16; r += 2)
        cell(0, 1, r, 60, 51, 0, 0);
    cell(0, 2, 0, 38, 52, 0, 0);
    cell(0, 2, 8, 45, 52, FX(FX_PTAB, 1), 0);
    for (r = 0; r < 16; r += 3)
        cell(1, 0, r, 62 - r, 53, r == 6 ? FX(FX_ARPTAB, 2) : 0, r == 9 ? FX(FX_GLIDE, 0x180) : 0);
    cell(1, 1, 0, 58, 53, FX(FX_SPEED, 3), 0);
    cell(1, 1, 8, 60, 50, FX(FX_SPEED, 6), FX(FX_VOL, 12));
    cell(1, 2, 4, 33, 52, FX(FX_RESET, 3), 0);
    cell(1, 2, 12, NOTE_RST, INS_NONE, 0, 0);
}

/* ------------------------------------------------------------------- random songs --- */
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

static void random_song(uint32_t seed)
{
    int i, ch, p, r, f;
    rs = 1000u + seed * 7919u;
    song_init(&song);
    song.rows = (uint8_t)(1 + rnd() % 32);
    song.speed = (uint8_t)(1 + rnd() % 6);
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
    song.nord = (uint16_t)(1 + rnd() % 5);
    for (i = 0; i < song.nord; i++) {
        song.ord[i].pat = (uint8_t)(rnd() % 3);
        song.ord[i].height = (uint8_t)(rnd() % 3 ? 0 : rnd() % (song.rows + 1u));
        song.ord[i].marker = (uint8_t)(rnd() % 4 == 0);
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
                            int v = (int)(rnd() % 0x1000u);
                            if (t == FX_SPEED) {           /* the ticks per row: mostly short songs */
                                unsigned span = rnd() % 40 == 0 ? 30u : 8u;
                                v = 1 + (int)(rnd() % span);
                            }
                            c->fx[f] = fx_make(t, v);
                        }
                }
}

/* ------------------------------------------------------------------- the tests --- */
static void test_tiny(void)
{
    /* the whole file, byte by byte: one note on A, two ticks, the CPC's clock, 50 Hz */
    static const uint8_t HDR[] = {'Y', 'M', '6', '!', 'L', 'e', 'O', 'n', 'A', 'r', 'D', '!', 0, 0, 0, 2, 0, 0, 0, 1, 0, 0,
                                  0x00, 0x0F, 0x42, 0x40, 0, 50, 0, 0, 0, 0, 0, 0, 'T', 0, 'A', 0, 'C', 0};
    static const uint8_t COL[16] = {0x8E, 0, 0, 0, 0, 0, 0, 0x3E, 0x0F, 0, 0, 0, 0, 0xFF, 0, 0};
    vec_t out = {0, 0, 0};
    ym6_opts_t o;
    ym6_info_t in;
    uint32_t i, r;
    song_tiny();
    CHECK_EQ(ym6_export(vec_sink, &out, 0, &in), 0);
    CHECK_EQ(sizeof(HDR), YM6_HEADER + 6);
    CHECK_EQ(out.n, sizeof(HDR) + 16 * 2 + 4);
    CHECK_EQ(in.bytes, out.n);
    CHECK_EQ(in.frames, 2);
    CHECK_EQ(in.loop_frame, 0);
    CHECK_EQ(in.clock, 1000000);
    CHECK_EQ(in.rate, 50);
    CHECK_EQ(in.interleaved, 1);
    CHECK(memcmp(out.p, HDR, sizeof(HDR)) == 0);
    for (r = 0; r < 16; r++)
        for (i = 0; i < 2; i++)
            CHECK_EQ(out.p[sizeof(HDR) + r * 2 + i], COL[r]);
    CHECK(memcmp(out.p + out.n - 4, "End!", 4) == 0);
    free(out.p);
    /* frame after frame: the same frames */
    ym6_opts_default(&o);
    CHECK_EQ(o.interleaved, 1);
    o.interleaved = 0;
    out.p = 0;
    out.n = out.cap = 0;
    CHECK_EQ(ym6_export(vec_sink, &out, &o, &in), 0);
    CHECK_EQ(out.n, sizeof(HDR) + 16 * 2 + 4);
    CHECK_EQ(out.p[19], 0);                      /* attributes: not interleaved */
    out.p[19] = 1;
    CHECK(memcmp(out.p, HDR, sizeof(HDR)) == 0);
    for (i = 0; i < 2; i++)
        for (r = 0; r < 16; r++)
            CHECK_EQ(out.p[sizeof(HDR) + i * 16 + r], COL[r]);
    CHECK(memcmp(out.p + out.n - 4, "End!", 4) == 0);
    free(out.p);
    check_all0("tiny");
    check_all("tiny, extra loops", 2);
    /* a loop of the tiny song: 3 passes of 2 ticks, the loop frame is still 0 */
    reference(2);
    CHECK_EQ(ref.n, 6);
    CHECK_EQ(ref_loop, 0);
}

static void test_strings(void)
{
    vec_t out = {0, 0, 0};
    ym6_opts_t o;
    ym6_info_t in, mi;
    ymf_t y;
    char big[400];
    song_tiny();
    /* the song's own, bounded by their arrays: no terminator in the title, none in the author */
    memset(song.title, 'x', sizeof(song.title));
    memset(song.author, 'y', sizeof(song.author));
    memset(song.comment, 'z', sizeof(song.comment));
    CHECK_EQ(ym6_export(vec_sink, &out, 0, &in), 0);
    CHECK(parse(out.p, out.n, &y));
    CHECK_EQ(strlen(y.name), TITLE_LEN);
    CHECK_EQ(strlen(y.author), TITLE_LEN);
    CHECK_EQ(strlen(y.comment), COMMENT_LEN);
    CHECK_EQ(in.bytes, out.n);
    ymf_free(&y);
    free(out.p);
    /* the options' strings: trimmed, control characters turned to spaces, a line feed kept, empty ones */
    memset(big, 'q', sizeof(big) - 1);
    big[sizeof(big) - 1] = 0;
    ym6_opts_default(&o);
    o.name = big;
    o.author = "a\tb\r\x01\x7f" "c";
    o.comment = "";
    out.p = 0;
    out.n = out.cap = 0;
    CHECK_EQ(ym6_export(vec_sink, &out, &o, &in), 0);
    CHECK(parse(out.p, out.n, &y));
    CHECK_EQ(strlen(y.name), YM6_STR_MAX);
    CHECK(strcmp(y.author, "a b   c") == 0);
    CHECK_EQ(strlen(y.comment), 0);
    CHECK_EQ(in.bytes, out.n);
    CHECK_EQ(ym6_measure(&o, &mi), 0);
    CHECK_EQ(mi.bytes, out.n);
    ymf_free(&y);
    free(out.p);
    o.name = "two\nlines";
    out.p = 0;
    out.n = out.cap = 0;
    CHECK_EQ(ym6_export(vec_sink, &out, &o, &in), 0);
    CHECK(parse(out.p, out.n, &y));
    CHECK(strcmp(y.name, "two\nlines") == 0);
    ymf_free(&y);
    free(out.p);
}

static void test_speed_and_loops(void)
{
    ym6_info_t in;
    ym6_opts_t o;
    int loop;
    /* speed effects: position 0 plays 3 rows at 2 and 3 at 5 (21 ticks), position 1 two at 5 and four at 4 (26) */
    song_speed();
    check_all0("speed");
    CHECK_EQ(ym6_measure(0, &in), 0);
    CHECK_EQ(in.frames, 21 + 26);
    CHECK_EQ(in.loop_frame, 0);
    song.loop = 1;
    check_all0("speed, loop 1");
    CHECK_EQ(ym6_measure(0, &in), 0);
    CHECK_EQ(in.loop_frame, 21);
    /* the structure: positions of 8, 4, 6 and 8 ticks; the loop is the start of one of them */
    new_song(4, 2);
    mk(50, LINK_SOFT);
    song.nord = 4;
    song.ord[1].pat = 1;
    song.ord[1].height = 2;
    song.ord[2].pat = 0;
    song.ord[2].height = 3;
    song.ord[2].transpose[0] = 2;
    song.ord[3].pat = 1;
    cell(0, 0, 0, 58, 50, 0, 0);
    cell(0, 1, 1, 61, 50, 0, 0);
    cell(1, 0, 0, 60, 50, 0, 0);
    cell(1, 2, 3, 64, 50, 0, 0);
    for (loop = 0; loop < 4; loop++) {
        static const uint32_t WANT[4] = {0, 8, 12, 18};
        song.loop = (uint16_t)loop;
        check_all0("loop");
        CHECK_EQ(ym6_measure(0, &in), 0);
        CHECK_EQ(in.frames, 26);
        CHECK_EQ(in.loop_frame, WANT[loop]);
    }
    /* a loop past the last position is the first, as the player does it */
    song.loop = 9;
    check_all0("loop out of range");
    CHECK_EQ(ym6_measure(0, &in), 0);
    CHECK_EQ(in.loop_frame, 0);
    /* the markers in the order list change nothing */
    {
        vec_t a = {0, 0, 0}, b = {0, 0, 0};
        song.loop = 2;
        CHECK_EQ(ym6_export(vec_sink, &a, 0, 0), 0);
        song.ord[0].marker = 1;
        song.ord[2].marker = 7;
        CHECK_EQ(ym6_export(vec_sink, &b, 0, 0), 0);
        CHECK_EQ(a.n, b.n);
        CHECK(a.n == b.n && memcmp(a.p, b.p, a.n) == 0);
        free(a.p);
        free(b.p);
    }
    /* extra loops: the loop part again, the loop frame where it was */
    song.loop = 2;
    check_all("extra 1", 1);
    check_all("extra 2", 2);
    ym6_opts_default(&o);
    o.extra_loops = 2;
    CHECK_EQ(ym6_measure(&o, &in), 0);
    CHECK_EQ(in.frames, 26 + 2 * (26 - 12));
    CHECK_EQ(in.loop_frame, 12);
    song.loop = 0;
    o.extra_loops = 3;
    CHECK_EQ(ym6_measure(&o, &in), 0);
    CHECK_EQ(in.frames, 4 * 26);
    check_all("extra 3, loop 0", 3);
    /* the loop frame in a tune with speed changes before the loop */
    song_tune();
    check_all0("tune");
    check_all("tune extra", 1);
    song.loop = 0;
    check_all0("tune loop 0");
}

static void test_registers(void)
{
    song_glide();
    check_all0("glide and slides");
    song_noise();
    check_all0("noise and arpeggios");
    song_hw();
    check_all0("hardware");
    song_shapes(0);
    check_all0("shapes");
    song_shapes(1);
    check_all0("shapes, retrig");
}

static uint32_t count_r13(const ymf_t *y, uint8_t *values, uint32_t max)
{
    uint32_t i, n = 0;
    for (i = 0; i < y->frames; i++)
        if (y->f[i][13] != 0xFF) {
            if (n < max)
                values[n] = y->f[i][13];
            n++;
        }
    return n;
}

static void test_r13(void)
{
    vec_t out = {0, 0, 0};
    ymf_t y;
    uint8_t v[64];
    uint32_t i, n, k;
    /* no hardware envelope: R13 is never written; R14 and R15 are zeros; the volumes stay in 0..15 */
    song_tune();
    song.ins[52].useHardwareEnvelope = 0;
    song.ins[52].mode = LINK_SOFT;
    CHECK_EQ(ym6_export(vec_sink, &out, 0, 0), 0);
    CHECK(parse(out.p, out.n, &y));
    CHECK_EQ(count_r13(&y, v, 64), 0);
    for (i = 0; i < y.frames; i++) {
        CHECK(y.f[i][14] == 0 && y.f[i][15] == 0);
        CHECK(y.f[i][8] <= 15 && y.f[i][9] <= 15 && y.f[i][10] <= 15);
        CHECK((y.f[i][7] & 0xC0) == 0 && y.f[i][6] <= 31 && y.f[i][1] <= 15 && y.f[i][3] <= 15 && y.f[i][5] <= 15);
    }
    ymf_free(&y);
    free(out.p);
    out.p = 0;
    out.n = out.cap = 0;
    /* shapes 10, 10, 14, 14, 10 (retrig), 10 (retrig), 10: written when the shape changes or the note retriggers */
    song_hw();
    CHECK_EQ(ym6_export(vec_sink, &out, 0, 0), 0);
    CHECK(parse(out.p, out.n, &y));
    CHECK_EQ(y.frames, 16);
    n = count_r13(&y, v, 64);
    CHECK_EQ(n, 4);
    CHECK_EQ(y.f[0][13], 10);
    CHECK_EQ(y.f[4][13], 14);
    CHECK_EQ(y.f[8][13], 10);
    CHECK_EQ(y.f[10][13], 10);
    CHECK_EQ(y.f[0][8], 0x10);                   /* the hardware envelope's volume bit */
    ymf_free(&y);
    free(out.p);
    out.p = 0;
    out.n = out.cap = 0;
    /* all sixteen shapes in a row (0-3 act as 9, 4-7 as 15): written at each change */
    new_song(16, 1);
    for (k = 0; k < 16; k++) {
        ins_t *in = mk(30 + (int)k, LINK_HARD);
        in->hwEnvelopeShape = (uint8_t)k;
        cell(0, 0, (int)k, 58, 30 + (int)k, 0, 0);
    }
    CHECK_EQ(ym6_export(vec_sink, &out, 0, 0), 0);
    CHECK(parse(out.p, out.n, &y));
    CHECK_EQ(y.frames, 16);
    n = count_r13(&y, v, 64);
    CHECK_EQ(n, 10);
    {
        static const uint8_t WANT[10] = {9, 15, 8, 9, 10, 11, 12, 13, 14, 15};
        for (k = 0; k < 10 && k < n; k++)
            CHECK_EQ(v[k], WANT[k]);
    }
    for (k = 0; k < 16; k++)
        CHECK_EQ(y.f[k][13] == 0xFF, !(k == 0 || k == 4 || k >= 8));
    ymf_free(&y);
    free(out.p);
    out.p = 0;
    out.n = out.cap = 0;
    /* with retrig every note writes it */
    for (k = 0; k < 16; k++)
        song.ins[30 + k].retrig = 1;
    CHECK_EQ(ym6_export(vec_sink, &out, 0, 0), 0);
    CHECK(parse(out.p, out.n, &y));
    CHECK_EQ(count_r13(&y, v, 64), 16);
    for (k = 0; k < 16; k++)
        CHECK_EQ(y.f[k][13], (uint32_t)ins_hw_shape((int)k));
    ymf_free(&y);
    free(out.p);
    /* the first frame of the file: the chip is new, so the shape of the first hardware sound is written there */
    song_hw();
    reference(0);
    CHECK(ref.f[0][13] != 0xFF && (ref.f[0][8] & 0x10));
}

static void test_empty(void)
{
    vec_t out = {0, 0, 0};
    ymf_t y;
    uint32_t i;
    song_init(&song);
    check_all0("empty song");
    CHECK_EQ(ym6_export(vec_sink, &out, 0, 0), 0);
    CHECK(parse(out.p, out.n, &y));
    CHECK_EQ(y.frames, 64 * 6);
    CHECK_EQ(y.loop, 0);
    for (i = 0; i < y.frames; i++)
        CHECK(y.f[i][7] == 0x3F && y.f[i][8] == 0 && y.f[i][9] == 0 && y.f[i][10] == 0 && y.f[i][13] == 0xFF);
    ymf_free(&y);
    free(out.p);
    /* the smallest song: one row of one tick */
    new_song(1, 1);
    check_all0("one tick");
    CHECK_EQ(ym6_measure(0, 0), 0);
    out.p = 0;
    out.n = out.cap = 0;
    CHECK_EQ(ym6_export(vec_sink, &out, 0, 0), 0);
    CHECK_EQ(out.n, YM6_HEADER + 3 + 16 + 4);
    free(out.p);
}

static void test_limits(void)
{
    ym6_opts_t o;
    ym6_info_t in;
    vec_t out = {0, 0, 0};
    song_init(&song);                            /* 384 frames */
    ym6_opts_default(&o);
    o.max_frames = 384;
    CHECK_EQ(ym6_measure(&o, &in), 0);
    CHECK_EQ(in.frames, 384);
    CHECK_EQ(ym6_export(vec_sink, &out, &o, &in), 0);
    CHECK_EQ(out.n, in.bytes);
    free(out.p);
    out.p = 0;
    out.n = out.cap = 0;
    o.max_frames = 383;
    CHECK_EQ(ym6_measure(&o, &in), YM6_E_TOO_LONG);
    CHECK_EQ(ym6_export(vec_sink, &out, &o, &in), YM6_E_TOO_LONG);
    CHECK_EQ(out.n, 0);                          /* nothing written before the length is known */
    player_is_clean();
    o.max_frames = 1;
    CHECK_EQ(ym6_export(vec_sink, &out, &o, 0), YM6_E_TOO_LONG);
    player_is_clean();
    /* the extra loops count too */
    o.max_frames = 1000;
    o.extra_loops = 1;
    CHECK_EQ(ym6_measure(&o, &in), 0);
    CHECK_EQ(in.frames, 768);
    o.extra_loops = 2;
    CHECK_EQ(ym6_measure(&o, &in), YM6_E_TOO_LONG);
    /* the default limit: 31 positions of 128 rows of 255 ticks are over a million */
    new_song(128, 255);
    song.nord = 31;
    ym6_opts_default(&o);
    CHECK_EQ(ym6_measure(&o, &in), YM6_E_TOO_LONG);
    CHECK_EQ(ym6_export(vec_sink, &out, 0, 0), YM6_E_TOO_LONG);
    CHECK_EQ(out.n, 0);
    player_is_clean();
    CHECK_EQ(YM6_MAX_FRAMES, 1000000);
    song.nord = 30;                              /* 979200 frames: allowed */
    CHECK_EQ(ym6_measure(&o, &in), 0);
    CHECK_EQ(in.frames, 30 * 128 * 255);
    /* no sink */
    CHECK_EQ(ym6_export(0, 0, 0, &in), YM6_E_ARG);
    CHECK_EQ(in.frames, 0);
    CHECK_EQ(in.bytes, 0);
}

typedef struct {
    uint32_t calls, fail_at, after_fail, bytes, max, min;
    int failed;
} sink_t;

static int log_sink(void *ctx, const uint8_t *d, uint32_t n)
{
    sink_t *s = ctx;
    (void)d;
    if (s->failed) {
        s->after_fail++;
        return 1;
    }
    s->calls++;
    if (n > s->max)
        s->max = n;
    if (n < s->min)
        s->min = n;
    if (s->fail_at && s->calls == s->fail_at) {
        s->failed = 1;
        return 7;
    }
    s->bytes += n;
    return 0;
}

static void test_sink(void)
{
    sink_t s;
    ym6_info_t in;
    ym6_opts_t o;
    uint32_t calls, k;
    static const int layout[2] = {1, 0};
    int l;
    song_tune();
    memcpy(&snap, &song, sizeof(song));
    for (l = 0; l < 2; l++) {
        uint32_t at[8];
        ym6_opts_default(&o);
        o.interleaved = (uint8_t)layout[l];
        memset(&s, 0, sizeof(s));
        s.min = 0xFFFFFFFFu;
        CHECK_EQ(ym6_export(log_sink, &s, &o, &in), 0);
        CHECK_EQ(s.bytes, in.bytes);
        CHECK(s.max <= YM6_CHUNK && s.min >= 1);
        CHECK_EQ(s.max, YM6_CHUNK);
        calls = s.calls;
        CHECK(calls > 10);
        at[0] = 1;
        at[1] = 2;
        at[2] = 3;
        at[3] = calls / 3;
        at[4] = calls / 2;
        at[5] = calls - 2;
        at[6] = calls - 1;
        at[7] = calls;
        for (k = 0; k < 8; k++) {
            memset(&s, 0, sizeof(s));
            s.min = 0xFFFFFFFFu;
            s.fail_at = at[k];
            CHECK_EQ(ym6_export(log_sink, &s, &o, &in), YM6_E_SINK);
            CHECK(s.failed);
            CHECK_EQ(s.calls, at[k]);
            CHECK_EQ(s.after_fail, 0);              /* not called again once it said no */
            player_is_clean();
            CHECK(memcmp(&snap, &song, sizeof(song)) == 0);
        }
    }
    /* the memory sink */
    {
        ym6_mem_t m;
        vec_t v = {0, 0, 0};
        uint8_t *buf;
        ym6_opts_default(&o);
        CHECK_EQ(ym6_export(vec_sink, &v, &o, &in), 0);
        buf = malloc(in.bytes + 8);
        memset(buf, 0xA5, in.bytes + 8);
        m.data = buf;
        m.cap = in.bytes;
        m.len = 0;
        CHECK_EQ(ym6_export(ym6_mem_sink, &m, &o, 0), 0);
        CHECK_EQ(m.len, in.bytes);
        CHECK(memcmp(buf, v.p, in.bytes) == 0);       /* streaming and in memory are the same bytes */
        CHECK_EQ(buf[in.bytes], 0xA5);
        m.cap = in.bytes - 1;                         /* one byte short */
        m.len = 0;
        CHECK_EQ(ym6_export(ym6_mem_sink, &m, &o, 0), YM6_E_SINK);
        CHECK(m.len <= m.cap);
        player_is_clean();
        m.cap = 0;
        m.len = 0;
        CHECK_EQ(ym6_export(ym6_mem_sink, &m, &o, 0), YM6_E_SINK);
        CHECK_EQ(m.len, 0);
        CHECK_EQ(buf[in.bytes], 0xA5);
        {
            uint8_t two[2];
            m.data = two;
            m.cap = 2;
            m.len = 0;
            CHECK_EQ(ym6_mem_sink(&m, (const uint8_t *)"ab", 2), 0);
            CHECK_EQ(ym6_mem_sink(&m, (const uint8_t *)"c", 1), 1);
            CHECK(two[0] == 'a' && two[1] == 'b' && m.len == 2);
        }
        free(buf);
        free(v.p);
    }
}

static void test_work(void)
{
    static const uint32_t SIZES[] = {0, 1, 2, 100, 0xFFFFFFFFu, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 30, 31, 100000};
    vec_t base = {0, 0, 0};
    ym6_opts_t o;
    ym6_info_t in, bi;
    uint32_t i, n;
    song_tune();
    ym6_opts_default(&o);
    CHECK_EQ(ym6_export(vec_sink, &base, &o, &bi), 0);
    n = bi.frames;
    /* the scratch holds work_size / frames registers: 0 (not enough, no scratch) = one register a pass */
    for (i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); i++) {
        vec_t v = {0, 0, 0};
        uint32_t size = SIZES[i], per, bytes;
        uint8_t *w;
        if (i >= 5 && i < 24)
            size = n * (i - 4);                  /* 1..19 registers worth, then a few off */
        if (i == 23)
            size = n * 5 + n - 1;
        bytes = size > 4 * n * 20 ? n * 20 : size;
        w = malloc(bytes + 1);
        o.work = w;
        o.work_size = bytes;
        per = bytes / n;
        CHECK_EQ(ym6_export(vec_sink, &v, &o, &in), 0);
        CHECK_EQ(v.n, base.n);
        CHECK(v.n == base.n && memcmp(v.p, base.p, v.n) == 0);
        CHECK_EQ(in.passes, exp_passes(1, per > 14 ? 14 : per));
        free(w);
        free(v.p);
    }
    /* a scratch buffer with no size is none */
    {
        vec_t v = {0, 0, 0};
        uint8_t dummy = 0;
        o.work = &dummy;
        o.work_size = 0;
        CHECK_EQ(ym6_export(vec_sink, &v, &o, &in), 0);
        CHECK_EQ(in.passes, 15);
        CHECK(v.n == base.n && memcmp(v.p, base.p, v.n) == 0);
        free(v.p);
    }
    free(base.p);
}

typedef struct {
    uint32_t calls, cancel_at, last_done, last_total;
    int bad, mutate;
} poll_t;

static int poll_fn(void *ctx, uint32_t done, uint32_t total)
{
    poll_t *p = ctx;
    p->calls++;
    if (done < p->last_done || (total && done > total) || (p->calls > 1 && total == 0 && p->last_total != 0))
        p->bad++;
    p->last_done = done;
    p->last_total = total;
    if (p->mutate && p->calls == (uint32_t)p->mutate)
        song.nord--;                              /* the song changes under the export */
    return p->cancel_at && p->calls == p->cancel_at;
}

static int dummy_calls;
static void dummy_frame(const uint8_t reg[16]) { (void)reg; dummy_calls++; }
static void dummy_row(void) { dummy_calls++; }

static void test_poll_and_state(void)
{
    poll_t p;
    ym6_opts_t o;
    ym6_info_t in;
    vec_t v = {0, 0, 0};
    song_init(&song);
    song.nord = 8;                               /* 3072 frames: three polls a pass */
    ym6_opts_default(&o);
    o.poll = poll_fn;
    o.poll_ctx = &p;
    memset(&p, 0, sizeof(p));
    CHECK_EQ(ym6_export(vec_sink, &v, &o, &in), 0);
    CHECK_EQ(in.frames, 3072);
    CHECK(p.calls >= 40 && !p.bad);
    CHECK_EQ(p.last_total, 3072 * 15);
    CHECK(p.last_done <= p.last_total);
    free(v.p);
    /* cancelled: the player is as after any other end */
    memset(&p, 0, sizeof(p));
    p.cancel_at = 5;
    v.p = 0;
    v.n = v.cap = 0;
    CHECK_EQ(ym6_export(vec_sink, &v, &o, &in), YM6_E_CANCEL);
    CHECK_EQ(p.calls, 5);
    player_is_clean();
    free(v.p);
    memset(&p, 0, sizeof(p));
    p.cancel_at = 1;                             /* while counting */
    CHECK_EQ(ym6_measure(&o, &in), YM6_E_CANCEL);
    player_is_clean();
    /* a song that changes between two passes does not give a file */
    memset(&p, 0, sizeof(p));
    p.mutate = 5;
    v.p = 0;
    v.n = v.cap = 0;
    CHECK_EQ(ym6_export(vec_sink, &v, &o, &in), YM6_E_REPLAY);
    CHECK_EQ(song.nord, 7);
    song.nord = 8;
    player_is_clean();
    free(v.p);
    v.p = 0;
    v.n = v.cap = 0;

    /* the player's own state is kept: hooks, lock, mute, filter, the cursor; the queue is run; it ends stopped */
    new_song(8, 3);
    mk(50, LINK_SOFT);
    cell(0, 0, 0, 58, 50, 0, 0);
    o.poll = 0;
    player_init(48000);
    player.frame_hook = dummy_frame;
    player.row_hook = dummy_row;
    player.stop_at_end = 1;
    player.lock = 1;
    player_set_filter(1);
    player_post(PC_MUTE, 5, 0, 0);
    player_post(PC_PLAY, 0, 0, 0);               /* it was playing */
    player_run_commands();
    player_step();
    player_step();
    player_post(PC_MUTE, 6, 0, 0);               /* waiting in the queue */
    {
        uint16_t ord = player.ord, row = player.row;
        uint32_t frames = player.frames, loops = player.loops;
        uint8_t loop_pat = player.loop_pat;
        memset(&snap, 0, 1);
        memcpy(&snap, &song, sizeof(song));
        dummy_calls = 0;
        CHECK_EQ(ym6_export(vec_sink, &v, &o, &in), 0);
        CHECK_EQ(dummy_calls, 0);
        CHECK(player.frame_hook == dummy_frame && player.row_hook == dummy_row);
        CHECK_EQ(player.stop_at_end, 1);
        CHECK_EQ(player.lock, 1);
        CHECK_EQ(player.filter, 1);
        CHECK_EQ(player.mute, 6);                 /* the queued command ran */
        CHECK_EQ(player.ord, ord);
        CHECK_EQ(player.row, row);
        CHECK_EQ(player.frames, frames);
        CHECK_EQ(player.loops, loops);
        CHECK_EQ(player.loop_pat, loop_pat);
        player_is_clean();
        CHECK(memcmp(&snap, &song, sizeof(song)) == 0);
        player.lock = 0;
        player.frame_hook = 0;
        player.row_hook = 0;
        player.stop_at_end = 0;
    }
    /* the same bytes, whatever was going on: a jam note, a full queue, a second time */
    {
        vec_t a = {0, 0, 0};
        int k, refused = 0;
        player_post(PC_JAM_ON, 0, 70, 50);
        player_post(PC_JAM_ON, 1, 72, 50);
        player_run_commands();
        player_step();
        for (k = 0; k < 70; k++)
            refused += player_post(PC_MUTE, 0, 0, 0) != 0;
        CHECK_EQ(refused, 6);                     /* the ring is full */
        CHECK_EQ(ym6_export(vec_sink, &a, &o, 0), 0);
        CHECK_EQ(a.n, v.n);
        CHECK(a.n == v.n && memcmp(a.p, v.p, a.n) == 0);
        CHECK_EQ(player.ch[0].jam, 0);
        CHECK_EQ(player_post(PC_MUTE, 0, 0, 0), 0);   /* and the queue has room again */
        player_run_commands();
        free(a.p);
        a.p = 0;
        a.n = a.cap = 0;
        CHECK_EQ(ym6_export(vec_sink, &a, &o, 0), 0);
        CHECK(a.n == v.n && memcmp(a.p, v.p, a.n) == 0);
        free(a.p);
    }
    free(v.p);
}

static void test_fuzz(void)
{
    uint32_t seed, total_frames = 0;
    int ok = 0;
    for (seed = 0; seed < 130; seed++) {
        char label[32];
        uint32_t checks = (uint32_t)check_n;
        random_song(seed);
        snprintf(label, sizeof(label), "fuzz %u", (unsigned)seed);
        check_all(label, seed % 5 == 0 ? 1 : 0);
        total_frames += ref.n;
        ok += (uint32_t)check_n > checks;
    }
    CHECK_EQ(ok, 130);
    printf("  fuzz: 130 random songs, %u frames replayed and compared\n", (unsigned)total_frames);
}

/* ------------------------------------------------------------------- files for ym6_check.sh --- */
static void write_files(const char *dir, const char *name, int interleaved, uint16_t extra)
{
    char path[512];
    FILE *f;
    vec_t out = {0, 0, 0};
    ym6_opts_t o;
    ym6_info_t in;
    uint32_t i, r;
    reference(extra);
    ym6_opts_default(&o);
    o.interleaved = (uint8_t)interleaved;
    o.extra_loops = extra;
    o.max_frames = 3000000;
    CHECK_EQ(ym6_export(vec_sink, &out, &o, &in), 0);
    snprintf(path, sizeof(path), "%s/%s.ym", dir, name);
    f = fopen(path, "wb");
    CHECK(f != 0);
    if (!f)
        return;
    fwrite(out.p, 1, out.n, f);
    fclose(f);
    free(out.p);
    snprintf(path, sizeof(path), "%s/%s.ref", dir, name);
    f = fopen(path, "w");
    CHECK(f != 0);
    if (!f)
        return;
    fprintf(f, "frames=%u loop=%u clock=%u rate=%u interleaved=%d\n", (unsigned)ref.n, (unsigned)ref_loop,
            (unsigned)song_clock(&song), song.tempo ? song.tempo : 50, interleaved);
    for (i = 0; i < ref.n; i++) {
        for (r = 0; r < 16; r++)
            fprintf(f, "%02X", ref.f[i][r]);
        fputc('\n', f);
    }
    fclose(f);
}

static void make_files(const char *dir)
{
    uint32_t seed;
    char name[32];
    song_tiny();
    write_files(dir, "tiny", 1, 0);
    song_tune();
    write_files(dir, "tune", 1, 0);
    write_files(dir, "tune_flat", 0, 0);
    write_files(dir, "tune_loops", 1, 2);
    song_speed();
    song.loop = 1;
    write_files(dir, "speed", 1, 0);
    song_shapes(0);
    write_files(dir, "shapes", 1, 0);
    song_shapes(1);
    write_files(dir, "shapes_flat", 0, 0);
    song_hw();
    write_files(dir, "hw", 1, 0);
    song_glide();
    write_files(dir, "glide", 1, 0);
    song_noise();
    write_files(dir, "noise", 0, 0);
    song_init(&song);
    write_files(dir, "empty", 1, 0);
    for (seed = 0; seed < 12; seed++) {
        random_song(500 + seed);
        snprintf(name, sizeof(name), "fuzz%02u", (unsigned)seed);
        write_files(dir, name, seed % 3 != 0, (uint16_t)(seed % 4 == 1));
    }
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : getenv("YM6_OUT_DIR");
    test_tiny();
    test_strings();
    test_speed_and_loops();
    test_registers();
    test_r13();
    test_empty();
    test_limits();
    test_sink();
    test_work();
    test_poll_and_state();
    test_fuzz();
    if (dir && *dir)
        make_files(dir);
    return check_done("ym6");
}
