/* SPDX-License-Identifier: GPL-3.0-only */
/* FM1-CPC-Tracker: a song, as the tracker edits and plays it (docs/ARCHITECTURE-ANALYSIS.md, docs/DESIGN.md).
 *
 * The model is Arkos Tracker 3's, with its names:
 *
 *   Song      the settings, the positions, the patterns, the tracks, the instruments, the tables
 *   Position  one place in the song's order: a pattern, its height (rows played), a transposition per
 *             channel and a marker
 *   Pattern   one Track for each of the three channels A, B, C
 *   Track     song.rows cells (1..128, 64 by default), held in one pool of rows; a track may be shared by
 *             several patterns, as in AT3
 *   Cell      a note, an instrument and up to four effects (an effect: a type and a 12-bit value)
 *   Tables    the arpeggio tables and the pitch tables (AT3's expressions): the effects a and p play them
 *
 * In flash and in files a song is a byte stream (song_write / song_read, the "FM1C" format): the
 * header, the instruments and tables it uses, the positions, the patterns and each track's rows with
 * the empty ones skipped. */
#pragma once
#include <stdint.h>
#include "ins.h"

enum { CH_A, CH_B, CH_C, NCH };

#define MAX_ORD 256                        /* positions */
#define MAX_PAT 256
#define MAX_TRK (MAX_PAT * NCH)
#define MAX_ROWS 128
#define POOL_ROWS 12288                    /* rows in all the tracks of a song */
#define NARP 32                            /* arpeggio tables */
#define NPIT 16                            /* pitch tables */
#define TAB_NAME_LEN 16
#define TITLE_LEN 32
#define COMMENT_LEN 64

/* a cell */
#define NOTE_NONE 0
#define NOTE_MAX 128                       /* notes 1..128 are AT3's notes 0..127: C-0 .. G-10 */
#define NOTE_RST 0xFE                      /* RST: the sound stops (AT3's "RST" / note off) */
#define NOTE_OFF NOTE_RST
#define NOTE_REF 46                        /* A-3, AT3's note 45: where its period formula gives ref_hz (it sounds at half; A-4 sounds at ref_hz) */
#define INS_NONE 0xFF                      /* the cell names no instrument */
#define INS_EMPTY 0                        /* AT3's numbering: instrument 0 is the reserved empty one (silence); yours are 1..MAX_INS-1 */
#define FX_SLOTS 4
typedef struct {
    uint8_t note, ins;
    uint16_t fx[FX_SLOTS];                 /* fx_make(): 0 = no effect */
} cell_t;

/* the effects: AT3's sixteen (its letters) and an extension of ours */
enum {
    FX_NONE,
    FX_ARPTAB,             /* a xx   play arpeggio table xx (0 = none) */
    FX_ARP3,               /* b xy   arpeggio of three notes: note, +x, +y */
    FX_ARP4,               /* c xyz  arpeggio of four notes: note, +x, +y, +z */
    FX_PITCH_DN,           /* d xxx  pitch slide, the period grows (8.8 per tick) */
    FX_FAST_UP,            /* e xxx  the same as u, 16 times faster */
    FX_FAST_DN,            /* f xxx  the same as d, 16 times faster */
    FX_GLIDE,              /* g xxx  slide to the next note at this speed */
    FX_VOL_IN,             /* i xxx  volume slide up (8.8 per tick) */
    FX_VOL_OUT,            /* o xxx  volume slide down */
    FX_PTAB,               /* p xx   play pitch table xx (0 = none) */
    FX_SPEED_INS,          /* s xx   force the speed of the instrument's envelopes (a value lasts xx + 1 ticks) */
    FX_PITCH_UP,           /* u xxx  pitch slide, the period shrinks */
    FX_VOL,                /* v x    the track's volume, 0..15 */
    FX_SPEED_ARP,          /* w xx   force the arpeggio's speed */
    FX_SPEED_PIT,          /* x xx   force the pitch table's speed */
    FX_RESET,              /* r x    volume 15-x, slides, arpeggios and pitch table off */
    FX_SPEED,              /* T xx   ticks per row from now on (AT3's speed track); ours */
    FX_NTYPES
};
/* in a u16: the types FX_ARPTAB..FX_SPEED_PIT are stored as type << 12 | value (12 bits), the last
 * ones (FX_RESET, FX_SPEED) as 0x0800 | n << 8 | value (8 bits), so that 0 is "no effect" */
uint16_t fx_make(int type, int value);
int fx_type(uint16_t fx);
int fx_value(uint16_t fx);
int fx_max(int type);                      /* the largest value: 0xFFF, 0xFF, 0xF, ... */
int fx_digits(int type);                   /* 0..3 hex digits (AT3's EffectUtil::getDigitCount) */
char fx_letter(int type);                  /* 'a'.. as AT3 shows them; '-' for none */
const char *fx_name(int type);             /* "ARPEGGIO TABLE", ... or NULL */
const char *fx_brief(int type);            /* the same, at most 9 characters */
int fx_next(int type, int dir);            /* the next in the list (for a knob), FX_NONE between */

