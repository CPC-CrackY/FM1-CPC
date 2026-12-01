/* SPDX-License-Identifier: GPL-3.0-only */
/* FM1-CPC-Tracker: the pattern view (HOME), included by ui.c.
 *
 *   ROW | A | B | C       a row number, then per channel the note, the instrument and one effect
 *
 * The three channels have a column each, in their colour. Above them a strip gives each channel's
 * track number (the pattern's tracks come from the song's pool and may be shared: a star), its
 * live level and its mute/solo mark; under it a line with the position, the pattern, its height and
 * the speed. Thirteen rows are shown, the cursor's in the middle (the rows of the positions around
 * it dimmed); the row playing glows. Below: the cursor cell's four effects, the instrument and the
 * order strip. */

#define PAT_X 16                               /* the row numbers' column */
#define COL_W 74                               /* a channel's column */
#define CELL_NOTE 2                            /* the fields' places in a column */
#define CELL_INS 22
#define CELL_FXT 36
#define CELL_FXV 42
#define CELL_END 60
#define PAT_STRIP_Y 24
#define PAT_SUB_Y 36
#define PAT_INFO_Y 205

static int pat_h(int o) { return song_pos_height(&song, clampi(o, 0, song.nord - 1)); }

/* the clipboard: a block of cells */
static struct {
    int rows, cols;
    cell_t c[MAX_ROWS][NCH];
} clip __attribute__((section(".pool")));

/* the position the view shows: the cursor's, or (following) the player's */
static int view_ord(void) { return player.playing && set.follow && player.ord < song.nord ? player.ord : ui.ord; }
static int view_row(void)
{
    int o = view_ord();
    return player.playing && set.follow && o == player.ord && player.row < pat_h(o) ? player.row : ui.row;
}

/* the cursor within the song: after edits elsewhere (an order, the rows) it may have been left outside */
static void cursor_fix(void)
{
    ui.ord = clampi(ui.ord, 0, song.nord - 1);
    ui.row = clampi(ui.row, 0, pat_h(ui.ord) - 1);
    ui.ch = clampi(ui.ch, 0, NCH - 1);
    ui.ins = (uint8_t)clampi(ui.ins, 1, MAX_INS - 1);
    if (ui.o_ord >= song.nord)
        ui.o_ord = song.nord - 1;
}

static void cursor_follow(void)
{
    if (player.playing && set.follow) {
        ui.ord = player.ord < song.nord ? player.ord : 0;
        ui.row = player.row < pat_h(ui.ord) ? player.row : 0;
    }
}

static void move_row(int d)
{
    int r = ui.row + d;
    while (r < 0) {                            /* past the top: the position before */
        if (ui.ord == 0) {
            r = 0;
            break;
        }
        ui.ord--;
        r += pat_h(ui.ord);
    }
    while (r >= pat_h(ui.ord)) {
        if (ui.ord + 1 >= song.nord) {
            r = pat_h(ui.ord) - 1;
            break;
        }
        r -= pat_h(ui.ord);
        ui.ord++;
    }
    ui.row = r;
}

/* where a row relative to a position lies: the position and row, 0 past the song's ends */
static int pat_locate(int o, int r, int *oo, int *rr)
{
    while (r < 0) {
        if (o == 0)
            return 0;
        o--;
        r += pat_h(o);
    }
    while (r >= pat_h(o)) {
        if (o + 1 >= song.nord)
            return 0;
        r -= pat_h(o);
        o++;
    }
    *oo = o;
    *rr = r;
    return 1;
}

static void blk_norm(int *r0, int *r1, int *c0, int *c1)
{
    *r0 = ui.b_r0 < ui.b_r1 ? ui.b_r0 : ui.b_r1;
    *r1 = ui.b_r0 < ui.b_r1 ? ui.b_r1 : ui.b_r0;
    *c0 = ui.b_c0 < ui.b_c1 ? ui.b_c0 : ui.b_c1;
    *c1 = ui.b_c0 < ui.b_c1 ? ui.b_c1 : ui.b_c0;
}

static void blk_copy(void)
{
    int r0, r1, c0, c1, r, c;
    blk_norm(&r0, &r1, &c0, &c1);
    clip.rows = r1 - r0 + 1;
    clip.cols = c1 - c0 + 1;
    for (c = c0; c <= c1; c++)
        for (r = r0; r <= r1; r++) {
            const cell_t *s = song_cell_ro(&song, cur_pat(), c, r);
            if (s)
                clip.c[r - r0][c - c0] = *s;
            else
                cell_blank(&clip.c[r - r0][c - c0]);
        }
}

