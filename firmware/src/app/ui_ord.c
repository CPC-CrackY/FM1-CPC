/* SPDX-License-Identifier: GPL-3.0-only */
/* FM1-CPC-Tracker: the ORDERS view (SEQ) and the SONG view (SEQ again), included by ui.c after
 * ui_views.c.
 *
 * ORDERS: the song's positions: which pattern, how many rows of it play, each channel's transposition,
 * the loop point, and the three tracks of the pattern (the numbers can be set so that patterns share
 * tracks, as in Arkos Tracker). SONG: the title, the timing, the chip, the memory, and the YM6 export. */

/* ---------------------------------------------------------------- orders --- */
#define OR_ROWS 12
#define OR_Y 48
enum { OC_PAT, OC_HGT, OC_TA, OC_TB, OC_TC, OC_KA, OC_KB, OC_KC, NOC };
static const int16_t OR_X[NOC] = {34, 56, 80, 104, 128, 170, 194, 218};
static const int8_t OR_W[NOC] = {12, 18, 18, 18, 18, 18, 18, 18};

static void ord_fix(void)
{
    ui.o_ord = clampi(ui.o_ord, 0, song.nord - 1);
    ui.o_col = clampi(ui.o_col, 0, NOC - 1);
}

static void ord_text(int i, int col, char *b)
{
    const pos_t *p = &song.ord[i];
    switch (col) {
    case OC_PAT: hex2(b, p->pat); break;
    case OC_HGT: dec3(b, song_pos_height(&song, i)); break;
    case OC_TA:
    case OC_TB:
    case OC_TC: {
        int v = p->transpose[col - OC_TA];
        b[0] = v < 0 ? '-' : '+';
        app_d(b + 1, v < 0 ? -v : v, 2);
        break;
    }
    default: dec3(b, song.pat[p->pat].trk[col - OC_KA]); break;
    }
}

/* a new position after o_ord, playing pattern np, with the height and transposes of the one it follows */
static int ord_add(int np)
{
    int at = ui.o_ord + 1, rc;
    pos_t from = song.ord[ui.o_ord];
    lock();
    rc = song_pos_insert(&song, at);
    if (rc == 0) {
        song.ord[at] = from;
        song.ord[at].pat = (uint8_t)np;
        song.ord[at].marker = 0;
    }
    unlock();
    if (rc)
        return rc;
    ui.o_ord = at;
    ui.dirty = 1;
    return 0;
}

static void ord_value(int32_t d)
{
    pos_t *p = &song.ord[ui.o_ord];
    int col = ui.o_col;
    if (col == OC_PAT) {
        p->pat = (uint8_t)clampi(p->pat + d, 0, MAX_PAT - 1);
    } else if (col == OC_HGT) {
        int h = clampi(song_pos_height(&song, ui.o_ord) + (int)d, 1, MAX_ROWS);
        if (h > song.rows) {
            ui_say("ROWS", "RAISE THEM IN SONG VIEW");
            h = song.rows;
        }
        p->height = (uint8_t)(h == song.rows ? 0 : h);
    } else if (col <= OC_TC) {
        p->transpose[col - OC_TA] = (int8_t)clampi(p->transpose[col - OC_TA] + d, -64, 63);
    } else {
        song.pat[p->pat].trk[col - OC_KA] = (uint16_t)clampi(song.pat[p->pat].trk[col - OC_KA] + d, 0, MAX_TRK - 1);
        undo_forget();                         /* the saved cells belonged to the track that was there */
    }
    ui.dirty = 1;
}

