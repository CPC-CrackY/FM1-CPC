/* SPDX-License-Identifier: GPL-3.0-only */
/* FM1-CPC-Tracker: the INSTRUMENT editor (EDIT), included by ui.c after ui_ord.c.
 *
 * Five pages, one button each (EDIT, ENV, LFO, FX, ARP light as the pages do; ALGORITHM steps through
 * them): 1 VOLUME, 2 PITCH, 3 ARPEGGIO, 4 NOISE (the four software envelopes: bars with a cursor, a
 * length, a loop point and a speed), 5 HARDWARE ENVELOPE (link, ratio, shape, period ...).
 * The pitch and arpeggio pages edit either the instrument's own envelope or one of the song's shared
 * tables (song.pit[], song.arp[]), and offer the factory tables (presets_ym.h) while their button is
 * held. LIBRARY (SEL) is in ui_views.c. */

#define GR_X 24                                /* the envelope graph */
#define GR_W 214
#define GR_Y 52
#define GR_H 118

static ins_t ins_clip;                         /* copy / paste */
static uint8_t clip_ok;
static tab_t pre_tab;                          /* the factory table being browsed (button held, ALGORITHM turned) */
static int pre_idx;
static uint8_t pre_on;
static uint8_t tap_ok[NB];                     /* a page button was pressed on its own page: a release is a tap */

static const uint8_t PAGE_BTN[NPAGE] = {B_EDIT, B_ENV, B_LFO, B_FX, B_ARP};
static const char *const PAGE_NAME[NPAGE] = {"VOL", "PITCH", "ARP", "NOISE", "HW ENV"};

/* the envelope a page edits: the instrument's own, or the table it is pointed at */
static env_t *page_env(int page)
{
    if (page == PG_PIT && ui.i_src[0])
        return &song.pit[ui.i_src[0] % NPIT].e;
    if (page == PG_ARP && ui.i_src[1])
        return &song.arp[ui.i_src[1] % NARP].e;
    return ins_env(cur_ins(), page);
}

static void env_start(env_t *e, int kind)      /* a first step: the envelope's natural value */
{
    if (e->len < MACRO_LEN) {
        e->v[e->len] = (int16_t)(kind == ENV_VOL ? 15 : 0);
        e->len++;
    }
}

/* -------------------------------------------------------------------- input --- */
static void env_value_change(int kind, int32_t d, int coarse)
{
    env_t *e = page_env(kind);
    int pos = ui.i_pos[kind], lo, hi, v;
    env_range(kind, &lo, &hi);
    lock();
    if (pos >= e->len) {                       /* the slot after the last step: it joins the envelope */
        pos = e->len;
        env_start(e, kind);
    }
    if (pos < e->len) {
        int step = coarse ? (kind == ENV_PITCH ? 16 : kind == ENV_NOISE ? 4 : kind == ENV_ARP ? 12 : 4) : 1;
        v = e->v[pos] + (int)d * step;
        e->v[pos] = (int16_t)clampi(v, lo, hi);
        ui.i_pos[kind] = pos;
    }
    env_clamp(e, kind);
    unlock();
    ins_changed(ui.ins);
}

static void env_len_change(int kind, int32_t d)
{
    env_t *e = page_env(kind);
    int len = e->len, n = clampi(len + (int)d, 0, MACRO_LEN), i;
    lock();
    for (i = len; i < n; i++)                  /* new steps repeat the last value (a first one starts as natural) */
        e->v[i] = len ? e->v[len - 1] : (int16_t)(kind == ENV_VOL ? 15 : 0);
    e->len = (uint8_t)n;
    env_clamp(e, kind);
    unlock();
    ui.i_pos[kind] = clampi(ui.i_pos[kind], 0, n < MACRO_LEN ? n : MACRO_LEN - 1);
    ins_changed(ui.ins);
}