static void blk_paste(void)
{
    int r, c, h = pat_h(ui.ord);
    if (!clip.rows) {
        ui_say("CLIPBOARD EMPTY", "SEL: COPY");
        return;
    }
    for (c = 0; c < clip.cols && ui.ch + c < NCH; c++)
        for (r = 0; r < clip.rows && ui.row + r < h; r++) {
            cell_t *d;
            if (cell_is_blank(&clip.c[r][c]) && !song_cell_ro(&song, cur_pat(), ui.ch + c, ui.row + r))
                continue;                      /* blank onto nothing: no track needed */
            d = edit_cell(cur_pat(), ui.ch + c, ui.row + r);
            if (!d)
                return;
            *d = clip.c[r][c];
        }
    ui_say("PASTED", "");
}

static void blk_clear(void)
{
    int r0, r1, c0, c1, r, c;
    blk_norm(&r0, &r1, &c0, &c1);
    for (c = c0; c <= c1; c++) {
        int marked = 0;
        for (r = r0; r <= r1; r++) {
            cell_t *d = song_cell(&song, cur_pat(), c, r);
            if (d) {
                if (!marked)
                    undo_mark(cur_pat(), c);
                marked = 1;
                cell_blank(d);
                ui.dirty = 1;
            }
        }
    }
    ui.blk = 0;
}

static void blk_transpose(int d)
{
    int r0, r1, c0, c1, r, c;
    blk_norm(&r0, &r1, &c0, &c1);
    for (c = c0; c <= c1; c++)
        for (r = r0; r <= r1; r++) {
            cell_t *x = song_cell(&song, cur_pat(), c, r);
            if (x && x->note >= 1 && x->note <= NOTE_MAX) {
                undo_mark(cur_pat(), c);
                x->note = (uint8_t)clampi(x->note + d, 1, NOTE_MAX);
                ui.dirty = 1;
            }
        }
}

/* the patterns sharing a track (0: it is nobody's) */
static int trk_users(int t)
{
    int p, ch, n = 0;
    for (p = 0; p < MAX_PAT; p++)
        for (ch = 0; ch < NCH; ch++)
            n += song.pat[p].trk[ch] == t;
    return n;
}

static void pat_unique(int p, int ch)
{
    if (trk_users(song.pat[p].trk[ch]) < 2) {
        ui_say("TRACK IS UNIQUE", "");
        return;
    }
    lock();
    if (song_pat_unlink(&song, p, ch) < 0) {
        unlock();
        ui_say("SONG FULL", "NO ROOM FOR A COPY");
        return;
    }
    unlock();
    undo_forget();
    ui.dirty = 1;
    ui_say("MADE UNIQUE", ch_name(ch));
}

static int muted_ch(int ch) { return (int)(player.mute >> ch & 1u); }
static int solo_ch(int ch)
{
    uint32_t all = (1u << NCH) - 1u;
    return player.mute == (all & ~(1u << ch));
}

/* LFO: the cursor's channel muted (tap) or soloed (held); again to undo */
static void chan_mute_input(void)
{
    if (hold_once(B_LFO, 600u)) {
        uint32_t me = 1u << ui.ch, all = (1u << NCH) - 1u;
        player.mute = (player.mute == (all & ~me)) ? 0u : (all & ~me);
        mute_send();
        ui_say(player.mute ? "SOLO" : "ALL ON", ch_name(ui.ch));
    } else if (released(B_LFO) && !ui.hold_done[B_LFO]) {
        player.mute ^= 1u << ui.ch;
        mute_send();
    }
}

/* a note from the keys (or MIDI): sound it on the cursor's channel; in edit mode also write it */
static void pat_key(int note)
{
    int ch = ui.ch, ins = ui.ins;
    jam_on(ch, note, ins);
    ui.last_note = (uint8_t)note;
    ui.field = 0;
    if (!ui.edit)
        return;
    if (player.playing) {                      /* live: quantised to the nearest row */
        int o = player.ord, r = player.row;
        if (player.tick * 2u >= player.speed && ++r >= pat_h(o)) {
            r = 0;
            o = o + 1 < song.nord ? o + 1 : song.loop;
        }
        {
            cell_t *c = edit_cell(song.ord[o].pat, ch, r);
            if (c) {
                c->note = (uint8_t)note;
                c->ins = (uint8_t)ins;
            }
        }
        return;
    }
    {
        cell_t *c = edit_cell(cur_pat(), ch, ui.row);
        if (c) {
            c->note = (uint8_t)note;
            c->ins = (uint8_t)ins;
        }
        move_row(set.step);
    }
}

