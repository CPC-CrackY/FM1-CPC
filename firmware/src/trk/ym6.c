/* SPDX-License-Identifier: GPL-3.0-only */
/* FM1-CPC-Tracker: the YM6 export (ym6.h). The song is played with player_step() as many times as the
 * layout needs; every pass produces the same frames, which the passes check against each other. */
#include "ym6.h"
#include "player.h"

#define NPLAYED 14                     /* R0..R13 come from the player, R14 and R15 are zeros */
#define POLL_EVERY 1024u
#define MAX_LIMIT 250000000u           /* 16 bytes a frame must fit in 32 bits */

static struct {
    ym6_sink_fn sink;
    void *ctx;
    ym6_poll_fn poll;
    void *poll_ctx;
    uint8_t stage[YM6_CHUNK];
    uint32_t n;                        /* bytes waiting in stage */
    int err;                           /* the sink refused */
    uint32_t k;                        /* frames played in this pass */
    uint32_t limit;                    /* the pass ends in error if it has not finished by then */
    int limit_err;
    uint32_t want_loops;               /* the pass ends when the song has looped more often */
    uint32_t done, total;              /* frames played in the earlier passes, in all passes */
    uint32_t loop_pos, loop_frame;
    uint8_t loop_seen;
    uint8_t col;                       /* the register one column pass writes */
    uint8_t first, count;              /* the registers one scratch pass keeps */
    uint8_t *work;
    uint32_t nframes;                  /* the frames a data pass must see */
} g;

typedef struct {
    uint8_t lock, loop_pat, stop_at_end;
    void (*frame_hook)(const uint8_t reg[16]);
    void (*row_hook)(void);
    uint16_t ord, row;
    uint32_t frames, loops;
} saved_t;

/* ----------------------------------------------------------------- output --- */
static int flush(void)
{
    if (g.n && !g.err && g.sink(g.ctx, g.stage, g.n))
        g.err = 1;
    g.n = 0;
    return g.err;
}

static void out_bytes(const uint8_t *p, uint32_t n)
{
    while (n && !g.err) {
        uint32_t k = YM6_CHUNK - g.n, i;
        if (k > n)
            k = n;
        for (i = 0; i < k; i++)
            g.stage[g.n + i] = p[i];
        g.n += k;
        p += k;
        n -= k;
        if (g.n == YM6_CHUNK)
            flush();
    }
}

static void out_zeros(uint32_t n)
{
    static const uint8_t Z[16];
    while (n && !g.err) {
        uint32_t k = n < sizeof(Z) ? n : (uint32_t)sizeof(Z);
        out_bytes(Z, k);
        n -= k;
    }
}

static void put16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

static void put32(uint8_t *p, uint32_t v)
{
    put16(p, v >> 16);
    put16(p + 2, v);
}

/* ------------------------------------------------------------------ hooks --- */
static void hook_flat(const uint8_t reg[16])
{
    uint8_t *p = g.stage + g.n;
    int i;
    for (i = 0; i < NPLAYED; i++)
        p[i] = reg[i];
    p[14] = p[15] = 0;
    g.n += 16;
}

static void hook_col(const uint8_t reg[16]) { g.stage[g.n++] = reg[g.col]; }

static void hook_work(const uint8_t reg[16])
{
    if (g.k < g.nframes) {
        uint32_t j;
        for (j = 0; j < g.count; j++)
            g.work[j * g.nframes + g.k] = reg[g.first + j];
    }
}

static void row_loop(void)                 /* the loop position's first row, the first time: the loop frame */
{
    if (!g.loop_seen && player.ord == g.loop_pos && player.row == 0) {
        g.loop_seen = 1;
        g.loop_frame = player.frames;
    }
}

/* ------------------------------------------------------------------ passes --- */
static void begin(saved_t *s)
{
    s->lock = player.lock;
    s->loop_pat = player.loop_pat;
    s->stop_at_end = player.stop_at_end;
    s->frame_hook = player.frame_hook;
    s->row_hook = player.row_hook;
    s->ord = player.ord;
    s->row = player.row;
    s->frames = player.frames;
    s->loops = player.loops;
    player.lock = 1;
    player.stop_at_end = 0;
}

static void end(const saved_t *s)
{
    player_run_commands();
    player_post(PC_STOP, 0, 0, 0);
    player_run_commands();                 /* stopped, the chip reset */
    player.frame_hook = s->frame_hook;
    player.row_hook = s->row_hook;
    player.stop_at_end = s->stop_at_end;
    player.loop_pat = s->loop_pat;
    player.ord = s->ord;
    player.row = s->row;
    player.frames = s->frames;
    player.loops = s->loops;
    player.lock = s->lock;
}

