/* SPDX-License-Identifier: GPL-3.0-only */
/* FM1-CPC-Tracker on the host: the whole app (UI, settings, tracker, the YM2149) against a simulated
 * FM-1 driven by a script. Audio goes to a WAV, the screen to PNGs, the lights to text. The
 * device-only parts (HAL, USB, OTA, flash driver) are replaced by plat.h implemented here. (FM1-GM's
 * gm_host, from FoMni's and X0X's.)
 *
 *   drive_host SCRIPT [OUTDIR]
 *
 * Script, one command per line (# comments):
 *   wait MS                      run the device for MS milliseconds
 *   press BTN | release BTN | tap BTN | hold BTN MS   (BTN: FX SEL ENV LFO EDIT GLO HOME SAVE ARP SEQ PLAY
 *                                REC OCT- OCT+)
 *   key K down|up | tapkey K     (K: 0..26 = F3..G5 at octave 0)
 *   turn ENC N [MS]              (ENC: SELECT ALGO PRESET K1 K2 K3 K4; N detents, MS apart, default 80)
 *   spin ENC N                   N detents at once, exactly N (no acceleration)
 *   master N                     MASTER pot 0..4096
 *   battery N                    the battery: 0..3 bars, 4 powered over USB (the default)
 *   midi B0 B1 B2                incoming USB MIDI message (hex bytes)
 *   wav FILE | wavstop           start / stop recording the output
 *   peakreset                    restart the output peak (expect peak_db_min / peak_db_max)
 *   shot FILE.png                save the screen (a %02d in the name: the shot's number, for a repeat)
 *   leds                         print the lit buttons and keys
 *   expect WHAT VALUE            check state: exit 1 on mismatch; VALUE "<N" / ">N" is a bound, "!N" not N
 *                                (see expect() for WHAT: ui cursor, song, cells, instruments, player, link)
 *   expectstr WHAT VALUE         check a text: title | insname I | msg (the message line); VALUE has no spaces
 *                                ("_" is one, "-" is empty; msg: it contains VALUE)
 *   reboot                       re-run boot from the simulated flash (persistence test)
 *   sysex HEX ..                 a SysEx message to the link (the bytes between F0 and F7); the
 *                                answer is printed (expect sxst: its status)
 *   linkcopy SRC DST             object SRC read whole over the link and written to DST, as the web
 *                                editor does, then read back and compared (link.c's object numbers)
 *   export_ym6 FILE              the song as a YM6 file, written straight from the exporter (the
 *                                player stopped first); expect ym6bytes / ym6frames are its size
 *   linkexport FILE              the same through the link: EXPORT, then READ 257 chunk by chunk with
 *                                their CRCs checked; the file is written to FILE
 *   serve                        the link on stdin and stdout until "quit" (tools/fm1cpc_link.py --sim)
 *   echo TEXT
 *   repeat N ... endrepeat       the lines between run N times (up to 4 nested)
 */
#define OM_HOST 1
#define _POSIX_C_SOURCE 199309L      /* clock_gettime under -std=c99 (Linux) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include <time.h>
#define __attribute__(x)

/* ------------------------------------------------------------ screen --- */
static uint16_t fb[240 * 240];          /* RGB565, byte-swapped as the panel takes it (gfx.c) */
static void lcd_sync(void) {}
static void lcd_fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint16_t c)
{
    uint32_t i, j;
    uint16_t sc = (uint16_t)(((c >> 8) & 0xFFu) | ((c & 0xFFu) << 8));
    for (j = y; j < y + h && j < 240u; j++)
        for (i = x; i < x + w && i < 240u; i++)
            fb[j * 240u + i] = sc;
}
static uint32_t blits;
static void lcd_blit(uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint16_t *px)
{
    uint32_t i, j;
    blits++;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            if (x + i < 240u && y + j < 240u)
                fb[(y + j) * 240u + x + i] = px[j * w + i];
}
/* text that runs off the screen, or out of its box, loses letters ("REAK TO ROW"): the simulator stops */
static void host_text_clipped(const char *what, const char *s)
{
    fprintf(stderr, "screen: %s \"%s\" does not fit\n", what, s);
    exit(1);
}
#define HOST_TEXT_CLIPPED host_text_clipped
#include "../firmware/src/gfx.c"
static unsigned str_len(const char *s) { return (unsigned)strlen(s); }
static void str_cpy(char *d, const char *s, unsigned max)
{
    unsigned i = 0;
    while (s[i] && i + 1 < max) {
        d[i] = s[i];
        i++;
    }
    d[i] = 0;
}
static void fmt_fix(char *b, int32_t v, int decimals)
{
    char t[12];
    int n = 0, neg = v < 0, i;
    uint32_t u = (uint32_t)(neg ? -v : v);
    do {
        t[n++] = (char)('0' + u % 10u);
        u /= 10u;
        if (n == decimals)
            t[n++] = '.';
    } while (u || n <= decimals);
    if (neg)
        t[n++] = '-';
    for (i = 0; i < n; i++)
        b[i] = t[n - 1 - i];
    b[n] = 0;
}
static void fmt_int(char *b, int32_t v) { fmt_fix(b, v, 0); }
#include "../firmware/src/lz4.c"


/* ---------------------------------------------------------- platform --- */
#include "../firmware/src/app/plat.h"

static uint32_t now_ms, held_btn, held_keys, master = 2048;
static int32_t enc_acc[NE];
static uint32_t lit_btn, lit_keys;

uint32_t plat_ms(void) { return now_ms; }
uint32_t plat_buttons(void) { return held_btn; }
uint32_t plat_keys(void) { return held_keys; }
int32_t plat_enc(int role)
{
    int32_t v = enc_acc[role];
    enc_acc[role] = 0;
    return v;
}
uint32_t plat_master(void) { return master; }
static int battery = 4;
int plat_battery(void) { return battery; }
int plat_battery_adc(void)
{
    static const int ADC[4] = {520, 545, 575, 600};   /* a reading inside each level (battery.h) */
    return battery >= 0 && battery < 4 ? ADC[battery] : -1;
}
void plat_leds(uint32_t b, uint32_t k)
{
    lit_btn = b;
    lit_keys = k;
}
static int glow_on = 1;                 /* the device's button glow (plat_glow); the lights printed are the bright ones */
void plat_glow(int on) { glow_on = on; }
void plat_play_red(int red) { (void)red; }      /* the device's PLAY colour: green, red while recording */

