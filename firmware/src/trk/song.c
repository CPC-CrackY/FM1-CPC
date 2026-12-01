/* SPDX-License-Identifier: GPL-3.0-only */
/* FM1-CPC-Tracker: the song (song.h): tracks in the row pool, the effects, the defaults, the byte stream. */
#include "song.h"
#include "presets_ym.h"
#include "../dsp/ym2149.h"

static void mem0(void *p, uint32_t n)
{
    uint8_t *b = p;
    while (n--)
        *b++ = 0;
}

/* ------------------------------------------------------------ effects --- */
/* each effect: AT3's letter, the name in full (the header, the docs) and short, at most 9
 * characters, the width of a knob's quarter of the footer in the 6-pixel font (tests/host/trk_test.c
 * checks it); the number of hex digits as AT3's EffectUtil::getDigitCount; the largest value */
static const struct {
    char letter;
    uint8_t digits;
    const char *name, *brief;
} FX_INFO[FX_NTYPES] = {
    {'-', 0, "NO EFFECT", "NONE"},
    {'a', 2, "ARPEGGIO TABLE", "ARP TABLE"},
    {'b', 2, "ARPEGGIO 3 NOTES", "ARP 3"},
    {'c', 3, "ARPEGGIO 4 NOTES", "ARP 4"},
    {'d', 3, "PITCH DOWN", "PITCH DN"},
    {'e', 3, "FAST PITCH UP", "FAST UP"},
    {'f', 3, "FAST PITCH DOWN", "FAST DN"},
    {'g', 3, "PITCH GLIDE", "GLIDE"},
    {'i', 3, "VOLUME IN", "VOL IN"},
    {'o', 3, "VOLUME OUT", "VOL OUT"},
    {'p', 2, "PITCH TABLE", "PIT TABLE"},
    {'s', 2, "INSTRUMENT SPEED", "INS SPEED"},
    {'u', 3, "PITCH UP", "PITCH UP"},
    {'v', 1, "VOLUME", "VOLUME"},
    {'w', 2, "ARPEGGIO SPEED", "ARP SPEED"},
    {'x', 2, "PITCH TABLE SPEED", "PIT SPEED"},
    {'r', 1, "RESET", "RESET"},
    {'T', 2, "SPEED (TICKS/ROW)", "SPEED"},
};

uint16_t fx_make(int type, int value)
{
    if (type <= FX_NONE || type >= FX_NTYPES)
        return 0;
    if (type < FX_RESET)
        return (uint16_t)(type << 12 | (value & 0xFFF));
    return (uint16_t)(0x0800 | (type - FX_RESET) << 8 | (value & 0xFF));
}

int fx_type(uint16_t fx)
{
    int t = fx >> 12;
    if (t)
        return t;
    if (!(fx & 0x0800))
        return FX_NONE;
    t = FX_RESET + ((fx >> 8) & 7);
    return t < FX_NTYPES ? t : FX_NONE;
}

int fx_value(uint16_t fx)
{
    int t = fx_type(fx);
    if (t == FX_NONE)
        return 0;
    return t < FX_RESET ? fx & 0xFFF : fx & 0xFF;
}

int fx_digits(int type) { return type > FX_NONE && type < FX_NTYPES ? FX_INFO[type].digits : 0; }

int fx_max(int type)
{
    int d = fx_digits(type);
    return d ? (1 << (4 * d)) - 1 : 0;
}

char fx_letter(int type) { return type >= 0 && type < FX_NTYPES ? FX_INFO[type].letter : '-'; }
const char *fx_name(int type) { return type > FX_NONE && type < FX_NTYPES ? FX_INFO[type].name : 0; }
const char *fx_brief(int type) { return type > FX_NONE && type < FX_NTYPES ? FX_INFO[type].brief : 0; }

int fx_next(int type, int dir)
{
    if (type <= FX_NONE || type >= FX_NTYPES)
        return dir > 0 ? FX_NONE + 1 : FX_NTYPES - 1;
    type += dir > 0 ? 1 : -1;
    return type <= FX_NONE || type >= FX_NTYPES ? FX_NONE : type;
}

