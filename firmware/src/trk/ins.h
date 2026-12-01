/* SPDX-License-Identifier: GPL-3.0-only */
/* FM1-CPC-Tracker: instruments (docs/ARCHITECTURE-ANALYSIS.md, docs/AT3-MAPPING.md).
 *
 * An instrument is the YM2149's whole timbre, as in Arkos Tracker 3:
 *   - four software envelopes (sequences of up to MACRO_LEN values, one value every speed+1 ticks,
 *     with a loop point): volume, pitch, arpeggio, noise
 *   - the hardware envelope: its shape (R13), its period (R11/R12) and how it is tied to the tone
 *   - the link, which says which of the tone and the hardware envelope sound (AT3's
 *     PsgInstrumentCellLink)
 *
 * The four envelopes are independent (each has its own length, loop and speed). Arkos Tracker's
 * instruments are one list of cells played together: at3_compat.c unrolls this model into such a list.
 *
 * The volume envelope also gives the instrument its life: with a loop point it goes on while the note
 * is held, without one the instrument ends after its last value (AT3's "empty instrument": silence).
 * The other three loop, or stay on their last value. No volume envelope (length 0) means volume 15
 * for ever. */
#pragma once
#include <stdint.h>

#define MACRO_LEN 48
#define MACRO_NONE 0xFF                /* env_t.loop: no loop */
#define INS_NAME_LEN 32
#define MAX_INS 64

typedef struct {
    uint8_t len;                       /* 0..MACRO_LEN; 0: the envelope is off */
    uint8_t loop;                      /* the index it goes back to after its last value; MACRO_NONE: none */
    uint8_t speed;                     /* a value lasts speed + 1 ticks (AT3's expression / instrument speed) */
    int16_t v[MACRO_LEN];
} env_t;

/* the four envelopes of an instrument share one layout; the values mean
 *   volume    0..15
 *   pitch     period units: positive = higher (AT3's pitch), subtracted from the period
 *   arpeggio  semitones added to the note, -64..63
 *   noise     0..31: 0 = no noise on this tick, else R6's value */
typedef env_t VolumeEnvelope;
typedef env_t PitchEnvelope;
typedef env_t ArpeggioEnvelope;
typedef env_t NoiseEnvelope;
enum { ENV_VOL, ENV_PITCH, ENV_ARP, ENV_NOISE, NENV };

/* how the tone (software) and the hardware envelope sound: AT3's PsgInstrumentCellLink */
enum {
    LINK_NOSOFT,                       /* no tone, no envelope: noise only (drums) or silence */
    LINK_SOFT,                         /* the tone alone */
    LINK_HARD,                         /* the envelope alone (buzz); its period follows the note */
    LINK_SOFT_TO_HARD,                 /* tone, with the envelope's period derived from the tone's (>> ratio) */
    LINK_HARD_TO_SOFT,                 /* envelope, with the tone's period derived from the envelope's (<< ratio) */
    LINK_SOFT_AND_HARD,                /* tone and envelope, each with its own period */
    NLINK
};

typedef struct {
    char name[INS_NAME_LEN];
    VolumeEnvelope volumeEnv;
    PitchEnvelope pitchEnv;
    ArpeggioEnvelope arpEnv;
    NoiseEnvelope noiseEnv;
    uint8_t useHardwareEnvelope;       /* the volume bits of R8..R10 select the hardware envelope */
    uint8_t hwEnvelopeShape;           /* R13: 0..15 (0-3 act as 9, 4-7 as 15; AT3 has 8..15) */
    uint16_t hwEnvelopePeriod;         /* R11/R12 when fixed; 0: from the note (mode) */
    /* what Arkos Tracker's cells have besides: */
    uint8_t mode;                      /* LINK_*; for a hardware instrument one of the three hardware links
                                        * (LINK_HARD..LINK_SOFT_AND_HARD, LINK_SOFT_TO_HARD if lower);
                                        * else LINK_SOFT or LINK_NOSOFT */
    uint8_t hwRatio;                   /* 0..7: LINK_SOFT_TO_HARD divides the tone's period by 2^ratio,
                                        * LINK_HARD_TO_SOFT multiplies the envelope's */
    uint8_t retrig;                    /* restart the envelope (write R13) when a note starts */
    int8_t hwArp;                      /* semitones added to the note for the envelope's own period */
    int16_t hwPitch;                   /* period units added to the envelope's period (AT3's hardware pitch) */
    uint8_t speed;                     /* 0: each envelope keeps its own speed; else it replaces them all
                                        * (same unit: a value lasts speed + 1 ticks) */
} InstrumentYM;
typedef InstrumentYM ins_t;

/* one tick of an instrument as Arkos Tracker's PsgInstrumentCell: the envelopes' values at their
 * positions, put together according to the link. The player plays them and at3_compat.c exports them. */
typedef struct {
    uint8_t link;                      /* LINK_*, after the gate below */
    uint8_t vol;                       /* 0..15: software volume; 16: the hardware envelope */
    uint8_t noise;                     /* 0: none, else R6 */
    uint8_t shape;                     /* R13: 8..15 */
    uint8_t ratio;                     /* 0..7 */
    uint8_t retrig;                    /* the instrument retriggers the envelope as a note starts */
    uint8_t force_hw;                  /* hw_period is the envelope's period, whatever the note */
    uint16_t hw_period;
    int16_t sw_arp, sw_pitch;          /* semitones, period units (positive: higher) for the tone's period */
    int16_t hw_arp, hw_pitch;          /* the same for the envelope's period */
} ins_cell_t;

/* The hardware links take the arpeggio and pitch envelopes for the envelope's own period (HARD,
 * HARD_TO_SOFT: they have no tone of their own, the tone follows the envelope) and add hwArp /
 * hwPitch; SOFT_AND_HARD gives them to the tone alone, SOFT_TO_HARD to the tone, the envelope
 * following. With a hardware link the volume envelope only gates: 0 closes the sound (the link
 * becomes LINK_NOSOFT, volume 0), any other value lets the envelope sound. */
void ins_cell(const ins_t *in, int vpos, int apos, int ppos, int npos, ins_cell_t *c);
/* the speed an envelope runs at (forced: an effect's value, or -1) */
int ins_env_speed(const ins_t *in, int kind, int forced);
/* one tick on: tick and position of an envelope; 1 when it ran out without a loop (the position
 * then stays on its last value) */
int env_step(const env_t *e, int speed, uint8_t *pos, uint16_t *tick);

void ins_init(ins_t *i);               /* a plain tone, volume 15, no envelope */
/* the link an instrument plays with: a consistent one whatever its fields say */
int ins_link(const ins_t *i);
env_t *ins_env(ins_t *i, int kind);
const env_t *ins_env_ro(const ins_t *i, int kind);
/* the value of an envelope at a step, in its range (0 when the envelope is off, volume 15) */
int env_value(const env_t *e, int kind, int idx);
void env_range(int kind, int *lo, int *hi);
void env_clamp(env_t *e, int kind);    /* len / loop / speed valid and every value in its range */
int ins_has_noise(const ins_t *i);
int ins_hw_shape(int shape);           /* 0..15 as the chip acts: 0-3 -> 9, 4-7 -> 15 */
