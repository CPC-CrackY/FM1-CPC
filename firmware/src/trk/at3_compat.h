/* SPDX-License-Identifier: GPL-3.0-only */
/* FM1-CPC-Tracker: the song as Arkos Tracker 3 describes it (docs/AT3-MAPPING.md).
 *
 * The data model is AT3's, but three things are not alike: an instrument here is four independent
 * envelopes, while AT3's is one list of cells played together; AT3's speeds live in a speed track,
 * ours in the T effect; AT3's RST is a note. This module answers, for every AT3 concept, "what would
 * AT3 hold here": a converter or an exporter (tools/fm1c2aks.py is one) only has to write what these
 * functions return, no design decision is left to it.
 *
 * Nothing is copied: each accessor computes its answer from the song_t, so a 150 KB song costs no
 * memory (no malloc, no stdio). The functions are pure and deterministic.
 *
 * What cannot be mapped 1:1 is counted by at3_report() (the AT3_L_* categories). */
#pragma once
#include <stdint.h>
#include "song.h"

/* ------------------------------------------------------------------ AT3's limits --- */
#define AT3_FORMAT_VERSION "3.0"           /* <formatVersion>: the only one At3SongImporter accepts */
#define AT3_NOTE_COUNT 128                 /* notes 0..127 (CellConstants::maximumNote) */
#define AT3_RST_NOTE 48                    /* CellConstants::rstNote: an RST is note 48, instrument 0 */
#define AT3_RST_INSTRUMENT 0
#define AT3_EFFECT_COUNT 4                 /* effects per cell (CellConstants::effectCount) */
#define AT3_TRACK_ROWS 128                 /* TrackConstants::maximumCapacity */
#define AT3_MIN_REPLAY_HZ 5                /* PsgFrequency::minimumReplayFrequencyHz */
#define AT3_MAX_REPLAY_HZ 5000
#define AT3_MIN_REF_HZ 100                 /* PsgFrequency reference frequency range */
#define AT3_MAX_REF_HZ 1000
#define AT3_ARP_MAX 119                    /* PsgValues::maximumArpeggio; the minimum is -119 */
#define AT3_PITCH_MAX 0xFFF                /* PsgValues::maximumPitch; the minimum is -0xFFF */
#define AT3_SW_PERIOD_MAX 0xFFF
#define AT3_HW_PERIOD_MAX 0xFFFF
#define AT3_MARKER_COLOR 0xFF404080u       /* a position's markerColor must not be 0 (the reader drops the list) */
#define AT3_PATTERN_COLOR 0xFF808080u      /* Pattern's default colorArgb */
#define AT3_EMPTY_INS_SPEED 255            /* the speed of AT3's empty instrument (one silent cell) */
#define AT3_MAX_CELLS 1024                 /* the longest unrolled instrument at3_ins_info() reports */

/* the serialized names are the contract, not the numbers: PsgInstrumentCellLink's own order */
enum { AT3_LINK_SOFT, AT3_LINK_HARD, AT3_LINK_SOFT_TO_HARD, AT3_LINK_HARD_TO_SOFT, AT3_LINK_SOFT_AND_HARD,
       AT3_LINK_NOSOFT, AT3_NLINK };
const char *at3_link_name(int link);       /* "softwareOnly", "hardwareOnly", ... as the .aks writes them */
int at3_link_from(int link);               /* fm1cpc's LINK_* -> AT3_LINK_* */

/* the effects: Effect.cpp's names (the .aks <name>); NULL for FX_NONE and for FX_SPEED (no AT3 effect) */
const char *at3_effect_name(int fx_type);

/* ----------------------------------------------------------------------- the song --- */
typedef struct {
    const char *psg_type;                  /* <type>: "ym" on the Atari ST clock, "ay" otherwise */
    uint32_t psg_frequency_hz;             /* <frequencyHz> */
    uint16_t reference_hz;                 /* <referenceFrequencyHz>, 100..1000 */
    uint16_t replay_hz;                    /* <replayFrequencyHz>, 5..5000 */
    const char *mixing_output;             /* <mixingOutput>: "center", "ABC" or "ACB" */
    uint8_t initial_speed;                 /* <initialSpeed> */
    uint8_t highlight;                     /* <highlightSpacing>, rows */
    uint8_t secondary_highlight;           /* <secondaryHighlight>, in units of highlight (> 1) */
    uint16_t loop_start;                   /* <loopStartPosition> */
    uint16_t end_position;                 /* <endPosition>: the last position */
    uint16_t positions;
    uint16_t patterns;                     /* patterns to write: 0 .. patterns-1, no gap */
    uint16_t tracks;                       /* track indexes are below this */
    uint16_t instruments;                  /* instrument 0 (AT3's empty one) .. instruments-1 */
    uint16_t arpeggios, pitches;           /* expression 0 (the empty one) .. count-1 */
} at3_song_t;
void at3_song(const song_t *s, at3_song_t *out);

