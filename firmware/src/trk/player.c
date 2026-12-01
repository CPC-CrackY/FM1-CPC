/* SPDX-License-Identifier: GPL-3.0-only */
/* FM1-CPC-Tracker: the sound driver (player.h). The channels are Arkos Tracker 3's ChannelPlayer
 * (source/player/channel/ChannelPlayer.cpp) written in C: the names of the state match its members. */
#include "player.h"

player_t player;

static uint32_t out_rate = 48000;
static uint16_t periods[128];              /* the period of each note (0..127) */
static uint32_t periods_clock, periods_ref;
static uint8_t last_shape;                 /* R13 as last written: a new shape writes it again */

/* the 8.8 fixed point of AT3's FpFloat: 16 bits of integer and 8 of fraction, wrapping at 24 bits */
#define FP_MASK 0xFFFFFFu
static int fp_int(uint32_t v) { return (int)((v >> 8) & 0xFFFFu); }
static int fp_signed(uint32_t v) { return (int)(int16_t)(uint16_t)((v >> 8) & 0xFFFFu); }
static uint32_t fp_neg(uint32_t v) { return (0u - v) & FP_MASK; }

typedef struct {
    int base_note, track_note;             /* notes 0..127: as the cell gives them (+ transposition), + arpeggio */
    int has_new;                           /* a note was read since the last tick (AT3's newPlayedNote) */
    uint32_t pitch, pitch_slide;           /* the pitch (a period offset, signed) and its slide per tick */
    uint32_t vol, vol_slide;               /* the track's volume 0..15 and its slide per tick */
    uint8_t glide, glide_inc;              /* looking for the goal; the period grows towards it */
    uint16_t glide_goal, glide_final, glide_init;
    uint8_t ins;                           /* the instrument playing, INS_NONE: the empty one */
    uint8_t ipos[NENV];
    uint16_t itick[NENV];
    int16_t forced_ins, forced_arp, forced_pit;   /* the speeds an effect forces, -1: none */
    uint8_t inline_on, inl_len;            /* arpeggio b / c in use instead of a table */
    int8_t inl[4];
    uint8_t arp_tab, pit_tab;
    uint8_t apos, ppos;
    uint16_t atick, ptick;
    uint16_t sw_last;                      /* the tone's period when the instrument gives none */
} cs_t;

static cs_t cs[NCH];

typedef struct {
    uint8_t vol, noise, tone, shape, retrig, hw;
    uint16_t sw, hw_period;
} frame_t;

static frame_t fr[NCH];

static void mem0(void *p, uint32_t n)
{
    uint8_t *b = p;
    while (n--)
        *b++ = 0;
}

static int wrap_to(int x, int max)         /* AT3's NumberUtil::restrictWithLoop: 0..max in a circle */
{
    int m = max + 1;
    x %= m;
    return x < 0 ? x + m : x;
}

static int period_of(int note)
{
    return periods[note < 0 ? 0 : note > 127 ? 127 : note];
}

uint16_t player_period(int note) { return periods[note < 1 ? 0 : note > 128 ? 127 : note - 1]; }

/* ------------------------------------------------------------ tables --- */
static const env_t *tab_env(const tab_t *t, int n, int id)
{
    return id > 0 && id < n && t[id].e.len > 0 ? &t[id].e : 0;
}

static int arp_read(cs_t *s)
{
    const env_t *e = 0;
    int end, loop, speed, val;
    if (s->inline_on) {
        end = s->inl_len - 1;
        loop = 0;
        speed = 0;
    } else if ((e = tab_env(song.arp, NARP, s->arp_tab)) != 0) {
        end = e->len - 1;
        loop = e->loop == MACRO_NONE || e->loop >= e->len ? end : e->loop;
        speed = e->speed;
    } else {
        end = loop = speed = 0;
    }
    if (s->forced_arp >= 0)
        speed = s->forced_arp;
    if (s->apos > end)
        s->apos = 0;
    val = s->inline_on ? s->inl[s->apos] : e ? env_value(e, ENV_ARP, s->apos) : 0;
    if (++s->atick > (uint16_t)speed) {
        s->atick = 0;
        if (++s->apos > end)
            s->apos = (uint8_t)loop;
    }
    return val;
}