static void ord_input(void)
{
    int32_t d;
    ord_fix();
    if ((d = enc(EN_SELECT)) != 0)
        ui.o_ord = clampi(ui.o_ord + d, 0, song.nord - 1);
    if ((d = enc(EN_ALGO)) != 0)
        ui.o_col = clampi(ui.o_col + (d > 0 ? 1 : -1), 0, NOC - 1);
    if ((d = enc(EN_K1)) != 0)
        ord_value(d);
    if ((d = enc(EN_K2)) != 0) {
        song.ord[ui.o_ord].pat = (uint8_t)clampi(song.ord[ui.o_ord].pat + d, 0, MAX_PAT - 1);
        ui.dirty = 1;
    }
    if ((d = enc(EN_K3)) != 0) {               /* the song's length: positions added or taken off the end */
        if (d > 0) {
            lock();
            if (song_pos_insert(&song, song.nord) == 0)
                ui.dirty = 1;
            unlock();
        } else if (song.nord > 1) {
            lock();
            song_pos_delete(&song, song.nord - 1);
            unlock();
            ui.dirty = 1;
        }
        ord_fix();
    }
    if ((d = enc(EN_K4)) != 0) {
        song.loop = (uint16_t)clampi(song.loop + d, 0, song.nord - 1);
        ui.dirty = 1;
    }
    if (pressed(B_ENV)) {                      /* a new, empty pattern after this position */
        int np = song_pat_free(&song);
        if (np < 0)
            ui_say("NO FREE PATTERN", "");
        else if (ord_add(np))
            ui_say("SONG FULL", "256 POSITIONS");
        else
            ui_say("NEW POSITION", "EMPTY PATTERN");
    }
    if (released(B_LFO) && !ui.hold_done[B_LFO]) {   /* a copy of this position, with its own tracks */
        int np = song_pat_free(&song), rc = np < 0 ? -2 : 0;
        if (rc == 0) {
            lock();
            rc = song_pat_copy(&song, song.ord[ui.o_ord].pat, np);
            unlock();
        }
        if (rc == 0 && ord_add(np))
            rc = -3;
        ui_say(rc == 0 ? "DUPLICATED" : rc == -2 ? "NO FREE PATTERN" : rc == -3 ? "SONG FULL" : "NO ROOM",
               rc == 0 ? "OWN TRACKS" : "");
    }
    if (hold_once(B_LFO, 700u)) {              /* take this position off the list (its pattern stays) */
        int rc;
        lock();
        rc = song_pos_delete(&song, ui.o_ord);
        unlock();
        ord_fix();
        if (rc == 0)
            ui.dirty = 1;
        ui_say(rc == 0 ? "POSITION DELETED" : "LAST POSITION", "");
    }
    if (released(B_FX) && !ui.hold_done[B_FX]) {     /* this position plays a new, empty pattern */
        int np = song_pat_free(&song);
        if (np < 0) {
            ui_say("NO FREE PATTERN", "");
        } else {
            song.ord[ui.o_ord].pat = (uint8_t)np;
            ui.dirty = 1;
            ui_say("NEW PATTERN", "");
        }
    }
    if (hold_once(B_FX, 1000u)) {              /* tracks of its own (the one under the cursor, or all three) */
        int ch, p = song.ord[ui.o_ord].pat;
        if (ui.o_col >= OC_KA)
            pat_unique(p, ui.o_col - OC_KA);
        else
            for (ch = 0; ch < NCH; ch++)
                pat_unique(p, ch);
    }
    if (released(B_SEL) && !ui.hold_done[B_SEL]) {   /* edit it */
        ui.ord = ui.o_ord;
        ui.row = 0;
        go(V_PAT);
    }
    if (hold_once(B_SEL, 1000u)) {             /* a marker flag, to find the place again */
        song.ord[ui.o_ord].marker = (uint8_t)!song.ord[ui.o_ord].marker;
        ui.dirty = 1;
        ui_say(song.ord[ui.o_ord].marker ? "MARKER SET" : "MARKER OFF", "");
    }
}

static void ord_row(int i, int32_t y)
{
    const pos_t *p = &song.ord[i];
    int cur = i == ui.o_ord, playing = player.playing && player.ord == i, k;
    char b[8];
    if (cur)
        rect(0, y, 240, ROW_H, th->sel);
    if (playing)
        rect(0, y, 3, ROW_H, th->play);
    hex2(b, (uint32_t)i);
    text(4, y, &FONT_XS, b, playing ? th->play : cur ? th->hi : th->dim);
    if (i == song.loop) {                      /* the loop point */
        rect(17, y + 1, 7, 10, th->acc);
        text(18, y, &FONT_XS, "L", th->bg);
    }
    if (p->marker)
        text(25, y, &FONT_XS, "*", th->hi);
    for (k = 0; k < NOC; k++) {
        int hot = cur && k == ui.o_col, zero = 0;
        uint16_t c = cur ? th->hi : th->text;
        ord_text(i, k, b);
        if (k >= OC_TA && k <= OC_TC)
            zero = p->transpose[k - OC_TA] == 0;
        else if (k == OC_HGT)
            zero = p->height == 0;
        else if (k >= OC_KA && trk_users(song.pat[p->pat].trk[k - OC_KA]) > 1)
            c = th->acc;                       /* a track shared with another pattern */
        if (zero)
            c = cur ? th->text : th->dim;
        if (hot)
            rect(OR_X[k] - 2, y, OR_W[k] + 4, ROW_H, th->acc);
        text(OR_X[k], y, &FONT_XS, b, hot ? th->bg : c);
    }
}