#define MQ 256
static uint32_t min_q[MQ], mi_w, mi_r;
static FILE *midi_log;
static uint32_t midi_out_count, clock_out_count;
static int out_on_note = -1, out_on_chan = -1;   /* the last note on sent on MIDI out */
int plat_midi_in(uint32_t *pkt)
{
    if (mi_r == mi_w)
        return 0;
    *pkt = min_q[mi_r++ % MQ];
    return 1;
}
void plat_midi_out(uint32_t pkt)
{
    midi_out_count++;
    if (((pkt >> 8) & 0xFF) == 0xF8) {
        clock_out_count++;
        return;
    }
    if (((pkt >> 8) & 0xF0) == 0x90 && (pkt >> 24)) {
        out_on_note = (int)((pkt >> 16) & 0x7F);
        out_on_chan = (int)((pkt >> 8) & 0x0F) + 1;
    }
    if (midi_log)
        fprintf(midi_log, "%u ms: %02X %02X %02X\n", now_ms, (pkt >> 8) & 0xFF, (pkt >> 16) & 0xFF, (pkt >> 24) & 0xFF);
}

/* flash: a simulated NOR (erase -> 0xFF, programming clears bits), kept across a simulated reboot,
 * under the firmware's own storage.c */
#include "ro_mem.h"
static uint8_t nor[0x100000];
static uint32_t store_writes;                    /* sectors erased: one a save of an object, or a song's sector */
static const uint8_t flash_ok = 1;
static int st_read(uint32_t off, void *dst, uint32_t n) { memcpy(dst, nor + off, n); return 0; }
static int st_erase(uint32_t off)
{
    memset(nor + off, 0xFF, 4096);
    store_writes++;
    return 0;
}
static int st_prog(uint32_t off, const void *src, uint32_t n)
{
    const uint8_t *p = src;
    uint32_t i;
    if ((off & 0xFFu) + n > 256u) {
        fprintf(stderr, "flash: a program crosses a page at %#x\n", off);
        exit(1);
    }
    if (ro_mem(src)) {
        fprintf(stderr, "flash: a program at %#x from read-only memory (the device's XIP flash)\n", off);
        exit(1);
    }
    for (i = 0; i < n; i++)
        nor[off + i] &= p[i];
    return 0;
}
#include "../firmware/src/storage.c"
#include "../firmware/src/app/plat_store.c"

static uint32_t cpu_pct;
uint32_t plat_cpu_pct(void) { return cpu_pct; }
uint32_t plat_cpu_peak_pct(void) { return cpu_pct; }
uint32_t plat_xruns(void) { return 0; }

/* -------------------------------------------------------------- app --- */
#include "../firmware/src/app/app.h"
song_t song;
#include "../firmware/src/app/settings.c"
#include "../firmware/src/app/ui.c"
/* the SysEx link, fed by the script's "sysex" lines; its answers are printed */
static uint8_t sx_in[1024];
static uint32_t sx_n, sx_pending;
static int link_rx(const uint8_t **p, uint32_t *n)
{
    if (!sx_pending)
        return 0;
    *p = sx_in;
    *n = sx_n;
    return 1;
}
static void link_rx_done(void) { sx_pending = 0; }
static uint8_t sx_last[1024];
static uint32_t sx_last_n;
static int sx_quiet, sx_serve, sx_st[8];       /* sx_st: each answer's status, by command (-1: none) */
static int link_tx(const uint8_t *p, uint32_t n)
{
    uint32_t i;
    memcpy(sx_last, p, n < sizeof sx_last ? n : sizeof sx_last);
    sx_last_n = n;
    if (n >= 7u)
        sx_st[p[4] & 7u] = p[5];
    if (sx_serve) {                             /* "serve": every answer whole, one "M" line each */
        printf("M");
        for (i = 0; i < n; i++)
            printf(" %02X", p[i]);
        printf("\n");
        return 0;
    }
    if (sx_quiet)
        return 0;
    printf("  sysex <");
    for (i = 0; i < n && i < 24u; i++)
        printf(" %02X", p[i]);
    printf(n > 24u ? " ... (%u bytes)\n" : "\n", n);
    return 0;
}
#include "../firmware/src/app/link.c"

