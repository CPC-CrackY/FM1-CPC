/* SPDX-License-Identifier: GPL-3.0-only */
/* FM1-CPC-Tracker: what the views share (loading a song, text entry, lists, the audition instrument)
 * and the views that are lists: LIBRARY, SONGS, SETUP, and the boot intro. Included by ui.c after
 * ui_mix.c. */

#define AUDITION_INS (MAX_INS - 1)             /* the library plays what it shows on this instrument */
static ins_t audition_keep;
static uint8_t audition_on;

static ins_t *cur_ins(void) { return &song.ins[ui.ins]; }

/* a song was loaded or made: the views start over */
static void song_loaded(void)
{
    int i;
    ui.ord = ui.row = ui.ch = 0;
    ui.o_ord = ui.o_col = 0;
    ui.blk = ui.marking = 0;
    ui.fxslot = ui.field = 0;
    ui.dirty = 0;
    undo_forget();
    ui.ins = first_ins();
    for (i = 0; i < NENV; i++)
        ui.i_pos[i] = 0;
    ui.i_src[0] = ui.i_src[1] = 0;
    ui.i_hw = 0;
    ui.i_name = -1;
    audition_on = 0;
    player.mute = 0;
    mute_send();
    player_post(PC_RESET, 0, 0, 0);
}

static void ins_changed(int i)
{
    player_post(PC_INS, (uint16_t)i, 0, 0);
    ui.dirty = 1;
}

static void audition_end(void)
{
    if (!audition_on)
        return;
    lock();
    song.ins[AUDITION_INS] = audition_keep;
    unlock();
    player_post(PC_INS, AUDITION_INS, 0, 0);   /* the song's own instrument back: not an edit (no "*") */
    audition_on = 0;
}

static void audition_set(const ins_t *e)
{
    if (!audition_on) {
        audition_keep = song.ins[AUDITION_INS];
        audition_on = 1;
    }
    lock();
    song.ins[AUDITION_INS] = *e;
    unlock();
    player_post(PC_INS, AUDITION_INS, 0, 0);
}

static void save_song(void)
{
    int rc;
    audition_end();
    lock();
    rc = song_save_slot(set.song);
    unlock();
    if (rc == 0) {
        char b[8];
        dec3(b, set.song);
        ui.dirty = 0;
        ui_say("SAVED TO", b);
    } else {
        ui_say(rc == -10 ? "NO ROOM" : "SAVE FAILED", rc == -10 ? "DELETE A SONG" : "");
    }
}

