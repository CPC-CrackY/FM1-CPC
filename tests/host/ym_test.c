/* SPDX-License-Identifier: GPL-3.0-only */
/* The YM2149 emulator against the datasheet's definitions, written again here independently:
 * the tone and noise timing, the LFSR, the sixteen envelope shapes, the DAC, the mixer, the stereo. */
#include <math.h>
#include <string.h>
#include "check.h"
#include "../../firmware/src/dsp/ym2149.h"

static const uint32_t CLOCKS[] = {1000000, 1773400, 2000000, 1789773, 1750000};

/* one output sample = one chip step: the chip's clock / 8 as the output rate */
static void chip_exact(ym_t *y, uint32_t clock)
{
    ym_reset(y, clock, clock / 8);
}

static void step(ym_t *y, uint32_t n)
{
    int32_t out[2];
    while (n--) {
        out[0] = out[1] = 0;
        ym_render(y, out, 1);
    }
}

static void test_tone_timing(void)
{
    size_t k, i;
    static const uint16_t PS[] = {0, 1, 2, 3, 7, 100, 142, 1000, 4095};
    for (k = 0; k < sizeof(CLOCKS) / sizeof(CLOCKS[0]); k++)
        for (i = 0; i < sizeof(PS) / sizeof(PS[0]); i++) {
            ym_t y;
            uint32_t n = 60000, s, edges = 0, p = PS[i] ? PS[i] : 1;
            uint8_t last;
            chip_exact(&y, CLOCKS[k]);
            ym_write(&y, 0, (uint8_t)PS[i]);
            ym_write(&y, 1, (uint8_t)(PS[i] >> 8));
            ym_write(&y, 7, 0x3E);
            ym_write(&y, 8, 15);
            last = y.tout[0];
            for (s = 0; s < n; s++) {
                step(&y, 1);
                if (y.tout[0] != last) {
                    edges++;
                    last = y.tout[0];
                }
            }
            /* a half period is P steps: f = clock / (16 P) */
            CHECK(edges == n / p || edges + 1 == n / p || edges == n / p + 1);
        }
}

static void test_tone_frequency_audio(void)
{
    ym_t y;
    static int32_t buf[2 * 48000];
    uint32_t i, crossings = 0;
    int prev = 0;
    ym_reset(&y, YM_CLOCK_CPC, 48000);
    ym_set_stereo(&y, YM_STEREO_MONO);
    ym_write(&y, 0, 142);
    ym_write(&y, 7, 0x3E);
    ym_write(&y, 8, 15);
    memset(buf, 0, sizeof(buf));
    ym_render(&y, buf, 48000);
    for (i = 1000; i < 48000; i++) {
        int v = buf[2 * i] > 0;
        if (v && !prev)
            crossings++;
        prev = v;
    }
    /* 1 MHz / (16 * 142) = 440.14 Hz: the notes of AT3's table sound as written */
    CHECK(crossings >= 430 && crossings <= 442);
}

static void test_noise(void)
{
    static const uint8_t NS[] = {0, 1, 2, 5, 31};
    size_t i;
    for (i = 0; i < sizeof(NS); i++) {
        ym_t y;
        uint32_t n = NS[i] ? NS[i] : 1, shifts = 0, s, prev;
        chip_exact(&y, 1000000);
        ym_write(&y, 6, NS[i]);
        ym_write(&y, 7, 0x37);
        ym_write(&y, 8, 15);
        prev = y.lfsr;
        CHECK_EQ(prev, 1);
        for (s = 0; s < 40000; s++) {
            step(&y, 1);
            if (y.lfsr != prev) {
                uint32_t fb = (prev ^ (prev >> 3)) & 1u;   /* taps at bits 0 and 3, as the datasheet */
                CHECK_EQ(y.lfsr, (prev >> 1) | (fb << 16));
                CHECK_EQ(y.nout, y.lfsr & 1);
                prev = y.lfsr;
                shifts++;
            }
        }
        /* the LFSR is shifted once every 2N steps */
        CHECK(shifts + 1 >= 40000 / (2 * n) && shifts <= 40000 / (2 * n) + 1);
    }
    {   /* the sequence is maximal: 2^17 - 1 states, back to 1 after exactly that many shifts */
        ym_t y;
        static uint8_t seen[1 << 17];
        uint32_t shifts = 0, repeats = 0;
        chip_exact(&y, 1000000);
        ym_write(&y, 6, 1);
        memset(seen, 0, sizeof(seen));
        seen[1] = 1;
        while (shifts < 131071) {
            uint32_t before = y.lfsr;
            step(&y, 1);
            if (y.lfsr != before) {
                shifts++;
                if (y.lfsr != 1 && seen[y.lfsr])
                    repeats++;
                seen[y.lfsr] = 1;
            }
        }
        CHECK_EQ(y.lfsr, 1);
        CHECK_EQ(repeats, 0);
    }
}

