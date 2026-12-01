/* SPDX-License-Identifier: GPL-3.0-only */
/* FM1-CPC-Tracker: the views' shared input (HOME/SEQ/EDIT/GLO, the transport) and the link's callbacks,
 * included by ui.c last. */

/* ---------------------------------------------------------- the link --- */
void ui_song_replaced(int slot)
{
    if (slot >= 0) {
        set.song = (uint8_t)slot;
        settings_save();
    }
    song_loaded();
    ui.dirty = slot < 0;
    ui_say("SONG RECEIVED", song.title);
}
void ui_song_deleted(int slot)
{
    if (slot == set.song)
        ui.dirty = 1;
}
void ui_stop(void) { player_post(PC_STOP, 0, 0, 0); }
int ui_song_dirty(void) { return ui.dirty; }

/* ------------------------------------------------------- shared input --- */
static void view_leave(int v)
{
    if (v == V_SETUP && setup_changed) {
        settings_save();
        setup_changed = 0;
    }
    if (v == V_LIB)
        audition_end();
    if (v == V_PAT)
        ui.marking = 0;
    if (v == V_INS) {
        ui.i_name = -1;
        pre_on = 0;
    }
}

static void view_key(int note)
{
    if (ui.view == V_LIB) {
        lib_audition(note);
        return;
    }
    if (ui.view == V_PAT) {
        pat_key(note);
        return;
    }
    jam_on(ui.ch, note, ui.ins);
}

static void views_input(void)
{
    int32_t d;
    int v = ui.view;
    if (v == V_INTRO) {
        intro_chime();
        if (plat_ms() - ui.intro_t0 > 7000u)
            go(V_PAT);
        return;
    }
    if (ui.chime && ui.chime < 6) {            /* the intro was cut short: its chime too */
        int c;
        for (c = 0; c < NCH; c++)
            player_post(PC_JAM_OFF, (uint16_t)c, 0, 0);
        ui.chime = 6;
    }
    if (ui.chime == 6 && audition_on && v != V_LIB) {
        audition_end();
        ui.chime = 7;
    }
    /* the views' buttons */
    if (pressed(B_HOME)) {
        go(v == V_PAT ? V_MIX : V_PAT);
        return;
    }
    if (pressed(B_SEQ)) {
        if (v == V_ORD) {
            go(V_SONG);
        } else {
            ui.o_ord = ui.ord;
            go(V_ORD);
        }
        return;
    }
    if (pressed(B_GLO)) {
        if (v == V_SONGS) {
            go(V_SETUP);
        } else {
            ui.sl_pos = set.song;
            go(V_SONGS);
        }
        return;
    }
    if (pressed(B_EDIT) && v != V_INS && v != V_LIB) {
        if (v == V_PAT) {
            const cell_t *c = song_cell_ro(&song, cur_pat(), ui.ch, ui.row);
            if (c && c->ins > 0 && c->ins < MAX_INS)
                ui.ins = c->ins;               /* the instrument under the cursor */
        }
        ui.i_page = PG_VOL;
        go(V_INS);
        return;
    }
    /* the transport */
    if (pressed(B_PLAY)) {
        if (player.playing) {
            player_post(PC_STOP, 0, 0, 0);
        } else {
            int from = v == V_ORD ? ui.o_ord : ui.ord;
            player_post(PC_PLAY, (uint16_t)from, 0, 0);
        }
    }
    if (hold_once(B_PLAY, 1000u)) {
        player_post(PC_PLAY, 0, 0, 0);
        ui_say("PLAYING", "FROM THE TOP");
    }
    if (pressed(B_REC)) {
        ui.edit ^= 1u;
        ui_say(ui.edit ? "EDIT MODE" : "EDIT OFF", ui.edit ? "KEYS WRITE NOTES" : "");
    }
    if (pressed(B_SAVE) && v != V_SONGS && v != V_LIB && v != V_INS)
        save_song();
    if (pressed(B_ARP) && (v == V_PAT || v == V_ORD))
        undo_swap();
    if (v != V_INS && v != V_LIB && (d = enc(EN_PRESET)) != 0) {   /* the instrument the keys play */
        char b[24];
        ui.ins = (uint8_t)clampi(ui.ins + d, 1, MAX_INS - 1);
        hex2(b, ui.ins);
        b[2] = ' ';
        name_clip(b + 3, song.ins[ui.ins].name, 18);
        if (!b[3])
            str_cpy(b + 3, "(EMPTY)", 18);
        ui_say("INSTRUMENT", b);
    }
    switch (v) {
    case V_PAT: pat_input(); break;
    case V_MIX: mix_input(); break;
    case V_ORD: ord_input(); break;
    case V_SONG: song_view_input(); break;
    case V_INS: ins_input(); break;
    case V_LIB: lib_input(); break;
    case V_SONGS: songs_input(); break;
    case V_SETUP: setup_input(); break;
    default: break;
    }
}

static void views_draw(void)
{
    switch (ui.view) {
    case V_PAT: pat_draw(); break;
    case V_MIX: mix_draw(); break;
    case V_ORD: ord_draw(); break;
    case V_SONG: song_view_draw(); break;
    case V_INS: ins_draw(); break;
    case V_LIB: lib_draw(); break;
    case V_SONGS: songs_draw(); break;
    case V_SETUP: setup_draw(); break;
    case V_INTRO: intro_draw(); break;
    default: break;
    }
}