/* -------------------------------------------------------------- clocks --- */
static const struct {
    uint32_t hz;
    const char *name;
} CLOCKS[NCLK] = {
    {1000000u, "CPC 1MHZ"},
    {1773400u, "ZX 1.77MHZ"},
    {2000000u, "ST 2MHZ"},
    {1789773u, "MSX 1.79MHZ"},
    {1750000u, "PENTAGON"},
};

uint32_t clock_hz(int clk) { return CLOCKS[clk >= 0 && clk < NCLK ? clk : 0].hz; }
const char *clock_name(int clk) { return CLOCKS[clk >= 0 && clk < NCLK ? clk : 0].name; }
uint32_t song_clock(const song_t *s) { return clock_hz(s->clock); }

/* AT3's PsgPeriod::getPeriod: the frequency of a note is ref * 2^((n - 45) / 12) (n: 0..127, A-4 = 57
 * -> 2 * ref: the chip's tone is clock / (16 P)), and P = round(clock / 8 / frequency). The power of
 * two is exact, the twelve roots are constants: no libm on the device */
static const float ROOT12[12] = {1.000000000f, 1.059463094f, 1.122462048f, 1.189207115f, 1.259921050f, 1.334839854f,
                                 1.414213562f, 1.498307077f, 1.587401052f, 1.681792831f, 1.781797436f, 1.887748625f};

void song_periods(const song_t *s, uint16_t table[128])
{
    float k = (float)song_clock(s) / 8.0f / (float)(s->ref_hz ? s->ref_hz : 440);
    int n;
    for (n = 0; n < 128; n++) {
        int d = n - 45, q = d >= 0 ? d / 12 : -((-d + 11) / 12), r = d - q * 12;
        float p = k / ROOT12[r];                 /* k * 2^-(r/12) * 2^-q */
        int e;
        for (e = 0; e < q; e++)
            p *= 0.5f;
        for (e = 0; e > q; e--)
            p *= 2.0f;
        p += 0.5f;
        table[n] = p >= 65535.0f ? 65535u : (uint16_t)(uint32_t)p;
    }
}

/* ------------------------------------------------------------- tracks --- */
static void cells_clear(cell_t *c, uint32_t n)
{
    while (n--) {
        int f;
        c->note = NOTE_NONE;
        c->ins = INS_NONE;
        for (f = 0; f < FX_SLOTS; f++)
            c->fx[f] = 0;
        c++;
    }
}

static int cell_empty(const cell_t *c)
{
    int f;
    if (c->note || c->ins != INS_NONE)
        return 0;
    for (f = 0; f < FX_SLOTS; f++)
        if (c->fx[f])
            return 0;
    return 1;
}

int song_trk_empty(const song_t *s, int trk)
{
    uint32_t r;
    const cell_t *c;
    if (trk < 0 || trk >= MAX_TRK || s->trk[trk] == TRK_NONE)
        return 1;
    c = &s->pool[s->trk[trk]];
    for (r = 0; r < s->rows; r++, c++)
        if (!cell_empty(c))
            return 0;
    return 1;
}

int song_pat_empty(const song_t *s, int pat)
{
    int ch;
    for (ch = 0; ch < NCH; ch++)
        if (!song_trk_empty(s, s->pat[pat].trk[ch]))
            return 0;
    return 1;
}

const cell_t *song_cell_ro(const song_t *s, int pat, int ch, int row)
{
    int t;
    if (ch < 0 || ch >= NCH || pat < 0 || pat >= MAX_PAT || row < 0 || row >= s->rows)
        return 0;
    t = s->pat[pat].trk[ch];
    if (t < 0 || t >= MAX_TRK || s->trk[t] == TRK_NONE)
        return 0;
    return &s->pool[s->trk[t] + (uint32_t)row];
}

cell_t *song_cell(song_t *s, int pat, int ch, int row) { return (cell_t *)song_cell_ro(s, pat, ch, row); }

/* how many patterns' channels name a track */
static int trk_refs(const song_t *s, int trk)
{
    int p, ch, n = 0;
    for (p = 0; p < MAX_PAT; p++)
        for (ch = 0; ch < NCH; ch++)
            n += s->pat[p].trk[ch] == trk;
    return n;
}