/* the sixteen shapes of R13, from the datasheet's four bits: Continue, Attack, Alternate, Hold */
static int model_level(int shape, uint32_t k)
{
    int cont = (shape >> 3) & 1, att = (shape >> 2) & 1, alt = (shape >> 1) & 1, hold = shape & 1;
    uint32_t seg = k / 32, pos = k % 32;
    int up;
    if (!cont) {                           /* 0-3 act as 9, 4-7 as 15 */
        cont = 1;
        hold = 1;
        alt = att;
    }
    if (seg > 0 && hold) {
        int end0 = att ? 31 : 0;
        return alt ? 31 - end0 : end0;
    }
    up = att ^ (alt ? (int)(seg & 1) : 0);
    return up ? (int)pos : 31 - (int)pos;
}

static void test_envelope(void)
{
    int shape;
    uint32_t k;
    for (shape = 0; shape < 16; shape++) {
        for (k = 0; k < 330; k++)
            CHECK_EQ(ym_env_level((uint8_t)shape, k), model_level(shape, k));
        {   /* in the chip: the period is the steps per ramp step; R13's write restarts it */
            static const uint16_t EP[] = {1, 3, 20};
            size_t e;
            for (e = 0; e < 3; e++) {
                ym_t y;
                chip_exact(&y, 1000000);
                ym_write(&y, 11, (uint8_t)EP[e]);
                ym_write(&y, 12, 0);
                ym_write(&y, 13, (uint8_t)shape);
                for (k = 0; k < 70u * EP[e]; k++) {
                    CHECK_EQ(y.elevel, model_level(shape, k / EP[e]));
                    step(&y, 1);
                }
                step(&y, 5);
                ym_write(&y, 13, (uint8_t)shape);
                CHECK_EQ(y.elevel, model_level(shape, 0));   /* a write of the same shape restarts */
            }
        }
    }
    /* the special values the player relies on */
    CHECK_EQ(ym_env_level(8, 0), 31);
    CHECK_EQ(ym_env_level(8, 31), 0);
    CHECK_EQ(ym_env_level(8, 32), 31);
    CHECK_EQ(ym_env_level(12, 0), 0);
    CHECK_EQ(ym_env_level(12, 31), 31);
    CHECK_EQ(ym_env_level(10, 32), 0);
    CHECK_EQ(ym_env_level(10, 63), 31);
    CHECK_EQ(ym_env_level(14, 32), 31);
    CHECK_EQ(ym_env_level(9, 1000), 0);
    CHECK_EQ(ym_env_level(11, 1000), 31);
    CHECK_EQ(ym_env_level(13, 1000), 31);
    CHECK_EQ(ym_env_level(15, 1000), 0);
}