/* one play of the song from its start, to the end (and the extra loops): the frames played, or an error */
static int pass(void (*frame)(const uint8_t reg[16]), void (*row)(void))
{
    player_run_commands();                 /* what is queued first: the ring then has room */
    player_post(PC_PLAY, 0, 0, 0);
    player_run_commands();
    player.frame_hook = frame;
    player.row_hook = row;
    g.k = 0;
    for (;;) {
        player_step();
        g.k++;
        if (g.n >= YM6_CHUNK && flush())
            return YM6_E_SINK;
        if (g.poll && g.k % POLL_EVERY == 0 && g.poll(g.poll_ctx, g.done + g.k, g.total))
            return YM6_E_CANCEL;
        if (player.loops > g.want_loops)
            return YM6_OK;
        if (g.k >= g.limit)
            return g.limit_err;
    }
}

static int count_pass(const ym6_opts_t *o, ym6_info_t *inf)
{
    int rc;
    g.loop_pos = song.loop < song.nord ? song.loop : 0;
    g.loop_seen = 0;
    g.loop_frame = 0;
    g.want_loops = o->extra_loops;
    g.limit = o->max_frames ? o->max_frames : YM6_MAX_FRAMES;
    if (g.limit > MAX_LIMIT)
        g.limit = MAX_LIMIT;
    g.limit_err = YM6_E_TOO_LONG;
    g.total = 0;
    rc = pass(0, row_loop);
    g.done += g.k;
    if (rc == YM6_OK) {
        inf->frames = g.k;
        inf->loop_frame = g.loop_frame;
        inf->passes = 1;
    }
    return rc;
}

static int data_pass(void (*frame)(const uint8_t reg[16]), ym6_info_t *inf)
{
    int rc;
    g.nframes = inf->frames;
    g.limit = inf->frames;
    g.limit_err = YM6_E_REPLAY;
    rc = pass(frame, 0);
    g.done += g.k;
    if (rc == YM6_OK && g.k != inf->frames)
        rc = YM6_E_REPLAY;
    if (rc == YM6_OK)
        inf->passes++;
    return rc;
}

/* the registers a data pass writes at once: 1, or as many as the scratch buffer has room for */
static uint32_t per_pass(const ym6_opts_t *o, uint32_t frames)
{
    uint32_t per = o->work ? o->work_size / frames : 0;
    return per > NPLAYED ? NPLAYED : per;
}

static uint32_t data_passes(const ym6_opts_t *o, uint32_t frames)
{
    uint32_t per = per_pass(o, frames);
    if (!o->interleaved)
        return 1;
    return per ? (NPLAYED + per - 1u) / per : NPLAYED;
}

static int data_interleaved(const ym6_opts_t *o, ym6_info_t *inf)
{
    uint32_t n = inf->frames, per = per_pass(o, n), c;
    for (c = 0; c < NPLAYED; c += per ? per : 1u) {
        int rc;
        if (per) {
            uint32_t m = NPLAYED - c < per ? NPLAYED - c : per, j;
            g.work = o->work;
            g.first = (uint8_t)c;
            g.count = (uint8_t)m;
            rc = data_pass(hook_work, inf);
            for (j = 0; rc == YM6_OK && j < m; j++)
                out_bytes(o->work + j * n, n);
        } else {
            g.col = (uint8_t)c;
            rc = data_pass(hook_col, inf);
        }
        if (rc == YM6_OK && g.err)
            rc = YM6_E_SINK;
        if (rc != YM6_OK)
            return rc;
    }
    out_zeros(2u * n);                     /* R14, R15 */
    return g.err ? YM6_E_SINK : YM6_OK;
}

/* ------------------------------------------------------------------ the file --- */
typedef struct {
    const char *s;
    uint32_t n;
} str_t;

static str_t str_of(const char *given, const char *own, uint32_t own_max)
{
    str_t r;
    uint32_t max = given ? YM6_STR_MAX : own_max;
    r.s = given ? given : own;
    r.n = 0;
    while (r.n < max && r.s[r.n])
        r.n++;
    return r;
}

static void out_str(const str_t *t)        /* control characters other than a line feed are spaces */
{
    uint32_t i;
    for (i = 0; i < t->n; i++) {
        uint8_t c = (uint8_t)t->s[i];
        if ((c < 0x20u && c != '\n') || c == 0x7Fu)
            c = ' ';
        out_bytes(&c, 1);
    }
    out_zeros(1);
}

