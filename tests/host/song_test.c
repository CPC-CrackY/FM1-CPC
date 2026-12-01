/* SPDX-License-Identifier: GPL-3.0-only */
/* The song model: effects, periods (against AT3's formula in double precision), tracks and the pool,
 * patterns and positions, the stream (round trip, damaged streams), and the instruments' envelopes. */
#include <math.h>
#include <string.h>
#include "check.h"
#include "../../firmware/src/trk/player.h"
#include "../../firmware/src/trk/presets_ym.h"

song_t song;

static song_t A, B;

/* ---- a growing buffer for the streams ---- */
typedef struct {
    uint8_t d[1 << 20];
    uint32_t n, r;
} buf_t;
static buf_t SA, SB;

static void put(void *ctx, const uint8_t *b, uint32_t n)
{
    buf_t *s = ctx;
    if (s->n + n <= sizeof(s->d))
        memcpy(s->d + s->n, b, n);
    s->n += n;
}
static int get(void *ctx)
{
    buf_t *s = ctx;
    return s->r < s->n ? s->d[s->r++] : -1;
}

/* a xorshift for the tests, so that they are the same everywhere */
static uint32_t rs = 12345;
static uint32_t rnd(void)
{
    rs ^= rs << 13;
    rs ^= rs >> 17;
    rs ^= rs << 5;
    return rs;
}

static void test_fx(void)
{
    int t, v;
    CHECK_EQ(fx_make(FX_NONE, 5), 0);
    CHECK_EQ(fx_type(0), FX_NONE);
    CHECK_EQ(fx_value(0), 0);
    for (t = FX_NONE + 1; t < FX_NTYPES; t++) {
        for (v = 0; v <= fx_max(t); v += (t < FX_RESET ? 37 : 1)) {
            uint16_t f = fx_make(t, v);
            CHECK(f != 0);
            CHECK_EQ(fx_type(f), t);
            CHECK_EQ(fx_value(f), v);
        }
        CHECK(fx_name(t) != NULL);
        CHECK(fx_brief(t) != NULL && strlen(fx_brief(t)) <= 9);
        CHECK(fx_letter(t) != '-');
        CHECK(fx_digits(t) >= 1 && fx_digits(t) <= 3);
        CHECK_EQ(fx_max(t), (1 << (4 * fx_digits(t))) - 1);
    }
    /* the letters are AT3's */
    CHECK_EQ(fx_letter(FX_ARPTAB), 'a');
    CHECK_EQ(fx_letter(FX_ARP3), 'b');
    CHECK_EQ(fx_letter(FX_ARP4), 'c');
    CHECK_EQ(fx_letter(FX_PITCH_DN), 'd');
    CHECK_EQ(fx_letter(FX_FAST_UP), 'e');
    CHECK_EQ(fx_letter(FX_FAST_DN), 'f');
    CHECK_EQ(fx_letter(FX_GLIDE), 'g');
    CHECK_EQ(fx_letter(FX_VOL_IN), 'i');
    CHECK_EQ(fx_letter(FX_VOL_OUT), 'o');
    CHECK_EQ(fx_letter(FX_PTAB), 'p');
    CHECK_EQ(fx_letter(FX_RESET), 'r');
    CHECK_EQ(fx_letter(FX_SPEED_INS), 's');
    CHECK_EQ(fx_letter(FX_PITCH_UP), 'u');
    CHECK_EQ(fx_letter(FX_VOL), 'v');
    CHECK_EQ(fx_letter(FX_SPEED_ARP), 'w');
    CHECK_EQ(fx_letter(FX_SPEED_PIT), 'x');
    CHECK_EQ(fx_digits(FX_ARPTAB), 2);
    CHECK_EQ(fx_digits(FX_ARP3), 2);
    CHECK_EQ(fx_digits(FX_ARP4), 3);
    CHECK_EQ(fx_digits(FX_VOL), 1);
    CHECK_EQ(fx_digits(FX_RESET), 1);
    CHECK_EQ(fx_digits(FX_GLIDE), 3);
    /* every u16 decodes to something that encodes back to a valid effect or to none */
    for (v = 0; v < 65536; v++) {
        uint16_t f = (uint16_t)v;
        int ty = fx_type(f);
        CHECK(ty >= FX_NONE && ty < FX_NTYPES);
        if (ty != FX_NONE) {
            uint16_t g = fx_make(ty, fx_value(f));
            CHECK_EQ(fx_type(g), ty);
            CHECK_EQ(fx_value(g), fx_value(f));
        }
    }
    /* the knob walks the whole list and comes back */
    t = FX_NONE;
    for (v = 0; v < FX_NTYPES - 1; v++)
        t = fx_next(t, 1);
    CHECK_EQ(t, FX_NTYPES - 1);
    CHECK_EQ(fx_next(t, 1), FX_NONE);
    CHECK_EQ(fx_next(FX_NONE, -1), FX_NTYPES - 1);
}