static void env_loop_change(int kind, int32_t d)
{
    env_t *e = page_env(kind);
    int l = e->loop == MACRO_NONE ? -1 : e->loop;
    if (!e->len)
        return;
    l = clampi(l + (int)d, -1, e->len - 1);
    lock();
    e->loop = (uint8_t)(l < 0 ? MACRO_NONE : l);
    unlock();
    ins_changed(ui.ins);
}

static void env_speed_change(int kind, int32_t d)
{
    env_t *e = page_env(kind);
    lock();
    e->speed = (uint8_t)clampi(e->speed + (int)d, 0, 255);
    unlock();
    ins_changed(ui.ins);
}

enum { HW_ON, HW_LINK, HW_RATIO, HW_SHAPE, HW_PERIOD, HW_RETRIG, HW_ARP, HW_PITCH, HW_SPEED, NHW };
static const char *const HW_NAME[NHW] = {"HARDWARE ENV", "LINK", "RATIO", "SHAPE R13", "PERIOD", "RETRIGGER",
                                         "HW ARPEGGIO", "HW PITCH", "SPEED (ALL)"};

static void hw_change(int row, int32_t d, int coarse)
{
    ins_t *in = cur_ins();
    int s = d > 0 ? 1 : -1;
    lock();
    switch (row) {
    case HW_ON:
        in->useHardwareEnvelope ^= 1u;
        if (in->useHardwareEnvelope && in->mode < LINK_HARD)
            in->mode = LINK_SOFT_TO_HARD;
        else if (!in->useHardwareEnvelope && in->mode >= LINK_HARD)
            in->mode = LINK_SOFT;
        break;
    case HW_LINK:
        in->mode = (uint8_t)wrapi(ins_link(in) + s, NLINK);
        in->useHardwareEnvelope = in->mode >= LINK_HARD;
        break;
    case HW_RATIO: in->hwRatio = (uint8_t)clampi(in->hwRatio + (int)d, 0, 7); break;
    case HW_SHAPE: in->hwEnvelopeShape = (uint8_t)clampi(in->hwEnvelopeShape + (int)d, 0, 15); break;
    case HW_PERIOD: in->hwEnvelopePeriod = (uint16_t)clampi(in->hwEnvelopePeriod + (int)d * (coarse ? 256 : 1), 0, 65535); break;
    case HW_RETRIG: in->retrig ^= 1u; break;
    case HW_ARP: in->hwArp = (int8_t)clampi(in->hwArp + (int)d * (coarse ? 12 : 1), -128, 127); break;
    case HW_PITCH: in->hwPitch = (int16_t)clampi(in->hwPitch + (int)d * (coarse ? 64 : 1), -32768, 32767); break;
    case HW_SPEED: in->speed = (uint8_t)clampi(in->speed + (int)d * (coarse ? 8 : 1), 0, 255); break;
    default: break;
    }
    unlock();
    ins_changed(ui.ins);
}

/* the browsed factory table lands in the page's envelope (and, in a table slot, names it) */
static void pre_apply(int page)
{
    env_t *e = page_env(page);
    lock();
    *e = pre_tab.e;
    if (page == PG_PIT && ui.i_src[0])
        str_cpy(song.pit[ui.i_src[0] % NPIT].name, pre_tab.name, TAB_NAME_LEN);
    if (page == PG_ARP && ui.i_src[1])
        str_cpy(song.arp[ui.i_src[1] % NARP].name, pre_tab.name, TAB_NAME_LEN);
    env_clamp(e, page);
    unlock();
    ui.i_pos[page] = clampi(ui.i_pos[page], 0, e->len < MACRO_LEN ? e->len : MACRO_LEN - 1);
    ins_changed(ui.ins);
    ui_say("TABLE LOADED", pre_tab.name);
}

static void pre_browse(int page, int32_t d)
{
    int n = page == PG_ARP ? NPRESET_ARP - 1 : NPRESET_PIT - 1;
    pre_idx = wrapi((pre_on ? pre_idx : 0) - 1 + (d > 0 ? 1 : -1), n) + 1;
    if (page == PG_ARP)
        preset_arp_table(pre_idx, &pre_tab);
    else
        preset_pit_table(pre_idx, &pre_tab);
    pre_on = 1;
}

