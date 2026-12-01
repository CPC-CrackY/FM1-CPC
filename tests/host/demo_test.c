/* SPDX-License-Identifier: GPL-3.0-only */
/* The example song (NEON CPC): it builds, it plays to its end with every register in range, all three
 * channels, the noise and the hardware envelope are heard, it loops, and it survives the byte stream.
 * `demo_test FILE` also writes the song as FILE (the .fm1c in assets/songs). */
#include <stdio.h>
#include <string.h>
#include "check.h"
#include "../../firmware/src/trk/player.h"
#include "../../firmware/src/trk/demo_song.h"

song_t song;
static song_t copy;

#define NT 6000
static uint8_t R[NT][16];
static uint32_t nf;
static void hook(const uint8_t reg[16])
{
    if (nf < NT)
        memcpy(R[nf], reg, 16);
    nf++;
}

static uint8_t buf[200000];
static uint32_t blen, rpos;
static void put(void *ctx, const uint8_t *b, uint32_t n)
{
    (void)ctx;
    if (blen + n <= sizeof buf)
        memcpy(buf + blen, b, n);
    blen += n;
}
static int get(void *ctx)
{
    (void)ctx;
    return rpos < blen ? buf[rpos++] : -1;
}

int main(int argc, char **argv)
{
    uint32_t k, tick = 0;
    int ch, ord, row;
    uint32_t active[3] = {0, 0, 0}, noise = 0, hw = 0, bad = 0, nonzero[16];
    uint32_t expect = 0;

    demo_song(&song);
    CHECK(!strcmp(song.title, "NEON CPC"));
    CHECK_EQ(song.nord, 8);
    CHECK_EQ(song.rows, 64);
    CHECK_EQ(song.loop, 1);
    CHECK_EQ(song.clock, CLK_CPC);
    for (ord = 0; ord < song.nord; ord++) {
        CHECK(song.ord[ord].pat <= 4);
        expect += (uint32_t)song_pos_height(&song, ord);
    }
    CHECK_EQ(expect, 7 * 64 + 32);

    /* the instruments the cells name exist in the starter kit */
    for (ord = 0; ord < song.nord; ord++)
        for (ch = 0; ch < 3; ch++)
            for (row = 0; row < song.rows; row++) {
                const cell_t *c = song_cell_ro(&song, song.ord[ord].pat, ch, row);
                if (c && c->ins != INS_NONE)
                    CHECK(c->ins >= 1 && c->ins < MAX_INS && song.ins[c->ins].name[0]);
            }

    /* play it once, to its end */
    player_init(48000);
    player.frame_hook = hook;
    player.stop_at_end = 1;
    player_post(PC_PLAY, 0, 0, 0);
    player_run_commands();
    while (player.playing && tick < NT) {
        player_step();
        tick++;
    }
    CHECK(!player.playing);
    CHECK(tick > expect * 6);                        /* speed 6, plus the ritardando's extra ticks */
    CHECK(tick < expect * 6 + 200);
    CHECK_EQ(nf, tick);
    memset(nonzero, 0, sizeof nonzero);
    for (k = 0; k < nf && k < NT; k++) {
        const uint8_t *r = R[k];
        int c;
        if ((r[1] | r[3] | r[5]) > 15 || r[6] > 31 || r[8] > 31 || r[9] > 31 || r[10] > 31 ||
            (r[13] > 15 && r[13] != 0xFF) || r[7] > 63 || r[14] || r[15])
            bad++;
        for (c = 0; c < 16; c++)
            if (r[c])
                nonzero[c]++;
        for (c = 0; c < 3; c++) {
            if (!(r[7] & (1 << c)) && (r[8 + c] & 31) && (r[2 * c] | r[2 * c + 1] << 8))
                active[c]++;
            if (!(r[7] & (8 << c)) && (r[8 + c] & 31))
                noise++;
            if (r[8 + c] & 16)
                hw++;
        }
    }
    CHECK_EQ(bad, 0);
    for (ch = 0; ch < 3; ch++)
        CHECK(active[ch] > 400);
    CHECK(noise > 400);                               /* the drums */
    CHECK(hw > 200);                                  /* the buzz bass and lead */
    CHECK(nonzero[11] + nonzero[12] > 0);             /* the envelope period is written */
    CHECK(nonzero[13] > 0);                           /* and its shape is */
    CHECK(R[tick - 1][8] == 0 && R[tick - 1][9] == 0 && R[tick - 1][10] == 0);   /* the RST cells: the end is quiet */

    /* the ritardando: the last position slows the song down (T07, T09, T0C), so it is not 6 ticks a row */
    {
        int seen_slow = 0;
        player_init(48000);
        player.frame_hook = NULL;
        player_post(PC_PLAY, 7, 0, 0);
        player_run_commands();
        for (k = 0; k < 400; k++) {
            player_step();
            if (player.speed > 6)
                seen_slow = 1;
        }
        CHECK(seen_slow);
    }

    /* it loops: with the loop on, the song comes round again (not before it has played) */
    player_init(48000);
    player.frame_hook = NULL;
    player.stop_at_end = 0;
    player_post(PC_PLAY, 0, 0, 0);
    player_run_commands();
    for (k = 0; k < tick * 2 + 10; k++)
        player_step();
    CHECK(player.loops >= 1);
    CHECK(player.playing);

    /* the byte stream: out, in, out again must be the same bytes */
    blen = 0;
    {
        uint32_t n = song_write(&song, put, NULL);
        uint32_t m;
        CHECK_EQ(n, blen);
        CHECK(n > 100 && n < sizeof buf);
        memset(&copy, 0, sizeof copy);
        rpos = 0;
        CHECK_EQ(song_read(&copy, get, NULL), 0);
        {
            static uint8_t buf2[200000];
            memcpy(buf2, buf, blen < sizeof buf2 ? blen : sizeof buf2);
            blen = 0;
            m = song_write(&copy, put, NULL);
            CHECK_EQ(m, n);
            CHECK(!memcmp(buf, buf2, n));
        }
        printf("  NEON CPC: %u ticks (%u.%02u s), %u bytes as .fm1c\n", (unsigned)tick, (unsigned)(tick / 50),
               (unsigned)(tick % 50 * 2), (unsigned)n);
        if (argc > 1) {
            FILE *f = fopen(argv[1], "wb");
            if (f) {
                fwrite(buf, 1, n, f);
                fclose(f);
            }
        }
    }
    return check_done("demo_test");
}