/* a track no pattern names: prefer the given one */
static int trk_new(const song_t *s, int prefer)
{
    int t;
    if (prefer >= 0 && prefer < MAX_TRK && !trk_refs(s, prefer))
        return prefer;
    for (t = 0; t < MAX_TRK; t++)
        if (s->trk[t] == TRK_NONE && !trk_refs(s, t))
            return t;
    return -1;
}

/* allocates a track's rows (cleared); NULL when the pool is full */
static cell_t *trk_alloc(song_t *s, int t)
{
    if (t < 0 || t >= MAX_TRK)
        return 0;
    if (s->trk[t] == TRK_NONE) {
        if (s->pool_used + s->rows > POOL_ROWS)
            song_compact(s);
        if (s->pool_used + s->rows > POOL_ROWS)
            return 0;
        s->trk[t] = s->pool_used;
        cells_clear(&s->pool[s->pool_used], s->rows);
        s->pool_used = (uint16_t)(s->pool_used + s->rows);
    }
    return &s->pool[s->trk[t]];
}

cell_t *song_cell_w(song_t *s, int pat, int ch, int row)
{
    cell_t *c;
    if (ch < 0 || ch >= NCH || pat < 0 || pat >= MAX_PAT || row < 0 || row >= s->rows)
        return 0;
    c = trk_alloc(s, s->pat[pat].trk[ch]);
    return c ? c + row : 0;
}

void song_compact(song_t *s)
{
    /* every track with something in it that a pattern names, moved down in the order it was in */
    static uint8_t refd[MAX_TRK];
    uint32_t used = 0;
    int p, ch, t;
    for (t = 0; t < MAX_TRK; t++)
        refd[t] = 0;
    for (p = 0; p < MAX_PAT; p++)
        for (ch = 0; ch < NCH; ch++)
            if (s->pat[p].trk[ch] < MAX_TRK)
                refd[s->pat[p].trk[ch]] = 1;
    for (;;) {
        int bt = -1;
        uint32_t best = POOL_ROWS;
        for (t = 0; t < MAX_TRK; t++)
            if (s->trk[t] != TRK_NONE && s->trk[t] >= used && s->trk[t] < best) {
                best = s->trk[t];
                bt = t;
            }
        if (bt < 0)
            break;
        if (!refd[bt] || song_trk_empty(s, bt)) {
            s->trk[bt] = TRK_NONE;
            continue;
        }
        if (best != used) {
            uint32_t r;
            for (r = 0; r < s->rows; r++)
                s->pool[used + r] = s->pool[best + r];
            s->trk[bt] = (uint16_t)used;
        }
        used += s->rows;
    }
    s->pool_used = (uint16_t)used;
}

uint32_t song_pool_free(const song_t *s) { return (uint32_t)((POOL_ROWS - s->pool_used) / s->rows); }

int song_set_rows(song_t *s, int rows)
{
    /* after song_compact the tracks sit at k * old for k = 0..n-1; each moves to k * rows, front to
     * back when they shrink, back to front when they grow (so a move never lands on one not yet moved) */
    static uint16_t at[MAX_TRK];           /* the track at k * old */
    static cell_t tmp[MAX_ROWS];
    int t, k, n, old = s->rows, p;
    if (rows < 1 || rows > MAX_ROWS)
        return -1;
    if (rows == old)
        return 0;
    song_compact(s);
    n = s->pool_used / old;
    if ((uint32_t)n * (uint32_t)rows > POOL_ROWS)
        return -1;
    for (t = 0; t < MAX_TRK; t++)
        if (s->trk[t] != TRK_NONE)
            at[s->trk[t] / old] = (uint16_t)t;
    for (k = rows < old ? 0 : n - 1; k >= 0 && k < n; k += rows < old ? 1 : -1) {
        uint32_t from = (uint32_t)k * (uint32_t)old, to = (uint32_t)k * (uint32_t)rows, r;
        uint32_t keep = (uint32_t)(rows < old ? rows : old);
        for (r = 0; r < keep; r++)
            tmp[r] = s->pool[from + r];
        for (r = 0; r < keep; r++)
            s->pool[to + r] = tmp[r];
        if (rows > old)
            cells_clear(&s->pool[to + keep], (uint32_t)(rows - old));
        s->trk[at[k]] = (uint16_t)to;
    }
    s->rows = (uint8_t)rows;
    s->pool_used = (uint16_t)((uint32_t)n * (uint32_t)rows);
    for (p = 0; p < MAX_ORD; p++)
        if (s->ord[p].height > rows)
            s->ord[p].height = 0;
    return 0;
}