static int pit_read(cs_t *s)
{
    const env_t *e = tab_env(song.pit, NPIT, s->pit_tab);
    int end = 0, loop = 0, speed = 0, val = 0;
    if (e) {
        end = e->len - 1;
        loop = e->loop == MACRO_NONE || e->loop >= e->len ? end : e->loop;
        speed = e->speed;
    }
    if (s->forced_pit >= 0)
        speed = s->forced_pit;
    if (s->ppos > end)
        s->ppos = 0;
    if (e)
        val = env_value(e, ENV_PITCH, s->ppos);
    if (++s->ptick > (uint16_t)speed) {
        s->ptick = 0;
        if (++s->ppos > end)
            s->ppos = (uint8_t)loop;
    }
    return val;
}

/* ------------------------------------------------------------ the cell --- */
static void inline_clear(cs_t *s)
{
    s->inl_len = 0;
    s->apos = 0;
    s->atick = 0;
}

static void reset_effects(cs_t *s, int inverted)
{
    s->vol = (uint32_t)(15 - (inverted & 15)) << 8;
    s->vol_slide = 0;
    s->pitch_slide = 0;
    inline_clear(s);
    s->arp_tab = 0;
    s->inline_on = 0;
    s->pit_tab = 0;
    s->ppos = 0;
    s->ptick = 0;
}

static void apply_fx(cs_t *s, int type, int v)
{
    switch (type) {
    case FX_VOL:
        s->vol = (uint32_t)(v & 0xFFFF) << 8;
        s->vol_slide = 0;
        break;
    case FX_VOL_IN:
        s->vol_slide = (uint32_t)v & 0xFFFFu;
        break;
    case FX_VOL_OUT:
        s->vol_slide = fp_neg((uint32_t)v & 0xFFFFu);
        break;
    case FX_PITCH_UP:
    case FX_FAST_UP:
        v = type == FX_FAST_UP ? (v << 4) & 0xFFFF : v;
        s->pitch_slide = fp_neg((uint32_t)v & 0xFFFFu);
        s->glide = 0;
        break;
    case FX_PITCH_DN:
    case FX_FAST_DN:
        v = type == FX_FAST_DN ? (v << 4) & 0xFFFF : v;
        s->pitch_slide = (uint32_t)v & 0xFFFFu;
        s->glide = 0;
        break;
    case FX_PTAB:
        s->pit_tab = (uint8_t)(v < NPIT ? v : 0);
        s->ppos = 0;
        s->ptick = 0;
        s->forced_pit = -1;
        break;
    case FX_RESET:
        reset_effects(s, v);
        break;
    case FX_SPEED_INS:
        s->forced_ins = (int16_t)v;
        break;
    case FX_SPEED_ARP:
        s->forced_arp = (int16_t)v;
        break;
    case FX_SPEED_PIT:
        s->forced_pit = (int16_t)v;
        break;
    case FX_ARP3:
        inline_clear(s);
        s->inl[0] = 0;
        s->inl[1] = (int8_t)((v >> 4) & 15);
        s->inl[2] = (int8_t)(v & 15);
        s->inl_len = 3;
        s->inline_on = 1;
        s->forced_arp = -1;
        break;
    case FX_ARP4:
        inline_clear(s);
        s->inl[0] = 0;
        s->inl[1] = (int8_t)((v >> 8) & 15);
        s->inl[2] = (int8_t)((v >> 4) & 15);
        s->inl[3] = (int8_t)(v & 15);
        s->inl_len = 4;
        s->inline_on = 1;
        s->forced_arp = -1;
        break;
    case FX_ARPTAB:
        s->inline_on = 0;
        s->arp_tab = (uint8_t)(v < NARP ? v : 0);
        s->apos = 0;
        s->atick = 0;
        s->forced_arp = -1;
        break;
    default:                               /* FX_GLIDE is read before the note; FX_SPEED is the row's */
        break;
    }
}