static void test_dac(void)
{
    uint32_t l;
    int v;
    CHECK_EQ(ym_dac(0), 0);
    CHECK_EQ(ym_dac(31), 8192);
    for (l = 2; l < 32; l++) {
        double r = (double)ym_dac(l) / (double)ym_dac(l - 1);
        CHECK(ym_dac(l) > ym_dac(l - 1));
        if (l > 4)
            CHECK(fabs(20.0 * log10(r) - 1.5) < 0.2);   /* 1.5 dB a step */
    }
    for (v = 0; v < 16; v++) {                           /* the fixed volumes use every second level */
        ym_t y;
        uint16_t top = 0;
        uint32_t s;
        chip_exact(&y, 1000000);
        ym_write(&y, 0, 4);
        ym_write(&y, 7, 0x3E);
        ym_write(&y, 8, (uint8_t)v);
        for (s = 0; s < 40; s++) {
            step(&y, 1);
            if (y.amp[0] > top)
                top = y.amp[0];
        }
        CHECK_EQ(top, v ? ym_dac(2u * (uint32_t)v + 1u) : 0);
    }
}

static void test_mixer(void)
{
    ym_t y;
    uint32_t s, high_idle = 0, andok = 1;
    chip_exact(&y, 1000000);
    ym_write(&y, 8, 15);
    for (s = 0; s < 200; s++) {                  /* tone and noise both off: held high (digidrums) */
        step(&y, 1);
        if (y.amp[0] == ym_dac(31))
            high_idle++;
    }
    CHECK_EQ(high_idle, 200);
    chip_exact(&y, 1000000);
    ym_write(&y, 0, 3);
    ym_write(&y, 6, 2);
    ym_write(&y, 7, 0x36);                       /* tone A and noise A on */
    ym_write(&y, 8, 15);
    for (s = 0; s < 4000; s++) {
        step(&y, 1);
        if ((y.amp[0] != 0) != (y.tout[0] && y.nout))
            andok = 0;
    }
    CHECK(andok);
    chip_exact(&y, 1000000);                     /* the envelope: bit 4 of the volume */
    ym_write(&y, 7, 0x3F);
    ym_write(&y, 8, 0x10);
    ym_write(&y, 11, 1);
    ym_write(&y, 13, 8);
    for (s = 0; s < 64; s++) {
        step(&y, 1);
        CHECK_EQ(y.amp[0], ym_dac(y.elevel));
    }
}

static void test_registers(void)
{
    ym_t y;
    int r;
    ym_reset(&y, 1000000, 48000);
    for (r = 0; r < 16; r++)
        ym_write(&y, (uint8_t)r, 0xFF);
    CHECK_EQ(y.reg[1], 0x0F);
    CHECK_EQ(y.reg[3], 0x0F);
    CHECK_EQ(y.reg[5], 0x0F);
    CHECK_EQ(y.reg[6], 0x1F);
    CHECK_EQ(y.reg[8], 0x1F);
    CHECK_EQ(y.reg[9], 0x1F);
    CHECK_EQ(y.reg[10], 0x1F);
    CHECK_EQ(y.reg[13], 0x0F);
    CHECK_EQ(y.reg[11], 0xFF);
    CHECK_EQ(y.reg[12], 0xFF);
    ym_write(&y, 16, 1);                          /* no such register */
    ym_reset(&y, 1000000, 48000);
    CHECK_EQ(y.reg[7], 0x3F);
    CHECK_EQ(y.lfsr, 1);
    CHECK_EQ(y.step, q16_div(125000, 48000));
}

static double energy(int stereo, int ch, int side)
{
    ym_t y;
    static int32_t buf[2 * 9600];
    double e = 0;
    uint32_t i;
    ym_reset(&y, 1000000, 48000);
    ym_set_stereo(&y, stereo);
    ym_write(&y, (uint8_t)(2 * ch), 100);
    ym_write(&y, 7, (uint8_t)(0x3F & ~(1 << ch)));
    ym_write(&y, (uint8_t)(8 + ch), 15);
    memset(buf, 0, sizeof(buf));
    ym_render(&y, buf, 9600);
    for (i = 1000; i < 9600; i++)
        e += fabs((double)buf[2 * i + (uint32_t)side]);
    return e;
}