static void page_set(int p)
{
    ui.i_page = (uint8_t)p;
    ui.i_name = -1;
    pre_on = 0;
}

static void ins_input(void)
{
    int32_t d;
    int p, page, mod, coarse;
    ins_t *in;
    ui.ins = (uint8_t)clampi(ui.ins, 1, MAX_INS - 1);
    in = cur_ins();
    for (p = 0; p < NPAGE; p++) {              /* the page buttons */
        int b = PAGE_BTN[p];
        if (pressed(b)) {
            tap_ok[b] = p == ui.i_page;
            if (p != ui.i_page)
                page_set(p);
        }
    }
    page = ui.i_page;
    mod = (page == PG_PIT && held(B_ENV)) || (page == PG_ARP && held(B_LFO));
    if (page == PG_PIT || page == PG_ARP) {
        int b = page == PG_PIT ? B_ENV : B_LFO, k = page == PG_PIT ? 0 : 1, n = page == PG_PIT ? NPIT : NARP;
        if (released(b)) {
            if (pre_on) {                      /* a factory table was browsed: it lands now */
                pre_apply(page);
                pre_on = 0;
            } else if (tap_ok[b] && !ui.hold_done[b]) {   /* a tap on the page's own button: the next source */
                char nb[8];
                ui.i_src[k] = (uint8_t)((ui.i_src[k] + 1) % n);
                app_i(nb, ui.i_src[k]);
                ui_say(ui.i_src[k] ? "TABLE" : "OWN ENVELOPE", ui.i_src[k] ? nb : "");
                ui.i_pos[page] = 0;
            }
        }
    }
    if ((d = enc(EN_PRESET)) != 0) {           /* the instrument being edited */
        ui.ins = (uint8_t)clampi(ui.ins + d, 1, MAX_INS - 1);
        in = cur_ins();
        ui.i_name = -1;
        pre_on = 0;
        ui.i_pos[PG_VOL] = ui.i_pos[PG_PIT] = ui.i_pos[PG_ARP] = ui.i_pos[PG_NOI] = 0;
        ui.i_src[0] = ui.i_src[1] = 0;
    }
    if ((d = enc(EN_ALGO)) != 0) {
        if (mod) {
            pre_browse(page, d);
            ui.hold_done[page == PG_PIT ? B_ENV : B_LFO] = 1;
        } else {
            page_set(wrapi(page + (d > 0 ? 1 : -1), NPAGE));
            page = ui.i_page;
        }
    }
    coarse = held(B_SEL);
    if (ui.i_name >= 0) {                      /* naming: SELECT moves, K1 changes the character */
        if ((d = enc(EN_SELECT)) != 0)
            ui.i_name = clampi(ui.i_name + (d > 0 ? 1 : -1), 0, INS_NAME_LEN - 2);
        if ((d = enc(EN_K1)) != 0) {
            lock();
            text_edit(in->name, INS_NAME_LEN, ui.i_name, d > 0 ? 1 : -1);
            unlock();
        }
    } else if (page == PG_HW) {
        if ((d = enc(EN_SELECT)) != 0)
            ui.i_hw = clampi(ui.i_hw + (d > 0 ? 1 : -1), 0, NHW - 1);
        if ((d = enc(EN_K1)) != 0) {
            hw_change(ui.i_hw, d, coarse);
            ui.hold_done[B_SEL] |= coarse;
        }
        if ((d = enc(EN_K2)) != 0)
            hw_change(ui.i_hw, d, 1);
    } else {
        env_t *e = page_env(page);
        if ((d = enc(EN_SELECT)) != 0) {
            if (mod) {
                int k = page == PG_PIT ? 0 : 1, n = page == PG_PIT ? NPIT : NARP;
                ui.i_src[k] = (uint8_t)clampi(ui.i_src[k] + (d > 0 ? 1 : -1), 0, n - 1);
                ui.hold_done[page == PG_PIT ? B_ENV : B_LFO] = 1;
                ui.i_pos[page] = 0;
            } else {
                ui.i_pos[page] = clampi(ui.i_pos[page] + (int)d, 0, e->len < MACRO_LEN ? e->len : MACRO_LEN - 1);
            }
        }
        if ((d = enc(EN_K1)) != 0) {
            env_value_change(page, d, coarse);
            ui.hold_done[B_SEL] |= coarse;
        }
        if ((d = enc(EN_K2)) != 0)
            env_len_change(page, d);
        if ((d = enc(EN_K3)) != 0)
            env_loop_change(page, d);
        if ((d = enc(EN_K4)) != 0)
            env_speed_change(page, d);
    }
    if (hold_once(B_SAVE, 800u)) {             /* the name */
        ui.i_name = ui.i_name < 0 ? 0 : -1;
        ui_say(ui.i_name < 0 ? "NAME DONE" : "NAME", ui.i_name < 0 ? "" : "SELECT: CHAR  K1: LETTER");
    }
    if (released(B_SAVE) && !ui.hold_done[B_SAVE])
        save_song();
    if (hold_once(B_SEL, 800u)) {              /* copy */
        ins_clip = *in;
        clip_ok = 1;
        ui_say("COPIED", in->name);
    }
    if (released(B_SEL) && !ui.hold_done[B_SEL])
        go(V_LIB);
    if (hold_once(B_EDIT, 800u)) {             /* paste */
        if (!clip_ok)
            ui_say("NOTHING COPIED", "SEL HOLD COPIES");
        else if (ins_is_blank(in) || confirm(20, "REPLACE INSTRUMENT?", "HOLD EDIT AGAIN")) {
            lock();
            *in = ins_clip;
            unlock();
            ins_changed(ui.ins);
            ui_say("PASTED", in->name);
        }
    }
    if (hold_once(B_FX, 800u) && confirm(21, "CLEAR INSTRUMENT?", "HOLD FX AGAIN")) {
        lock();
        ins_init(in);
        in->name[0] = 0;
        unlock();
        ins_changed(ui.ins);
        ui_say("CLEARED", "");
    }
}

