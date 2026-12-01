/* SPDX-License-Identifier: GPL-3.0-only */
/* FM1-CPC-Tracker: the mixer view (HOME again), included by ui.c.
 *
 * What the chip is doing, live: a strip a channel (the note and instrument playing, tone / noise /
 * envelope flags, the level with its peak hold), the noise and the hardware envelope's shape with
 * its phase, the registers R0..R13, the three scopes and the last four seconds as a piano roll. */

static const char *const SHAPE_NAME[8] = {"SAW DOWN", "DECAY LOW", "TRI DN-UP", "DECAY HIGH",
                                          "SAW UP", "ATTACK HIGH", "TRI UP-DN", "ATTACK LOW"};
static const char *shape_name(int shape) { return SHAPE_NAME[ins_hw_shape(shape) & 7]; }
static const char *const LINK_NAME[NLINK] = {"NOSOFT", "SOFT", "HARD", "S>H", "H>S", "S+H"};
static const char *const LINK_SHORT[NLINK] = {"NOSF", "SOFT", "HARD", "S>H", "H>S", "S+H"};

/* the chip's shape (R13 as the chip acts on it) as a waveform: three ramps' worth of steps, the
 * current one marked (mark < 0: none) */
static void env_graph(int32_t x, int32_t y, int32_t w, int32_t h, int shape, int mark, uint16_t col)
{
    int k, sh = ins_hw_shape(shape);
    int32_t px = 0, py = 0;
    if (!band_has(y, h))
        return;
    rect(x, y, w, h, mixc(th->bg, th->panel, 200));
    frame_rect(x, y, w, h, th->line);
    for (k = 0; k < 96; k += 32)               /* the ramps' bounds */
        rect(x + 1 + k * (w - 3) / 95, y + 1, 1, h - 2, mixc(th->bg, th->line, 128));
    for (k = 0; k < 96; k++) {
        int32_t cx = x + 1 + k * (w - 3) / 95, lv = ym_env_level((uint8_t)sh, (uint32_t)k);
        int32_t cy = y + h - 3 - lv * (h - 6) / 31;
        if (k)
            cv_line(px, py, cx, cy, col);
        px = cx;
        py = cy;
    }
    if (mark >= 0) {
        int32_t mx = x + 1 + mark * (w - 3) / 95;
        rect(mx, y + 1, 1, h - 2, th->play);
    }
}

/* the four bits of R13: C(ontinue) A(ttack) ALT(ernate) H(old), lit when set */
static void shape_bits(int32_t x, int32_t y, int shape)
{
    static const char *const N[4] = {"C", "A", "ALT", "H"};
    int i;
    shape &= 15;
    for (i = 0; i < 4; i++) {
        int on = shape >> (3 - i) & 1;
        int32_t w = text_w(&FONT_XS, N[i]) + 4;
        rect(x, y, w, 12, on ? th->acc : th->line);
        text(x + 2, y, &FONT_XS, N[i], on ? th->bg : th->dim);
        x += w + 2;
    }
}

static int mix_marker(void)                    /* the envelope's step on the graph, from the chip */
{
    const ym_t *c = &player.chip;
    int sh = ins_hw_shape(c->reg[13]), k;
    if (c->ehold_on)
        return 95;
    for (k = 0; k < 3; k++)
        if (ym_env_level((uint8_t)sh, (uint32_t)(k * 32 + c->epos)) == c->elevel)
            return k * 32 + c->epos;
    return c->epos;
}

static void mix_tick(void)                     /* once a frame: the roll moves, the peaks fall */
{
    int c;
    ui.roll_pos = (uint8_t)((ui.roll_pos + 1u) % ROLL_N);
    for (c = 0; c < NCH; c++) {
        const chan_t *k = &player.ch[c];
        ui.roll[c][ui.roll_pos] = (uint8_t)(k->level && k->note >= 1 && k->note <= NOTE_MAX ? k->note : 0);
        if (k->level >= ui.pk[c]) {
            ui.pk[c] = k->level;
            ui.pk_t[c] = ui.frame;
        } else if (ui.frame - ui.pk_t[c] > 30u && ui.frame % 3u == 0 && ui.pk[c])
            ui.pk[c]--;
    }
}