int song_ins_used(const song_t *s, int i)
{
    uint32_t r;
    for (r = 0; r < s->pool_used; r++)
        if (s->pool[r].ins == i)
            return 1;
    return 0;
}

/* ----------------------------------------------------------- patterns --- */
int song_pat_used(const song_t *s, int pat)
{
    int i, n = 0;
    for (i = 0; i < s->nord; i++)
        n += s->ord[i].pat == pat;
    return n;
}

int song_pat_free(const song_t *s)
{
    int p;
    for (p = 0; p < MAX_PAT; p++)
        if (!song_pat_used(s, p) && song_pat_empty(s, p))
            return p;
    return -1;
}

/* gives a pattern's channel a track of its own, with the rows of src (a track index, or TRK_NONE: empty) */
static int pat_own(song_t *s, int pat, int ch, int src)
{
    int old = s->pat[pat].trk[ch], t;
    cell_t *dst;
    if (src >= 0 && src < MAX_TRK && s->trk[src] != TRK_NONE && !song_trk_empty(s, src)) {
        s->pat[pat].trk[ch] = 0xFFFFu;     /* so that trk_new does not count this reference */
        t = trk_new(s, pat * NCH + ch);
        if (t < 0) {
            s->pat[pat].trk[ch] = (uint16_t)old;
            return -1;
        }
        s->pat[pat].trk[ch] = (uint16_t)t;
        dst = trk_alloc(s, t);
        if (!dst) {
            s->pat[pat].trk[ch] = (uint16_t)old;
            return -1;
        }
        {
            const cell_t *from = &s->pool[s->trk[src]];     /* trk_alloc may have compacted: src moved with it */
            uint32_t r;
            for (r = 0; r < s->rows; r++)
                dst[r] = from[r];
        }
    } else {
        s->pat[pat].trk[ch] = 0xFFFFu;
        t = trk_new(s, pat * NCH + ch);
        if (t < 0) {
            s->pat[pat].trk[ch] = (uint16_t)old;
            return -1;
        }
        s->pat[pat].trk[ch] = (uint16_t)t;
        s->trk[t] = TRK_NONE;
    }
    if (old < MAX_TRK && old != t && !trk_refs(s, old))
        s->trk[old] = TRK_NONE;
    return 0;
}

int song_pat_copy(song_t *s, int from, int to)
{
    int ch;
    if (from < 0 || from >= MAX_PAT || to < 0 || to >= MAX_PAT || from == to)
        return -1;
    for (ch = 0; ch < NCH; ch++) {
        int src = s->pat[from].trk[ch];
        if (pat_own(s, to, ch, src) < 0)
            return -1;
    }
    return 0;
}

int song_pat_link(song_t *s, int from, int to, int ch)
{
    int old;
    if (from < 0 || from >= MAX_PAT || to < 0 || to >= MAX_PAT || ch < 0 || ch >= NCH)
        return -1;
    old = s->pat[to].trk[ch];
    s->pat[to].trk[ch] = s->pat[from].trk[ch];
    if (old < MAX_TRK && !trk_refs(s, old))
        s->trk[old] = TRK_NONE;
    return 0;
}

int song_pat_unlink(song_t *s, int pat, int ch)
{
    int t;
    if (pat < 0 || pat >= MAX_PAT || ch < 0 || ch >= NCH)
        return -1;
    t = s->pat[pat].trk[ch];
    if (t >= MAX_TRK || trk_refs(s, t) < 2)
        return 0;
    return pat_own(s, pat, ch, t);
}

/* ---------------------------------------------------------- positions --- */
int song_pos_insert(song_t *s, int at)
{
    int i;
    if (s->nord >= MAX_ORD || at < 0 || at > s->nord)
        return -1;
    for (i = s->nord; i > at; i--)
        s->ord[i] = s->ord[i - 1];
    if (at == s->nord)
        s->ord[at] = s->ord[at ? at - 1 : 0];
    s->nord++;
    if (s->loop >= at && s->loop + 1 < s->nord)
        s->loop++;
    return 0;
}

