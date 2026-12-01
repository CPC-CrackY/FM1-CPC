/* SPDX-License-Identifier: GPL-3.0-only */
/* FM1-CPC-Tracker: the example song "NEON CPC" (demo_song.c), the song a new FM-1 starts with. It is
 * built with the song API, so it follows the model whatever its stream format becomes. */
#pragma once
#include "song.h"

/* a complete example in A minor: intro, verse, chorus, break, outro (about a minute at 50 Hz).
 * It uses the starter kit's instruments 1..16, arpeggio and pitch tables, a hardware envelope bass
 * (the chorus), glides, a pitch-table vibrato, a position transpose and a closing ritardando. */
void demo_song(song_t *s);
