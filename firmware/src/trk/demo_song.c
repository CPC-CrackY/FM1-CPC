/* SPDX-License-Identifier: GPL-3.0-only */
/* FM1-CPC-Tracker: the example song (demo_song.h).
 *
 * The tracks are written as text, one token a row, 16 rows a bar (4 rows a beat):
 *   .         an empty row            RST       note off
 *   A-4       a note (A-4 sounds at 440 Hz) with the track's own instrument
 *   A-4:0C    a note with instrument 0C (hex); A-4:-- a note with none: it goes on with the instrument
 *             playing (a legato, or the target of a glide)
 *   /g100     after a note (or after '.'): an effect, its letter and as many hex digits as it has */
#include "demo_song.h"

static int hexv(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    return 0;
}

static int note_of(const char *t)                /* "A-4", "C#3": the cell's note */
{
    static const uint8_t SEMI[7] = {9, 11, 0, 2, 4, 5, 7};      /* A B C D E F G */
    int n = t[0] - 'A';
    if (n < 0 || n > 6)
        return 0;
    return (t[2] - '0') * 12 + SEMI[n] + (t[1] == '#') + 1;
}

static void track(song_t *s, int pat, int ch, int def, const char *txt)
{
    int row = 0;
    while (*txt && row < s->rows) {
        cell_t c = {0, INS_NONE, {0, 0, 0, 0}};
        while (*txt == ' ')
            txt++;
        if (!*txt)
            break;
        if (*txt == '.') {
            txt++;
        } else if (*txt == 'R') {
            c.note = NOTE_RST;
            txt += 3;
        } else {
            c.note = (uint8_t)note_of(txt);
            c.ins = (uint8_t)def;
            txt += 3;
            if (*txt == ':') {
                if (txt[1] == '-')
                    c.ins = INS_NONE;
                else
                    c.ins = (uint8_t)(hexv(txt[1]) << 4 | hexv(txt[2]));
                txt += 3;
            }
        }
        if (*txt == '/') {
            int type, v = 0, i, n;
            for (type = 1; type < FX_NTYPES && fx_letter(type) != txt[1]; type++)
                ;
            txt += 2;
            n = type < FX_NTYPES ? fx_digits(type) : 0;
            for (i = 0; i < n; i++)
                v = v << 4 | hexv(*txt++);
            if (type < FX_NTYPES)
                c.fx[0] = fx_make(type, v);
        }
        if (c.note || c.fx[0]) {
            cell_t *d = song_cell_w(s, pat, ch, row);
            if (d)
                *d = c;
        }
        row++;
    }
}

static void text(char *dst, const char *src, int max)
{
    int i = 0;
    while (src[i] && i < max - 1) {
        dst[i] = src[i];
        i++;
    }
    dst[i] = 0;
}

#define E16 ". . . . . . . . . . . . . . . . "

/* the starter kit: 1 SQUARE LEAD  2 SQUARE BASS  3 ARP MAJOR  4 PLUCK  5 KICK  6 SNARE  7 HAT  8 HAT OPEN
 * 9 BUZZ BASS (hardware envelope)  10 SOFT PAD  11 VIB LEAD  12 ARP MINOR  13 TOM  14 CRASH
 * 15 BUZZ LEAD (hardware envelope)  16 LASER */
enum { P_INTRO, P_VERSE, P_CHORUS, P_BREAK, P_OUTRO };

static void intro(song_t *s)
{
    track(s, P_INTRO, CH_A, 12,
          "A-3 . . . . . . . . . . . . . . . "
          "F-3:03 . . . . . . . . . . . . . . . "
          "C-4:03 . . . . . . . . . . . . . . . "
          "G-3:03 . . . . . . . . . . . . . . . ");
    track(s, P_INTRO, CH_B, 10,
          "A-2 . . . . . . . . . . . . . . . "
          "F-2 . . . . . . . . . . . . . . . "
          "C-3 . . . . . . . . . . . . . . . "
          "G-2 . . . . . . . . . . . . . . . ");
    track(s, P_INTRO, CH_C, 7,
          E16 E16
          "C-4 . C-4 . C-4 . C-4 . C-4 . C-4 . C-4 . C-4 . "
          "C-4 . C-4 . C-4 . C-4 . C-4:06 . C-4:06 . C-4:06 C-4:06 C-4:06 ");
}

static void verse(song_t *s)
{
    track(s, P_VERSE, CH_A, 1,
          "E-5/p01 . . . A-5 . . . C-6 . B-5 . A-5 . . . "
          "F-5 . . . A-5 . . . C-6 . A-5 . F-5 . . . "
          "G-5 . . . E-5 . . . G-5 . C-6 . B-5 . G-5 . "
          "D-5 . . . G-5 . . . B-5 . A-5 . G-5 . E-5 . ");
    track(s, P_VERSE, CH_B, 2,
          "A-2 . A-3 . A-2 . A-3 . A-2 . A-3 . A-2 . E-3 . "
          "F-2 . F-3 . F-2 . F-3 . F-2 . F-3 . F-2 . C-3 . "
          "C-3 . C-4 . C-3 . C-4 . C-3 . C-4 . C-3 . G-3 . "
          "G-2 . G-3 . G-2 . G-3 . G-2 . G-3 . G-2 . D-3 . ");
    track(s, P_VERSE, CH_C, 7,
          "C-3:05 . C-4 . C-4:06 . C-4 . C-3:05 . C-3:05 . C-4:06 . C-4:08 . "
          "C-3:05 . C-4 . C-4:06 . C-4 . C-3:05 . C-3:05 . C-4:06 . C-4:08 . "
          "C-3:05 . C-4 . C-4:06 . C-4 . C-3:05 . C-3:05 . C-4:06 . C-4:08 . "
          "C-3:05 . C-4 . C-4:06 . C-4 . C-3:05 . C-4:06 . C-5:0D C-4:0D C-4:0D C-3:0D ");
}