int song_pos_delete(song_t *s, int at)
{
    int i;
    if (s->nord <= 1 || at < 0 || at >= s->nord)
        return -1;
    for (i = at; i + 1 < s->nord; i++)
        s->ord[i] = s->ord[i + 1];
    s->nord--;
    if (s->loop > at || s->loop >= s->nord)
        s->loop = s->loop > 0 ? (uint16_t)(s->loop - 1) : 0;
    return 0;
}

int song_pos_height(const song_t *s, int pos)
{
    int h = pos >= 0 && pos < MAX_ORD ? s->ord[pos].height : 0;
    return h < 1 || h > s->rows ? s->rows : h;
}

/* ------------------------------------------------------------ the song --- */
static void strcpy_ins_empty(ins_t *in)     /* instrument 0: silence */
{
    static const char NAME[] = "EMPTY";
    unsigned i;
    ins_init(in);
    for (i = 0; i < sizeof(NAME); i++)
        in->name[i] = NAME[i];
    in->mode = LINK_NOSOFT;
    in->volumeEnv.len = 1;
    in->volumeEnv.v[0] = 0;
}

void song_init(song_t *s)
{
    int p, ch, i;
    mem0(s, sizeof(*s) - sizeof(s->pool));
    s->rows = 64;
    s->speed = 6;
    s->tempo = 50;
    s->clock = CLK_CPC;
    s->stereo = YM_STEREO_ABC;
    s->ref_hz = 440;
    s->hl[0] = 4;
    s->hl[1] = 16;
    s->nord = 1;
    for (p = 0; p < MAX_PAT; p++)
        for (ch = 0; ch < NCH; ch++)
            s->pat[p].trk[ch] = (uint16_t)(p * NCH + ch);
    for (i = 0; i < MAX_TRK; i++)
        s->trk[i] = TRK_NONE;
    for (i = 0; i < MAX_INS; i++)
        ins_init(&s->ins[i]);
    strcpy_ins_empty(&s->ins[INS_EMPTY]);
    presets_default_song(s);
    s->pool_used = 0;
}

/* --------------------------------------------------------- the stream --- */
typedef struct {
    void (*put)(void *, const uint8_t *, uint32_t);
    void *ctx;
    uint32_t n;
} wr_t;

static void w8(wr_t *w, uint32_t v)
{
    uint8_t b = (uint8_t)v;
    w->put(w->ctx, &b, 1);
    w->n++;
}
static void w16(wr_t *w, uint32_t v)
{
    w8(w, v);
    w8(w, v >> 8);
}
static void wbytes(wr_t *w, const void *p, uint32_t n)
{
    w->put(w->ctx, p, n);
    w->n += n;
}

static void w_env(wr_t *w, const env_t *e)
{
    int k;
    w8(w, e->len);
    if (e->len) {
        w8(w, e->loop);
        w8(w, e->speed);
        for (k = 0; k < e->len; k++)
            w16(w, (uint16_t)e->v[k]);
    }
}

static void w_ins(wr_t *w, const ins_t *in)
{
    int k;
    wbytes(w, in->name, sizeof(in->name));
    w8(w, (uint32_t)(in->useHardwareEnvelope ? 1 : 0) | (uint32_t)(in->retrig ? 2 : 0));
    w8(w, in->mode);
    w8(w, in->hwRatio);
    w8(w, (uint8_t)in->hwArp);
    w16(w, (uint16_t)in->hwPitch);
    w8(w, in->hwEnvelopeShape);
    w16(w, in->hwEnvelopePeriod);
    w8(w, in->speed);
    for (k = 0; k < NENV; k++)
        w_env(w, ins_env_ro(in, k));
}

static int ins_blank(const ins_t *in)
{
    int k;
    if (in->name[0] || in->useHardwareEnvelope || in->mode != LINK_SOFT)
        return 0;
    for (k = 0; k < NENV; k++)
        if (ins_env_ro(in, k)->len)
            return 0;
    return 1;
}

static void w_tab(wr_t *w, int idx, const tab_t *t)
{
    w8(w, (uint32_t)idx);
    wbytes(w, t->name, sizeof(t->name));
    w_env(w, &t->e);
}