static uint8_t last_fx = FX_VOL;               /* the effect a knob starts a blank slot with */

static void pat_knob(int k, int32_t d)
{
    int ch = ui.ch, s = ui.fxslot;
    cell_t *c;
    if (ui.blk && k == 0) {
        blk_transpose(d);
        return;
    }
    c = edit_cell(cur_pat(), ch, ui.row);
    if (!c)
        return;
    ui.field = (uint8_t)k;
    switch (k) {
    case 0:                                    /* the note: semitones (from the last one, on an empty cell) */
        if (c->note < 1 || c->note > NOTE_MAX) {
            c->note = ui.last_note;
            if (c->ins == INS_NONE)
                c->ins = ui.ins;
        } else {
            c->note = (uint8_t)clampi(c->note + d, 1, NOTE_MAX);
        }
        ui.last_note = c->note;
        jam_preview(ch, c->note, c->ins == INS_NONE ? ui.ins : c->ins);
        break;
    case 1: {                                  /* the instrument; below 01: none */
        int v = c->ins == INS_NONE ? 0 : c->ins;
        v = clampi(v + d, 0, MAX_INS - 1);
        c->ins = (uint8_t)(v < 1 ? INS_NONE : v);
        if (v >= 1)
            ui.ins = (uint8_t)v;
        break;
    }
    case 2: {                                  /* the effect's type: the list, with "none" between its ends */
        int t = fx_type(c->fx[s]), i, n = d < 0 ? -d : d;
        const char *nm;
        for (i = 0; i < n; i++)
            t = fx_next(t, d < 0 ? -1 : 1);
        c->fx[s] = t == FX_NONE ? 0u : fx_make(t, clampi(fx_value(c->fx[s]), 0, fx_max(t)));
        if (t != FX_NONE)
            last_fx = (uint8_t)t;
        nm = fx_name(t);
        ui_say(t == FX_NONE ? "FX: NONE" : "FX", nm ? nm : "");
        break;
    }
    default: {                                 /* its value; a blank slot starts with the last type */
        int t = fx_type(c->fx[s]), v;
        if (t == FX_NONE)
            t = last_fx;
        v = clampi(fx_value(c->fx[s]) + d, 0, fx_max(t));
        c->fx[s] = fx_make(t, v);
        break;
    }
    }
}