static void read_cell(int c, const cell_t *cl, int transpose)
{
    cs_t *s = &cs[c];
    int f, glide = 0;
    for (f = 0; f < FX_SLOTS; f++)         /* the glide first: it changes what the note means */
        if (fx_type(cl->fx[f]) == FX_GLIDE) {
            s->pitch_slide = (uint32_t)fx_value(cl->fx[f]) & 0xFFFFu;
            s->glide = 1;
            glide = 1;
            break;
        }
    if (cl->note == NOTE_RST || (cl->note >= 1 && cl->note <= NOTE_MAX)) {
        int rst = cl->note == NOTE_RST;
        int read_note = (rst ? 4 * 12 : cl->note - 1) + transpose;   /* AT3's RST is a note, instrument 0 */
        s->has_new = 1;
        if (glide && !rst) {
            int goal = period_of(read_note), base = period_of(s->base_note);
            uint16_t pitched = (uint16_t)(base + fp_int(s->pitch));
            s->glide_final = (uint16_t)(goal - base);
            s->glide_goal = (uint16_t)goal;
            s->glide_init = (uint16_t)base;
            s->glide_inc = goal >= (int)pitched;
        } else {
            s->base_note = read_note;
            s->pitch = 0;
            s->pitch_slide = 0;
            s->glide = 0;
            if (rst || cl->ins != INS_NONE) {      /* an instrument alone does nothing */
                int k;
                s->vol_slide = 0;
                s->forced_arp = -1;
                s->apos = 0;
                s->atick = 0;
                s->forced_pit = -1;
                s->ppos = 0;
                s->ptick = 0;
                for (k = 0; k < NENV; k++) {
                    s->ipos[k] = 0;
                    s->itick[k] = 0;
                }
                s->forced_ins = -1;
                s->ins = rst || cl->ins >= MAX_INS ? INS_EMPTY : cl->ins;
            }
        }
    }
    for (f = 0; f < FX_SLOTS; f++) {
        int t = fx_type(cl->fx[f]);
        if (t != FX_NONE)
            apply_fx(s, t, fx_value(cl->fx[f]));
    }
}

/* ------------------------------------------------------- trailing effects --- */
static void glide_done(cs_t *s)
{
    s->pitch = (uint32_t)s->glide_final << 8;
    s->glide = 0;
    s->pitch_slide = 0;
}

static void glide_step(cs_t *s)
{
    int cur;
    if (!s->glide)
        return;
    s->pitch = s->glide_inc ? (s->pitch + s->pitch_slide) & FP_MASK : (s->pitch - s->pitch_slide) & FP_MASK;
    cur = (uint16_t)(s->glide_init + fp_int(s->pitch));
    if (cur == s->glide_goal)
        glide_done(s);
    else if (s->glide_goal > cur) {
        if (!s->glide_inc)
            glide_done(s);
    } else if (s->glide_inc)
        glide_done(s);
}

static void volume_step(cs_t *s)
{
    s->vol = (s->vol + s->vol_slide) & FP_MASK;
    if (fp_int(s->vol) & 0x8000)
        s->vol = 0;
    else if (fp_int(s->vol) > 15)
        s->vol = 15u << 8;
}