uint32_t song_write(const song_t *s, void (*put)(void *, const uint8_t *, uint32_t), void *ctx)
{
    wr_t w = {put, ctx, 0};
    int p, ch, i, n, r;
    wbytes(&w, SONG_MAGIC, 4);
    w8(&w, SONG_FORMAT);
    wbytes(&w, s->title, sizeof(s->title));
    wbytes(&w, s->author, sizeof(s->author));
    wbytes(&w, s->comment, sizeof(s->comment));
    w8(&w, s->rows);
    w8(&w, s->speed);
    w16(&w, s->tempo);
    w8(&w, s->clock);
    w8(&w, s->stereo);
    w16(&w, s->ref_hz);
    w8(&w, s->hl[0]);
    w8(&w, s->hl[1]);
    w16(&w, s->nord);
    w16(&w, s->loop);
    for (i = 1, n = 0; i < MAX_INS; i++)
        n += !ins_blank(&s->ins[i]);
    w16(&w, (uint32_t)n);
    for (i = 1; i < MAX_INS; i++)
        if (!ins_blank(&s->ins[i])) {
            w8(&w, (uint32_t)i);
            w_ins(&w, &s->ins[i]);
        }
    for (i = 1, n = 0; i < NARP; i++)
        n += s->arp[i].e.len != 0;
    w8(&w, (uint32_t)n);
    for (i = 1; i < NARP; i++)
        if (s->arp[i].e.len)
            w_tab(&w, i, &s->arp[i]);
    for (i = 1, n = 0; i < NPIT; i++)
        n += s->pit[i].e.len != 0;
    w8(&w, (uint32_t)n);
    for (i = 1; i < NPIT; i++)
        if (s->pit[i].e.len)
            w_tab(&w, i, &s->pit[i]);
    for (i = 0; i < s->nord; i++) {
        const pos_t *o = &s->ord[i];
        w8(&w, o->pat);
        w8(&w, o->height);
        for (ch = 0; ch < NCH; ch++)
            w8(&w, (uint8_t)o->transpose[ch]);
        w8(&w, o->marker);
    }
    /* the patterns that are played or have something in them, and the tracks they name */
    for (p = 0, n = 0; p < MAX_PAT; p++)
        n += song_pat_used(s, p) || !song_pat_empty(s, p);
    w16(&w, (uint32_t)n);
    for (p = 0; p < MAX_PAT; p++)
        if (song_pat_used(s, p) || !song_pat_empty(s, p)) {
            w8(&w, (uint32_t)p);
            for (ch = 0; ch < NCH; ch++)
                w16(&w, s->pat[p].trk[ch]);
        }
    {
        static uint8_t wanted[MAX_TRK];
        for (i = 0; i < MAX_TRK; i++)
            wanted[i] = 0;
        for (p = 0; p < MAX_PAT; p++)
            if (song_pat_used(s, p) || !song_pat_empty(s, p))
                for (ch = 0; ch < NCH; ch++)
                    if (s->pat[p].trk[ch] < MAX_TRK && !song_trk_empty(s, s->pat[p].trk[ch]))
                        wanted[s->pat[p].trk[ch]] = 1;
        for (i = 0, n = 0; i < MAX_TRK; i++)
            n += wanted[i];
        w16(&w, (uint32_t)n);
        for (i = 0; i < MAX_TRK; i++) {
            const cell_t *c;
            uint32_t skip = 0;
            if (!wanted[i])
                continue;
            w16(&w, (uint32_t)i);
            c = &s->pool[s->trk[i]];
            for (r = 0; r < s->rows; r++, c++) {
                int f;
                uint32_t m = (c->note ? 1u : 0u) | (c->ins != INS_NONE ? 2u : 0u);
                for (f = 0; f < FX_SLOTS; f++)
                    m |= c->fx[f] ? 4u << f : 0u;
                if (!m) {
                    if (++skip == 128u) {
                        w8(&w, 0x80u | 127u);
                        skip = 0;
                    }
                    continue;
                }
                if (skip)
                    w8(&w, 0x80u | (skip - 1u));
                skip = 0;
                w8(&w, m);
                if (m & 1u)
                    w8(&w, c->note);
                if (m & 2u)
                    w8(&w, c->ins);
                for (f = 0; f < FX_SLOTS; f++)
                    if (m & (4u << f))
                        w16(&w, c->fx[f]);
            }
            w8(&w, 0x40);                  /* the end of the track */
        }
    }
    w8(&w, 0xEE);
    return w.n;
}