static void ord_draw(void)
{
    int n = song.nord, first = ui.o_ord - OR_ROWS / 2 + 1, i, k;
    char b[48], *s;
    if (first > n - OR_ROWS)
        first = n - OR_ROWS;
    if (first < 0)
        first = 0;
    if (band_has(24, 24)) {                    /* the column heads */
        rect(0, 24, 240, 24, th->panel);
        text(4, 25, &FONT_XS, "POS", th->dim);
        text(34, 25, &FONT_XS, "PAT", th->dim);
        text(56, 25, &FONT_XS, "HGT", th->dim);
        text_c(113, 25, &FONT_XS, "TRANSPOSE", th->dim);
        text_c(203, 25, &FONT_XS, "TRACKS", th->dim);
        for (k = 0; k < 6; k++) {
            char a[2] = {(char)('A' + k % 3), 0};
            text(OR_X[OC_TA + k] + 6, 36, &FONT_XS, a, chan_col(k % 3));
        }
        rect(0, 47, 240, 1, th->line);
    }
    for (i = first; i < n && i < first + OR_ROWS; i++) {
        int32_t y = OR_Y + (i - first) * ROW_H;
        if (band_has(y, ROW_H))
            ord_row(i, y);
    }
    if (band_has(194, 28)) {
        const pos_t *p = &song.ord[ui.o_ord];
        s = app_s(b, "POS ");
        s = app_h(s, (uint32_t)ui.o_ord, 2);
        s = app_s(s, "/");
        s = app_h(s, (uint32_t)n, 2);
        s = app_s(s, " LOOP ");
        app_h(s, song.loop, 2);
        text(4, 194, &FONT_XS, b, th->text);
        if (ui.o_col >= OC_KA) {               /* who shares the track under the cursor */
            int t = song.pat[p->pat].trk[ui.o_col - OC_KA], u = trk_users(t);
            s = app_s(b, "TRACK ");
            s = app_i(s, t);
            s = app_s(s, " IN ");
            s = app_i(s, u);
            app_s(s, u == 1 ? " PAT" : " PATS");
        } else {
            s = app_s(b, "PAT ");
            s = app_h(s, p->pat, 2);
            s = app_s(s, " USED ");
            s = app_i(s, song_pat_used(&song, p->pat));
            app_s(s, song_pat_empty(&song, p->pat) ? "X EMPTY" : "X");
        }
        text_r(236, 194, &FONT_XS, b, th->dim);
        text_c(120, 208, &FONT_XS, "SEL EDIT  ENV NEW  LFO DUP/DEL  FX NEW", th->dim);
    }
    footer("VALUE", "PATTERN", "SONG LEN", "LOOP");
}

/* ------------------------------------------------------------------ song --- */
enum { SS_TITLE, SS_AUTHOR, SS_TEMPO, SS_SPEED, SS_ROWS, SS_CLOCK, SS_REF, SS_STEREO, SS_BEAT, SS_BAR, SS_LOOP,
       SS_INS, SS_POOL, SS_TRACKS, SS_EXPORT, NSS };
static const char *const SS_NAME[NSS] = {"TITLE", "AUTHOR", "TEMPO", "SPEED", "ROWS", "PSG CLOCK", "REF A-4",
                                         "STEREO", "BEAT", "BAR", "LOOP TO", "INSTRUMENTS", "POOL ROWS",
                                         "TRACKS", "EXPORT YM6"};