/* ------------------------------------------------------ the instrument --- */
static void instrument_frame(int c, int pit_val)
{
    cs_t *s = &cs[c];
    chan_t *ch = &player.ch[c];
    frame_t *f = &fr[c];
    const ins_t *in;
    ins_cell_t cell;
    int sw = s->sw_last, hw = 0, vol, link, k, retrig;

    f->hw = f->retrig = f->noise = f->tone = f->vol = 0;
    if (s->ins == INS_NONE || s->ins == INS_EMPTY || s->ins >= MAX_INS) {   /* the empty instrument */
        ch->link = LINK_NOSOFT;
        ch->vol = ch->level = 0;
        ch->noise = 0;
        ch->tone = 0;
        return;
    }
    in = &song.ins[s->ins];
    ins_cell(in, s->ipos[ENV_VOL], s->ipos[ENV_ARP], s->ipos[ENV_PITCH], s->ipos[ENV_NOISE], &cell);
    link = cell.link;
    f->noise = cell.noise;
    f->tone = link != LINK_HARD && link != LINK_NOSOFT;
    vol = cell.vol;
    retrig = s->has_new && s->itick[ENV_VOL] == 0 && cell.retrig;

    if (link == LINK_SOFT || link == LINK_SOFT_AND_HARD || link == LINK_SOFT_TO_HARD) {
        sw = period_of(wrap_to(s->track_note + cell.sw_arp, 127));
        sw += fp_signed(s->pitch);
        sw -= pit_val;
        sw -= cell.sw_pitch;
    }
    if (link == LINK_SOFT_TO_HARD) {
        hw = sw >> cell.ratio;
        if (cell.ratio > 0 && ((sw >> (cell.ratio - 1)) & 1))
            hw++;
        hw -= cell.hw_pitch;
    } else if (link == LINK_HARD || link == LINK_HARD_TO_SOFT || link == LINK_SOFT_AND_HARD) {
        if (cell.force_hw) {
            hw = cell.hw_period;
        } else {
            hw = period_of(wrap_to(s->track_note + cell.hw_arp, 127));
            hw += fp_signed(s->pitch);
            hw -= pit_val;
            hw -= cell.hw_pitch;
        }
    }
    if (link == LINK_HARD_TO_SOFT)
        sw = hw * (1 << cell.ratio);   /* multiply: hw may be negative before the wrap */
    sw = wrap_to(sw, 0xFFF);
    hw = wrap_to(hw, 0xFFFF);
    if (link != LINK_NOSOFT && link != LINK_HARD)
        s->sw_last = (uint16_t)sw;

    if (vol <= 15) {
        vol -= 15 - fp_int(s->vol);
        if (vol < 0)
            vol = 0;
    }
    f->vol = (uint8_t)vol;
    f->sw = (uint16_t)sw;
    if (vol == 16) {
        f->hw = 1;
        f->hw_period = (uint16_t)hw;
        f->shape = cell.shape;
        f->retrig = (uint8_t)retrig;
    }
    ch->link = (uint8_t)link;
    ch->vol = (uint8_t)vol;
    ch->level = (uint8_t)(vol <= 15 ? vol : player.chip.elevel >> 1);
    ch->noise = f->noise;
    ch->tone = f->tone;
    ch->period = (uint16_t)sw;
    ch->hw_period = (uint16_t)hw;

    for (k = 0; k < NENV; k++) {
        if (env_step(ins_env_ro(in, k), ins_env_speed(in, k, s->forced_ins), &s->ipos[k], &s->itick[k]) && k == ENV_VOL) {
            int j;
            for (j = 0; j < NENV; j++) {
                s->ipos[j] = 0;
                s->itick[j] = 0;
            }
            s->ins = INS_NONE;         /* a volume envelope without a loop ends the sound */
            break;
        }
    }
}

static void channel_tick(int c)
{
    cs_t *s = &cs[c];
    chan_t *ch = &player.ch[c];
    int arp = arp_read(s), pit;
    s->track_note = wrap_to(s->base_note + arp, 127);
    glide_step(s);
    if (!s->glide)
        s->pitch = (s->pitch + s->pitch_slide) & FP_MASK;
    volume_step(s);
    pit = pit_read(s);
    instrument_frame(c, pit);
    s->has_new = 0;
    ch->ins = s->ins;
    ch->note = (uint8_t)(s->track_note + 1);
    ch->track_vol = (uint8_t)fp_int(s->vol);
}