typedef struct {
    int (*get)(void *);
    void *ctx;
    int bad;
} rd_t;

static uint32_t r8(rd_t *r)
{
    int v = r->get(r->ctx);
    if (v < 0) {
        r->bad = 1;
        return 0;
    }
    return (uint32_t)v;
}
static uint32_t r16(rd_t *r)
{
    uint32_t a = r8(r);
    return a | r8(r) << 8;
}
static void rbytes(rd_t *r, void *p, uint32_t n)
{
    uint8_t *b = p;
    while (n--)
        *b++ = (uint8_t)r8(r);
}

static void r_env(rd_t *r, env_t *e, int kind)
{
    int k;
    e->len = (uint8_t)r8(r);
    e->loop = MACRO_NONE;
    e->speed = 0;
    for (k = 0; k < MACRO_LEN; k++)
        e->v[k] = 0;
    if (e->len > MACRO_LEN) {
        r->bad = 1;
        e->len = 0;
    }
    if (e->len) {
        e->loop = (uint8_t)r8(r);
        e->speed = (uint8_t)r8(r);
        for (k = 0; k < e->len; k++)
            e->v[k] = (int16_t)r16(r);
    }
    env_clamp(e, kind);
}

static void r_ins(rd_t *r, ins_t *in)
{
    int k;
    uint32_t fl;
    ins_init(in);
    rbytes(r, in->name, sizeof(in->name));
    in->name[sizeof(in->name) - 1u] = 0;
    fl = r8(r);
    in->useHardwareEnvelope = (uint8_t)(fl & 1u);
    in->retrig = (uint8_t)((fl >> 1) & 1u);
    in->mode = (uint8_t)r8(r);
    if (in->mode >= NLINK) {
        in->mode = LINK_SOFT;
        r->bad = 1;
    }
    in->hwRatio = (uint8_t)(r8(r) & 7u);
    in->hwArp = (int8_t)r8(r);
    in->hwPitch = (int16_t)r16(r);
    in->hwEnvelopeShape = (uint8_t)(r8(r) & 15u);
    in->hwEnvelopePeriod = (uint16_t)r16(r);
    in->speed = (uint8_t)r8(r);
    for (k = 0; k < NENV; k++)
        r_env(r, ins_env(in, k), k);
}

uint32_t ins_write(const ins_t *in, void (*put)(void *, const uint8_t *, uint32_t), void *ctx)
{
    wr_t w = {put, ctx, 0};
    w_ins(&w, in);
    return w.n;
}

int ins_read(ins_t *in, int (*get)(void *), void *ctx)
{
    rd_t r = {get, ctx, 0};
    r_ins(&r, in);
    if (r.bad)
        ins_init(in);
    return r.bad ? -1 : 0;
}

static void r_tab(rd_t *r, tab_t *t, int kind)
{
    rbytes(r, t->name, sizeof(t->name));
    t->name[sizeof(t->name) - 1u] = 0;
    r_env(r, &t->e, kind);
}