/* ------------------------------------------------------------ text entry --- */
static const char CHARSET[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-!?.#&'+*/:()";

/* the character at pos of s (a buffer of max bytes) steps d places along CHARSET; the string reaches
 * pos (padded with spaces) and ends there if the character is a space */
static void text_edit(char *s, int max, int pos, int32_t d)
{
    int i, k = 0, n = (int)sizeof CHARSET - 1, len;
    if (pos > max - 2)
        pos = max - 2;
    len = (int)str_len(s);
    if (len <= pos) {
        for (i = len; i <= pos; i++)
            s[i] = ' ';
        s[pos + 1] = 0;
    }
    for (i = 0; i < n; i++)
        if (CHARSET[i] == s[pos])
            k = i;
    s[pos] = CHARSET[wrapi(k + (int)d, n)];
    for (i = (int)str_len(s); i > 0 && s[i - 1] == ' '; i--)
        s[i - 1] = 0;
    ui.dirty = 1;
}

/* a name cut to n characters, for the lists */
static void name_clip(char *d, const char *s, int n)
{
    int i;
    for (i = 0; i < n && s[i]; i++)
        d[i] = s[i];
    d[i] = 0;
}

/* a list of rows: name left, value right, the current one highlighted; 14 pixels a row */
static int list_first(int n, int cur, int vis)
{
    int first = cur - vis / 2;
    if (first > n - vis)
        first = n - vis;
    return first < 0 ? 0 : first;
}

static void list_row_bg(int y, int cur)
{
    if (!cur)
        return;
    rect(0, y, 240, 14, th->sel);
    rect(0, y, 3, 14, rainbow(ui.frame * 24u));
}

static void list_draw(const char *const *names, int n, int cur, void (*value)(int, char *), int y0, int vis)
{
    int i, first = list_first(n, cur, vis);
    for (i = first; i < n && i < first + vis; i++) {
        int y = y0 + (i - first) * 14;
        char b[48];
        if (!band_has(y, 14))
            continue;
        list_row_bg(y, i == cur);
        text(8, y + 1, &FONT_XS, names[i], i == cur ? th->hi : th->text);
        b[0] = 0;
        value(i, b);
        text_r(234, y + 1, &FONT_XS, b, i == cur ? th->hi : th->acc);
    }
}

/* ----------------------------------------------------------- the library --- */
enum { LS_USER = NGROUP_YM, NLS };             /* the factory groups, then the user's banks */

static int lib_count(int src) { return src == LS_USER ? LIB_N : 8; }
static const char *lib_src_name(int src) { return src == LS_USER ? "USER" : GROUP_YM[src]; }

static void lib_entry(int src, int i, ins_t *out)
{
    if (src == LS_USER)
        lib_get(i, out);
    else
        preset_ym(src * 8 + i, out);
}

static void lib_audition(int note)
{
    ins_t e;
    lib_entry(ui.lib_src, ui.lib_pos, &e);
    if (ins_is_blank(&e))
        return;
    audition_set(&e);
    jam_on(ui.ch, note, AUDITION_INS);
}

static void lib_input(void)
{
    int32_t d;
    ins_t e;
    if ((d = enc(EN_ALGO)) != 0 || (d = enc(EN_K1)) != 0) {
        ui.lib_src = wrapi(ui.lib_src + (d > 0 ? 1 : -1), NLS);
        ui.lib_pos = 0;
    }
    if ((d = enc(EN_K2)) != 0) {
        int step = ui.lib_src == LS_USER ? LIB_BANK : 8;
        ui.lib_pos = clampi(ui.lib_pos / step * step + (d > 0 ? step : -step), 0, lib_count(ui.lib_src) - 1);
    }
    if ((d = enc(EN_SELECT)) != 0)
        ui.lib_pos = clampi(ui.lib_pos + d, 0, lib_count(ui.lib_src) - 1);
    if (pressed(B_EDIT)) {
        audition_end();
        go(V_INS);
        return;
    }
    if (pressed(B_SEL)) {                      /* load it into the instrument being edited */
        lib_entry(ui.lib_src, ui.lib_pos, &e);
        if (ins_is_blank(&e)) {
            ui_say("EMPTY SLOT", "");
            return;
        }
        audition_end();
        lock();
        *cur_ins() = e;
        unlock();
        ins_changed(ui.ins);
        ui_say("LOADED", e.name);
        go(V_INS);
        return;
    }
    if (pressed(B_SAVE)) {
        int rc;
        if (ui.lib_src != LS_USER) {
            ui_say("PRESETS FIXED", "USE THE USER BANKS");
            return;
        }
        if (ins_is_blank(cur_ins())) {
            ui_say("NOTHING TO STORE", "");
            return;
        }
        if (lib_used(ui.lib_pos) && !confirm(10 + ui.lib_pos, "OVERWRITE?", "SAVE AGAIN"))
            return;
        lock();
        rc = lib_put(ui.lib_pos, cur_ins());
        unlock();
        ui_say(rc == 0 ? "STORED" : rc == -10 ? "NO ROOM" : "STORE FAILED", rc == 0 ? cur_ins()->name : "");
    }
    if (hold_once(B_LFO, 800u) && ui.lib_src == LS_USER && lib_used(ui.lib_pos)) {
        if (confirm(300 + ui.lib_pos, "DELETE?", "HOLD LFO AGAIN")) {
            ins_t blank;
            ins_init(&blank);
            blank.name[0] = 0;
            lock();
            lib_put(ui.lib_pos, &blank);
            unlock();
            ui_say("DELETED", "");
        }
    }
}

static void lib_draw(void)
{
    int n = lib_count(ui.lib_src), first = ui.lib_pos - 5, i;
    char b[48];
    if (band_has(24, 20)) {
        char *p = app_s(b, lib_src_name(ui.lib_src));
        if (ui.lib_src == LS_USER) {
            p = app_s(p, " BANK ");
            app_i(p, ui.lib_pos / LIB_BANK + 1);
        }
        rect(0, 24, 240, 20, th->panel);
        text(4, 26, &FONT_B, "<", th->dim);
        text_c(120, 26, &FONT_B, b, th->hi);
        text(228, 26, &FONT_B, ">", th->dim);
    }
    if (first > n - 12)
        first = n - 12;
    if (first < 0)
        first = 0;
    for (i = first; i < n && i < first + 12; i++) {
        int32_t y = 48 + (i - first) * 13;
        int cur = i == ui.lib_pos;
        ins_t e;
        if (!band_has(y, 13))
            continue;
        if (cur) {
            rect(0, y, 240, 13, th->sel);
            rect(0, y, 3, 13, rainbow(ui.frame * 24u));
        } else if (ui.lib_src == LS_USER && i % LIB_BANK == 0 && i > first) {
            rect(0, y, 240, 1, th->line);
        }
        dec3(b, (uint32_t)i);
        text(8, y, &FONT_XS, b, th->dim);
        lib_entry(ui.lib_src, i, &e);
        if (ins_is_blank(&e)) {
            text(34, y, &FONT_XS, "- - -", th->dim);
            continue;
        }
        name_clip(b, e.name, 24);
        text(34, y, &FONT_XS, b, cur ? th->hi : th->text);
        text_r(234, y, &FONT_XS, LINK_NAME[ins_link(&e)], th->acc);
    }
    footer("SOURCE", "JUMP", "", "");
    if (band_has(208, 12))
        text_c(120, 208, &FONT_XS, ui.lib_src == LS_USER ? "SEL LOAD  SAVE STORE  LFO HOLD DEL" : "SEL LOAD  KEYS HEAR",
               th->dim);
}

/* ---------------------------------------------------------------- songs --- */
static void songs_start(const char *msg, const char *hint)
{
    set.song = (uint8_t)ui.sl_pos;
    settings_save();
    song_loaded();
    ui_say(msg, hint);
    go(V_PAT);
}

static void songs_input(void)
{
    int32_t d;
    if ((d = enc(EN_SELECT)) != 0)
        ui.sl_pos = clampi(ui.sl_pos + d, 0, NSLOTS - 1);
    if (pressed(B_SEL)) {                      /* load */
        if (!slot_info[ui.sl_pos].used) {
            ui_say("EMPTY SLOT", "ENV NEW  FX DEMO");
        } else if (!ui.dirty || confirm(1, "UNSAVED SONG", "SEL AGAIN: LOAD")) {
            int rc;
            player_post(PC_STOP, 0, 0, 0);
            lock();
            rc = song_load_slot(ui.sl_pos);
            unlock();
            set.song = (uint8_t)ui.sl_pos;
            settings_save();
            song_loaded();
            ui_say(rc == 0 ? "LOADED" : "DAMAGED SONG", rc == 0 ? song.title : "NEW SONG INSTEAD");
            go(V_PAT);
        }
    }
    if (pressed(B_ENV) && (!ui.dirty || confirm(2, "UNSAVED SONG", "ENV AGAIN: NEW"))) {
        player_post(PC_STOP, 0, 0, 0);
        lock();
        song_init(&song);
        unlock();
        songs_start("NEW SONG", "SAVE TO KEEP IT");
    }
    if (pressed(B_FX) && (!ui.dirty || confirm(5, "UNSAVED SONG", "FX AGAIN: DEMO"))) {
        player_post(PC_STOP, 0, 0, 0);         /* the demo song, as a new song for this slot */
        lock();
        demo_song(&song);
        unlock();
        songs_start("DEMO SONG", "SAVE TO KEEP IT");
    }
    if (pressed(B_SAVE)) {
        if (slot_info[ui.sl_pos].used && ui.sl_pos != set.song && !confirm(3, "OVERWRITE?", "SAVE AGAIN"))
            return;
        set.song = (uint8_t)ui.sl_pos;
        settings_save();
        save_song();
    }
    if (hold_once(B_LFO, 800u) && slot_info[ui.sl_pos].used) {
        if (confirm(4, "DELETE?", "HOLD LFO AGAIN")) {
            song_delete_slot(ui.sl_pos);
            ui_say("DELETED", "");
            if (ui.sl_pos == set.song)
                ui.dirty = 1;                  /* the song is still here, no longer saved */
        }
    }
}

static void songs_draw(void)
{
    int first = ui.sl_pos - 6, i;
    if (first > NSLOTS - 13)
        first = NSLOTS - 13;
    if (first < 0)
        first = 0;
    for (i = first; i < first + 13; i++) {
        int32_t y = 26 + (i - first) * 14;
        char b[32];
        const slot_info_t *s = &slot_info[i];
        if (!band_has(y, 14))
            continue;
        if (i == ui.sl_pos) {
            rect(0, y, 240, 14, th->sel);
            rect(0, y, 3, 14, rainbow(ui.frame * 24u));
        }
        dec3(b, (uint32_t)i);
        text(8, y + 1, &FONT_XS, b, i == set.song ? th->hi : th->dim);
        if (i == set.song)
            text(30, y + 1, &FONT_XS, ">", th->play);
        text(40, y + 1, &FONT_XS, s->used ? (s->title[0] ? s->title : "UNTITLED") : "- - -",
             s->used ? (i == ui.sl_pos ? th->hi : th->text) : th->dim);
        if (s->used) {
            uint32_t k = (s->bytes + 102u) / 1024u, t = (s->bytes * 10u + 512u) / 1024u % 10u;
            fmt_int(b, (int32_t)k);
            if (k < 10u) {
                uint32_t l = str_len(b);
                b[l] = '.', b[l + 1] = (char)('0' + t), b[l + 2] = 0;
            }
            str_cpy(b + str_len(b), "K", 2);
            text_r(234, y + 1, &FONT_XS, b, th->acc);
        }
    }
    if (band_has(210, 14)) {                   /* the room in flash */
        uint32_t cap = plat_obj_capacity(), room = plat_obj_room();
        char b[32];
        meter(8, 213, 120, 6, (int32_t)((cap - room) / 256u), (int32_t)(cap / 256u), th->acc);
        fmt_int(b, (int32_t)(room / 1024u));
        str_cpy(b + str_len(b), "K FREE", 8);
        text_r(234, 210, &FONT_XS, b, th->dim);
    }
    footer("SEL LOAD", "SAVE", "ENV NEW", "LFO DEL");
}

/* ---------------------------------------------------------------- setup --- */
enum { SU_THEME, SU_CRT, SU_INTRO, SU_WIPES, SU_LEDS, SU_STEP, SU_FOLLOW, SU_MIDI, SU_FILTER, SU_VERSION, SU_CPU,
       SU_BATT, NSU };
static const char *const SU_NAME[NSU] = {"THEME", "CRT LINES", "BOOT INTRO", "WIPES", "BUTTON LIGHTS",
                                         "EDIT STEP", "FOLLOW PLAY", "MIDI IN", "OUTPUT FILTER", "VERSION",
                                         "AUDIO LOAD", "BATTERY"};
static uint8_t setup_changed;

static void su_value(int row, char *b)
{
    switch (row) {
    case SU_THEME: str_cpy(b, THEMES[set.theme % NTHEMES].name, 20); break;
    case SU_CRT: str_cpy(b, set.crt ? "ON" : "OFF", 4); break;
    case SU_INTRO: str_cpy(b, set.intro ? "ON" : "OFF", 4); break;
    case SU_WIPES: str_cpy(b, set.wipes ? "ON" : "OFF", 4); break;
    case SU_LEDS: str_cpy(b, set.leds ? "ON" : "OFF", 4); break;
    case SU_STEP: fmt_int(b, set.step); break;
    case SU_FOLLOW: str_cpy(b, set.follow ? "ON" : "OFF", 4); break;
    case SU_MIDI: str_cpy(b, set.midi_in ? "THE KEYS" : "OFF", 10); break;
    case SU_FILTER: str_cpy(b, set.filter ? "ON" : "OFF", 4); break;
    case SU_VERSION:
        str_cpy(b, OM_VERSION, 12);
        if (OM_REV[0])
            str_cpy(b + str_len(b), " R", 3), str_cpy(b + str_len(b), OM_REV, 8);
        break;
    case SU_CPU:                               /* the average, and the slowest block lately */
        fmt_int(b, (int32_t)plat_cpu_pct());
        str_cpy(b + str_len(b), "% PEAK ", 8);
        fmt_int(b + str_len(b), (int32_t)ui.cpu_peak);
        str_cpy(b + str_len(b), "%", 2);
        break;
    case SU_BATT: {                            /* the bars, and the divider's reading (to check the thresholds) */
        int v = plat_battery(), a = plat_battery_adc();
        static const char *const L[4] = {"LOW", "1/3", "2/3", "3/3"};
        if (v == 4) {
            str_cpy(b, "USB POWER", 10);
            break;
        }
        str_cpy(b, v >= 0 && v < 4 ? L[v] : "--", 4);
        if (a >= 0) {
            str_cpy(b + str_len(b), "  ADC ", 7);
            fmt_int(b + str_len(b), a);
        }
        break;
    }
    default: b[0] = 0; break;
    }
}

static void setup_input(void)
{
    int32_t d;
    if ((d = enc(EN_SELECT)) != 0)
        ui.setup_row = clampi(ui.setup_row + d, 0, NSU - 1);
    if ((d = enc(EN_K1)) != 0) {
        int s = d > 0 ? 1 : -1;
        switch (ui.setup_row) {
        case SU_THEME: set.theme = (uint8_t)wrapi(set.theme + s, NTHEMES); break;
        case SU_CRT: set.crt ^= 1u; break;
        case SU_INTRO: set.intro ^= 1u; break;
        case SU_WIPES: set.wipes ^= 1u; break;
        case SU_LEDS: set.leds ^= 1u; break;
        case SU_STEP: set.step = (uint8_t)clampi(set.step + s, 0, 16); break;
        case SU_FOLLOW: set.follow ^= 1u; break;
        case SU_MIDI: set.midi_in ^= 1u; break;
        case SU_FILTER:
            set.filter ^= 1u;
            player_set_filter(set.filter);
            break;
        default: return;
        }
        setup_changed = 1;
    }
}

static void setup_draw(void)
{
    list_draw(SU_NAME, NSU, ui.setup_row, su_value, 30, 13);
    if (band_has(200, 24))
        text_c(120, 210, &FONT_XS, "OCT- + OCT+ AT POWER ON: CALIBRATE", th->dim);
    footer("VALUE", "", "", "");
}

/* ---------------------------------------------------------------- intro --- */
static void intro_start(void)
{
    ui.view = V_INTRO;
    ui.intro_t0 = plat_ms();
    ui.chime = 0;
}

static void intro_chime(void)                  /* a bell arpeggio on A B C */
{
    static const uint8_t NOTES[4] = {61, 68, 73, 80};   /* C-5 G-5 C-6 G-6 */
    uint32_t t = plat_ms() - ui.intro_t0;
    if (ui.chime == 0 && t > 300u) {
        ins_t bell;
        preset_ym(28, &bell);                  /* BELL */
        audition_set(&bell);
        ui.chime = 1;
    }
    while (ui.chime >= 1 && ui.chime <= 4 && t > 300u + (uint32_t)(ui.chime - 1) * 140u) {
        player_post(PC_JAM_ON, (uint16_t)((ui.chime - 1) % NCH), NOTES[ui.chime - 1], AUDITION_INS);
        ui.chime++;
    }
    if (ui.chime == 5 && t > 2600u) {
        int c;
        for (c = 0; c < NCH; c++)
            player_post(PC_JAM_OFF, (uint16_t)c, 0, 0);
        ui.chime = 6;
    }
}

/* the logo's fall: -40 above the screen, down to rest at a = 500 ms, then one damped bounce */
static int32_t logo_drop(int32_t a, int32_t rest)
{
    int32_t s;
    if (a < 0)
        return -40;
    if (a < 500)
        return -40 + (rest + 40) * a * a / 250000;
    if (a >= 900)
        return rest;
    s = isin((uint32_t)(a - 500) * 16u / 100u);
    return rest - (s < 0 ? 0 : s) * 20 * (900 - a) / 400 / 127;
}

static void intro_draw(void)
{
    uint32_t t = plat_ms() - ui.intro_t0, f = ui.frame;
    int i;
    /* the star field: three layers, the near ones fast and bright */
    for (i = 0; i < 90; i++) {
        uint32_t h = (uint32_t)i * 2654435761u, layer = (uint32_t)i % 3u, sp = 1u << layer;
        int32_t x, y;
        uint16_t c;
        h ^= h >> 15;                          /* mixed, so that x and y do not line up */
        h *= 2246822519u;
        h ^= h >> 13;
        x = (int32_t)((h >> 8) % 240u) - (int32_t)((f * sp) % 240u);
        y = (int32_t)((h >> 20) % 240u);
        c = layer == 0 ? th->line : layer == 1 ? th->dim : RGB(255, 255, 255);
        if (x < 0)
            x += 240;
        rect(x, y, layer == 2 ? 2 : 1, 1, c);
    }
    /* the logo: two lines that drop in one after the other and bounce */
    {
        static const char *const LINE[2] = {"FM1-CPC", "TRACKER"};
        int l;
        for (l = 0; l < 2; l++) {
            uint16_t grad[32], out[32];
            int32_t w = text_w(&FONT_L, LINE[l]), x = 120 - w / 2, k;
            int32_t y = logo_drop((int32_t)t - l * 160, 30 + l * 34);
            for (k = 0; k < 32; k++) {
                grad[k] = l == 0 ? (k < 14 ? mixc(RGB(255, 255, 255), RGB(70, 140, 255), k * 18)
                                           : k < 16 ? RGB(255, 255, 255)
                                                    : mixc(RGB(120, 60, 30), RGB(255, 210, 140), (k - 16) * 16))
                                 : mixc(RGB(255, 255, 255), RGB(255, 120, 60), k * 8);
                out[k] = RGB(0, 0, 0);
            }
            text_grad(x - 1, y, &FONT_L, LINE[l], out);
            text_grad(x + 1, y, &FONT_L, LINE[l], out);
            text_grad(x, y + 2, &FONT_L, LINE[l], out);
            text_grad(x, y, &FONT_L, LINE[l], grad);
            if (t > 1000u + (uint32_t)l * 160u && t < 1600u + (uint32_t)l * 160u)   /* a glint runs across */
                rect(x + (int32_t)(t - 1000u - (uint32_t)l * 160u) * w / 600, y, 3, 32, RGB(255, 255, 255));
        }
    }
    if (t > 1200u) {
        text_c(120, 102, &FONT_B, "YM2149 / AY-3-8910 TRACKER", th->acc);
        text_c(120, 124, &FONT_XS, "CPC  ATARI ST  ZX SPECTRUM  MSX", th->dim);
    }
    if (OM_REV[0] && t > 1200u)
        text_c(120, 140, &FONT_XS, "REV " OM_REV, th->dim);
    /* copper bars and the sine scroller */
    copper(160, 40, f * 3u);
    {
        static const char *const SCROLL =
            "      WELCOME TO FM1-CPC-TRACKER ... THREE VOICES, NOISE AND HARDWARE ENVELOPES ... "
            "AN ARKOS TRACKER STYLE SONG MODEL ... 64 FACTORY SOUNDS, 128 OF YOUR OWN ... "
            "256 SONG SLOTS ... EXPORT YM6 OVER USB ... PRESS ANY BUTTON TO START TRACKING ...      ";
        int32_t n = (int32_t)str_len(SCROLL), off = (int32_t)(f * 4u) % (n * 16), x;
        for (x = -(off % 16); x < 240; x += 16) {
            int32_t ci = (off / 16 + (x + off % 16) / 16) % n;
            char ch[2] = {SCROLL[ci], 0};
            int32_t y = 164 + isin((uint32_t)(x / 5) + f * 2u) * 8 / 127;
            uint16_t g[32];
            int k;
            for (k = 0; k < 32; k++)           /* each letter its colour, lighter at the top */
                g[k] = mixc(RGB(255, 255, 255), rainbow((uint32_t)x * 2u + f * 12u), 80 + k * 5);
            text_grad(x + 2, y + 2, &FONT_L, ch, (const uint16_t[32]){0});
            text_grad(x, y, &FONT_L, ch, g);
        }
    }
    if ((f / 15u) & 1u)
        text_c(120, 216, &FONT_XS, "PRESS ANY BUTTON", th->text);
}