static void pat_input(void)
{
    int32_t d;
    int k;
    cursor_fix();
    cursor_follow();
    if ((d = enc(EN_SELECT)) != 0) {
        if (held(B_SEL)) {
            if (!ui.marking) {
                ui.marking = ui.blk = 1;
                ui.b_r0 = ui.b_r1 = ui.row;
                ui.b_c0 = ui.b_c1 = ui.ch;
            }
            ui.hold_done[B_SEL] = 1;
            ui.row = clampi(ui.row + (d > 0 ? 1 : -1), 0, pat_h(ui.ord) - 1);
            ui.b_r1 = ui.row;
        } else {
            if (player.playing && set.follow)
                player_post(PC_PLAY, (uint16_t)ui.ord, (uint8_t)clampi(ui.row + d, 0, pat_h(ui.ord) - 1), 0);
            move_row(d);
        }
    }
    if ((d = enc(EN_ALGO)) != 0) {
        int prev = ui.ch;
        ui.ch = clampi(ui.ch + (d > 0 ? 1 : -1), 0, NCH - 1);
        if (held(B_SEL)) {
            if (!ui.marking) {
                ui.marking = ui.blk = 1;
                ui.b_r0 = ui.b_r1 = ui.row;
                ui.b_c0 = prev;
            }
            ui.hold_done[B_SEL] = 1;
            ui.b_c1 = ui.ch;
        }
    }
    for (k = 0; k < 4; k++)
        if ((d = enc(EN_K1 + k)) != 0)
            pat_knob(k, d);
    /* FX: the effect slot the column shows (tap); the cursor's track made its own (held) */
    if (hold_once(B_FX, 1000u))
        pat_unique(cur_pat(), ui.ch);
    else if (released(B_FX) && !ui.hold_done[B_FX]) {
        char b[8];
        ui.fxslot = (uint8_t)((ui.fxslot + 1) % FX_SLOTS);
        app_i(app_s(b, "SLOT "), ui.fxslot + 1);
        ui_say("EFFECT", b);
    }
    if (pressed(B_ENV)) {
        if (ui.blk) {
            blk_clear();
            ui_say("BLOCK CLEARED", "");
        } else {
            cell_t *c = edit_cell(cur_pat(), ui.ch, ui.row);
            if (c) {
                if (c->note == NOTE_RST)
                    cell_blank(c);
                else
                    c->note = NOTE_RST;
                ui.field = 0;
                move_row(set.step);
            }
        }
    }
    /* LFO: mute (tap) / solo (held) */
    chan_mute_input();
    /* SEL: the block */
    if (released(B_SEL)) {
        if (ui.marking) {
            ui.marking = 0;                    /* the block stays marked */
        } else if (!ui.hold_done[B_SEL]) {
            if (!ui.blk) {                     /* nothing marked: the cursor's track */
                ui.b_r0 = 0;
                ui.b_r1 = pat_h(ui.ord) - 1;
                ui.b_c0 = ui.b_c1 = ui.ch;
            }
            blk_copy();
            ui.blk = 0;
            ui_say("COPIED", ui.b_c0 == ui.b_c1 && ui.b_r1 - ui.b_r0 + 1 == pat_h(ui.ord) ? "THE TRACK" : "THE BLOCK");
        }
    } else if (!ui.marking && hold_once(B_SEL, 1000u)) {
        blk_paste();
    }
}

/* ------------------------------------------------------------- drawing --- */
static void fx_text(uint16_t fx, char *b)      /* "v00F", or "...." */
{
    int t = fx_type(fx);
    if (!fx || t == FX_NONE) {
        b[0] = b[1] = b[2] = b[3] = '.';
        b[4] = 0;
        return;
    }
    b[0] = fx_letter(t);
    app_h(b + 1, (uint32_t)fx_value(fx), 3);
}

static void ins_text(const cell_t *c, char *b)  /* "0A" or ".." */
{
    if (c && c->ins != INS_NONE)
        hex2(b, c->ins);
    else
        b[0] = b[1] = '.', b[2] = 0;
}

static void pat_strip(int32_t x, int ch)
{
    uint16_t cc = chan_col(ch);
    int lv = player.ch[ch].level, shared, t = song.pat[song.ord[view_ord()].pat].trk[ch];
    char b[8], *p;
    if (!band_has(PAT_STRIP_Y, 12))
        return;
    shared = trk_users(t) > 1;
    rect(x, PAT_STRIP_Y, COL_W - 2, 12, th->panel);
    rect(x, PAT_STRIP_Y, COL_W - 2, 1, muted_ch(ch) ? th->line : mixc(th->line, cc, 80 + lv * 11));   /* lit as it plays */
    text(x + 2, PAT_STRIP_Y, &FONT_XS, ch_name(ch), muted_ch(ch) ? th->dim : (lv > 10 ? th->hi : cc));
    p = app_d(app_s(b, "T"), t, 3);
    if (shared)
        app_s(p, "*");
    text(x + 10, PAT_STRIP_Y, &FONT_XS, b, shared ? th->hi : th->dim);
    meter(x + 44, PAT_STRIP_Y + 4, 20, 4, lv, 15, lv > 12 ? th->rec : cc);
    if (solo_ch(ch))
        text(x + COL_W - 10, PAT_STRIP_Y, &FONT_XS, "S", th->hi);
    else if (muted_ch(ch))
        text(x + COL_W - 10, PAT_STRIP_Y, &FONT_XS, "M", th->rec);
}

static void pat_sub(int o)
{
    char b[48], *p;
    if (!band_has(PAT_SUB_Y, 12))
        return;
    rect(0, PAT_SUB_Y, 240, 12, mixc(th->bg, th->panel, 160));
    p = app_s(b, "ORD ");
    p = app_h(p, (uint32_t)o, 2);
    p = app_s(p, "/");
    p = app_h(p, (uint32_t)(song.nord - 1), 2);
    p = app_s(p, " PAT ");
    p = app_h(p, song.ord[o].pat, 2);
    p = app_s(p, " H");
    p = app_i(p, pat_h(o));
    p = app_s(p, " SPD ");
    p = app_i(p, player.playing ? player.speed : song.speed);
    p = app_s(p, " ");
    p = app_i(p, song.tempo);
    app_s(p, "HZ");
    text(2, PAT_SUB_Y, &FONT_XS, b, th->text);
    if (song.ord[o].marker)
        text_r(238, PAT_SUB_Y, &FONT_XS, "MARK", th->acc);
    else if (o == song.loop)
        text_r(238, PAT_SUB_Y, &FONT_XS, "LOOP", th->acc);
}