/* -------------------------------------------------------------------- draw --- */
static void ins_tabs(void)
{
    int i;
    if (!band_has(24, 12))
        return;
    for (i = 0; i < NPAGE; i++) {
        int on = i == ui.i_page;
        rect(i * 48, 24, 48, 12, on ? th->acc : th->panel);
        if (i)
            rect(i * 48, 25, 1, 10, th->line);
        text_c(i * 48 + 24, 24, &FONT_XS, PAGE_NAME[i], on ? th->bg : th->dim);
    }
}

static void ins_line(void)
{
    const ins_t *in = cur_ins();
    char b[40];
    int off = 0;
    if (!band_has(37, 12))
        return;
    app_h(b, ui.ins, 2);
    text(4, 37, &FONT_XS, b, th->acc);
    if (ui.i_name >= 0 && ui.i_name > 17)
        off = ui.i_name - 17;
    name_clip(b, in->name + (off < (int)str_len(in->name) ? off : (int)str_len(in->name)), 18);
    text(22, 37, &FONT_XS, b[0] || ui.i_name >= 0 ? b : "UNNAMED", b[0] ? th->text : th->dim);
    if (ui.i_name >= 0)
        rect(22 + (ui.i_name - off) * 6, 48, 6, 1, rainbow(ui.frame * 24u));
    text(134, 37, &FONT_XS, LINK_NAME[ins_link(in)], th->acc);
    if (ui.i_page == PG_PIT || ui.i_page == PG_ARP) {
        int src = ui.i_src[ui.i_page == PG_PIT ? 0 : 1];
        if (src) {
            app_i(app_s(b, "TABLE "), src);
            text_r(236, 37, &FONT_XS, b, th->hi);
        } else {
            text_r(236, 37, &FONT_XS, "OWN", th->dim);
        }
    } else if (ui.i_page != PG_HW) {
        const env_t *e = ins_env_ro(in, ui.i_page);
        app_i(app_s(b, "SPD "), in->speed ? in->speed : e->speed);
        text_r(236, 37, &FONT_XS, b, in->speed ? th->hi : th->dim);
    }
}