static void test_periods(void)
{
    int clk, n, off = 0, big = 0;
    for (clk = 0; clk < NCLK; clk++) {
        uint16_t tab[128];
        song_init(&A);
        A.clock = (uint8_t)clk;
        song_periods(&A, tab);
        for (n = 0; n < 128; n++) {
            double freq = 440.0 * pow(2.0, (n - 45) / 12.0);
            double p = floor((double)clock_hz(clk) / 8.0 / freq + 0.5);
            if (p > 65535.0)
                p = 65535.0;
            if ((double)tab[n] != p)
                off++;
            if (fabs((double)tab[n] - p) > 1.0)
                big++;
            if (n > 0)
                CHECK(tab[n] <= tab[n - 1]);
        }
    }
    CHECK_EQ(big, 0);
    CHECK(off <= 4);                       /* the single-precision roots may differ by one at a tie */
    printf("  periods: %d of %d differ from the double-precision table by one\n", off, 5 * 128);
    /* the notes the CPC players know */
    song_init(&A);
    {
        uint16_t tab[128];
        song_periods(&A, tab);
        CHECK_EQ(tab[57], 142);            /* A-4 = 440 Hz at 1 MHz: clock / (16 * 142) */
        CHECK_EQ(tab[45], 284);            /* AT3's reference note (its "A-3") is the octave below */
        CHECK_EQ(tab[69], 71);
        CHECK_EQ(tab[33], 568);
        CHECK_EQ(tab[0], 3822);
        A.ref_hz = 432;
        song_periods(&A, tab);
        CHECK_EQ(tab[57], 145);
    }
}

static int song_valid(const song_t *s)
{
    uint32_t i, r, used = 0;
    int p, ch, f, k;
    static uint8_t cover[POOL_ROWS];
    if (s->rows < 1 || s->rows > MAX_ROWS || s->speed < 1 || s->tempo < 1 || s->tempo > 300 || s->clock >= NCLK)
        return 0;
    if (s->stereo >= YM_NSTEREO || s->nord < 1 || s->nord > MAX_ORD || s->loop >= s->nord || s->pool_used > POOL_ROWS)
        return 0;
    for (i = 0; i < s->nord; i++)
        if (s->ord[i].height > s->rows)
            return 0;
    for (p = 0; p < MAX_PAT; p++)
        for (ch = 0; ch < NCH; ch++)
            if (s->pat[p].trk[ch] >= MAX_TRK)
                return 0;
    memset(cover, 0, sizeof(cover));
    for (i = 0; i < MAX_TRK; i++) {
        if (s->trk[i] == TRK_NONE)
            continue;
        if (s->trk[i] + s->rows > s->pool_used)
            return 0;
        for (r = 0; r < s->rows; r++) {
            if (cover[s->trk[i] + r])
                return 0;
            cover[s->trk[i] + r] = 1;
        }
        used += s->rows;
    }
    for (i = 0; i < s->pool_used; i++) {
        const cell_t *c = &s->pool[i];
        if (c->note > NOTE_MAX && c->note != NOTE_RST)
            return 0;
        if (c->ins >= MAX_INS && c->ins != INS_NONE)
            return 0;
        for (f = 0; f < FX_SLOTS; f++)
            if (c->fx[f] && fx_make(fx_type(c->fx[f]), fx_value(c->fx[f])) != c->fx[f])
                return 0;
    }
    for (i = 0; i < MAX_INS; i++)
        for (k = 0; k < NENV; k++) {
            env_t e = *ins_env_ro(&s->ins[i], k), c;
            c = e;
            env_clamp(&c, k);
            if (memcmp(&c, &e, sizeof(e)) != 0)
                return 0;
        }
    return s->ins[INS_EMPTY].mode == LINK_NOSOFT && s->ins[INS_EMPTY].volumeEnv.v[0] == 0;
}