/* ---------------------------------------------------------- the registers --- */
static void build_registers(void)
{
    ymstate_t *st = &player.st;
    int c, noise_ch = -1, hw_ch = -1;
    for (c = 0; c < NCH; c++) {
        const frame_t *f = &fr[c];
        ymstate_tone(st, c, (f->tone || f->hw) ? f->sw : cs[c].sw_last);
        ymstate_mix(st, c, f->tone, f->noise > 0);
        ymstate_volume(st, c, f->vol);
        if (f->noise > 0)
            noise_ch = c;              /* the last channel asking for noise sets R6 */
        if (f->hw)
            hw_ch = c;
    }
    if (noise_ch >= 0)
        ymstate_noise(st, fr[noise_ch].noise);
    if (hw_ch >= 0) {
        const frame_t *f = &fr[hw_ch];
        int retrig = f->retrig || f->shape != last_shape;
        ymstate_env_period(st, f->hw_period);
        ymstate_env_shape(st, f->shape, retrig);
        if (retrig)
            last_shape = f->shape;
    }
}

/* --------------------------------------------------------------- the song --- */
static void read_row(void)
{
    const pos_t *p;
    const cell_t *cl[NCH];
    int c, f;
    if (player.ord >= song.nord)
        player.ord = 0;
    p = &song.ord[player.ord];
    for (c = 0; c < NCH; c++)
        cl[c] = song_cell_ro(&song, p->pat, c, player.row);
    for (c = 0; c < NCH; c++)              /* the speed first, as AT3's speed track */
        for (f = 0; cl[c] && f < FX_SLOTS; f++)
            if (fx_type(cl[c]->fx[f]) == FX_SPEED && fx_value(cl[c]->fx[f]) >= 1)
                player.speed = (uint8_t)fx_value(cl[c]->fx[f]);
    for (c = 0; c < NCH; c++)
        if (cl[c] && !player.ch[c].jam)
            read_cell(c, cl[c], p->transpose[c]);
}

static void advance(void)
{
    if (++player.row >= (uint16_t)song_pos_height(&song, player.ord)) {
        player.row = 0;
        if (player.loop_pat)
            return;
        if (++player.ord >= song.nord) {
            player.ord = song.loop < song.nord ? song.loop : 0;
            player.loops++;
            if (player.stop_at_end)
                player.playing = 0;
        }
    }
}

static void tick(void)
{
    int c;
    if (player.playing && player.tick == 0) {
        if (player.row_hook)
            player.row_hook();
        read_row();
    }
    for (c = 0; c < NCH; c++)
        channel_tick(c);
    build_registers();
    if (player.frame_hook) {
        uint8_t reg[16];
        ymstate_frame(&player.st, reg);
        player.frame_hook(reg);
    }
    ymstate_commit(&player.st, &player.chip);
    ymstate_end_frame(&player.st);
    if (player.playing) {
        player.frames++;
        if (++player.tick >= player.speed) {
            player.tick = 0;
            advance();
        }
    }
}

void player_step(void) { tick(); }

static uint32_t tick_len_now(void)
{
    uint32_t hz = song.tempo ? song.tempo : 50;
    return (out_rate << 16) / hz;
}

void player_set_filter(int on)
{
    player.filter = on != 0;
    ym_set_filter(&player.chip, player.filter);
}

static void channels_init(void)
{
    int c;
    mem0(cs, sizeof(cs));
    mem0(fr, sizeof(fr));
    for (c = 0; c < NCH; c++) {
        cs[c].vol = 15u << 8;
        cs[c].ins = INS_NONE;
        cs[c].forced_ins = cs[c].forced_arp = cs[c].forced_pit = -1;
        player.ch[c].ins = INS_NONE;
        player.ch[c].note = 0;
        player.ch[c].level = player.ch[c].vol = player.ch[c].noise = player.ch[c].tone = 0;
        player.ch[c].link = LINK_NOSOFT;
        player.ch[c].track_vol = 15;
        player.ch[c].period = player.ch[c].hw_period = 0;
    }
}