static void strings(const ym6_opts_t *o, str_t t[3])
{
    t[0] = str_of(o->name, song.title, TITLE_LEN);
    t[1] = str_of(o->author, song.author, TITLE_LEN);
    t[2] = str_of(o->comment, song.comment, COMMENT_LEN);
}

static void fill_info(const ym6_opts_t *o, ym6_info_t *inf)
{
    str_t t[3];
    strings(o, t);
    inf->clock = song_clock(&song);
    inf->rate = song.tempo ? song.tempo : 50u;
    inf->interleaved = o->interleaved != 0;
    inf->bytes = YM6_HEADER + t[0].n + t[1].n + t[2].n + 3u + 16u * inf->frames + 4u;
}

static int write_file(const ym6_opts_t *o, ym6_info_t *inf)
{
    static const uint8_t TAIL[4] = {'E', 'n', 'd', '!'};
    uint8_t h[YM6_HEADER] = {'Y', 'M', '6', '!', 'L', 'e', 'O', 'n', 'A', 'r', 'D', '!'};
    str_t t[3];
    int rc;
    uint32_t i;
    strings(o, t);
    put32(h + 12, inf->frames);
    put32(h + 16, inf->interleaved ? 1u : 0u);
    put16(h + 20, 0);                      /* no digidrums */
    put32(h + 22, inf->clock);
    put16(h + 26, inf->rate);
    put32(h + 28, inf->loop_frame);
    put16(h + 32, 0);                      /* no additional data */
    out_bytes(h, YM6_HEADER);
    for (i = 0; i < 3; i++)
        out_str(&t[i]);
    if (g.err)
        return YM6_E_SINK;
    g.total = inf->frames * (1u + data_passes(o, inf->frames));
    if (inf->interleaved) {
        rc = data_interleaved(o, inf);
    } else {
        flush();                           /* the frames go 16 bytes a time: the stage starts empty */
        rc = g.err ? YM6_E_SINK : data_pass(hook_flat, inf);
    }
    if (rc != YM6_OK)
        return rc;
    out_bytes(TAIL, 4);
    return flush() ? YM6_E_SINK : YM6_OK;
}

/* ------------------------------------------------------------------ the API --- */
void ym6_opts_default(ym6_opts_t *o)
{
    uint8_t *b = (uint8_t *)o;
    uint32_t i;
    for (i = 0; i < sizeof(*o); i++)
        b[i] = 0;
    o->interleaved = 1;
}

static int run(ym6_sink_fn sink, void *ctx, const ym6_opts_t *opts, ym6_info_t *info)
{
    ym6_opts_t def;
    ym6_info_t inf;
    saved_t sv;
    int rc;
    uint8_t *b = (uint8_t *)&inf;
    uint32_t i;
    for (i = 0; i < sizeof(inf); i++)
        b[i] = 0;
    if (!opts) {
        ym6_opts_default(&def);
        opts = &def;
    }
    g.sink = sink;
    g.ctx = ctx;
    g.poll = opts->poll;
    g.poll_ctx = opts->poll_ctx;
    g.n = 0;
    g.err = 0;
    g.done = 0;
    begin(&sv);
    rc = count_pass(opts, &inf);
    if (rc == YM6_OK) {
        fill_info(opts, &inf);
        if (sink)
            rc = write_file(opts, &inf);
    }
    end(&sv);
    if (info)
        *info = inf;
    return rc;
}

int ym6_measure(const ym6_opts_t *opts, ym6_info_t *info) { return run(0, 0, opts, info); }

int ym6_export(ym6_sink_fn sink, void *ctx, const ym6_opts_t *opts, ym6_info_t *info)
{
    if (!sink) {
        if (info) {
            uint8_t *b = (uint8_t *)info;
            uint32_t i;
            for (i = 0; i < sizeof(*info); i++)
                b[i] = 0;
        }
        return YM6_E_ARG;
    }
    return run(sink, ctx, opts, info);
}

int ym6_mem_sink(void *ctx, const uint8_t *data, uint32_t n)
{
    ym6_mem_t *m = ctx;
    uint32_t i;
    if (m->len > m->cap || n > m->cap - m->len)
        return 1;
    for (i = 0; i < n; i++)
        m->data[m->len + i] = data[i];
    m->len += n;
    return 0;
}