/* ------------------------------------------------------------------ the instruments --- */
/* AT3's PsgInstrumentCell: what is serialized in <cell> of an instrument; each field holds what it
 * holds in AT3 whether or not the link uses it (the unused ones are AT3's defaults: ratio 4,
 * hardwareEnvelope 8, the rest 0), so that an equal sound is an equal cell */
typedef struct {
    uint8_t link;                          /* AT3_LINK_* */
    uint8_t volume;                        /* 0..15 (0 for the links with the hardware envelope) */
    uint8_t noise;                         /* 0..31 */
    uint16_t primary_period;               /* forced period; 0: from the note */
    uint8_t primary_arp_note;              /* arpeggio = 12 * octave + note_in_octave */
    int8_t primary_arp_octave;             /* -10..10 */
    int16_t primary_pitch;
    uint8_t ratio;                         /* 0..7 */
    uint8_t hardware_envelope;             /* 8..15 */
    uint16_t secondary_period;
    uint8_t secondary_arp_note;
    int8_t secondary_arp_octave;
    int16_t secondary_pitch;
    uint8_t retrig;                        /* the cell's own: always 0 (see at3_ins_info_t.retrig) */
} at3_psg_cell_t;

enum {                                     /* at3_ins_info_t.flags: what could not be kept as it is */
    AT3_IF_TRUNCATED = 1,                  /* the unrolled instrument is longer than AT3_MAX_CELLS */
    AT3_IF_SPEED_MIXED = 2,                /* envelopes with different speeds: effect s does not map */
    AT3_IF_RETRIG_LEGATO = 4,              /* retrig on a legato note starts at another tick */
    AT3_IF_ARP_CLAMPED = 8,                /* an arpeggio past +-119 was clamped */
    AT3_IF_PITCH_CLAMPED = 16,             /* a pitch past +-0xFFF was clamped */
    AT3_IF_SHAPE_REMAPPED = 32             /* hardware shape 0..7 written as 9 or 15 (the chip acts alike) */
};

typedef struct {
    const char *name;
    uint8_t hole;                          /* a free slot: it is AT3's empty instrument */
    uint8_t speed;                         /* PsgPart speed: ticks per cell - 1 */
    uint8_t looping;                       /* isLooping: 0 = the instrument ends (then the empty one plays) */
    uint8_t retrig;                        /* isRetrig of the instrument */
    uint16_t length;                       /* cells to write */
    uint16_t loop_start;                   /* loopStartIndex */
    uint16_t end;                          /* endIndex = length - 1 */
    uint32_t full_length;                  /* cells a faithful unrolling needs (> length: truncated) */
    uint16_t flags;                        /* AT3_IF_* */
} at3_ins_info_t;

int at3_ins_count(const song_t *s);        /* the instruments to write: 0 .. count-1 */
/* 0 = done; -1: not an instrument */
int at3_ins_info(const song_t *s, int ins, at3_ins_info_t *out);
/* the cell number index (0 .. length-1) of an instrument, equal to ins_cell() of the player at that
 * tick; returns the AT3_IF_ARP_CLAMPED / AT3_IF_PITCH_CLAMPED bits it needed, or -1 for a bad index */
int at3_psg_instrument_cell(const song_t *s, int ins, int index, at3_psg_cell_t *out);

/* ------------------------------------------------------------------ the expressions --- */
/* AT3's Expression: an arpeggio or a pitch table. Index 0 is the empty one (one value, 0) */
typedef struct {
    const char *name;
    uint8_t hole;                          /* a free slot: AT3's empty expression */
    uint8_t speed;                         /* a value lasts speed + 1 ticks */
    uint8_t shift;                         /* always 0 */
    uint8_t length;
    uint8_t loop_start, end;               /* an expression always loops: no loop = the last value */
    uint8_t clamped;                       /* a value was out of AT3's range */
} at3_expr_info_t;
int at3_expression_count(const song_t *s, int is_arp);
int at3_expression_info(const song_t *s, int is_arp, int index, at3_expr_info_t *out);   /* 0, or -1 */
int at3_expression_value(const song_t *s, int is_arp, int index, int pos);

/* ---------------------------------------------------------------- the cells, tracks --- */
typedef struct {
    uint8_t slot;                          /* the effect's index in the cell, 0..3 */
    uint8_t type;                          /* FX_*, never FX_SPEED */
    uint16_t value;                        /* AT3's logical value */
} at3_effect_t;