void player_reset_chips(void)
{
    int32_t lp[2], dc[2], dcx[2];
    int i;
    for (i = 0; i < 2; i++) {              /* the output filters keep their state: no thump */
        lp[i] = player.chip.lp[i];
        dc[i] = player.chip.dc[i];
        dcx[i] = player.chip.dc_x[i];
    }
    ym_reset(&player.chip, song_clock(&song), out_rate);
    ym_set_stereo(&player.chip, song.stereo < YM_NSTEREO ? song.stereo : YM_STEREO_MONO);
    ym_set_filter(&player.chip, player.filter);
    ym_mute(&player.chip, player.mute);
    for (i = 0; i < 2; i++) {
        player.chip.lp[i] = lp[i];
        player.chip.dc[i] = dc[i];
        player.chip.dc_x[i] = dcx[i];
    }
    ymstate_reset(&player.st);
    if (periods_clock != song_clock(&song) || periods_ref != song.ref_hz || periods[0] == 0) {
        song_periods(&song, periods);
        periods_clock = song_clock(&song);
        periods_ref = song.ref_hz;
    }
    channels_init();
    last_shape = 0xFF;
    player.tick = 0;
    player.speed = song.speed ? song.speed : 6;
    player.tick_len = tick_len_now();
}

void player_init(uint32_t out_hz)
{
    out_rate = out_hz;
    periods[0] = 0;
    player.mute = 0;
    player.filter = 0;
    player_reset_chips();
}

/* ------------------------------------------------------------ commands --- */
#define RING 64u
static struct {
    uint8_t cmd, b, c;
    uint16_t a;
} ring[RING];
static volatile uint32_t r_head, r_tail;

int player_post(uint8_t cmd, uint16_t a, uint8_t b, uint8_t c)
{
    uint32_t h = r_head;
    if (h - r_tail >= RING)
        return -1;
    ring[h % RING].cmd = cmd;
    ring[h % RING].a = a;
    ring[h % RING].b = b;
    ring[h % RING].c = c;
    __asm__ volatile("" ::: "memory");
    r_head = h + 1u;
    return 0;
}

static void jam_on(int c, int note, int ins)
{
    cell_t cl;
    int f;
    cl.note = (uint8_t)note;
    cl.ins = (uint8_t)ins;
    for (f = 0; f < FX_SLOTS; f++)
        cl.fx[f] = 0;
    reset_effects(&cs[c], 0);              /* the key plays clean: full volume, no slide, no arpeggio */
    cs[c].forced_arp = cs[c].forced_pit = -1;
    player.ch[c].jam = 1;
    read_cell(c, &cl, 0);
}

static void do_cmd(uint8_t cmd, uint16_t a, uint8_t b, uint8_t c)
{
    switch (cmd) {
    case PC_PLAY: {
        int ch;
        player_reset_chips();
        player.ord = a < song.nord ? a : 0;
        player.row = b < song_pos_height(&song, player.ord) ? b : 0;
        player.loop_pat = c;
        player.frames = player.loops = 0;
        player.tick_left = 0;
        for (ch = 0; ch < NCH; ch++)
            player.ch[ch].jam = 0;
        player.playing = 1;
        break;
    }
    case PC_STOP:
    case PC_RESET:
        player.playing = 0;
        player_reset_chips();
        break;
    case PC_JAM_ON:
        if (a < NCH && b >= 1u && b <= NOTE_MAX)
            jam_on(a, b, c < MAX_INS ? c : INS_EMPTY);
        break;
    case PC_JAM_OFF:
        if (a < NCH) {
            cell_t rst;
            int f;
            rst.note = NOTE_RST;
            rst.ins = INS_EMPTY;
            for (f = 0; f < FX_SLOTS; f++)
                rst.fx[f] = 0;
            read_cell(a, &rst, 0);
            player.ch[a].jam = 0;
        }
        break;
    case PC_MUTE:
        player.mute = (uint32_t)a | (uint32_t)b << 16;
        ym_mute(&player.chip, player.mute);
        break;
    case PC_INS: {
        int ch, k;
        for (ch = 0; ch < NCH; ch++)
            if (cs[ch].ins == a)
                for (k = 0; k < NENV; k++) {   /* an envelope that got shorter */
                    const env_t *e = ins_env_ro(&song.ins[a & (MAX_INS - 1)], k);
                    if (cs[ch].ipos[k] >= e->len) {
                        cs[ch].ipos[k] = 0;
                        cs[ch].itick[k] = 0;
                    }
                }
        break;
    }
    default:
        break;
    }
}