static void test_new_song(void)
{
    int i;
    song_init(&A);
    CHECK(song_valid(&A));
    CHECK_EQ(A.rows, 64);
    CHECK_EQ(A.nord, 1);
    CHECK_EQ(A.pool_used, 0);
    CHECK_EQ(A.tempo, 50);
    CHECK_EQ(A.ref_hz, 440);
    CHECK(strcmp(A.ins[INS_EMPTY].name, "EMPTY") == 0);
    CHECK(A.ins[1].volumeEnv.len > 0);     /* the default instruments are in */
    CHECK(song_pat_empty(&A, 0));
    CHECK(song_cell(&A, 0, 0, 0) == NULL);
    for (i = 0; i < NCH; i++)
        CHECK_EQ(song_pos_height(&A, 0), 64);
    CHECK_EQ(song_clock(&A), 1000000);
    CHECK_EQ(clock_hz(CLK_ST), 2000000);
    CHECK(clock_name(CLK_ZX) != NULL);
    CHECK_EQ(MAX_INS, 64);
}

static void test_edit(void)
{
    int p, ch, r;
    cell_t *c;
    song_init(&A);
    c = song_cell_w(&A, 0, 1, 10);
    CHECK(c != NULL);
    CHECK_EQ(A.pool_used, 64);
    CHECK_EQ(c->note, NOTE_NONE);
    CHECK_EQ(c->ins, INS_NONE);
    c->note = 50;
    c->ins = 3;
    c->fx[2] = fx_make(FX_GLIDE, 0x123);
    CHECK(song_cell(&A, 0, 1, 10) == c);
    CHECK(song_cell(&A, 0, 1, 64) == NULL);
    CHECK(song_cell(&A, 0, 3, 0) == NULL);
    CHECK(song_cell(&A, 300, 0, 0) == NULL);
    CHECK(!song_pat_empty(&A, 0));
    CHECK(song_ins_used(&A, 3));
    CHECK(!song_ins_used(&A, 4));
    /* the rows change: the cells stay where they are */
    CHECK_EQ(song_set_rows(&A, 32), 0);
    CHECK_EQ(A.rows, 32);
    CHECK_EQ(song_cell(&A, 0, 1, 10)->note, 50);
    CHECK_EQ(song_set_rows(&A, 100), 0);
    CHECK_EQ(song_cell(&A, 0, 1, 10)->note, 50);
    CHECK_EQ(song_cell(&A, 0, 1, 99)->note, 0);
    CHECK_EQ(song_set_rows(&A, 0), -1);
    CHECK_EQ(song_set_rows(&A, 129), -1);
    CHECK_EQ(song_set_rows(&A, 64), 0);
    CHECK(song_valid(&A));
    /* an empty track frees its rows */
    song_cell_w(&A, 1, 0, 0);
    CHECK_EQ(A.pool_used, 128);
    song_compact(&A);
    CHECK_EQ(A.pool_used, 64);
    CHECK(song_cell(&A, 1, 0, 0) == NULL);
    CHECK_EQ(song_cell(&A, 0, 1, 10)->fx[2], fx_make(FX_GLIDE, 0x123));
    /* copy, link, unlink */
    CHECK_EQ(song_pat_copy(&A, 0, 2), 0);
    CHECK(song_cell(&A, 2, 1, 10) != song_cell(&A, 0, 1, 10));
    CHECK_EQ(song_cell(&A, 2, 1, 10)->note, 50);
    song_cell(&A, 2, 1, 10)->note = 60;
    CHECK_EQ(song_cell(&A, 0, 1, 10)->note, 50);
    CHECK_EQ(song_pat_link(&A, 0, 3, 1), 0);
    CHECK(song_cell(&A, 3, 1, 10) == song_cell(&A, 0, 1, 10));
    song_cell(&A, 3, 1, 10)->note = 61;
    CHECK_EQ(song_cell(&A, 0, 1, 10)->note, 61);
    CHECK_EQ(song_pat_unlink(&A, 3, 1), 0);
    CHECK(song_cell(&A, 3, 1, 10) != song_cell(&A, 0, 1, 10));
    CHECK_EQ(song_cell(&A, 3, 1, 10)->note, 61);
    song_cell(&A, 3, 1, 10)->note = 62;
    CHECK_EQ(song_cell(&A, 0, 1, 10)->note, 61);
    CHECK(song_valid(&A));
    CHECK_EQ(song_pat_free(&A), 1);
    /* positions */
    A.ord[0].pat = 0;
    A.ord[0].transpose[1] = -3;
    CHECK_EQ(song_pos_insert(&A, 1), 0);
    CHECK_EQ(A.nord, 2);
    CHECK_EQ(A.ord[1].transpose[1], -3);
    A.ord[1].pat = 2;
    A.ord[1].height = 16;
    CHECK_EQ(song_pos_height(&A, 1), 16);
    A.loop = 1;
    CHECK_EQ(song_pos_insert(&A, 0), 0);
    CHECK_EQ(A.loop, 2);
    CHECK_EQ(song_pos_delete(&A, 0), 0);
    CHECK_EQ(A.loop, 1);
    CHECK_EQ(song_pos_delete(&A, 1), 0);
    CHECK_EQ(A.nord, 1);
    CHECK_EQ(A.loop, 0);
    CHECK_EQ(song_pos_delete(&A, 0), -1);
    while (A.nord < MAX_ORD)
        CHECK_EQ(song_pos_insert(&A, A.nord), 0);
    CHECK_EQ(song_pos_insert(&A, 0), -1);
    CHECK(song_valid(&A));
    /* the pool fills up: every track of every pattern a track of its own */
    song_init(&A);
    for (p = 0; p < MAX_PAT; p++)
        for (ch = 0; ch < NCH; ch++) {
            c = song_cell_w(&A, p, ch, 0);
            if (!c)
                break;
            c->note = 40;
        }
    CHECK_EQ(A.pool_used, 64 * 192);
    CHECK(song_cell_w(&A, 200, 0, 0) == NULL);
    CHECK(song_valid(&A));
    r = 0;
    for (p = 0; p < 192 / 3; p++)
        r += song_cell(&A, p, 0, 0) && song_cell(&A, p, 0, 0)->note == 40;
    CHECK_EQ(r, 64);
}