static void mix_input(void)
{
    int32_t d;
    int k;
    cursor_fix();
    for (k = 0; k < NCH; k++)
        if ((d = enc(EN_K1 + k)) != 0) {       /* K1..K3: mute A, B, C */
            player.mute ^= 1u << k;
            mute_send();
        }
    if ((d = enc(EN_K4)) != 0) {
        int c;
        for (c = 0; c < NCH; c++)
            ui.pk[c] = 0;
    }
    if ((d = enc(EN_ALGO)) != 0)
        ui.ch = clampi(ui.ch + (d > 0 ? 1 : -1), 0, NCH - 1);
    chan_mute_input();
}

static void mix_strip(int c, int32_t x, int32_t y)
{
    const chan_t *k = &player.ch[c];
    uint16_t cc = chan_col(c);
    int muted = muted_ch(c), lv = k->level, i;
    char b[24], *p;
    int32_t w = 78;
    rect(x + 1, y, w - 2, 62, th->panel);
    frame_rect(x + 1, y, w - 2, 62, c == ui.ch ? th->acc : th->line);
    rect(x + 2, y + 1, w - 4, 1, mixc(th->line, cc, 60 + lv * 12));
    text(x + 5, y + 3, &FONT_B, ch_name(c), muted ? th->dim : cc);
    note_name(k->level ? k->note : 0, b);
    text(x + 18, y + 3, &FONT_B, b, muted ? th->dim : th->hi);
    if (muted)
        text_r(x + w - 4, y + 3, &FONT_XS, solo_ch(c) ? "SOLO" : "MUTE", solo_ch(c) ? th->hi : th->rec);
    p = k->ins != INS_NONE ? app_h(b, k->ins, 2) : app_s(b, "--");
    app_s(p, " ");
    if (k->ins != INS_NONE && k->ins < MAX_INS)
        str_cpy(p + 1, song.ins[k->ins].name, 10);
    text(x + 5, y + 21, &FONT_XS, b, th->text);
    for (i = 0; i < 3; i++) {                  /* tone, noise, hardware envelope */
        static const char L[3] = {'T', 'N', 'H'};
        int on = i == 0 ? k->tone : i == 1 ? k->noise != 0 : k->vol == 16;
        char s[2] = {L[i], 0};
        rect(x + 5 + i * 14, y + 34, 12, 12, on ? (i == 2 ? th->acc : cc) : th->line);
        text(x + 8 + i * 14, y + 34, &FONT_XS, s, on ? th->bg : th->dim);
    }
    text(x + 50, y + 34, &FONT_XS, LINK_SHORT[k->link < NLINK ? k->link : 0], th->dim);
    for (i = 0; i < 15; i++)                   /* the level: 15 steps, the peak hold a mark */
        rect(x + 5 + i * 4, y + 49, 3, 7, i < lv ? (i >= 12 ? th->rec : muted ? th->dim : cc) : th->line);
    if (ui.pk[c])
        rect(x + 5 + (ui.pk[c] - 1) * 4, y + 57, 3, 2, th->hi);
}