void player_run_commands(void)
{
    while (r_tail != r_head) {
        uint32_t t = r_tail % RING;
        do_cmd(ring[t].cmd, ring[t].a, ring[t].b, ring[t].c);
        r_tail++;
    }
}

static void render(int32_t *out, uint32_t n)
{
    if (player.lock) {                     /* the song is being loaded or saved: only the chip runs */
        ym_render_far(&player.chip, out, n);
        return;
    }
    player_run_commands();
    while (n) {
        uint32_t k;
        if (player.tick_left < (1u << 16)) {
            tick();
            player.tick_len = tick_len_now();
            player.tick_left += player.tick_len;
            if (player.stop_at_end && !player.playing)
                return;                    /* an export: it ends exactly at the loop */
            continue;
        }
        k = player.tick_left >> 16;
        if (k > n)
            k = n;
        ym_render_far(&player.chip, out, k);
        player.tick_left -= k << 16;
        out += 2u * k;
        n -= k;
    }
}

/* the safety net (as FM1-GM's): every sample the player hands on is clipped to 16 bits, which the
 * device scales by the master (Q12, up to 4096) >> 4 into its 24-bit output. A level no real mix
 * reaches (PLAYER_GUARD, 18 dB over the clip) means the engine's state is broken: the block is
 * dropped, the player stops and the chip starts over, a click rather than the noise. */
volatile uint32_t player_guard_trips;
volatile int32_t player_raw_peak;          /* the last block's peak before the clip */

void player_render(int32_t *out, uint32_t n)
{
    uint32_t i;
    int32_t m = 0;
    render(out, n);
    for (i = 0; i < 2u * n; i++) {
        int32_t v = out[i];
        if (v > m)
            m = v;
        else if (-v > m)
            m = -v;
        out[i] = v > PLAYER_CLIP ? PLAYER_CLIP : v < -PLAYER_CLIP ? -PLAYER_CLIP : v;
    }
    player_raw_peak = m;
    if (m > PLAYER_GUARD || m < 0) {       /* m < 0: -2^31, the one value with no magnitude */
        for (i = 0; i < 2u * n; i++)
            out[i] = 0;
        player.playing = 0;
        player_reset_chips();
        for (i = 0; i < 2u; i++)           /* the filters too, this time: they may be what broke */
            player.chip.lp[i] = player.chip.dc[i] = player.chip.dc_x[i] = 0;
        player_guard_trips++;
    }
}

#ifdef OM_HOST
void player_test_poison(void)              /* tests only: the output filter's state absurd, as memory gone bad */
{
    player.chip.dc[0] = player.chip.dc[1] = 1 << 30;
}

/* tests only: what still sounds: bit n a channel with a volume and its tone or noise open */
uint32_t player_hanging(void)
{
    uint32_t m = 0;
    int c;
    for (c = 0; c < NCH; c++) {
        uint8_t r7 = player.chip.reg[7];
        int open = !((r7 >> c) & 1) || !((r7 >> (c + 3)) & 1);
        if (player.chip.reg[8 + c] && open)
            m |= 1u << c;
    }
    return m;
}
#endif

void note_name(uint8_t note, char out[4])
{
    static const char NAMES[12][2] = {{'C', '-'}, {'C', '#'}, {'D', '-'}, {'D', '#'}, {'E', '-'}, {'F', '-'},
                                      {'F', '#'}, {'G', '-'}, {'G', '#'}, {'A', '-'}, {'A', '#'}, {'B', '-'}};
    if (note == NOTE_RST) {
        out[0] = 'R';
        out[1] = 'S';
        out[2] = 'T';
    } else if (note >= 1 && note <= NOTE_MAX) {
        int n = note - 1, o = n / 12;
        out[0] = NAMES[n % 12][0];
        out[1] = NAMES[n % 12][1];
        out[2] = (char)(o < 10 ? '0' + o : 'A');
    } else {
        out[0] = out[1] = out[2] = '-';
    }
    out[3] = 0;
}