static int ss_char;                            /* the title's or author's character the knob changes */
static uint8_t exp_wait, exp_busy;             /* EXPORT chosen while playing: waits for the stop; running */
static uint32_t exp_pct, exp_bytes, exp_t;

/* the export's poll (link.c): the percentage, and a frame so that the screen does not freeze */
void ui_export_progress(uint32_t done, uint32_t total)
{
    char b[16];
    exp_pct = total ? done / (total / 100u + 1u) : 0u;
    if (exp_pct > 99u)
        exp_pct = 99u;
    app_s(app_i(app_s(b, ""), (int)exp_pct), "%");
    ui_say("EXPORTING", b);
#ifndef OM_HOST
    fm1_wdt_feed();                            /* the export holds the main loop for seconds */
#endif
    draw_all();
}

static void export_run(void)
{
    uint32_t bytes = 0, frames = 0;
    int st;
    char b[24], *p;
    exp_busy = 1;
    st = link_export_prepare(&bytes, &frames);
    exp_busy = 0;
    if (st == 0) {
        exp_bytes = bytes;
        p = app_i(b, (int)((bytes + 1023u) / 1024u));
        p = app_s(p, "K ");
        p = app_i(p, (int)frames);
        app_s(p, " FRAMES");
        ui_say("YM6 READY", b);
    } else {
        exp_bytes = 0;
        ui_say(st == 3 ? "NO ROOM" : st == 4 ? "FLASH ERROR" : st == 5 ? "PLAYER BUSY" : "EXPORT FAILED",
               st == 3 ? "DELETE A SONG" : st == 6 ? "SONG TOO LONG?" : "");
    }
}

static void export_start(void)
{
    if (exp_busy)
        return;
    if (player.playing) {                      /* the export plays the song itself: stop first */
        player_post(PC_STOP, 0, 0, 0);
        exp_wait = 1;
        exp_t = plat_ms();
        ui_say("STOPPING", "");
        return;
    }
    export_run();
}

static void ss_value(int row, char *b)
{
    char *p = b;
    switch (row) {
    case SS_TEMPO: app_s(app_i(p, song.tempo), " HZ"); break;
    case SS_SPEED: app_i(p, song.speed); break;
    case SS_ROWS: app_i(p, song.rows); break;
    case SS_CLOCK: app_s(p, clock_name(song.clock)); break;
    case SS_REF: app_s(app_i(p, song.ref_hz), " HZ"); break;
    case SS_STEREO:
        app_s(p, song.stereo == YM_STEREO_ABC ? "ABC" : song.stereo == YM_STEREO_ACB ? "ACB" : "MONO");
        break;
    case SS_BEAT: song.hl[0] ? app_i(p, song.hl[0]) : app_s(p, "OFF"); break;
    case SS_BAR: song.hl[1] ? app_i(p, song.hl[1]) : app_s(p, "OFF"); break;
    case SS_LOOP: app_h(p, song.loop, 2); break;
    case SS_INS: {
        int i, n = 0;
        for (i = 1; i < MAX_INS; i++)
            n += !ins_is_blank(&song.ins[i]);
        p = app_s(app_i(p, n), "/");
        app_i(p, MAX_INS - 1);
        break;
    }
    case SS_POOL: app_i(app_s(app_i(p, song.pool_used), "/"), POOL_ROWS); break;
    case SS_TRACKS: {
        int i, n = 0;
        for (i = 0; i < MAX_TRK; i++)
            n += song.trk[i] != TRK_NONE;
        app_i(app_s(app_i(p, n), "/"), MAX_TRK);
        break;
    }
    case SS_EXPORT:
        if (exp_busy)
            app_s(app_i(p, (int)exp_pct), "%");
        else if (exp_wait)
            app_s(p, "STOPPING");
        else if (exp_bytes)
            app_s(app_i(p, (int)((exp_bytes + 1023u) / 1024u)), "K READY");
        else
            app_s(p, "SEL");
        break;
    default: break;
    }
}