static void mix_draw(void)
{
    const ym_t *ym = &player.chip;
    int c, i;
    char b[32];
    /* the title bar over copper */
    if (band_has(24, 14)) {
        char *p;
        copper(24, 14, ui.frame * 2u + 20u);
        text_sh(4, 25, &FONT_XS, "MIXER", th->hi);
        p = app_s(b, clock_name(song.clock));
        p = app_s(p, " ");
        app_s(p, song.stereo == YM_STEREO_ABC ? "ABC" : song.stereo == YM_STEREO_ACB ? "ACB" : "MONO");
        text_r(236, 25, &FONT_XS, b, th->text);
    }
    for (c = 0; c < NCH; c++)
        if (band_has(40, 62))
            mix_strip(c, c * 80, 40);
    /* the noise and the hardware envelope */
    if (band_has(108, 30)) {
        int nz = ym->reg[6] & 31, used = ((ym->reg[8] | ym->reg[9] | ym->reg[10]) & 16) != 0;
        char *p;
        rect(0, 108, 118, 30, th->panel);
        text(4, 108, &FONT_XS, "NOISE", th->dim);
        p = app_h(app_s(b, "R6="), (uint32_t)nz, 2);
        text(40, 108, &FONT_XS, b, th->text);
        meter(4, 122, 108, 4, 31 - nz, 31, th->acc);
        p = app_h(app_s(b, "MIX R7="), ym->reg[7], 2);
        text(4, 126, &FONT_XS, b, th->dim);
        (void)p;
        rect(120, 108, 120, 30, th->panel);
        env_graph(122, 109, 66, 28, ym->reg[13], used ? mix_marker() : -1, used ? th->acc : th->dim);
        text(192, 108, &FONT_XS, "ENV", used ? th->acc : th->dim);
        app_h(app_s(b, "R13="), ym->reg[13] & 15u, 1);
        text(192, 118, &FONT_XS, b, th->text);
        app_h(app_s(b, "P"), (uint32_t)(ym->reg[11] | ym->reg[12] << 8), 4);
        text(192, 128, &FONT_XS, b, th->dim);
    }
    /* R0..R13 */
    if (band_has(140, 26)) {
        for (i = 0; i < 14; i++) {
            int32_t x = 4 + (i % 7) * 34, y = 141 + (i / 7) * 12;
            char *p = app_h(app_s(b, "R"), (uint32_t)i, 1);
            text(x, y, &FONT_XS, b, th->dim);
            p = app_h(b, ym->reg[i], 2);
            text(x + 14, y, &FONT_XS, b, ym->reg[i] ? th->text : th->dim);
            (void)p;
        }
    }
    /* the scopes */
    for (c = 0; c < NCH; c++) {
        int32_t x = c * 80 + 1, y = 166, s;
        uint16_t cc = chan_col(c);
        int muted = muted_ch(c);
        if (!band_has(y, 32))
            continue;
        rect(x, y, 78, 32, mixc(th->bg, cc, player.ch[c].level * 3));
        frame_rect(x, y, 78, 32, muted ? th->line : mixc(th->line, cc, 128));
        for (s = 0; s < 76; s++) {
            int a = ym->scope[c][(ym->scope_pos + (uint32_t)(s * YM_SCOPE / 76)) % YM_SCOPE];
            int b2 = ym->scope[c][(ym->scope_pos + (uint32_t)((s + 1) * YM_SCOPE / 76)) % YM_SCOPE];
            int ya = y + 29 - a * 26 / 127, yb = y + 29 - b2 * 26 / 127;
            cv_line(x + 1 + s, clampi(ya, y + 1, y + 30), x + 2 + s, clampi(yb, y + 1, y + 30), muted ? th->dim : cc);
        }
    }
    /* the piano roll: the last four seconds, a lane a channel */
    if (band_has(200, 24)) {
        int k;
        rect(0, 200, 240, 23, th->panel);
        for (c = 0; c < NCH; c++)
            rect(0, 200 + c * 8, 240, 1, mixc(th->panel, th->line, 160));
        for (k = 0; k < ROLL_N; k++) {
            int col = (ui.roll_pos + 1 + k) % ROLL_N;
            for (c = 0; c < NCH; c++) {
                int n = ui.roll[c][col];
                if (n) {
                    int32_t y = 200 + c * 8 + 6 - clampi((n - 25) * 6 / 60, 0, 6);
                    rect(k * 2, y, 2, 2, chan_col(c));
                }
            }
        }
    }
    {
        char a[10], bb[10], cc[10];
        app_s(app_s(a, "MUTE A "), muted_ch(0) ? "ON" : "");
        app_s(app_s(bb, "MUTE B "), muted_ch(1) ? "ON" : "");
        app_s(app_s(cc, "MUTE C "), muted_ch(2) ? "ON" : "");
        footer(a, bb, cc, "PEAK RST");
    }
}