static void pat_cell_draw(int32_t x, int32_t y, const cell_t *c, int ch, int dimmed, int cursor_cell, uint16_t bg)
{
    char n[4], in[3], fx[5];
    uint16_t cc = chan_col(ch), nc_ = c && c->note ? cc : th->dim, ic = c && c->ins != INS_NONE ? th->acc : th->dim;
    uint16_t fc = c && c->fx[ui.fxslot] ? th->hi : th->dim;
    int s;
    note_name(c ? c->note : 0, n);
    if (c && c->note == NOTE_RST)
        nc_ = th->text;
    ins_text(c, in);
    fx_text(c ? c->fx[ui.fxslot] : 0, fx);
    if (dimmed) {
        nc_ = mixc(nc_, bg, 150);
        ic = mixc(ic, bg, 150);
        fc = mixc(fc, bg, 150);
    }
    if (cursor_cell) {                         /* the field the knobs touched last stands out */
        static const int FX0[4] = {CELL_NOTE, CELL_INS, CELL_FXT, CELL_FXV};
        static const int FW[4] = {18, 12, 6, 18};
        rect(x + FX0[ui.field & 3u] - 1, y, FW[ui.field & 3u] + 2, ROW_H, mixc(th->sel, th->acc, 90));
    }
    text(x + CELL_NOTE, y, &FONT_XS, n, nc_);
    text(x + CELL_INS, y, &FONT_XS, in, ic);
    text(x + CELL_FXT, y, &FONT_XS, fx, fc);
    if (c)
        for (s = 0; s < FX_SLOTS; s++)         /* the other effects the cell has */
            if (c->fx[s])
                rect(x + CELL_END + 2 + s * 3, y + 5, 2, 2, s == ui.fxslot ? th->hi : mixc(th->dim, th->hi, 100));
}