static int nice_span(int kind, int maxabs)
{
    int span = kind == ENV_ARP ? 12 : 16;
    if (kind == ENV_ARP)
        return maxabs > 12 ? (maxabs + 11) / 12 * 12 : 12;
    while (span < maxabs && span < 2048)
        span *= 2;
    return span;
}

static void env_page_draw(int page)
{
    const env_t *e = pre_on ? &pre_tab.e : page_env(page);
    int kind = page, len = e->len, pos = ui.i_pos[page], i, lo, hi, signed_ = 0, span = 0;
    int sw, sx, x0;
    uint16_t col = page == PG_VOL ? chan_col(0) : page == PG_PIT ? chan_col(1) : page == PG_ARP ? chan_col(2) : th->hi;
    int32_t yz;
    char b[48], *s;
    env_range(kind, &lo, &hi);
    if (kind == ENV_PITCH || kind == ENV_ARP) {
        int m = 0;
        signed_ = 1;
        for (i = 0; i < len; i++)
            m = e->v[i] < 0 ? (-e->v[i] > m ? -e->v[i] : m) : (e->v[i] > m ? e->v[i] : m);
        span = nice_span(kind, m);
    } else {
        span = kind == ENV_VOL ? 15 : 31;
    }
    sw = GR_W / (len < 12 ? 12 : len);
    if (sw > 16)
        sw = 16;
    sx = sw;
    x0 = GR_X;
    yz = signed_ ? GR_Y + GR_H / 2 : GR_Y + GR_H - 1;
    if (band_has(GR_Y, GR_H + 12)) {
        rect(GR_X, GR_Y, GR_W, GR_H, mixc(th->bg, th->panel, 180));
        /* the loop's span, behind the bars */
        if (len && e->loop != MACRO_NONE && e->loop < len)
            rect(x0 + e->loop * sx, GR_Y, (len - e->loop) * sx, GR_H, mixc(th->bg, col, 36));
        /* the grid and the axis */
        if (signed_) {
            for (i = -2; i <= 2; i++)
                rect(GR_X, yz + i * (GR_H / 2 - 2) / 2, GR_W, 1, i ? th->line : th->dim);
            app_i(app_s(b, "+"), span);
            text_r(22, GR_Y, &FONT_XS, b, th->dim);
            text_r(22, yz - 6, &FONT_XS, "0", th->dim);
            app_i(app_s(b, "-"), span);
            text_r(22, GR_Y + GR_H - 12, &FONT_XS, b, th->dim);
        } else {
            for (i = 0; i <= 4; i++)
                rect(GR_X, GR_Y + 1 + i * (GR_H - 3) / 4, GR_W, 1, i == 4 ? th->dim : th->line);
            app_i(b, span);
            text_r(22, GR_Y, &FONT_XS, b, th->dim);
            text_r(22, GR_Y + GR_H - 12, &FONT_XS, "0", th->dim);
        }
        /* the cursor's column */
        if (pos <= len && pos < MACRO_LEN && !pre_on) {
            rect(x0 + pos * sx, GR_Y, sx, GR_H, mixc(th->bg, th->hi, 56));
            rect(x0 + pos * sx, GR_Y, sx, 1, th->hi);
            rect(x0 + pos * sx, GR_Y + GR_H - 1, sx, 1, th->hi);
        }
        /* the bars */
        for (i = 0; i < len; i++) {
            int v = e->v[i], h;
            int32_t bx = x0 + i * sx, by;
            uint16_t c = i == pos && !pre_on ? th->hi : col;
            if (signed_) {
                h = (v < 0 ? -v : v) * (GR_H / 2 - 2) / span;
                if (!h && v)
                    h = 1;
                by = v < 0 ? yz + 1 : yz - h;
                rect(bx, by, sw > 2 ? sw - 1 : sw, v < 0 ? h : h + 1, c);
            } else {
                h = v * (GR_H - 3) / span;
                if (!h && v)
                    h = 1;
                rect(bx, yz - h, sw > 2 ? sw - 1 : sw, h + 1, c);
            }
        }
        /* the end of a volume envelope that does not loop: the instrument stops there */
        if (kind == ENV_VOL && len && e->loop == MACRO_NONE && len * sx < GR_W)
            rect(x0 + len * sx, GR_Y, 1, GR_H, th->rec);
        /* the ruler: step numbers, the loop start and the end */
        rect(GR_X, GR_Y + GR_H, GR_W, 12, th->panel);
        for (i = 0; i < len; i += 4) {
            app_i(b, i);
            text(x0 + i * sx + 1, GR_Y + GR_H, &FONT_XS, b, th->dim);
        }
        if (len && e->loop != MACRO_NONE && e->loop < len) {
            int32_t lx = x0 + e->loop * sx;
            rect(lx, GR_Y + GR_H, 8, 12, th->play);
            text(lx + 1, GR_Y + GR_H, &FONT_XS, "L", th->bg);
        }
        if (len) {
            int32_t ex = x0 + (len - 1) * sx + sw - 8;
            rect(ex < x0 ? x0 : ex, GR_Y + GR_H, 8, 12, th->rec);
            text((ex < x0 ? x0 : ex) + 1, GR_Y + GR_H, &FONT_XS, "E", th->bg);
        }
        if (!len)
            text_c(GR_X + GR_W / 2, GR_Y + GR_H / 2 - 6, &FONT_XS,
                   kind == ENV_VOL ? "OFF: VOL 15 FOR EVER  K2 ADDS" : "OFF  K2 ADDS STEPS", th->dim);
    }
    /* the numbers */
    if (band_has(186, 36)) {
        int v = pos < len ? e->v[pos] : 0;
        s = app_s(b, "STEP ");
        s = app_i(s, pos);
        s = app_s(s, "/");
        s = app_i(s, len);
        if (pos < len) {
            s = app_s(s, "  VALUE ");
            if (signed_ && v > 0)
                s = app_s(s, "+");
            s = app_i(s, v);
            if (kind == ENV_ARP && ui.last_note + v >= 1 && ui.last_note + v <= NOTE_MAX) {
                char nn[4];
                note_name((uint8_t)(ui.last_note + v), nn);
                s = app_s(s, "  = ");
                s = app_s(s, nn);
            }
        } else if (len < MACRO_LEN) {
            s = app_s(s, "  K1 ADDS");
        }
        text(4, 186, &FONT_XS, b, th->text);
        s = app_s(b, "LOOP ");
        s = e->loop != MACRO_NONE ? app_i(s, e->loop) : app_s(s, "OFF");
        s = app_s(s, "  SPEED ");
        s = app_i(s, e->speed);
        s = app_s(s, "  = ");
        s = app_i(s, e->speed + 1);
        app_s(s, e->speed ? " TICKS" : " TICK");
        text(4, 198, &FONT_XS, b, th->text);
        if (pre_on) {
            app_s(app_s(b, "RELEASE TO LOAD: "), pre_tab.name);
            text(4, 210, &FONT_XS, b, th->hi);
        } else if (kind == ENV_PITCH || kind == ENV_ARP) {
            int src = ui.i_src[kind == ENV_PITCH ? 0 : 1];
            if (src) {
                const char *nm = kind == ENV_PITCH ? song.pit[src % NPIT].name : song.arp[src % NARP].name;
                app_s(app_s(b, "TABLE: "), nm[0] ? nm : "UNNAMED");
                text(4, 210, &FONT_XS, b, th->acc);
            } else {
                text(4, 210, &FONT_XS, kind == ENV_PITCH ? "HOLD ENV: TABLE (SELECT) PRESET (ALGO)"
                                                         : "HOLD LFO: TABLE (SELECT) PRESET (ALGO)", th->dim);
            }
        } else {
            text(4, 210, &FONT_XS, kind == ENV_VOL ? "KEYS PLAY IT   SEL HOLD+K1: BIG STEPS"
                                                   : "KEYS PLAY IT   SEL LIBRARY", th->dim);
        }
    }
    footer("VALUE", "LENGTH", "LOOP", "SPEED");
}