/* a song with a bit of everything */
static void rich(song_t *s)
{
    int p, ch, r, f, i;
    song_init(s);
    strcpy(s->title, "TEST SONG");
    strcpy(s->author, "ME");
    strcpy(s->comment, "A COMMENT");
    s->rows = 48;
    s->speed = 5;
    s->tempo = 60;
    s->clock = CLK_ST;
    s->stereo = YM_STEREO_ACB;
    s->ref_hz = 432;
    s->hl[0] = 3;
    s->hl[1] = 12;
    for (i = 0; i < 5; i++)
        song_pos_insert(s, s->nord);
    s->loop = 2;
    for (i = 0; i < s->nord; i++) {
        s->ord[i].pat = (uint8_t)(i % 3);
        s->ord[i].height = (uint8_t)(i == 1 ? 32 : 0);
        s->ord[i].transpose[0] = (int8_t)i;
        s->ord[i].transpose[1] = (int8_t)(-i);
        s->ord[i].marker = (uint8_t)(i == 3);
    }
    for (p = 0; p < 3; p++)
        for (ch = 0; ch < NCH; ch++)
            for (r = 0; r < s->rows; r += 1 + (int)(rnd() % 5)) {
                cell_t *c = song_cell_w(s, p, ch, r);
                c->note = (uint8_t)(rnd() % 3 == 0 ? NOTE_RST : 1 + rnd() % 128);
                c->ins = (uint8_t)(rnd() % 2 ? rnd() % MAX_INS : INS_NONE);
                for (f = 0; f < FX_SLOTS; f++)
                    if (rnd() % 3 == 0) {
                        int t = 1 + (int)(rnd() % (FX_NTYPES - 1));
                        c->fx[f] = fx_make(t, (int)(rnd() % (uint32_t)(fx_max(t) + 1)));
                    }
            }
    song_pat_link(s, 0, 4, 2);
    s->ins[40] = s->ins[2];
    strcpy(s->ins[40].name, "CUSTOM");
    s->ins[40].volumeEnv.len = 5;
    s->ins[40].volumeEnv.loop = 2;
    s->ins[40].volumeEnv.speed = 3;
    for (i = 0; i < 5; i++)
        s->ins[40].volumeEnv.v[i] = (int16_t)(15 - 3 * i);
    s->ins[40].useHardwareEnvelope = 1;
    s->ins[40].hwEnvelopeShape = 12;
    s->ins[40].hwEnvelopePeriod = 777;
    s->ins[40].mode = LINK_SOFT_TO_HARD;
    s->ins[40].hwRatio = 3;
    s->ins[40].retrig = 1;
    s->ins[40].hwArp = -5;
    s->ins[40].hwPitch = -300;
    s->ins[40].speed = 2;
    memset(&s->arp[7], 0, sizeof(tab_t));
    strcpy(s->arp[7].name, "MY ARP");
    s->arp[7].e.len = 4;
    s->arp[7].e.loop = 1;
    s->arp[7].e.speed = 1;
    s->arp[7].e.v[0] = 0;
    s->arp[7].e.v[1] = 4;
    s->arp[7].e.v[2] = -7;
    s->arp[7].e.v[3] = 12;
    memset(&s->pit[5], 0, sizeof(tab_t));
    strcpy(s->pit[5].name, "MY PIT");
    s->pit[5].e.len = 3;
    s->pit[5].e.loop = MACRO_NONE;
    s->pit[5].e.v[0] = -100;
    s->pit[5].e.v[1] = 0;
    s->pit[5].e.v[2] = 32767;
    env_clamp(&s->pit[5].e, ENV_PITCH);
}