int song_read(song_t *s, int (*get)(void *), void *ctx)
{
    rd_t r = {get, ctx, 0};
    char magic[4];
    int i, n, ch;
    rbytes(&r, magic, 4);
    if (magic[0] != 'F' || magic[1] != 'M' || magic[2] != '1' || magic[3] != 'C' || r8(&r) != SONG_FORMAT) {
        song_init(s);
        return -1;
    }
    song_init(s);
    mem0(s->arp, sizeof(s->arp));
    mem0(s->pit, sizeof(s->pit));
    for (i = 0; i < MAX_INS; i++)
        ins_init(&s->ins[i]);
    strcpy_ins_empty(&s->ins[INS_EMPTY]);
    rbytes(&r, s->title, sizeof(s->title));
    rbytes(&r, s->author, sizeof(s->author));
    rbytes(&r, s->comment, sizeof(s->comment));
    s->title[sizeof(s->title) - 1u] = s->author[sizeof(s->author) - 1u] = s->comment[sizeof(s->comment) - 1u] = 0;
    s->rows = (uint8_t)r8(&r);
    s->speed = (uint8_t)r8(&r);
    s->tempo = (uint16_t)r16(&r);
    s->clock = (uint8_t)r8(&r);
    s->stereo = (uint8_t)r8(&r);
    s->ref_hz = (uint16_t)r16(&r);
    s->hl[0] = (uint8_t)r8(&r);
    s->hl[1] = (uint8_t)r8(&r);
    s->nord = (uint16_t)r16(&r);
    s->loop = (uint16_t)r16(&r);
    if (s->rows < 1 || s->rows > MAX_ROWS || s->speed < 1 || s->tempo < 1 || s->tempo > 300 || s->clock >= NCLK ||
        s->stereo >= YM_NSTEREO || s->ref_hz < 100 || s->ref_hz > 1000 || s->nord < 1 || s->nord > MAX_ORD ||
        s->loop >= s->nord)
        r.bad = 1;
    if (r.bad) {
        song_init(s);
        return -1;
    }
    n = (int)r16(&r);
    for (i = 0; i < n && !r.bad; i++) {
        uint32_t idx = r8(&r);
        if (idx < 1 || idx >= MAX_INS) {
            r.bad = 1;
            break;
        }
        r_ins(&r, &s->ins[idx]);
    }
    n = (int)r8(&r);
    for (i = 0; i < n && !r.bad; i++) {
        uint32_t idx = r8(&r);
        if (idx < 1 || idx >= NARP) {
            r.bad = 1;
            break;
        }
        r_tab(&r, &s->arp[idx], ENV_ARP);
    }
    n = (int)r8(&r);
    for (i = 0; i < n && !r.bad; i++) {
        uint32_t idx = r8(&r);
        if (idx < 1 || idx >= NPIT) {
            r.bad = 1;
            break;
        }
        r_tab(&r, &s->pit[idx], ENV_PITCH);
    }
    for (i = 0; i < s->nord && !r.bad; i++) {
        pos_t *o = &s->ord[i];
        o->pat = (uint8_t)r8(&r);
        o->height = (uint8_t)r8(&r);
        if (o->height > s->rows)
            o->height = 0;
        for (ch = 0; ch < NCH; ch++)
            o->transpose[ch] = (int8_t)r8(&r);
        o->marker = (uint8_t)r8(&r);
    }
    n = (int)r16(&r);
    for (i = 0; i < n && !r.bad; i++) {
        uint32_t p = r8(&r);
        for (ch = 0; ch < NCH; ch++) {
            uint32_t t = r16(&r);
            if (t >= MAX_TRK)
                r.bad = 1;
            else
                s->pat[p].trk[ch] = (uint16_t)t;
        }
    }
    n = (int)r16(&r);
    for (i = 0; i < n && !r.bad; i++) {
        uint32_t t = r16(&r), row = 0;
        cell_t *c;
        if (t >= MAX_TRK || s->trk[t] != TRK_NONE || s->pool_used + s->rows > POOL_ROWS) {
            r.bad = 1;
            break;
        }
        s->trk[t] = s->pool_used;
        c = &s->pool[s->pool_used];
        cells_clear(c, s->rows);
        s->pool_used = (uint16_t)(s->pool_used + s->rows);
        for (;;) {
            uint32_t m = r8(&r);
            int f;
            if (r.bad || m == 0x40u)
                break;
            if (m & 0x80u) {
                row += (m & 0x7Fu) + 1u;
                continue;
            }
            if (m & 0x40u || row >= s->rows) {
                r.bad = 1;
                break;
            }
            if (m & 1u) {
                c[row].note = (uint8_t)r8(&r);
                if (c[row].note > NOTE_MAX && c[row].note != NOTE_RST)
                    c[row].note = NOTE_NONE;
            }
            if (m & 2u) {
                c[row].ins = (uint8_t)r8(&r);
                if (c[row].ins >= MAX_INS)
                    c[row].ins = INS_NONE;
            }
            for (f = 0; f < FX_SLOTS; f++)
                if (m & (4u << f)) {
                    uint16_t fx = (uint16_t)r16(&r);
                    c[row].fx[f] = fx_make(fx_type(fx), fx_value(fx));     /* a value that is not an effect: none */
                }
            row++;
        }
    }
    if (r8(&r) != 0xEEu)
        r.bad = 1;
    if (r.bad) {
        song_init(s);
        return -1;
    }
    return 0;
}
