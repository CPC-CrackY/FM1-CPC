/* SPDX-License-Identifier: GPL-3.0-only */
/* FM1-CPC-Tracker: the factory instruments and tables (presets_ym.c).
 *
 * 64 instruments in 8 groups of 8 (preset i is group i / 8, number i % 8), a ready-to-play kit for a
 * new song, and the factory arpeggio and pitch tables. All of it is const data parsed when asked for:
 * no malloc, no libc. Periods and pitches are those of a 1 MHz PSG (the CPC); the other clocks keep
 * the notes but scale the period-unit values (pitch, hardware period). */
#pragma once
#include <stdint.h>
#include "ins.h"
#include "song.h"

#define NPRESET_YM 64
#define NGROUP_YM 8
#define NPRESET_ARP 20                 /* arpeggio tables 1..19 (0 is "none") */
#define NPRESET_PIT 10                 /* pitch tables 1..9 (0 is "none") */

/* LEAD BASS ARP PLUCK DRUMS BUZZ FX PAD */
extern const char *const GROUP_YM[NGROUP_YM];

/* preset i (taken modulo 64) as a whole instrument: ins_init'ed, named (at most 31 characters) */
void preset_ym(int i, ins_t *out);
const char *preset_ym_name(int i);
/* 1 for a percussion instrument (the DRUMS group) or one that only makes noise (LINK_NOSOFT) */
int preset_ym_noise(int i);

/* a new song's starter kit in instruments 1..16 (see presets_ym.c; slot 0 is the empty instrument and
 * is left alone) and every factory table; s->pool is not touched */
void presets_default_song(song_t *s);

/* the factory tables, i = 1..NPRESET_ARP-1 / 1..NPRESET_PIT-1 (the slots song_init fills); any other
 * i gives an empty table */
void preset_arp_table(int i, tab_t *out);
void preset_pit_table(int i, tab_t *out);