static void ss_change(int row, int32_t d, int coarse)
{
    int v;
    switch (row) {
    case SS_TITLE: text_edit(song.title, TITLE_LEN, ss_char, d > 0 ? 1 : -1); return;
    case SS_AUTHOR: text_edit(song.author, TITLE_LEN, ss_char, d > 0 ? 1 : -1); return;
    case SS_TEMPO: song.tempo = (uint16_t)clampi(song.tempo + (int)d * (coarse ? 10 : 1), 1, 300); break;
    case SS_SPEED: song.speed = (uint8_t)clampi(song.speed + (int)d * (coarse ? 4 : 1), 1, 255); break;
    case SS_ROWS:
        v = clampi(song.rows + (int)d * (coarse ? 8 : 1), 1, MAX_ROWS);
        if (v != song.rows) {
            int rc;
            lock();
            rc = song_set_rows(&song, v);
            unlock();
            if (rc) {
                ui_say("NO ROOM", "FOR MORE ROWS");
                return;
            }
            undo_forget();
        }
        break;
    case SS_CLOCK:
        song.clock = (uint8_t)wrapi(song.clock + (d > 0 ? 1 : -1), NCLK);
        if (!player.playing)
            player_post(PC_RESET, 0, 0, 0);
        break;
    case SS_REF:
        song.ref_hz = (uint16_t)clampi(song.ref_hz + (int)d * (coarse ? 10 : 1), 300, 600);
        if (!player.playing)
            player_post(PC_RESET, 0, 0, 0);
        break;
    case SS_STEREO:
        song.stereo = (uint8_t)wrapi(song.stereo + (d > 0 ? 1 : -1), YM_NSTEREO);
        if (!player.playing)
            player_post(PC_RESET, 0, 0, 0);
        break;
    case SS_BEAT: song.hl[0] = (uint8_t)clampi(song.hl[0] + (int)d, 0, 32); break;
    case SS_BAR: song.hl[1] = (uint8_t)clampi(song.hl[1] + (int)d, 0, 64); break;
    case SS_LOOP: song.loop = (uint16_t)clampi(song.loop + (int)d, 0, song.nord - 1); break;
    default: return;
    }
    ui.dirty = 1;
}

static void song_view_input(void)
{
    int32_t d;
    if (exp_wait && !player.playing) {
        exp_wait = 0;
        export_run();
    } else if (exp_wait && plat_ms() - exp_t > 3000u) {
        exp_wait = 0;
        ui_say("PLAYER BUSY", "");
    }
    if ((d = enc(EN_SELECT)) != 0)
        ui.song_row = clampi(ui.song_row + d, 0, NSS - 1);
    if ((d = enc(EN_ALGO)) != 0 && ui.song_row <= SS_AUTHOR)
        ss_char = clampi(ss_char + (d > 0 ? 1 : -1), 0, TITLE_LEN - 2);
    if ((d = enc(EN_K1)) != 0)
        ss_change(ui.song_row, d, 0);
    if ((d = enc(EN_K2)) != 0)
        ss_change(ui.song_row, d, 1);
    if (pressed(B_SEL) && ui.song_row == SS_EXPORT)
        export_start();
}

static void song_view_draw(void)
{
    int i, first = list_first(NSS, ui.song_row, 13);
    for (i = first; i < NSS && i < first + 13; i++) {
        int y = 28 + (i - first) * 14, cur = i == ui.song_row;
        char b[48];
        if (!band_has(y, 14))
            continue;
        list_row_bg(y, cur);
        text(8, y + 1, &FONT_XS, SS_NAME[i], cur ? th->hi : th->text);
        if (i <= SS_AUTHOR) {                  /* the names run left to right, the character marked */
            const char *s = i == SS_TITLE ? song.title : song.author;
            text(56, y + 1, &FONT_XS, s, cur ? th->hi : th->acc);
            if (cur)
                rect(56 + ss_char * 6, y + 12, 6, 2, rainbow(ui.frame * 24u));
        } else {
            b[0] = 0;
            ss_value(i, b);
            text_r(234, y + 1, &FONT_XS, b, cur ? th->hi : th->acc);
        }
    }
    if (ui.song_row <= SS_AUTHOR)
        footer("CHAR", "", "", "ALGO POS");
    else if (ui.song_row == SS_EXPORT)
        footer("", "", "", "SEL RUN");
    else
        footer("VALUE", ui.song_row == SS_TEMPO || ui.song_row == SS_ROWS || ui.song_row == SS_REF ? "COARSE" : "", "", "");
}