static uint32_t stream_of(const song_t *s, buf_t *b)
{
    b->n = b->r = 0;
    return song_write(s, put, b);
}

static int same_cells(const song_t *a, const song_t *b)
{
    int p, ch, r, f;
    for (p = 0; p < MAX_PAT; p++)
        for (ch = 0; ch < NCH; ch++)
            for (r = 0; r < a->rows; r++) {
                const cell_t *x = song_cell_ro(a, p, ch, r), *y = song_cell_ro(b, p, ch, r);
                cell_t e = {NOTE_NONE, INS_NONE, {0}};
                if (!x)
                    x = &e;
                if (!y)
                    y = &e;
                if (x->note != y->note || x->ins != y->ins)
                    return 0;
                for (f = 0; f < FX_SLOTS; f++)
                    if (x->fx[f] != y->fx[f])
                        return 0;
            }
    return 1;
}

static void test_stream(void)
{
    uint32_t n, n2;
    int i;
    rich(&A);
    CHECK(song_valid(&A));
    n = stream_of(&A, &SA);
    CHECK(n == SA.n && n < sizeof(SA.d));
    CHECK(memcmp(SA.d, "FM1C", 4) == 0);
    CHECK_EQ(SA.d[4], SONG_FORMAT);
    CHECK_EQ(song_read(&B, get, &SA), 0);
    CHECK(song_valid(&B));
    CHECK(strcmp(B.title, "TEST SONG") == 0 && strcmp(B.author, "ME") == 0 && strcmp(B.comment, "A COMMENT") == 0);
    CHECK_EQ(B.rows, 48);
    CHECK_EQ(B.speed, 5);
    CHECK_EQ(B.tempo, 60);
    CHECK_EQ(B.clock, CLK_ST);
    CHECK_EQ(B.stereo, YM_STEREO_ACB);
    CHECK_EQ(B.ref_hz, 432);
    CHECK_EQ(B.nord, A.nord);
    CHECK_EQ(B.loop, 2);
    CHECK(memcmp(B.ord, A.ord, sizeof(pos_t) * A.nord) == 0);
    CHECK(same_cells(&A, &B));
    CHECK(song_cell_ro(&B, 4, 2, 0) == song_cell_ro(&B, 0, 2, 0) || !song_cell_ro(&B, 0, 2, 0));
    CHECK(memcmp(&A.ins[40], &B.ins[40], sizeof(ins_t)) == 0);
    CHECK(memcmp(&A.arp[7], &B.arp[7], sizeof(tab_t)) == 0);
    CHECK(memcmp(&A.pit[5], &B.pit[5], sizeof(tab_t)) == 0);
    for (i = 0; i < MAX_INS; i++)
        CHECK(memcmp(&A.ins[i], &B.ins[i], sizeof(ins_t)) == 0);
    n2 = stream_of(&B, &SB);
    CHECK_EQ(n, n2);
    CHECK(memcmp(SA.d, SB.d, n) == 0);         /* writing it again gives the same bytes */
    /* the shared track stays shared (and is stored once) */
    {
        uint32_t used = B.pool_used;
        song_compact(&B);
        CHECK(B.pool_used <= used);
    }
    /* a bad magic, a bad version, too short */
    SA.r = 0;
    SA.d[0] = 'X';
    CHECK(song_read(&B, get, &SA) < 0);
    CHECK(song_valid(&B));
    stream_of(&A, &SA);
    SA.d[4] = 99;
    CHECK(song_read(&B, get, &SA) < 0);
    CHECK(song_valid(&B));
    stream_of(&A, &SA);
    SA.n = 3;
    CHECK(song_read(&B, get, &SA) < 0);
    stream_of(&A, &SA);
    SA.n -= 1;                                 /* the end mark missing */
    CHECK(song_read(&B, get, &SA) < 0);
    CHECK(song_valid(&B));
    /* the default song round trips too, and it is small */
    song_init(&A);
    n = stream_of(&A, &SA);
    CHECK(n < 4000);
    CHECK_EQ(song_read(&B, get, &SA), 0);
    CHECK(song_valid(&B));
    CHECK(memcmp(A.ins, B.ins, sizeof(A.ins)) == 0);
    printf("  stream: empty song %u bytes", n);
    rich(&A);
    printf(", the test song %u bytes\n", stream_of(&A, &SA));
}