static void test_stereo_mute(void)
{
    int c;
    for (c = 0; c < 3; c++) {
        double l = energy(YM_STEREO_MONO, c, 0), r = energy(YM_STEREO_MONO, c, 1);
        CHECK(l > 1000 && fabs(l - r) < 1e-6 * l);
    }
    CHECK(energy(YM_STEREO_ABC, 0, 0) > 2 * energy(YM_STEREO_ABC, 0, 1));
    CHECK(energy(YM_STEREO_ABC, 2, 1) > 2 * energy(YM_STEREO_ABC, 2, 0));
    CHECK(fabs(energy(YM_STEREO_ABC, 1, 0) - energy(YM_STEREO_ABC, 1, 1)) < 1e-6 * energy(YM_STEREO_ABC, 1, 0));
    CHECK(energy(YM_STEREO_ACB, 2, 0) > 0.7 * energy(YM_STEREO_ACB, 2, 1) && energy(YM_STEREO_ACB, 1, 1) > 2 * energy(YM_STEREO_ACB, 1, 0));
    {
        ym_t y;
        static int32_t buf[2 * 4800];
        uint32_t i;
        double e = 0;
        ym_reset(&y, 1000000, 48000);
        ym_write(&y, 0, 100);
        ym_write(&y, 7, 0x3E);
        ym_write(&y, 8, 15);
        ym_mute(&y, 1);
        memset(buf, 0, sizeof(buf));
        ym_render(&y, buf, 4800);
        for (i = 0; i < 9600; i++)
            e += fabs((double)buf[i]);
        CHECK(e == 0);
        CHECK_EQ(y.level[0], 0);
    }
}

static void test_meters(void)
{
    ym_t y;
    static int32_t buf[2 * 4800];
    uint32_t i;
    int nz = 0;
    ym_reset(&y, 1000000, 48000);
    ym_write(&y, 0, 100);
    ym_write(&y, 7, 0x3E);
    ym_write(&y, 8, 15);
    memset(buf, 0, sizeof(buf));
    ym_render(&y, buf, 4800);
    CHECK(y.peak[0] > 1000);
    CHECK_EQ(y.peak[1], 0);
    for (i = 0; i < YM_SCOPE; i++)
        nz += y.scope[0][i] != 0;
    CHECK(nz > 10);
}

static void test_q16(void)
{
    uint32_t n, d;
    for (d = 1; d < 3000; d += 37)
        for (n = 0; n < d * 30000u; n += d * 997u + 13u) {
            uint64_t want = ((uint64_t)n << 16) / d;
            if (n < d * 32768u)
                CHECK_EQ(q16_div(n, d), (uint32_t)want);
        }
}

static void test_determinism(void)
{
    static int32_t a[2 * 4800], b[2 * 4800];
    ym_t y;
    int run;
    uint32_t i;
    for (run = 0; run < 2; run++) {
        int32_t *o = run ? b : a;
        ym_reset(&y, 2000000, 48000);
        ym_set_stereo(&y, YM_STEREO_ACB);
        ym_set_filter(&y, 1);
        ym_write(&y, 0, 90);
        ym_write(&y, 2, 111);
        ym_write(&y, 6, 9);
        ym_write(&y, 7, 0x30);
        ym_write(&y, 8, 12);
        ym_write(&y, 9, 0x10);
        ym_write(&y, 10, 9);
        ym_write(&y, 11, 200);
        ym_write(&y, 13, 14);
        memset(o, 0, sizeof(a));
        for (i = 0; i < 4800; i += 480)
            ym_render(&y, o + 2 * i, 480);
    }
    CHECK(memcmp(a, b, sizeof(a)) == 0);
}

int main(void)
{
    test_tone_timing();
    test_tone_frequency_audio();
    test_noise();
    test_envelope();
    test_dac();
    test_mixer();
    test_registers();
    test_stereo_mute();
    test_meters();
    test_q16();
    test_determinism();
    return check_done("ym");
}