typedef struct {
    uint8_t pat;                           /* the pattern played */
    uint8_t height;                        /* rows played (AT3's position height); 0: the whole pattern */
    int8_t transpose[NCH];                 /* semitones added to the notes of each channel */
    uint8_t marker;                        /* 0: none, else a mark shown in the order list */
} pos_t;

typedef struct {
    uint16_t trk[NCH];                     /* the track of each channel: an index in song.trk[] */
} pat_t;

typedef struct {
    char name[TAB_NAME_LEN];
    env_t e;                               /* len 0: the slot is free */
} tab_t;

/* PSG clocks */
enum { CLK_CPC, CLK_ZX, CLK_ST, CLK_MSX, CLK_PENTAGON, NCLK };
uint32_t clock_hz(int clk);
const char *clock_name(int clk);

typedef struct {
    char title[TITLE_LEN], author[TITLE_LEN], comment[COMMENT_LEN];
    uint8_t rows;                          /* rows per pattern, 1..MAX_ROWS */
    uint8_t speed;                         /* initial ticks per row, 1..255 */
    uint16_t tempo;                        /* the replay frequency in Hz, 1..300: the tick's rate (50 on a CPC) */
    uint8_t clock;                         /* CLK_* */
    uint8_t stereo;                        /* YM_STEREO_* */
    uint16_t ref_hz;                       /* the reference frequency of A-4: 440 */
    uint8_t hl[2];                         /* row highlights: beat, bar */
    uint16_t nord;                         /* positions, 1..MAX_ORD */
    uint16_t loop;                         /* the position it goes back to after the last */
    uint16_t pool_used;                    /* rows of pool[] in use */
    pos_t ord[MAX_ORD];
    pat_t pat[MAX_PAT];
    uint16_t trk[MAX_TRK];                 /* each track's first row in pool[], TRK_NONE: empty */
    tab_t arp[NARP];                       /* arpeggio tables; index 0 is "none" and not used */
    tab_t pit[NPIT];                       /* pitch tables; index 0 is "none" */
    ins_t ins[MAX_INS];
    cell_t pool[POOL_ROWS];
} song_t;
#define TRK_NONE 0xFFFFu

extern song_t song;

void song_init(song_t *s);                 /* a new song: one empty pattern, the default arpeggio tables */
uint32_t song_clock(const song_t *s);
/* the 128 periods of the notes (AT3's PsgPeriod::getPeriod): table[n] for the note n = cell.note - 1 */
void song_periods(const song_t *s, uint16_t table[128]);

/* the cell at a row of a pattern's channel; NULL for an empty (unallocated) track */
cell_t *song_cell(song_t *s, int pat, int ch, int row);
const cell_t *song_cell_ro(const song_t *s, int pat, int ch, int row);
/* the same, allocating the track; NULL when the pool is full */
cell_t *song_cell_w(song_t *s, int pat, int ch, int row);
int song_trk_empty(const song_t *s, int trk);
int song_pat_empty(const song_t *s, int pat);
int song_pat_used(const song_t *s, int pat);       /* positions that play it */
int song_pat_free(const song_t *s);                /* the first pattern no position plays and that is empty, -1 */
int song_pat_copy(song_t *s, int from, int to);    /* a pattern's tracks copied (own tracks); 0 = done, -1 no room */
int song_pat_link(song_t *s, int from, int to, int ch);   /* to's channel shares from's track (as AT3) */
int song_pat_unlink(song_t *s, int pat, int ch);   /* its own copy of a shared track; 0 = done, -1 no room */
void song_compact(song_t *s);              /* frees empty tracks' rows */
int song_set_rows(song_t *s, int rows);    /* 0 = done (tracks cut or extended); -1 no room */
int song_ins_used(const song_t *s, int i); /* an instrument any cell names */
uint32_t song_pool_free(const song_t *s);  /* tracks that still fit */
int song_pos_insert(song_t *s, int at);    /* a position before at (a copy of it); 0 = done, -1 full */
int song_pos_delete(song_t *s, int at);    /* 0 = done, -1 it is the last one */
int song_pos_height(const song_t *s, int pos);     /* the rows that position plays, 1..rows */

/* the byte stream: song_write calls put for each run of bytes, returns the length */
#define SONG_MAGIC "FM1C"
#define SONG_FORMAT 1u
uint32_t song_write(const song_t *s, void (*put)(void *ctx, const uint8_t *b, uint32_t n), void *ctx);
/* get returns the next byte or -1; returns 0 = read, < 0 = not a song / damaged (s is then a new song) */
int song_read(song_t *s, int (*get)(void *ctx), void *ctx);
/* one instrument, as the stream has it (the library keeps them so) */
uint32_t ins_write(const ins_t *in, void (*put)(void *ctx, const uint8_t *b, uint32_t n), void *ctx);
int ins_read(ins_t *in, int (*get)(void *ctx), void *ctx);