static void test_stream_fuzz(void)
{
    int it, ok = 0, bad = 0;
    rich(&A);
    stream_of(&A, &SA);
    for (it = 0; it < 6000; it++) {
        uint32_t k, n = SA.n;
        memcpy(SB.d, SA.d, n);
        SB.n = n;
        SB.r = 0;
        switch (it % 4) {
        case 0:                                /* some bytes changed */
            for (k = 0; k < 1 + rnd() % 4; k++)
                SB.d[rnd() % n] = (uint8_t)rnd();
            break;
        case 1:                                /* cut short */
            SB.n = rnd() % n;
            break;
        case 2:                                /* the header hit hard */
            for (k = 0; k < 3; k++)
                SB.d[5 + rnd() % 160] = (uint8_t)rnd();
            break;
        default:                               /* a byte of the tracks' part */
            SB.d[n / 2 + rnd() % (n / 2)] ^= (uint8_t)(1u << (rnd() % 8));
            break;
        }
        if (song_read(&B, get, &SB) == 0)
            ok++;
        else
            bad++;
        CHECK(song_valid(&B));
    }
    printf("  stream fuzz: %d read, %d refused\n", ok, bad);
    CHECK(bad > 1000);
}

static void put_nothing(void *ctx, const uint8_t *b, uint32_t n)
{
    (void)ctx;
    (void)b;
    (void)n;
}