static void hw_value(int row, char *b)
{
    const ins_t *in = cur_ins();
    char *p = b;
    switch (row) {
    case HW_ON: app_s(p, in->useHardwareEnvelope ? "ON" : "OFF"); break;
    case HW_LINK: app_s(p, LINK_NAME[ins_link(in)]); break;
    case HW_RATIO: app_i(p, in->hwRatio); break;
    case HW_SHAPE:
        p = app_h(p, in->hwEnvelopeShape, 1);
        p = app_s(p, " ");
        app_s(p, shape_name(in->hwEnvelopeShape));
        break;
    case HW_PERIOD:
        if (!in->hwEnvelopePeriod) {
            app_s(p, "FROM THE NOTE");
        } else {
            p = app_h(p, in->hwEnvelopePeriod, 4);
            p = app_s(p, " = ");
            app_i(p, in->hwEnvelopePeriod);
        }
        break;
    case HW_RETRIG: app_s(p, in->retrig ? "ON" : "OFF"); break;
    case HW_ARP:
        if (in->hwArp > 0)
            p = app_s(p, "+");
        app_i(p, in->hwArp);
        break;
    case HW_PITCH:
        if (in->hwPitch > 0)
            p = app_s(p, "+");
        app_i(p, in->hwPitch);
        break;
    case HW_SPEED:
        if (in->speed)
            app_i(p, in->speed);
        else
            app_s(p, "EACH OWN");
        break;
    default: break;
    }
}