typedef struct {
    int16_t note;                          /* 0..127, or -1: none */
    int16_t instrument;                    /* 0..63, or -1: not serialized (a legato note) */
    uint8_t n_effects;
    at3_effect_t effect[AT3_EFFECT_COUNT];
} at3_cell_t;
/* The cell of song track trk (an index in song.trk[]) at a row; 1 = there is something to write.
 * An RST is note AT3_RST_NOTE with instrument AT3_RST_INSTRUMENT; an instrument without a note and the
 * T effect are not in the cell (AT3 has neither). */
int at3_cell(const song_t *s, int trk, int row, at3_cell_t *out);
/* The effects of a cell (bit f = slot f) that AT3's player clears when it reads the cell: AT3 runs
 * CellEffectsChecker::correctEffects on every cell (a second effect of the same family, anything before a
 * reset, a glide next to an instrument, a zero value after a reset...). The firmware's player does not,
 * so the two play such a cell differently; at3_report() counts them (AT3_L_FX_IGNORED). */
unsigned at3_cell_ignored(const at3_cell_t *c);
/* 1 = the track has at least a cell to write */
int at3_track_used(const song_t *s, int trk);

/* the speed track of a pattern: the value (1..255) a row sets, 0 for none. Its index is the pattern's */
int at3_speed(const song_t *s, int pat, int row);

/* ------------------------------------------------ positions, patterns ------------ */
typedef struct {
    uint16_t pattern;
    uint16_t height;                       /* 1..128 */
    int8_t transpose[NCH];                 /* <transposition>s, the non-zero ones */
    uint8_t marker;                        /* 0: none */
} at3_position_t;
int at3_position(const song_t *s, int pos, at3_position_t *out);
/* markerName for a marker: "" for none, else its number in decimal; returns the length */
int at3_marker_name(uint8_t marker, char out[4]);

/* A pattern holds, for each channel, <trackIndex> (its own track, 3 * pattern + channel as in AT3) and,
 * when the song points the channel at another track, <linkedTrackIndex> (that one). The track it plays
 * is linked if present, else its own. The tracks are numbered as in song.trk[]. */
typedef struct {
    uint16_t track[NCH];
    int32_t linked[NCH];                   /* -1: none */
    uint16_t speed_track;                  /* the pattern's index */
    uint16_t event_track;                  /* the pattern's index, always empty */
} at3_pattern_t;
int at3_pattern(const song_t *s, int pat, at3_pattern_t *out);

/* ------------------------------------------------------------------------ the report --- */
enum {
    AT3_L_INS_ARP,                         /* arpeggio past +-119 in an instrument: clamped */
    AT3_L_INS_PITCH,                       /* pitch past +-0xFFF in an instrument: clamped */
    AT3_L_INS_TRUNCATED,                   /* instrument longer than AT3_MAX_CELLS once unrolled */
    AT3_L_INS_SPEED_FX,                    /* effect s played on envelopes with different speeds */
    AT3_L_INS_RETRIG,                      /* retrig on legato notes at another tick */
    AT3_L_INS_ALONE,                       /* an instrument without a note: not in AT3's cell */
    AT3_L_SPEED_CONFLICT,                  /* two different T effects on a row of a pattern: the last wins */
    AT3_L_TABLE,                           /* a table value out of range: clamped */
    AT3_L_REF_HZ,                          /* reference frequency out of 100..1000: clamped */
    AT3_L_TEMPO,                           /* replay frequency below 5 Hz: raised to 5 */
    AT3_L_HIGHLIGHT,                       /* the row highlights are not 'n' and 'm * n' rows */
    AT3_L_FX_VALUE,                        /* an effect value with more digits than AT3's effect: masked */
    AT3_L_FX_IGNORED,                      /* an effect AT3's player clears (at3_cell_ignored): the firmware plays it */
    AT3_NLOSS,                              /* above: something is lost; below: converted exactly, for information */
    AT3_I_SPEED_MOVED = AT3_NLOSS,         /* T effects, now speed track cells */
    AT3_I_RST_INS,                         /* an RST with an instrument number: AT3 gives it instrument 0 */
    AT3_I_MARKER,                          /* positions with a marker: the number becomes its name */
    AT3_I_SHAPE,                           /* instruments with a hardware shape 0..7 */
    AT3_NREPORT
};
typedef struct {
    uint32_t count[AT3_NREPORT];
    int32_t first[AT3_NREPORT];            /* where the first was: an instrument, a pattern, a table, a position; -1 */
} at3_report_t;
void at3_report(const song_t *s, at3_report_t *r);
const char *at3_report_name(int cat);