static void test_ins(void)
{
    ins_t in;
    ins_cell_t c;
    uint8_t pos = 0;
    uint16_t tk = 0;
    int i, ends;
    ins_init(&in);
    CHECK_EQ(ins_link(&in), LINK_SOFT);
    ins_cell(&in, 0, 0, 0, 0, &c);
    CHECK_EQ(c.link, LINK_SOFT);
    CHECK_EQ(c.vol, 15);
    CHECK_EQ(c.noise, 0);
    /* a volume envelope: 5 values, loop at 2, speed 1 (two ticks each), no loop: 15 14 ... */
    {
        env_t e;
        memset(&e, 0, sizeof(e));
        e.len = 3;
        e.loop = MACRO_NONE;
        e.speed = 1;
        e.v[0] = 10;
        e.v[1] = 5;
        e.v[2] = 0;
        ends = 0;
        for (i = 0; i < 10; i++) {
            int v = env_value(&e, ENV_VOL, pos);
            if (i < 6)
                CHECK_EQ(v, i / 2 == 0 ? 10 : i / 2 == 1 ? 5 : 0);
            ends = env_step(&e, e.speed, &pos, &tk);
            if (ends)
                break;
        }
        CHECK_EQ(i, 5);                         /* ran out after the third value's second tick */
        CHECK_EQ(ends, 1);
        CHECK_EQ(pos, 2);                       /* it stays on the last value */
        e.loop = 1;
        pos = 0;
        tk = 0;
        for (i = 0; i < 40; i++) {
            ends = env_step(&e, e.speed, &pos, &tk);
            CHECK_EQ(ends, 0);
            CHECK(pos <= 2);
        }
        pos = 0;
        tk = 0;
        for (i = 0; i < 6; i++)
            env_step(&e, e.speed, &pos, &tk);
        CHECK_EQ(pos, 1);                       /* 0 0 1 1 2 2 -> back to the loop point */
        CHECK_EQ(ins_env_speed(&in, ENV_VOL, 7), 7);
        in.speed = 4;
        CHECK_EQ(ins_env_speed(&in, ENV_VOL, -1), 4);
        in.speed = 0;
        in.volumeEnv.speed = 9;
        CHECK_EQ(ins_env_speed(&in, ENV_VOL, -1), 9);
    }
    /* the links */
    ins_init(&in);
    in.useHardwareEnvelope = 1;
    in.hwEnvelopeShape = 10;
    in.mode = LINK_HARD;
    in.hwEnvelopePeriod = 0;
    ins_cell(&in, 0, 0, 0, 0, &c);
    CHECK_EQ(c.link, LINK_HARD);
    CHECK_EQ(c.vol, 16);
    CHECK_EQ(c.shape, 10);
    CHECK_EQ(c.force_hw, 0);
    in.hwEnvelopePeriod = 400;
    ins_cell(&in, 0, 0, 0, 0, &c);
    CHECK_EQ(c.force_hw, 1);
    CHECK_EQ(c.hw_period, 400);
    in.volumeEnv.len = 2;
    in.volumeEnv.loop = 0;
    in.volumeEnv.v[0] = 0;
    in.volumeEnv.v[1] = 9;
    ins_cell(&in, 0, 0, 0, 0, &c);
    CHECK_EQ(c.vol, 0);                         /* the volume envelope gates the hardware sound */
    CHECK_EQ(c.link, LINK_NOSOFT);
    ins_cell(&in, 1, 0, 0, 0, &c);
    CHECK_EQ(c.vol, 16);
    CHECK_EQ(ins_hw_shape(2), 9);
    CHECK_EQ(ins_hw_shape(6), 15);
    CHECK_EQ(ins_hw_shape(12), 12);
    /* every preset is valid, plays through ins_cell and writes */
    {
        int p;
        for (p = 0; p < NPRESET_YM; p++) {
            ins_t pr;
            int k;
            preset_ym(p, &pr);
            CHECK(strlen(preset_ym_name(p)) > 0);
            for (k = 0; k < NENV; k++) {
                env_t e = *ins_env_ro(&pr, k), c2 = e;
                env_clamp(&c2, k);
                CHECK(memcmp(&e, &c2, sizeof(e)) == 0);
            }
            for (k = 0; k < 64; k++) {
                ins_cell(&pr, k % (pr.volumeEnv.len + 1), k % (pr.arpEnv.len + 1), k % (pr.pitchEnv.len + 1),
                         k % (pr.noiseEnv.len + 1), &c);
                CHECK(c.vol <= 16 && c.noise <= 31 && c.shape <= 15 && c.ratio <= 7);
            }
            CHECK(ins_write(&pr, put_nothing, NULL) > 0);
        }
    }
}

static void test_ins_stream(void)
{
    int p;
    for (p = 0; p < NPRESET_YM; p++) {
        ins_t a, b;
        preset_ym(p, &a);
        SA.n = SA.r = 0;
        ins_write(&a, put, &SA);
        CHECK_EQ(ins_read(&b, get, &SA), 0);
        CHECK(memcmp(&a, &b, sizeof(a)) == 0);
    }
    {   /* damaged: never out of range */
        int it;
        ins_t a, b;
        preset_ym(5, &a);
        SA.n = SA.r = 0;
        ins_write(&a, put, &SA);
        for (it = 0; it < 3000; it++) {
            uint32_t k;
            memcpy(SB.d, SA.d, SA.n);
            SB.n = it % 5 == 0 ? rnd() % SA.n : SA.n;
            SB.r = 0;
            for (k = 0; k < 1 + rnd() % 3; k++)
                SB.d[rnd() % SA.n] = (uint8_t)rnd();
            if (ins_read(&b, get, &SB) == 0) {
                int e;
                for (e = 0; e < NENV; e++) {
                    env_t x = *ins_env_ro(&b, e), y = x;
                    env_clamp(&y, e);
                    CHECK(memcmp(&x, &y, sizeof(x)) == 0);
                }
                CHECK(b.mode < NLINK && b.hwRatio <= 7);
            }
        }
    }
}

int main(void)
{
    test_fx();
    test_periods();
    test_new_song();
    test_edit();
    test_stream();
    test_stream_fuzz();
    test_ins();
    test_ins_stream();
    return check_done("song");
}