static void chorus(song_t *s)
{
    track(s, P_CHORUS, CH_A, 11,
          "A-5 . . . A-5 . C-6 . E-6 . . . D-6 . C-6 . "
          "C-6 . . . A-5 . F-5 . A-5 . C-6 . F-6 . . . "
          "G-5 . G-5 . C-6 . E-6 . G-6 . . . E-6 . C-6 . "
          "B-5 . D-6 . G-6 . . . F-6 . D-6 . B-5 . G-5 . ");
    track(s, P_CHORUS, CH_B, 9,
          "A-3 . A-3 . A-3 . A-3 . A-3 . A-3 . A-3 . E-3 . "
          "F-3 . F-3 . F-3 . F-3 . F-3 . F-3 . F-3 . C-4 . "
          "C-4 . C-4 . C-4 . C-4 . C-4 . C-4 . C-4 . G-3 . "
          "G-3 . G-3 . G-3 . G-3 . G-3 . G-3 . G-3 . D-4 . ");
    track(s, P_CHORUS, CH_C, 7,
          "C-4:0E . C-4 . C-4:06 . C-4 . C-3:05 . C-3:05 . C-4:06 . C-4:08 . "
          "C-3:05 . C-4 . C-4:06 . C-4 . C-3:05 . C-3:05 . C-4:06 . C-4:08 . "
          "C-3:05 . C-4 . C-4:06 . C-4 . C-3:05 . C-3:05 . C-4:06 . C-4:08 . "
          "C-3:05 . C-4 . C-4:06 . C-4 . C-3:05 . C-4:06 . C-5:0D C-4:0D C-4:0D C-3:0D ");
}

static void breakdown(song_t *s)
{
    track(s, P_BREAK, CH_A, 15,
          "A-4 . . . . . . . C-5:--/g100 . . . . . . . "
          "F-4 . . . . . . . A-4:--/g100 . . . . . . . "
          "C-5 . . . . . . . E-5:--/g100 . . . . . . . "
          "G-4 . . . . . . . B-4:--/g100 . . . . . . . ");
    track(s, P_BREAK, CH_B, 10,
          "A-3 . . . . . . . . . . . . . . . "
          "F-3 . . . . . . . . . . . . . . . "
          "C-4 . . . . . . . . . . . . . . . "
          "G-3 . . . . . . . . . . . . . . . ");
    track(s, P_BREAK, CH_C, 5,
          "C-3 . . . . . . . C-3 . . . . . . . "
          "C-3 . . . . . . . C-3 . . . . . . . "
          "C-3 . . . . . . . C-3 . . . . . . . "
          "C-3 . . . . . . . C-3 . . . C-5:10 . . . ");
}

static void outro(song_t *s)
{
    track(s, P_OUTRO, CH_A, 12,
          "A-3 . . . . . . . ./T07 . . . . . . . "
          "./T09 . . . . . . . ./T0C . . . . . . RST ");
    track(s, P_OUTRO, CH_B, 2,
          "A-2 . . . . . . . . . . . . . . . "
          ". . . . . . . . . . . . . . . RST ");
    track(s, P_OUTRO, CH_C, 14,
          "C-4 . . . . . . . . . . . . . . . "
          ". . . . . . . . . . . . . . . RST ");
}

void demo_song(song_t *s)
{
    static const struct {
        uint8_t pat, height, marker;
        int8_t tr[NCH];
    } ORD[] = {
        {P_INTRO, 0, 1, {0, 0, 0}},   {P_VERSE, 0, 2, {0, 0, 0}}, {P_VERSE, 0, 0, {0, 0, 0}},
        {P_CHORUS, 0, 3, {0, 0, 0}},  {P_BREAK, 0, 4, {0, 0, 0}}, {P_VERSE, 0, 2, {2, 2, 0}},
        {P_CHORUS, 0, 3, {2, 2, 0}},  {P_OUTRO, 32, 5, {0, 0, 0}},
    };
    int i, ch;
    song_init(s);
    text(s->title, "NEON CPC", TITLE_LEN);
    text(s->author, "FM1-CPC-TRACKER", TITLE_LEN);
    text(s->comment, "Example song: A minor, 50 Hz, CPC clock (1 MHz)", COMMENT_LEN);
    s->rows = 64;
    s->speed = 6;
    s->tempo = 50;
    s->clock = CLK_CPC;
    s->nord = (uint16_t)(sizeof ORD / sizeof ORD[0]);
    s->loop = 1;
    for (i = 0; i < s->nord; i++) {
        s->ord[i].pat = ORD[i].pat;
        s->ord[i].height = ORD[i].height;
        s->ord[i].marker = ORD[i].marker;
        for (ch = 0; ch < NCH; ch++)
            s->ord[i].transpose[ch] = ORD[i].tr[ch];
    }
    intro(s);
    verse(s);
    chorus(s);
    breakdown(s);
    outro(s);
}