static void hw_page_draw(void)
{
    const ins_t *in = cur_ins();
    int i, link = ins_link(in), used = in->useHardwareEnvelope;
    char b[40];
    /* the shape, as the chip draws it */
    if (band_has(GR_Y, 44)) {
        rect(0, GR_Y, 240, 42, th->panel);
        env_graph(4, GR_Y + 1, 150, 40, in->hwEnvelopeShape, -1, used ? th->acc : th->dim);
        app_h(app_s(b, "R13 = "), in->hwEnvelopeShape, 1);
        text(162, GR_Y + 2, &FONT_XS, b, th->text);
        shape_bits(162, GR_Y + 15, in->hwEnvelopeShape);
        text(162, GR_Y + 29, &FONT_XS, shape_name(in->hwEnvelopeShape), used ? th->acc : th->dim);
    }
    for (i = 0; i < NHW; i++) {
        int y = 97 + i * 12, cur = i == ui.i_hw;
        int off = (i == HW_RATIO && link != LINK_SOFT_TO_HARD && link != LINK_HARD_TO_SOFT) ||
                  (i >= HW_SHAPE && i <= HW_PITCH && !used);
        if (!band_has(y, 12))
            continue;
        if (cur) {
            rect(0, y, 240, 12, th->sel);
            rect(0, y, 3, 12, rainbow(ui.frame * 24u));
        }
        text(8, y, &FONT_XS, HW_NAME[i], cur ? th->hi : off ? th->dim : th->text);
        b[0] = 0;
        hw_value(i, b);
        text_r(234, y, &FONT_XS, b, cur ? th->hi : off ? th->dim : th->acc);
    }
    if (band_has(206, 14))
        text_c(120, 208, &FONT_XS, used ? "KEYS PLAY IT   K2: COARSE STEPS" : "HARDWARE ENV OFF: SET LINK OR HW ON",
               th->dim);
    footer("VALUE", "COARSE", "", "");
}

static void ins_draw(void)
{
    ins_tabs();
    ins_line();
    if (ui.i_page == PG_HW)
        hw_page_draw();
    else
        env_page_draw(ui.i_page);
}