/* ---------------------------------------------------------- outputs --- */
static void png_write(const char *path)
{
    /* RGB PNG with stored (uncompressed) deflate blocks: no zlib needed */
    static uint8_t raw[240 * (1 + 240 * 3)];
    FILE *f = fopen(path, "wb");
    uint32_t crc_t[256], i, j, k, n = 0, a = 1, b = 0, pos, len = sizeof raw;
    uint8_t hdr[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    if (!f) {
        fprintf(stderr, "cannot write %s\n", path);
        return;
    }
    for (i = 0; i < 256; i++) {
        uint32_t c = i;
        for (k = 0; k < 8; k++)
            c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        crc_t[i] = c;
    }
    for (j = 0; j < 240; j++) {
        raw[n++] = 0;
        for (i = 0; i < 240; i++) {
            uint16_t p = fb[j * 240 + i];
            p = (uint16_t)((p >> 8) | (p << 8));
            raw[n++] = (uint8_t)(((p >> 11) & 31) * 255 / 31);
            raw[n++] = (uint8_t)(((p >> 5) & 63) * 255 / 63);
            raw[n++] = (uint8_t)((p & 31) * 255 / 31);
        }
    }
    for (i = 0; i < len; i++) {
        a = (a + raw[i]) % 65521;
        b = (b + a) % 65521;
    }
#define PUT32(v) do { uint8_t q_[4] = {(uint8_t)((v) >> 24), (uint8_t)((v) >> 16), (uint8_t)((v) >> 8), (uint8_t)(v)}; fwrite(q_, 1, 4, f); } while (0)
    fwrite(hdr, 1, 8, f);
    {
        uint8_t ih[17] = {'I', 'H', 'D', 'R', 0, 0, 0, 240, 0, 0, 0, 240, 8, 2, 0, 0, 0};
        uint32_t c = 0xFFFFFFFFu;
        PUT32(13u);
        fwrite(ih, 1, 17, f);
        for (i = 0; i < 17; i++)
            c = crc_t[(c ^ ih[i]) & 255] ^ (c >> 8);
        PUT32(~c);
    }
    {
        uint32_t nblk = (len + 65534) / 65535, zlen = 2 + len + nblk * 5 + 4, c = 0xFFFFFFFFu;
        uint8_t *z = malloc(zlen + 4), *q = z;
        memcpy(q, "IDAT", 4);
        q += 4;
        *q++ = 0x78;
        *q++ = 0x01;
        for (pos = 0; pos < len;) {
            uint32_t m = len - pos > 65535 ? 65535 : len - pos;
            *q++ = pos + m >= len ? 1 : 0;
            *q++ = (uint8_t)m;
            *q++ = (uint8_t)(m >> 8);
            *q++ = (uint8_t)~m;
            *q++ = (uint8_t)(~m >> 8);
            memcpy(q, raw + pos, m);
            q += m;
            pos += m;
        }
        *q++ = (uint8_t)(b >> 8);
        *q++ = (uint8_t)b;
        *q++ = (uint8_t)(a >> 8);
        *q++ = (uint8_t)a;
        PUT32(zlen);
        fwrite(z, 1, zlen + 4, f);
        for (i = 0; i < zlen + 4; i++)
            c = crc_t[(c ^ z[i]) & 255] ^ (c >> 8);
        PUT32(~c);
        free(z);
    }
    {
        uint8_t ie[4] = {'I', 'E', 'N', 'D'};
        uint32_t c = 0xFFFFFFFFu;
        PUT32(0u);
        fwrite(ie, 1, 4, f);
        for (i = 0; i < 4; i++)
            c = crc_t[(c ^ ie[i]) & 255] ^ (c >> 8);
        PUT32(~c);
    }
    fclose(f);
}

static FILE *wav;
static uint32_t wav_frames;
static float peak_out;
static void wav_open(const char *path)
{
    static const uint8_t h[44] = {0};
    wav = fopen(path, "wb");
    if (wav)
        fwrite(h, 1, 44, wav);
    wav_frames = 0;
}
static void wav_close(void)
{
    uint32_t bytes = wav_frames * 4, v;
    if (!wav)
        return;
    fseek(wav, 0, SEEK_SET);
    fwrite("RIFF", 1, 4, wav);
    v = 36 + bytes;
    fwrite(&v, 4, 1, wav);
    fwrite("WAVEfmt ", 1, 8, wav);
    v = 16;
    fwrite(&v, 4, 1, wav);
    {
        uint16_t fmt[2] = {1, 2};
        uint32_t r[2] = {44100, 44100 * 4};
        uint16_t al[2] = {4, 16};
        fwrite(fmt, 2, 2, wav);
        fwrite(r, 4, 2, wav);
        fwrite(al, 2, 2, wav);
    }
    fwrite("data", 1, 4, wav);
    fwrite(&bytes, 4, 1, wav);
    fclose(wav);
    wav = 0;
}

/* --------------------------------------------------------- the device --- */
static double audio_due_ms, render_ns_total, render_budget_ns_total;
static uint32_t ui_due;
static double now_ns(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1e9 + (double)t.tv_nsec;
}

static void boot(void)
{
    static int fresh = 1;
    if (fresh)                                   /* a new device: the flash erased */
        memset(nor, 0xFF, sizeof nor);
    fresh = 0;
    player_init(44100);
    settings_load();
    song_boot_load();
    lcd_fill(0, 0, 240, 240, 0);
    ui_init();
}

static void run_ms(uint32_t ms)
{
    static int32_t blk[512];
    uint32_t i, k;
    for (i = 0; i < ms; i++) {
        now_ms++;
        while (audio_due_ms <= (double)now_ms) {      /* 256-frame blocks, as the device renders them */
            double t0 = now_ns(), dt;
            memset(blk, 0, sizeof blk);
            player_render(blk, 256);
            for (k = 0; k < 512; k++) {               /* the master: as the device (main_fm1.c) */
                int32_t v = blk[k] * (int32_t)master >> 4;
                blk[k] = v > 8388607 ? 8388607 : v < -8388607 ? -8388607 : v;
            }
#ifdef OM_WEB
            web_audio(blk, 256);
#endif
            dt = now_ns() - t0;
            render_ns_total += dt;
            render_budget_ns_total += 256.0 * 1e9 / 44100.0;
            cpu_pct = (uint32_t)(100.0 * dt / (256.0 * 1e9 / 44100.0));
            for (k = 0; k < 256; k++) {
                float l = (float)blk[2 * k] / 8388608.0f, r = (float)blk[2 * k + 1] / 8388608.0f;
                int16_t s[2];
                if (fabsf(l) > peak_out)
                    peak_out = fabsf(l);
                if (fabsf(r) > peak_out)
                    peak_out = fabsf(r);
                s[0] = (int16_t)(l * 32767.0f);
                s[1] = (int16_t)(r * 32767.0f);
                if (wav) {
                    fwrite(s, 2, 2, wav);
                    wav_frames++;
                }
            }
            audio_due_ms += 256.0 * 1000.0 / 44100.0;
        }
        link_service();
        if (now_ms >= ui_due) {
            ui_due = now_ms + 16;
            ui_frame();
        } else {
            ui_input_only();
        }
    }
}

/* ---------------------------------------------------------- script --- */
static const char *const BTN_N[NB] = {"FX", "SEL", "ENV", "LFO", "EDIT", "GLO", "HOME", "SAVE", "ARP", "SEQ",
                                      "PLAY", "REC", "OCT-", "OCT+"};
static const char *const ENC_N[NE] = {"SELECT", "ALGO", "PRESET", "K1", "K2", "K3", "K4"};

static int find_name(const char *const *t, int n, const char *s)
{
    int i;
    for (i = 0; i < n; i++)
        if (!strcmp(t[i], s))
            return i;
    return -1;
}

/* linkcopy SRC DST: what the web editor does, through the link: object SRC read whole (READ),
 * written to DST (WRITE, DATA, then the load once the player has stopped), and read back to compare */
static uint8_t lc_a[1u << 18], lc_b[1u << 18];
static uint32_t lc_bytes;
static int lc_send(const uint8_t *m, uint32_t n, uint32_t want)
{
    memset(sx_st, -1, sizeof sx_st);
    memcpy(sx_in, m, n);
    sx_n = n;
    sx_pending = 1;
    run_ms(10);
    return sx_st[want & 7u];
}

/* READ answer: F0 7D 46 44 43 st obj(2) offset(3) total(3) crc(3) packed-bytes F7 */
static int lc_read(uint32_t obj, uint8_t *out, uint32_t *len)
{
    uint32_t off = 0, total = 1;
    while (off < total) {
        uint8_t m[16] = {0x7D, 0x46, 0x44, 3};
        uint32_t k;
        int st;
        lk_put(lk_put(m + 4, obj, 2), off, 3);
        if ((st = lc_send(m, 9, 0x43)) != 0)
            return st;
        total = lk_num(sx_last + 11, 3);
        if (total > sizeof lc_a || lk_num(sx_last + 8, 3) != off)
            return -2;
        k = lk_unpack(out + off, sx_last + 17, sx_last_n - 18u, total - off);
        if (!k || lk_crc(out + off, k) != lk_num(sx_last + 14, 3))
            return -4;
        off += k;
    }
    *len = total;
    return 0;
}

/* the YM6 file written by the exporter: straight (export_ym6) or over the link (linkexport) */
static uint32_t ym6_bytes_last, ym6_frames_last, ym6_loop_last;
static int ym6_file_sink(void *ctx, const uint8_t *d, uint32_t n) { return fwrite(d, 1, n, (FILE *)ctx) != n; }

static int export_ym6(const char *path)
{
    ym6_opts_t o;
    ym6_info_t info;
    FILE *f;
    int rc;
    ym6_bytes_last = ym6_frames_last = ym6_loop_last = 0;
    ui_stop();
    run_ms(60);
    if (!(f = fopen(path, "wb"))) {
        printf("  export_ym6: cannot write %s\n", path);
        return -1;
    }
    ym6_opts_default(&o);
    rc = ym6_export(ym6_file_sink, f, &o, &info);
    fclose(f);
    if (rc) {
        printf("  export_ym6: error %d\n", rc);
        return rc;
    }
    ym6_bytes_last = info.bytes;
    ym6_frames_last = info.frames;
    ym6_loop_last = info.loop_frame;
    return 0;
}

static int linkexport(const char *path)
{
    uint8_t m[8] = {0x7D, 0x46, 0x44, 8};
    uint32_t n = 0;
    int st, i;
    FILE *f;
    sx_quiet = 1;
    ym6_bytes_last = ym6_frames_last = ym6_loop_last = 0;
    for (i = 0; i < 20; i++) {                  /* a song that plays is stopped first: asked again */
        if ((st = lc_send(m, 4, 0x48)) != 5)
            break;
        run_ms(100);
    }
    if (st) {
        printf("  linkexport: EXPORT status %d\n", st);
        goto out;
    }
    ym6_bytes_last = lk_num(sx_last + 6, 4);
    ym6_frames_last = lk_num(sx_last + 10, 4);
    ym6_loop_last = lk_num(sx_last + 14, 4);
    if ((st = lc_read(LK_YM6, lc_a, &n)) != 0) {
        printf("  linkexport: READ: status %d\n", st);
        goto out;
    }
    if (n != ym6_bytes_last) {
        printf("  linkexport: %u bytes read, %u announced\n", n, ym6_bytes_last);
        st = -3;
        goto out;
    }
    if (!(f = fopen(path, "wb"))) {
        printf("  linkexport: cannot write %s\n", path);
        st = -5;
        goto out;
    }
    fwrite(lc_a, 1, n, f);
    fclose(f);
out:
    sx_quiet = 0;
    if (st)
        ym6_bytes_last = ym6_frames_last = ym6_loop_last = 0;
    lc_bytes = st ? 0u : n;
    return st;
}

/* serve, for tools/fm1cpc_link.py --sim: each line on stdin is the bytes of a SysEx (as the "sysex" command
 * takes them), or "wait MS" to let the FM-1 run (a song's load comes after the player has stopped), or
 * "quit". Each is answered with an "M" line (hex, F0 .. F7) for every message the link sent, then a "." */
static void serve(void)
{
    static char ln[4096];
    sx_serve = 1;
    while (fgets(ln, sizeof ln, stdin) && strncmp(ln, "quit", 4)) {
        if (!strncmp(ln, "wait", 4)) {
            run_ms((uint32_t)atoi(ln + 4));
        } else {
            char *q = ln;
            sx_n = 0;
            while (*q && sx_n < sizeof sx_in) {
                char *e;
                unsigned long v = strtoul(q, &e, 16);
                if (e == q)
                    break;
                sx_in[sx_n++] = (uint8_t)v;
                q = e;
            }
            sx_pending = sx_n != 0;
            run_ms(10);
        }
        printf(".\n");
        fflush(stdout);
    }
    sx_serve = 0;
}

static int expect_str(const char *what, const char *idx, const char *val)
{
    char got[64], want[64];
    unsigned i;
    if (!strcmp(what, "title"))
        str_cpy(got, song.title, sizeof got);
    else if (!strcmp(what, "insname"))
        str_cpy(got, song.ins[atoi(idx) % MAX_INS].name, sizeof got);
    else if (!strcmp(what, "msg"))
        snprintf(got, sizeof got, "%s %s", ui.msg[0], ui.msg[1]);
    else {
        printf("FAIL unknown expectstr %s\n", what);
        return 1;
    }
    str_cpy(want, !strcmp(what, "insname") ? val : idx, sizeof want);
    if (!strcmp(want, "-"))
        want[0] = 0;
    for (i = 0; want[i]; i++)
        if (want[i] == '_')
            want[i] = ' ';
    i = (unsigned)strlen(got);
    while (i && got[i - 1] == ' ')
        got[--i] = 0;
    if (!strcmp(what, "msg") ? !strstr(got, want) : strcmp(got, want)) {
        printf("FAIL expectstr %s: \"%s\", wanted \"%s\"\n", what, got, want);
        return 1;
    }
    printf("  ok %s \"%s\"\n", what, got);
    return 0;
}

static int linkcopy(uint32_t src, uint32_t dst)
{
    uint32_t na, nb, off;
    uint8_t m[16 + 600] = {0x7D, 0x46, 0x44, 4};
    int st, i;
    sx_quiet = 1;
    lc_bytes = 0;
    if ((st = lc_read(src, lc_a, &na)) != 0) {
        printf("  linkcopy: READ %u: status %d\n", src, st);
        goto out;
    }
    lk_put(lk_put(m + 4, dst, 2), na, 3);
    if ((st = lc_send(m, 9, 0x44)) != 0) {
        printf("  linkcopy: WRITE %u: status %d\n", dst, st);
        goto out;
    }
    for (off = 0; off < na; off += LK_CHUNK) {
        uint32_t k = na - off < LK_CHUNK ? na - off : LK_CHUNK;
        m[3] = 5;
        lk_put(m + 4, off, 3);
        if ((st = lc_send(m, 7u + lk_pack(m + 7, lc_a + off, k), 0x45)) != 0) {
            printf("  linkcopy: DATA at %u: status %d\n", off, st);
            goto out;
        }
    }
    for (i = 0; dst < LK_LIB && i < 400 && sx_st[7] < 0; i++)
        run_ms(10);                             /* a song: the load, once the player has stopped */
    if (dst < LK_LIB && (st = sx_st[7]) != 0) {
        printf("  linkcopy: load: status %d\n", st);
        goto out;
    }
    if (dst < LK_LIB)                           /* a song comes back as the song now in memory */
        dst = dst < LK_MEM ? dst : LK_MEM;
    if ((st = lc_read(dst, lc_b, &nb)) != 0 || nb != na || memcmp(lc_a, lc_b, na)) {
        printf("  linkcopy: read back %u: status %d, %u bytes of %u%s\n", dst, st, nb, na,
               st || nb != na ? "" : ", different");
        st = st ? st : -3;
        goto out;
    }
    lc_bytes = na;
out:
    sx_quiet = 0;
    return st;
}

static int expect(const char *what, const char *val)
{
    int got;
    if (!strcmp(what, "playing"))
        got = player.playing;
    else if (!strcmp(what, "edit"))
        got = ui.edit;
    else if (!strcmp(what, "view"))
        got = ui.view;
    else if (!strcmp(what, "row"))
        got = ui.row;
    else if (!strcmp(what, "ord"))
        got = ui.ord;
    else if (!strcmp(what, "ch"))
        got = ui.ch;
    else if (!strcmp(what, "ins"))
        got = ui.ins;
    else if (!strcmp(what, "oct"))
        got = set.oct;
    else if (!strcmp(what, "song"))
        got = set.song;
    else if (!strcmp(what, "battwarn"))             /* low-battery warnings shown */
        got = (int)ui.batt_warns;
    else if (!strcmp(what, "dirty"))
        got = ui.dirty;
    else if (!strcmp(what, "theme"))
        got = set.theme;
    else if (!strcmp(what, "nord"))
        got = song.nord;
    else if (!strcmp(what, "rows"))
        got = song.rows;
    else if (!strcmp(what, "loop"))
        got = song.loop;
    else if (!strcmp(what, "play_ord"))
        got = player.ord;
    else if (!strcmp(what, "play_row"))
        got = player.row;
    else if (!strcmp(what, "mute"))
        got = (int)player.mute;
    else if (!strcmp(what, "free"))                 /* bytes free in the chunk store */
        got = (int)plat_obj_room();
    else if (!strcmp(what, "store_writes"))
        got = (int)store_writes;
    else if (!strcmp(what, "blk"))
        got = ui.blk;
    else if (!strcmp(what, "linkbytes"))            /* the bytes the last linkcopy moved (0: it failed) */
        got = (int)lc_bytes;
    else if (!strcmp(what, "sxst"))                 /* the last SysEx answer's status */
        got = sx_last_n >= 7u ? sx_last[5] : -1;
    else if (!strcmp(what, "fxslot"))
        got = ui.fxslot;
    else if (!strcmp(what, "field"))
        got = ui.field;
    else if (!strcmp(what, "page"))
        got = ui.i_page;
    else if (!strcmp(what, "ipos"))                 /* the instrument editor's step cursor on its page */
        got = ui.i_pos[ui.i_page % NENV];
    else if (!strcmp(what, "ihw"))                  /* the hardware page's row */
        got = ui.i_hw;
    else if (!strcmp(what, "iname"))                /* the name's character being edited, -1: not naming */
        got = ui.i_name;
    else if (!strcmp(what, "isrc0"))                /* the pitch table the editor shows (0: the instrument's own) */
        got = ui.i_src[0];
    else if (!strcmp(what, "isrc1"))
        got = ui.i_src[1];
    else if (!strcmp(what, "o_ord"))
        got = ui.o_ord;
    else if (!strcmp(what, "o_col"))
        got = ui.o_col;
    else if (!strcmp(what, "song_row"))
        got = ui.song_row;
    else if (!strcmp(what, "setup_row"))
        got = ui.setup_row;
    else if (!strcmp(what, "lib_src"))
        got = ui.lib_src;
    else if (!strcmp(what, "lib_pos"))
        got = ui.lib_pos;
    else if (!strcmp(what, "sl_pos"))
        got = ui.sl_pos;
    else if (!strcmp(what, "pat"))                  /* the pattern at the cursor's position */
        got = song.ord[ui.ord].pat;
    else if (!strcmp(what, "height"))               /* its position's rows */
        got = song_pos_height(&song, ui.ord);
    else if (!strncmp(what, "trk", 3))              /* trkC: the track channel C plays at the cursor's position */
        got = song.pat[song.ord[ui.ord].pat].trk[atoi(what + 3) % NCH];
    else if (!strncmp(what, "otrk", 4))             /* otrkC: the same at the order view's position */
        got = song.pat[song.ord[ui.o_ord].pat].trk[atoi(what + 4) % NCH];
    else if (!strncmp(what, "opat", 4))             /* opatO: the pattern position O plays */
        got = song.ord[atoi(what + 4) % MAX_ORD].pat;
    else if (!strncmp(what, "oheight", 7))          /* oheightO: its rows */
        got = song.ord[atoi(what + 7) % MAX_ORD].height;
    else if (!strncmp(what, "otrans", 6))           /* otransO.C: its transpose */
        got = song.ord[atoi(what + 6) % MAX_ORD].transpose[atoi(strchr(what, '.') ? strchr(what, '.') + 1 : "0") % NCH];
    else if (!strncmp(what, "omark", 5))
        got = song.ord[atoi(what + 5) % MAX_ORD].marker;
    else if (!strcmp(what, "tempo"))
        got = song.tempo;
    else if (!strcmp(what, "speed"))
        got = song.speed;
    else if (!strcmp(what, "clock"))
        got = song.clock;
    else if (!strcmp(what, "stereo"))
        got = song.stereo;
    else if (!strcmp(what, "ref"))
        got = song.ref_hz;
    else if (!strcmp(what, "hl_beat"))
        got = song.hl[0];
    else if (!strcmp(what, "hl_bar"))
        got = song.hl[1];
    else if (!strcmp(what, "pool_used"))
        got = song.pool_used;
    else if (!strcmp(what, "filter"))
        got = set.filter;
    else if (!strcmp(what, "setup_theme"))
        got = set.theme;
    else if (!strcmp(what, "crt"))
        got = set.crt;
    else if (!strcmp(what, "step"))
        got = set.step;
    else if (!strcmp(what, "follow"))
        got = set.follow;
    else if (!strcmp(what, "wipes"))
        got = set.wipes;
    else if (!strcmp(what, "midi_in"))
        got = set.midi_in;
    else if (!strcmp(what, "ym6bytes"))             /* the last YM6 export's size (0: none / failed) */
        got = (int)ym6_bytes_last;
    else if (!strcmp(what, "ym6frames"))
        got = (int)ym6_frames_last;
    else if (!strcmp(what, "ym6loop"))
        got = (int)ym6_loop_last;
    else if (!strcmp(what, "uiym6"))                /* the size the SONG view's EXPORT YM6 prepared (0: none) */
        got = (int)exp_bytes;
    else if (!strncmp(what, "slotused", 8))         /* slotusedS: 0..255 */
        got = slot_info[atoi(what + 8)].used;
    else if (!strncmp(what, "note", 4) || !strncmp(what, "cins", 4) ||
             (!strncmp(what, "cfx", 3) && what[3] != 't' && what[3] != 'v')) {
        /* noteC.R / cinsC.R / cfxC.R.S: the cell of channel C, row R, at the cursor's position (S: the
         * effect slot 0..3; the value is fx_make's: type << 12 | value, 0 = none) */
        const char *p = what + (what[1] == 'f' ? 3 : 4);
        const char *d1 = strchr(p, '.');
        const char *d2 = d1 ? strchr(d1 + 1, '.') : 0;
        int c = atoi(p) % NCH, r = d1 ? atoi(d1 + 1) : 0, s = d2 ? atoi(d2 + 1) : 0;
        const cell_t *x = song_cell_ro(&song, song.ord[ui.ord].pat, c, r);
        got = !x ? (what[1] == 'i' ? INS_NONE : 0) : what[0] == 'n' ? x->note : what[1] == 'i' ? x->ins : x->fx[s % FX_SLOTS];
    } else if (!strncmp(what, "cfxt", 4)) {        /* cfxtC.R.S: the effect's type (FX_*) */
        const char *p = what + 4, *d1 = strchr(p, '.'), *d2 = d1 ? strchr(d1 + 1, '.') : 0;
        const cell_t *x = song_cell_ro(&song, song.ord[ui.ord].pat, atoi(p) % NCH, d1 ? atoi(d1 + 1) : 0);
        got = x ? fx_type(x->fx[(d2 ? atoi(d2 + 1) : 0) % FX_SLOTS]) : 0;
    } else if (!strncmp(what, "cfxv", 4)) {        /* cfxvC.R.S: the effect's value */
        const char *p = what + 4, *d1 = strchr(p, '.'), *d2 = d1 ? strchr(d1 + 1, '.') : 0;
        const cell_t *x = song_cell_ro(&song, song.ord[ui.ord].pat, atoi(p) % NCH, d1 ? atoi(d1 + 1) : 0);
        got = x ? fx_value(x->fx[(d2 ? atoi(d2 + 1) : 0) % FX_SLOTS]) : 0;
    } else if (!strncmp(what, "envlen", 6)) {      /* envlenI.K: instrument I's envelope K (0 vol 1 pitch 2 arp 3 noise) length */
        const char *d1 = strchr(what, '.');
        got = ins_env_ro(&song.ins[atoi(what + 6) % MAX_INS], d1 ? atoi(d1 + 1) % NENV : 0)->len;
    } else if (!strncmp(what, "envloop", 7)) {     /* the loop point (255: none) */
        const char *d1 = strchr(what, '.');
        got = ins_env_ro(&song.ins[atoi(what + 7) % MAX_INS], d1 ? atoi(d1 + 1) % NENV : 0)->loop;
    } else if (!strncmp(what, "envspeed", 8)) {
        const char *d1 = strchr(what, '.');
        got = ins_env_ro(&song.ins[atoi(what + 8) % MAX_INS], d1 ? atoi(d1 + 1) % NENV : 0)->speed;
    } else if (!strncmp(what, "envv", 4)) {        /* envvI.K.P: the value at step P */
        const char *d1 = strchr(what, '.'), *d2 = d1 ? strchr(d1 + 1, '.') : 0;
        got = ins_env_ro(&song.ins[atoi(what + 4) % MAX_INS], d1 ? atoi(d1 + 1) % NENV : 0)->v[(d2 ? atoi(d2 + 1) : 0) % MACRO_LEN];
    } else if (!strncmp(what, "arplen", 6))        /* arplenT: arpeggio table T's length */
        got = song.arp[atoi(what + 6) % NARP].e.len;
    else if (!strncmp(what, "arpv", 4)) {          /* arpvT.P */
        const char *d1 = strchr(what, '.');
        got = song.arp[atoi(what + 4) % NARP].e.v[(d1 ? atoi(d1 + 1) : 0) % MACRO_LEN];
    } else if (!strncmp(what, "pitlen", 6))
        got = song.pit[atoi(what + 6) % NPIT].e.len;
    else if (!strncmp(what, "pitv", 4)) {
        const char *d1 = strchr(what, '.');
        got = song.pit[atoi(what + 4) % NPIT].e.v[(d1 ? atoi(d1 + 1) : 0) % MACRO_LEN];
    } else if (!strncmp(what, "hwon", 4))          /* hwonI: the use of the hardware envelope */
        got = song.ins[atoi(what + 4) % MAX_INS].useHardwareEnvelope;
    else if (!strncmp(what, "shape", 5))            /* shapeI: R13 */
        got = song.ins[atoi(what + 5) % MAX_INS].hwEnvelopeShape;
    else if (!strncmp(what, "link", 4) && what[4] >= '0' && what[4] <= '9')   /* linkI: LINK_* */
        got = ins_link(&song.ins[atoi(what + 4) % MAX_INS]);
    else if (!strncmp(what, "hwperiod", 8))
        got = song.ins[atoi(what + 8) % MAX_INS].hwEnvelopePeriod;
    else if (!strncmp(what, "hwratio", 7))
        got = song.ins[atoi(what + 7) % MAX_INS].hwRatio;
    else if (!strncmp(what, "hwretrig", 8))
        got = song.ins[atoi(what + 8) % MAX_INS].retrig;
    else if (!strncmp(what, "hwarp", 5))
        got = song.ins[atoi(what + 5) % MAX_INS].hwArp;
    else if (!strncmp(what, "hwpitch", 7))
        got = song.ins[atoi(what + 7) % MAX_INS].hwPitch;
    else if (!strncmp(what, "insspeed", 8))
        got = song.ins[atoi(what + 8) % MAX_INS].speed;
    else if (!strncmp(what, "insblank", 8))         /* insblankI: the instrument is empty */
        got = ins_is_blank(&song.ins[atoi(what + 8) % MAX_INS]);
    else if (!strncmp(what, "libused", 7))
        got = lib_used(atoi(what + 7));
    else if (!strcmp(what, "lib_loaded"))            /* the library bank in the cache (settings.c): the bank holding slot 0 reads as used */
        got = lib_used(0);
    else if (!strncmp(what, "chlevel", 7))          /* chlevelC: player.ch[C].level now */
        got = player.ch[atoi(what + 7) % NCH].level;
    else if (!strncmp(what, "chnote", 6))
        got = player.ch[atoi(what + 6) % NCH].note;
    else if (!strncmp(what, "chins", 5))
        got = player.ch[atoi(what + 5) % NCH].ins;
    else if (!strncmp(what, "chvol", 5))
        got = player.ch[atoi(what + 5) % NCH].vol;
    else if (!strncmp(what, "chnoise", 7))
        got = player.ch[atoi(what + 7) % NCH].noise;
    else if (!strncmp(what, "chlink", 6))
        got = player.ch[atoi(what + 6) % NCH].link;
    else if (!strncmp(what, "chtone", 6))
        got = player.ch[atoi(what + 6) % NCH].tone;
    else if (!strncmp(what, "reg", 3))              /* regN: R0..R13 as the last tick built them */
        got = player.st.reg[atoi(what + 3) & 15];
    else if (!strcmp(what, "jams")) {               /* channels the keys play (none once they are up) */
        int c;
        got = 0;
        for (c = 0; c < NCH; c++)
            got += player.ch[c].jam != 0;
    } else if (!strcmp(what, "jamch")) {            /* the channel the keys play (-1: none) */
        int c;
        got = -1;
        for (c = 0; c < NCH && got < 0; c++)
            if (player.ch[c].jam)
                got = c;
    } else if (!strcmp(what, "hanging"))            /* what sounds with no key down (the song stopped) */
        got = player.playing ? 0 : (int)player_hanging();
    else if (!strcmp(what, "level")) {              /* the loudest channel's level now */
        int c;
        got = 0;
        for (c = 0; c < NCH; c++)
            if (player.ch[c].level > got)
                got = player.ch[c].level;
    }
    else if (!strcmp(what, "peak_db_max") || !strcmp(what, "peak_db_min")) {
        double db = 20.0 * log10(peak_out > 1e-9f ? peak_out : 1e-9f);
        int bad = what[8] == 'm' && what[9] == 'a' ? db > atof(val) : db < atof(val);
        printf("%s peak %.1f dBFS (%s %s)\n", bad ? "FAIL" : "  ok", db, what + 8, val);
        return bad;
    } else {
        printf("FAIL unknown expect %s\n", what);
        return 1;
    }
    if (val[0] == '<' || val[0] == '>') {
        int lim = (int)strtol(val + 1, 0, 0);
        if (val[0] == '<' ? got >= lim : got <= lim) {
            printf("FAIL expect %s %s, got %d\n", what, val, got);
            return 1;
        }
        printf("  ok %s == %d (%s)\n", what, got, val);
        return 0;
    }
    if (val[0] == '!') {
        if (got == (int)strtol(val + 1, 0, 0)) {
            printf("FAIL expect %s %s, got %d\n", what, val, got);
            return 1;
        }
        printf("  ok %s == %d (%s)\n", what, got, val);
        return 0;
    }
    if (got != (int)strtol(val, 0, 0)) {
        printf("FAIL expect %s == %s, got %d\n", what, val, got);
        return 1;
    }
    printf("  ok %s == %d\n", what, got);
    return 0;
}

#ifndef OM_WEB
int main(int argc, char **argv)
{
    FILE *sc;
    char line[512], out[400];
    const char *dir = argc > 2 ? argv[2] : ".";
    int lineno = 0, fails = 0;
    struct {                                         /* repeat N ... endrepeat (up to 4 deep) */
        long pos;
        int left, line;
    } rp[4];
    int rsp = 0, shot_seq = 0;
    if (argc < 2) {
        fprintf(stderr, "usage: drive_host SCRIPT [OUTDIR]\n");
        return 2;
    }
    sc = fopen(argv[1], "r");
    if (!sc) {
        perror(argv[1]);
        return 2;
    }
    snprintf(out, sizeof out, "%s/midi_out.txt", dir);
    midi_log = fopen(out, "w");
    boot();
    while (fgets(line, sizeof line, sc)) {
        char cmd[32] = {0}, a[256] = {0}, b[64] = {0}, c[64] = {0};
        lineno++;
        if (line[0] == '#' || sscanf(line, "%31s %255s %63s %63s", cmd, a, b, c) < 1)
            continue;
        if (!strcmp(cmd, "wait"))
            run_ms((uint32_t)atoi(a));
        else if (!strcmp(cmd, "hold")) {             /* hold BTN MS */
            int i = find_name(BTN_N, NB, a);
            if (i < 0) {
                printf("line %d: no button %s\n", lineno, a);
                return 2;
            }
            held_btn |= 1u << i;
            run_ms((uint32_t)atoi(b));
            held_btn &= ~(1u << i);
            run_ms(40);
        } else if (!strcmp(cmd, "press") || !strcmp(cmd, "release") || !strcmp(cmd, "tap")) {
            int i = find_name(BTN_N, NB, a);
            if (i < 0) {
                printf("line %d: no button %s\n", lineno, a);
                return 2;
            }
            if (cmd[0] != 'r')
                held_btn |= 1u << i;
            if (cmd[0] == 't')
                run_ms(40);
            if (cmd[0] != 'p')
                held_btn &= ~(1u << i);
            run_ms(cmd[0] == 't' ? 40 : 2);
        } else if (!strcmp(cmd, "key") || !strcmp(cmd, "tapkey")) {
            int k = atoi(a) % NKEYS;
            if (cmd[0] == 't') {
                held_keys |= 1u << k;
                run_ms(60);
                held_keys &= ~(1u << k);
                run_ms(30);
            } else {
                if (!strcmp(b, "down"))
                    held_keys |= 1u << k;
                else
                    held_keys &= ~(1u << k);
                run_ms(2);
            }
        } else if (!strcmp(cmd, "turn")) {
            int e = find_name(ENC_N, NE, a), n = atoi(b), s = n > 0 ? 1 : -1;
            uint32_t gap = c[0] ? (uint32_t)atoi(c) : 80u;
            if (e < 0) {
                printf("line %d: no encoder %s\n", lineno, a);
                return 2;
            }
            for (; n; n -= s) {
                enc_acc[e] += s;
                run_ms(gap);
            }
        } else if (!strcmp(cmd, "spin")) {
            int e = find_name(ENC_N, NE, a);
            if (e < 0) {
                printf("line %d: no encoder %s\n", lineno, a);
                return 2;
            }
            enc_acc[e] += atoi(b);
            accel_off = 1;
            run_ms(1);
            accel_off = 0;
        } else if (!strcmp(cmd, "master"))
            master = (uint32_t)atoi(a);
        else if (!strcmp(cmd, "battery"))
            battery = atoi(a);
        else if (!strcmp(cmd, "midi")) {
            uint32_t s = (uint32_t)strtoul(a, 0, 16), d1 = (uint32_t)strtoul(b, 0, 16), d2 = (uint32_t)strtoul(c, 0, 16);
            uint32_t cin = s >= 0xF0 ? 0x0F : s >> 4;
            min_q[mi_w++ % MQ] = cin | s << 8 | d1 << 16 | d2 << 24;
        } else if (!strcmp(cmd, "wav")) {
            snprintf(out, sizeof out, "%s/%s", dir, a);
            wav_open(out);
        } else if (!strcmp(cmd, "wavstop"))
            wav_close();
        else if (!strcmp(cmd, "peakreset"))
            peak_out = 0.0f;
        else if (!strcmp(cmd, "shot")) {             /* shot FILE.png (a %02d in it: the shot's number in a repeat) */
            char nm[256];
            if (strchr(a, '%'))
                snprintf(nm, sizeof nm, a, shot_seq++);
            else
                snprintf(nm, sizeof nm, "%s", a);
            snprintf(out, sizeof out, "%s/%s", dir, nm);
            png_write(out);
        } else if (!strcmp(cmd, "leds")) {
            int i;
            printf("  leds: buttons");
            for (i = 0; i < NB; i++)
                if (lit_btn >> i & 1u)
                    printf(" %s", BTN_N[i]);
            printf(" | keys ");
            for (i = 0; i < NKEYS; i++)
                printf("%c", (lit_keys >> i & 1u) ? '#' : '.');
            printf("\n");
        } else if (!strcmp(cmd, "expect") || !strcmp(cmd, "expectstr")) {
            int f = cmd[6] ? expect_str(a, b, c) : expect(a, b), i;
            if (f) {
                printf("  ^ line %d", lineno);
                for (i = 0; i < rsp; i++)
                    printf(" (repeat: %d more)", rp[i].left - 1);
                printf("\n");
            }
            fails += f;
        } else if (!strcmp(cmd, "reboot")) {
            memset(&set, 0, sizeof set);
            memset(&song, 0xA5, sizeof song);           /* RAM is lost: everything from the flash */
            boot();
        } else if (!strcmp(cmd, "sysex")) {         /* sysex HEX HEX ...: the bytes between F0 and F7 */
            char *q = line + 6;
            sx_n = 0;
            while (*q && sx_n < sizeof sx_in) {
                char *e;
                unsigned long v = strtoul(q, &e, 16);
                if (e == q)
                    break;
                sx_in[sx_n++] = (uint8_t)v;
                q = e;
            }
            sx_pending = 1;
            run_ms(20);
        } else if (!strcmp(cmd, "serve")) {         /* serve: the link on stdin and stdout (see serve()) */
            serve();
        } else if (!strcmp(cmd, "linkcopy")) {      /* linkcopy SRC DST: objects as link.c numbers them */
            if (linkcopy((uint32_t)atoi(a), (uint32_t)atoi(b)) != 0) {
                printf("line %d: linkcopy %s %s failed\n", lineno, a, b);
                fails++;
            } else {
                printf("  ok linkcopy %s %s (%u bytes)\n", a, b, lc_bytes);
            }
        } else if (!strcmp(cmd, "export_ym6")) {    /* export_ym6 FILE */
            snprintf(out, sizeof out, "%s/%s", dir, a);
            if (export_ym6(out) != 0) {
                printf("line %d: export_ym6 %s failed\n", lineno, a);
                fails++;
            } else {
                printf("  ok export_ym6 %s (%u bytes, %u frames)\n", a, ym6_bytes_last, ym6_frames_last);
            }
        } else if (!strcmp(cmd, "linkexport")) {    /* linkexport FILE */
            snprintf(out, sizeof out, "%s/%s", dir, a);
            if (linkexport(out) != 0) {
                printf("line %d: linkexport %s failed\n", lineno, a);
                fails++;
            } else {
                printf("  ok linkexport %s (%u bytes)\n", a, ym6_bytes_last);
            }
        } else if (!strcmp(cmd, "echo"))
            printf("%s", line + 5);
        else if (!strcmp(cmd, "repeat")) {
            if (rsp >= 4) {
                printf("line %d: repeat nested too deep\n", lineno);
                return 2;
            }
            rp[rsp].pos = ftell(sc);
            rp[rsp].left = atoi(a) > 1 ? atoi(a) : 1;
            rp[rsp].line = lineno;
            rsp++;
        } else if (!strcmp(cmd, "endrepeat")) {
            if (rsp <= 0) {
                printf("line %d: endrepeat without repeat\n", lineno);
                return 2;
            }
            if (--rp[rsp - 1].left > 0) {
                fseek(sc, rp[rsp - 1].pos, SEEK_SET);
                lineno = rp[rsp - 1].line;
            } else {
                rsp--;
            }
        } else {
            printf("line %d: unknown command %s\n", lineno, cmd);
            return 2;
        }
    }
    wav_close();
    if (midi_log)
        fclose(midi_log);
    printf("host: %u ms simulated, %u blits, render %.1f%% of real time (host CPU)%s\n", now_ms, blits,
           render_budget_ns_total > 0 ? 100.0 * render_ns_total / render_budget_ns_total : 0.0,
           fails ? ", EXPECTATIONS FAILED" : "");
    return fails ? 1 : 0;
}
#endif /* OM_WEB */