static void pat_draw(void)
{
    int o = view_ord(), cr = view_row(), i, j;
    int r0 = cr - NROWS_VIS / 2;
    int32_t x0[NCH];
    for (j = 0; j < NCH; j++) {
        x0[j] = PAT_X + j * COL_W;
        pat_strip(x0[j], j);
    }
    pat_sub(o);
    for (j = 0; j < NCH; j++)                  /* the columns, each faintly in its colour */
        rect(x0[j], ROWS_Y, COL_W - 2, NROWS_VIS * ROW_H, mixc(th->bg, chan_col(j), 14));
    for (i = 0; i < NROWS_VIS; i++) {
        int oo, rr, y = ROWS_Y + i * ROW_H, here;
        uint16_t rowbg = th->bg;
        char b[4];
        if (!band_has(y, ROW_H) || !pat_locate(o, r0 + i, &oo, &rr))
            continue;
        here = oo == o;
        if (song.hl[1] && rr % song.hl[1] == 0)
            rowbg = mixc(th->bg, th->line, 200);
        else if (song.hl[0] && rr % song.hl[0] == 0)
            rowbg = mixc(th->bg, th->line, 110);
        if (here && rr == cr)
            rowbg = player.playing && set.follow ? mixc(th->sel, th->play, 50) : th->sel;
        if (rowbg != th->bg)
            rect(0, y, 240, ROW_H, rowbg);
        if (rr == 0)                           /* a position's first row: a rule above it */
            rect(0, y, 240, 1, th->line);
        if (player.playing && player.ord == oo && player.row == rr) {   /* the play position bar */
            rect(0, y, 240, ROW_H, mixc(rowbg, th->play, 60));
            rect(0, y, 3, ROW_H, th->play);
        }
        hex2(b, (uint32_t)rr);
        text(3, y, &FONT_XS, b, here && rr == cr ? th->hi : (song.hl[0] && rr % song.hl[0] == 0) ? th->text : th->dim);
        for (j = 0; j < NCH; j++) {
            const cell_t *c = song_cell_ro(&song, song.ord[oo].pat, j, rr);
            if (here && ui.blk) {
                int br0, br1, bc0, bc1;
                blk_norm(&br0, &br1, &bc0, &bc1);
                if (rr >= br0 && rr <= br1 && j >= bc0 && j <= bc1)
                    rect(x0[j], y, COL_W - 2, ROW_H, mixc(rowbg, th->acc, 90));
            }
            pat_cell_draw(x0[j], y, c, j, !here, here && rr == cr && j == ui.ch && !player.playing, rowbg);
        }
    }
    {   /* the cursor: a box whose colour runs round the wheel */
        int32_t y = ROWS_Y + (NROWS_VIS / 2) * ROW_H;
        if (o == ui.ord)
            frame_rect(x0[ui.ch], y - 1, COL_W - 2, ROW_H + 2, rainbow(ui.frame * 24u));
    }
    if (ui.edit) {                             /* the edit mode's frame */
        uint16_t rc = mixc(th->rec, th->bg, player.playing ? (int32_t)(ui.frame % 16u) * 8 : 0);
        frame_rect(0, ROWS_Y - 1, 240, NROWS_VIS * ROW_H + 2, rc);
    }
    if (band_has(PAT_INFO_Y - 1, 20)) {        /* the octave and instrument, the cell's effects */
        char b[32];
        const ins_t *in = &song.ins[ui.ins];
        const cell_t *c = song_cell_ro(&song, cur_pat(), ui.ch, ui.row);
        int32_t x;
        int s;
        rect(0, PAT_INFO_Y - 1, 240, 19, th->panel);
        b[0] = 'O', b[1] = (char)('0' + set.oct), b[2] = 0;
        x = text(3, PAT_INFO_Y, &FONT_XS, b, th->acc) + 5;
        hex2(b, ui.ins);
        x = text(x, PAT_INFO_Y, &FONT_XS, b, th->hi) + 4;
        {
            char nm[9];
            str_cpy(nm, in->name[0] ? in->name : "(EMPTY)", sizeof nm);
            text(x, PAT_INFO_Y, &FONT_XS, nm, th->text);
        }
        for (s = 0; s < FX_SLOTS; s++) {       /* the four effects; the slot FX shows is lit */
            char f[5];
            fx_text(c ? c->fx[s] : 0, f);
            text(86 + s * 29, PAT_INFO_Y, &FONT_XS, f, s == ui.fxslot ? th->hi : c && c->fx[s] ? th->text : th->dim);
        }
        if (ui.edit)
            text_r(238, PAT_INFO_Y, &FONT_XS, player.playing ? "REC" : "EDT", th->rec);
        else if (set.step != 1) {
            app_i(app_s(b, "S"), set.step);
            text_r(238, PAT_INFO_Y, &FONT_XS, b, th->dim);
        }
    }
    if (band_has(218, 6)) {                    /* the order strip */
        int p, w = song.nord > 0 ? 236 / (song.nord > 59 ? 59 : song.nord) : 4;
        int first = o > 58 ? o - 58 : 0;
        if (w > 16)
            w = 16;
        for (p = first; p < song.nord && (p - first) * w < 236; p++) {
            uint16_t c = p == o ? th->hi : p == song.loop ? th->acc : th->line;
            rect(2 + (p - first) * w, 219, w - 1, 3, c);
        }
    }
    {   /* the footer: the knobs */
        const cell_t *c = song_cell_ro(&song, cur_pat(), ui.ch, ui.row);
        char n[4], in[3], a[12], b[12], d[12], e[12];
        int t;
        if (ui.blk) {
            footer("TRANSP", "ENV:CLR", "SEL:COPY", "");
            return;
        }
        note_name(c ? c->note : 0, n);
        ins_text(c, in);
        app_s(app_s(a, "NOTE "), n);
        app_s(app_s(b, "INS "), in);
        t = c ? fx_type(c->fx[ui.fxslot]) : FX_NONE;
        if (t != FX_NONE && fx_brief(t))
            app_s(d, fx_brief(t));
        else
            app_i(app_s(d, "FX"), ui.fxslot + 1);
        if (t != FX_NONE)
            app_h(app_s(e, "VAL "), (uint32_t)fx_value(c->fx[ui.fxslot]), 3);
        else
            app_s(e, "VAL --");
        footer(a, b, d, e);
    }
}
