# My First Song with FM1-CPC-Tracke

Français : [TUTORIEL-PREMIER-MORCEAU.md](TUTORIEL-PREMIER-MORCEAU.md) · Español: [TUTORIAL-PRIMERA-CANCION.md](TUTORIAL-PRIMERA-CANCION.md)

A workshop for discovering the **M-VAVE FM-1**, understanding a **tracker**, making your own sounds, and composing
an entire short piece of music before exporting it as **YM6**.

You don't need to know how to read sheet music or understand sound synthesis.
Allow one to two hours for your first session; you can save your work and pick it up again at any step.

We'll create **PETIT VOYAGE**, a retro piece about **46 seconds** long, with:

- a melody on channel **A**;
- a bass on channel **B**;
- a kick drum and hi-hat on channel **C**;
- an introduction, a theme, a variation, and an ending.

> **Important: this tutorial is for FM1-CPC-Tracker, not the original M-VAVE firmware or FM1-TRAX.**
> The firmware package builds and its memory budgets are checked, but its operation on a real FM-1 still
> needs to be validated. Installation and returning to the original firmware are explained in
> [INSTALL.md](../INSTALL.md) (in French). Do not install anything without reading these precautions.

## Table of Contents

1. [Getting Oriented](#1-getting-oriented)
2. [Understanding What We'll Write](#2-understanding-what-well-write)
3. [Creating and Setting Up the Song](#3-creating-and-setting-up-the-song)
4. [Understanding Instruments and Envelopes](#4-understanding-instruments-and-envelopes)
5. [Building Our Four Instruments](#5-building-our-four-instruments)
6. [Writing the First Bar](#6-writing-the-first-bar)
7. [Creating the Musical Progression](#7-creating-the-musical-progression)
8. [Preparing a Variation, an Introduction, and an Ending](#8-preparing-a-variation-an-introduction-and-an-ending)
9. [Putting the Song Together in the Sequencer](#9-putting-the-song-together-in-the-sequencer)
10. [Listening and Balancing](#10-listening-and-balancing)
11. [Recording and Saving to a Computer](#11-recording-and-saving-to-a-computer)
12. [Exporting as YM6](#12-exporting-as-ym6)
13. [Going Further with Arpeggios and the Hardware Envelope](#13-going-further-with-arpeggios-and-the-hardware-envelope)
14. [Troubleshooting Common Problems](#14-troubleshooting-common-problems)

---

## 1. Getting Oriented

### Before Making a Sound

1. Turn down the **MASTER** knob, especially before connecting headphones.
2. Turn on the FM-1. If the intro appears, press any button once to dismiss it.
3. The first time you use it, the **NEON CPC** song may already be loaded. Press **PLAY** to listen,
   then press **PLAY** again to stop.
4. Gradually turn the volume back up.

Chip sounds can be very high-pitched, so a moderate volume is enough.

### Buttons and Encoders

An **encoder** is a knob that turns in steps. In this tutorial:

- **press** means a short press;
- **hold** means keep the button pressed, then release it;
- **turn** refers to the encoders, never to pressing down on their shafts.

Depending on the labels on your device, `ALGO` may be marked **ALGORITHM** and `PRESET` may be marked **PRESETS**.

| Control | Main purpose |
|---|---|
| **HOME** | go to PATTERN; press again to show MIXER |
| **SEQ** | go to ORDERS; press again to show SONG |
| **EDIT** | open the editor for the current instrument |
| **GLO** | go to SONGS; press again to show SETUP |
| **PLAY** | start or stop playback |
| **SAVE** | save the song |
| **SELECT**, **ALGO** | move around the screens |
| **K1 through K4** | change the values shown on the current screen |
| **PRESET** | choose the current instrument |

**Always check the view name before you do anything.** For example, **ENV** writes a rest in PATTERN,
but opens the PITCH page in the instrument editor and creates a position in ORDERS.

To return to a particular screen, press until you see its name; don't blindly count presses.

### Without the Device

The project's emulator uses the same editor. From the project root:

```sh
python3 -m http.server -d web 8000
```

Open `http://localhost:8000/`. You need the supplied WebAssembly module, or one built with
`sh host/build_web.sh`. The first click dismisses the intro; then click **PLAY** to enable the sound
and start the music. The USB-MIDI part of this tutorial applies to the physical device.

## 2. Understanding What We'll Write

### A Tracker Is Not an Audio Recorde

A tracker is a list of musical instructions that scrolls **from top to bottom**:

> “On this row, play this note with this instrument.”

It doesn't store the sound coming through your headphones. It stores a recipe that the sound engine plays back.

In our case, the simulated chip is a **YM2149 / AY-3-8910**. It provides three musical channels.
A channel can play only one pitch at a time: a new event may replace the previous one.
To have melody, bass, and percussion together, we use all three channels.

### Note, Instrument, Pattern, Position, Song

| Term | Simple way to think of it |
|---|---|
| **Note** | which keyboard key to play: low or high |
| **Instrument** | how that note sounds and changes over time |
| **Cell** | one box: one channel and one row, with a note, instrument, and possibly effects |
| **Track** | the column of cells for one channel in a pattern |
| **Pattern** | a short musical block containing all three channels |
| **Position** | a step in the playlist that points to a pattern |
| **Song** | the instruments, patterns, their settings, and the order in which to play them |

A position doesn't necessarily contain a new copy of the music. Two positions can point to the **same pattern**:
editing that pattern then changes every time it plays.

### Reading Notes

The tracker uses the international letter names:

| Display | Fixed-do name |
|---|---|
| C | do |
| D | re |
| E | mi |
| F | fa |
| G | sol |
| A | la |
| B | ti/si |

`A-4` means **A (la), octave 4**. `A-2` is the same note name, two octaves lower.
`C#4` is C-sharp. The hyphen in `C-4` does not mean “minus four.”

We'll stick to the white keys: **A minor**, then F major, C major, and G major.

### Time: Rows, Ticks, and Speed

For this exercise:

- **TEMPO = 50 Hz**: the player advances by 50 small steps, called *ticks*, per second;
- **SPEED = 6**: one row lasts 6 ticks, or **0.12 seconds**;
- **4 rows = 1 beat**: here, that corresponds to **125 beats per minute**;
- **16 rows = 1 bar of 4 beats**, or **1.92 seconds**.

Note: **TEMPO is not a BPM value in this firmware**. At a constant TEMPO, increasing SPEED slows the song down.

### Hexadecimal Numbers

PATTERN rows are numbered in base 16:

```text
00 01 02 03 04 05 06 07 08 09 0A 0B 0C 0D 0E 0F
```

After `09` come `0A`, `0B`, and so on. There is no row `10` in a 16-row pattern:
`10` in hexadecimal is 16 in decimal.

Our four beats will start on rows **00, 04, 08, and 0C**.
Instrument and pattern numbers are also displayed in hexadecimal.

## 3. Creating and Setting Up the Song

### Start with a Blank Slate

1. Stop playback.
2. If you already have work in progress, press **SAVE** before continuing.
3. Open **SONGS** with **GLO**.
4. Turn **SELECT** to an **empty** slot. Note its number: this will be your slot.
5. Press **ENV** to create a new song. If the screen asks you to confirm because there are unsaved changes,
   release **ENV**, then press it again.
6. You'll return to PATTERN. The notes are empty; factory instruments may already be present.
7. Press **SAVE** to reserve this new slot.

> We'll replace instruments **01 through 04 in this new song only**.
> Do not do this in your previous song.

### Set the Song Parameters

With **SEQ**, show **SONG**, not ORDERS.

- **SELECT** chooses a setting row.
- **K1** changes its value.
- On TITLE or AUTHOR, **ALGO** chooses the character and **K1** changes the letter.

Set:

| Setting | Value |
|---|---|
| TITLE | `PETIT VOYAGE` |
| AUTHOR | a name of your choice |
| TEMPO | `50 HZ` |
| SPEED | `6` |
| ROWS | `16` |
| PSG CLOCK | `CPC 1MHZ` |
| REF A-4 | `440 HZ` |
| STEREO | `MONO`, for straightforward listening to start with |
| BEAT | `4` |
| BAR | `16` |
| LOOP TO | `00` |

Reduce ROWS **before** entering notes. We choose 16 rows to make the first bars quick to write; firmware
patterns can be longer.

Press **SAVE**.

## 4. Understanding Instruments and Envelopes

### A Note Can Change Without You Pressing a Key Again

Imagine plucking a string:

1. the sound starts;
2. it is loud;
3. it gets quieter;
4. it disappears.

This change in volume is an **envelope**. It belongs to the instrument, not to the melody.
So the same instrument can play `A-4`, then `C-5`, with the same kind of attack and fade-out.

### Attack, Decay, Sustain, Release

These terms often come up with synthesizers:

| Term | Meaning |
|---|---|
| **Attack** | time taken to rise to the desired volume |
| **Decay** | drop in volume after the attack |
| **Sustain** | level or repeated part while the note is held |
| **Release** | fade-out after the note ends |

**Here, these are not four ADSR controls.** We draw sequences of values.
For example, a sequence `15, 12, 9, 6, 3, 0` produces an immediate attack and a decay.
A sequence `0, 3, 7, 11, 15` produces a gradual attack.

Sustain is made with a **loop point**. There is no automatic ADSR release phase:
for this workshop, short sounds end through their volume sequence, and `RST` cuts off a channel.

### Four Software Envelopes

| Page | What changes | Example |
|---|---|---|
| VOL | volume, from 0 to 15 | plucked sound or percussion |
| PITCH | tone period | small slide or vibrato |
| ARP | note offset in semitones | arpeggio or downward pitch drop |
| NOISE | noise period, 1 to 31; 0 disables noise | hiss, hi-hat, snare drum |

A **semitone** is the interval between two neighboring keys, including black keys.
`+12` semitones is one octave higher; `-12` is one octave lower.

The PITCH page's pitch is an offset to the **period**, not a value in semitones:
a larger period gives a lower sound.

### Length, Loop, and Speed

On the four sequence pages:

| Encoder | Action |
|---|---|
| SELECT | choose the step to edit |
| K1 | change that step's value |
| K2 | set the number of steps, or length |
| K3 | choose the loop step, or no loop |
| K4 | set the speed |

Steps start at **0**. A length of 4 contains steps 0, 1, 2, and 3.

Each step lasts **speed + 1 ticks**:

- speed 0: 20 ms at 50 Hz;
- speed 1: 40 ms;
- speed 2: 60 ms.

A volume envelope with 8 steps at speed 2 therefore lasts **480 ms**, with no loop.
Don't confuse this local speed with **SPEED = 6**, which sets the song's row duration.

With no loop, the end of the **VOL envelope ends the sound**. On the other pages, the last value stays
active if no loop is set. A VOL length of **0 is not silence**: it gives a constant volume of 15.

## 5. Building Our Four Instruments

We'll modify four instrument numbers:

| Number | Suggested name | Role |
|---|---|---|
| 01 | `PLUCK` | plucked melody |
| 02 | `BASS` | low notes |
| 03 | `KICK` | electronic kick drum |
| 04 | `HAT` | noise hi-hat |

### Prepare a Blank Instrument

Repeat this preparation **for each of the four instruments**, before applying its recipe:

1. Press **EDIT** to open INSTRUMENT.
2. Choose its number with **PRESET**.
3. Hold **FX** for about one second, then release. The screen asks `CLEAR INSTRUMENT?`.
4. Hold **FX** for one second again, then release: the instrument is reset (`CLEARED`).
5. Press **EDIT** briefly to return to the **VOL** page.

Clearing removes the old envelopes and disables the hardware envelope. It leaves a simple tone instrument,
`SOFT`. A blank sound may continue indefinitely while its VOL length is 0: this is not a fault.

To name the instrument:

1. hold **SAVE** for about one second, then release;
2. **SELECT** chooses the character position, and **K1** changes the letter;
3. hold **SAVE** again, then release, to finish the name.

A **short** press on SAVE saves the song; a **long** press in INSTRUMENT edits the name.

### Instrument 01: PLUCK, a Plucked Melody

On the VOL page:

1. Use **K2** to set the length to **8**.
2. Use **K3** to scroll down to **no loop**.
3. Use **K4** to set the speed to **2**.
4. Use SELECT and K1 to enter:

| Step | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 |
|---|---|---|---|---|---|---|---|---|
| Volume | 15 | 13 | 11 | 9 | 7 | 5 | 3 | 0 |

Leave PITCH, ARP, and NOISE at length **0**. Keep the hardware envelope disabled.

Play a key and listen. The sound should start clearly, then fade, even if you keep the key pressed.
Play the key again to restart the envelope.

**Experiment:** set the VOL speed to 0, listen to the shorter pluck, then return it to **2**.
You've changed the *decay* time without changing the melody notes.

### Instrument 02: BASS

Prepare number 02 as described above, then set VOL to:

- length **8**;
- no loop;
- speed **1**;
- values **12, 12, 11, 10, 8, 6, 3, 0**.

Leave the other three envelopes empty and the hardware envelope disabled.
This sound lasts about 320 ms. It will leave a little space before the next beat.

To hear it in the low register, use OCT-/OCT+ if needed; later, we'll enter the notes `A-2`, `F-2`, and so on directly with the encoder.

### Instrument 03: KICK

The kick drum combines a volume decay with a **rapid drop in pitch**.

Prepare number 03, then:

| Page | Length | Loop | Speed | Values, in order |
|---|---|---|---|---|
| VOL, EDIT button | 6 | none | 0 | 15, 12, 8, 5, 2, 0 |
| ARP, LFO button | 6 | none | 0 | 12, 7, 0, -5, -12, -12 |

On ARP, check that the source shows **OWN**: we're editing the instrument's own envelope,
not a shared table. After clearing, OWN is the expected source.

Pressing LFO opens ARP; **pressing it again while this page is already open changes the source**.
If you changed the source by mistake, hold LFO, turn SELECT until source 0 is selected, then release.

Leave PITCH and NOISE empty, the link set to SOFT, and the hardware envelope disabled.
We'll play this sound on `C-3`: it starts an octave higher, then drops into the low register.
It will sound like a little console-style “pew-boom” rather than an acoustic kick drum.

### Instrument 04: HAT

The hi-hat doesn't need a precise pitch: we'll use the **noise generator**.

Prepare number 04, then:

| Page | Length | Loop | Speed | Values, in order |
|---|---|---|---|---|
| VOL, EDIT button | 4 | none | 0 | 9, 6, 3, 0 |
| NOISE, short FX press | 4 | none | 0 | 2, 3, 4, 0 |

Then open the **HW ENV** page with **ARP**:

1. **SELECT** chooses the **LINK** row.
2. Turn **K1** to **NOSOFT**.
3. Check that **HARDWARE ENV** is disabled.

NOSOFT means “no tone” here. The non-zero NOISE values open the noise generator:
the result is a little percussive hiss, not a whistling note.

Noise is shared by the YM2149's three channels. In this exercise, only HAT uses it.

**Checkpoint:** you now have four different sounds. Press **SAVE** briefly to keep them in your song.
They don't need to be stored separately in the library to be saved.

## 6. Writing the First Ba

### Slow, Safe Entry Without Playing the Keyboard

Show **PATTERN** with HOME and stop playback.
We'll use the encoders so you don't have to find the right octaves on the keyboard.

For each event:

1. **SELECT** chooses the row.
2. **ALGO** chooses channel A, B, or C.
3. **PRESET** chooses the current instrument.
4. **K1** places or changes the note; turn it until the requested name appears.
5. **K2** explicitly sets the instrument number for this cell.

On an empty cell, the first turn of K1 recalls the last note used: keep turning while reading the screen.
**K1 and K2 edit cells even when REC is off.**

For this workshop, leave **REC off** and don't touch K3/K4: they are for effects.
REC mode can also enter notes from the keyboard, but we don't need it here.

### Pattern 00: A Mino

At the start, position 00 uses pattern 00. Enter exactly the following events.
Leave all other cells **empty**.

| Row | Channel A: melody | Instrument | Channel B: bass | Instrument | Channel C: percussion | Instrument |
|---|---|---|---|---|---|---|
| 00 | A-4 | 01 | A-2 | 02 | C-3 | 03 |
| 02 | — | — | — | — | C-3 | 04 |
| 04 | C-5 | 01 | A-2 | 02 | — | — |
| 06 | — | — | — | — | C-3 | 04 |
| 08 | E-5 | 01 | E-2 | 02 | C-3 | 03 |
| 0A | — | — | — | — | C-3 | 04 |
| 0C | C-5 | 01 | A-2 | 02 | — | — |
| 0E | — | — | — | — | C-3 | 04 |

In our tables, **— means “leave empty,”** not a note.

Empty cells do not automatically stop the previous sound: its envelope continues.
The kick and hi-hat share channel C because they don't start on the same rows.

### First Listen

1. Hold PLAY for about one second to start from the beginning.
2. Listen to the bar repeat a few times.
3. Press PLAY to stop.

You should hear “melody + bass + a little beat.” There's only one position for now, so it repeats; that's normal.

### Fixing a Mistake

- Wrong note: move the cursor to it and change **K1**.
- Wrong instrument: change **K2**, not just PRESET.
- To clear one cell unambiguously: select **that cell** by holding SEL and turning SELECT one row,
  then return to the starting row **before releasing SEL**. Then press ENV: `BLOCK CLEARED` clears the selection.
- To simply cut off a note, press ENV without a selection to write `RST`. The cursor may move according to
  the EDIT STEP setting; move it back if needed.
- In PATTERN, **ARP** undoes the last available edit; another press redoes it.
  This is not a save operation or an unlimited history.

Press SAVE.

## 7. Creating the Musical Progression

A series of four bars is enough to give a piece a sense of direction:

```text
A minor → F major → C major → G majo
   Am          F           C           G
```

We'll copy the first bar, keep its rhythm, and then replace its notes.

### Duplicate Without Changing the Original

1. Show **ORDERS** with SEQ.
2. Use SELECT to go to position 00.
3. Press **LFO briefly**, then release.
4. The message `DUPLICATED / OWN TRACKS` means a new position and an independent pattern copy have been created.
   In our new song, this copy is **pattern 01**.
5. Press **SEL** to open this new bar in PATTERN.

**Do not hold LFO: a long press deletes a position.**

Replace only the notes on channels A and B on the four rows below. Keep instruments 01 and 02,
and **do not change channel C**.

| Pattern | Chord | A, row 00 | A, row 04 | A, row 08 | A, row 0C | B, row 00 | B, row 04 | B, row 08 | B, row 0C |
|---|---|---|---|---|---|---|---|---|---|
| 00, already done | Am | A-4 | C-5 | E-5 | C-5 | A-2 | A-2 | E-2 | A-2 |
| 01 | F | A-4 | C-5 | F-5 | C-5 | F-2 | F-2 | C-3 | F-2 |
| 02 | C | G-4 | C-5 | E-5 | C-5 | C-3 | C-3 | G-2 | C-3 |
| 03 | G | G-4 | B-4 | D-5 | B-4 | G-2 | G-2 | D-3 | G-2 |

To create **02**, return to ORDERS, select the last position, duplicate it with a brief LFO press,
then open it with SEL. Do the same for **03**.

At this point, ORDERS should contain four positions using **00, 01, 02, and 03**, respectively.
Start playback from position 00: you now have your first four-bar theme.

> Don't simply transpose the whole A minor bar to F: that would give you F **minor**.
> The notes above also change the chord's character.

## 8. Preparing a Variation, an Introduction, and an Ending

We'll create three more patterns. To keep track of their numbers, use this method:

1. Show ORDERS.
2. Use SELECT to return to **position 00**, the one that uses pattern 00.
3. Duplicate with **a brief LFO press**: the next free pattern becomes a copy of 00, inserted right afte
   this position. The other positions move down, but keep their patterns.
4. Open the new position with SEL and edit it.

For each new copy, start again from **position 00**, not from the last copy you created.
Keep at least one position referencing each prepared pattern: a pattern that isn't referenced may be reused
as a free slot when creating something later.
We'll reorganize the entire ORDERS list in the next step.

### Pattern 04: A Melodic Response

Create copy 04 and change only the melody:

| Row | A, instrument 01 |
|---|---|
| 00 | E-5 |
| 04 | G-5 |
| 08 | E-5 |
| 0C | A-5 |

The bass and percussion stay the same as in 00.

### Pattern 05: The Introduction

Create a new copy of 00, which should be pattern **05**.
Clear its entire A track:

1. In PATTERN, choose channel A, row 00.
2. Hold SEL and turn SELECT to row **0F**.
3. Release SEL, then press **ENV**.
4. `BLOCK CLEARED` confirms the track has been cleared.

The introduction now contains only bass and percussion.
Because this is an independent copy, the melody in 00 remains unchanged.

### Pattern 06: The Ending

Create another copy of 00, which should be pattern **06**.
Clear all three tracks, then enter the table below.

To clear all three tracks at once: start at A/00, hold SEL, move SELECT to 0F and ALGO to C,
release SEL, then press ENV.

| Row | A | Instrument | B | Instrument | C | Instrument |
|---|---|---|---|---|---|---|
| 00 | A-4 | 01 | A-2 | 02 | C-3 | 03 |
| 04 | E-5 | 01 | — | — | — | — |
| 08 | A-4 | 01 | A-2 | 02 | — | — |

The remaining rows stay empty. The unlooped envelopes finish on their own:
you get a resolution on A, followed by a brief silence.

Press SAVE. Patterns **00 through 06** now exist, even if the positions list is still provisional.

## 9. Putting the Song Together in the Sequence

### What ORDERS Does

ORDERS is our playlist. Reusing a pattern does not use up a new copy of its notes.
For our arrangement, we need **24 positions**.

In ORDERS:

- SELECT chooses the position;
- K2 chooses the pattern played by that position;
- one positive click of K3 adds a position at the end of the list;
- one negative click of K3 removes the last position;
- K4 sets the loop point.

Turn K3 **slowly, one click at a time**, until there are 24 positions, numbered **00 through 17**
on screen. Hexadecimal `17` is 23: counting position 00, that makes 24.

For each position, set PAT with K2 according to this plan:

| Section | Positions as displayed | Patterns in order |
|---|---|---|
| Introduction | 00, 01 | 05, 05 |
| Theme, first pass | 02, 03, 04, 05 | 00, 01, 02, 03 |
| Theme, second pass | 06, 07, 08, 09 | 00, 01, 02, 03 |
| Variation, first pass | 0A, 0B, 0C, 0D | 04, 01, 02, 03 |
| Variation, second pass | 0E, 0F, 10, 11 | 04, 01, 02, 03 |
| Theme return | 12, 13, 14, 15 | 00, 01, 02, 03 |
| Ending | 16, 17 | 06, 06 |

Also check:

- **HGT = 16** for every position;
- transpositions **TA, TB, TC = +00**;
- the loop point **L** is at position **00**.

Do not change the TRACKS columns: they allow advanced track sharing, which we don't need here.

### Listening to the Complete Arrangement

In ORDERS, choose position **00**, then hold PLAY for about one second.
A short press starts from the selected position; holding for about a second forces playback to start
from the beginning of the song.

The song lasts:

```text
24 positions × 16 rows × 6 ticks ÷ 50 Hz = 46.08 seconds
```

After the ending, the player returns to loop point 00. **It does not stop automatically.**
The ending is musical; looping is a playback setting. Press PLAY to stop.

**Checkpoint:** you should recognize a rhythmic entrance, the theme, a higher-pitched response,
the return of the theme, and a more stripped-down ending.

## 10. Listening and Balancing

HOME can show the **MIXER**: the levels and oscilloscopes make all three channels visible.

- K1, K2, and K3 respectively enable/disable A, B, and C there.
- In PATTERN, a short LFO press mutes or unmutes the cursor's channel; a long press solos it.
- These controls are for **listening to channels separately**, not for writing an introduction or an ending.

Before the final listen, make sure all three channels are enabled again.
Our arrangement is written in the patterns, not in the monitoring mutes.

If the melody drowns everything else out:

1. stop playback;
2. open instrument 01;
3. lower its VOL values slightly, for example `13, 11, 9, 7, 5, 3, 1, 0`;
4. listen again.

Editing instrument 01 changes **every note that uses it**, in every pattern.
This is very useful for mixing an entire song, but it's not a local change.

To change the volume of just one note, you can use an effect:

1. in PATTERN, move to the note;
2. press FX briefly and choose a free effect slot out of the four;
3. K3 chooses type **v**;
4. K4 sets, for example, the hexadecimal value **C**, or 12 out of 15.

The field may show `v00C`. **v000 cuts the volume**; it does not mean “no effect.”
This channel volume may persist: set **v00F** wherever you want to return to the maximum.
This exercise is optional; the main song works without any effects.

## 11. Recording and Saving to a Compute

### Don't Confuse the Three File Types

| Format | Contents | What is it for? |
|---|---|---|
| **FM1C**, `.fm1c` extension | your editable project: notes, instruments, arrangement | continue working in FM1-CPC-Tracker |
| **YM6**, `.ym` extension | chip commands, frame by frame | listen to or reuse the sound stream |
| **AKS**, `.aks` extension | an Arkos Tracker project made by conversion | try continuing the edit in AT3 |

A YM6 **does not replace saving the project**: it does not keep your patterns in an editable form.

1. Stop playback.
2. Press SAVE.
3. In SONGS, check the title and selected slot.

### Make an FM1C Copy over USB-MIDI

Connect a USB data cable. Close any applications that use the FM-1's MIDI port
(DAW, M-VAVE application, web page using MIDI).

Run the following commands in a terminal opened **at the project root**.
For USB-MIDI, preferably use **Python directly on Windows**; WSL does not automatically see Windows USB-MIDI ports.
For Python on Linux or macOS, replace `py` with `python3`.

```powershell
py -m pip install mido python-rtmidi
py tools\fm1cpc_link.py info
py tools\fm1cpc_link.py list
py tools\fm1cpc_link.py get mem petit_voyage.fm1c
```

`mem` reads the song currently in memory. To read a saved slot, replace `mem` with its **decimal** number,
as reported by `list`:

```powershell
py tools\fm1cpc_link.py get 3 petit_voyage_slot3.fm1c
```

This `3` is an example: use your own slot.
If several devices are connected, put `--port` **before** the command:

```powershell
py tools\fm1cpc_link.py --port "FM-1" info
```

Keep several dated copies of your project.
To reload a file, after saving the currently open song:

```powershell
py tools\fm1cpc_link.py put petit_voyage.fm1c mem
```

**Warning: this command replaces the song in memory.** You'll then need SAVE to keep it in an FM-1 slot.

> The USB-MIDI client is tested against the firmware's link code in the simulator,
> but has not yet been tested on a real FM-1.

## 12. Exporting as YM6

### The Easy Way: Request the File from Your Compute

Stop playback, then run:

```powershell
py tools\fm1cpc_link.py export petit_voyage.ym
```

The tool:

1. asks the FM-1 to play the song **virtually**;
2. waits for the YM6 to be generated;
3. reads the file over USB-MIDI and checks each block;
4. writes `petit_voyage.ym` to the current folder;
5. erases the temporary export object from flash.

This deletes **neither the song nor its saved copy**. The `--keep` option, placed after the filename,
simply keeps the temporary YM6 copy on the device.

Virtual rendering is not a recording of the headphone output: you don't need to play the song in real time,
and the MASTER knob does not set the file's volume.

### Understanding the Command on the Device

You can also open **SONG**, scroll down to **EXPORT YM6**, then press **SEL**.
After a few seconds, `YM6 READY` means a YM6 has been created in flash.

The FM-1 does not appear as a USB drive and does not provide a user file system here:
you still need to transfer the file to your computer using the client.
The `export` command above is all you need; there's no reason to run both methods one after another.

### Check and Listen to the Result

From the same terminal:

```powershell
py tools\ym6tool.py info petit_voyage.ym
py tools\ym6tool.py validate --strict petit_voyage.ym
py tools\ym6tool.py wav petit_voyage.ym petit_voyage.wav
```

Then open the WAV in your audio player.
This tool's WAV rendering is simple and mono: it's for checking the music, not for reproducing the FM-1's
analog output exactly.

Without the optional exercises that would change the duration, expect:

- **2,304 frames**;
- a playback rate of **50 Hz**;
- a PSG clock of **1,000,000 Hz**;
- a duration of **46.08 seconds**;
- a loop point at **frame 0**.

A YM player can follow this point and repeat the music indefinitely. The file contains one complete pass
through our arrangement; the player decides whether to loop it.

### Export from the Project, Without an FM-1

If you've already retrieved `petit_voyage.fm1c`, the same exporter works on a computer.
Under WSL/Linux, from the project root:

```sh
sh host/build_tool.sh
build/host/fm1cpc_tool ym petit_voyage.fm1c petit_voyage.ym
python3 tools/ym6tool.py validate --strict petit_voyage.ym
```

This method does not require WSL to access USB-MIDI.

### And Arkos Tracker 3?

**AT3 does not import a YM6 as an editable song.** Its Streamed Music Analyzer analyzes a stream
and extracts instruments from it; it does not automatically reconstruct our patterns.

To try to recover an editable project, use the FM1C copy:

```powershell
py tools\fm1c2aks.py petit_voyage.fm1c petit_voyage.aks
```

The converter is **experimental**: opening the result in AT3 still needs to be validated.
Read the conversion warnings; never discard the original FM1C.
See [AT3-MAPPING.md](AT3-MAPPING.md) (in French) for details about its limitations.

## 13. Going Further with Arpeggios and the Hardware Envelope

These experiments are optional. First save a copy of the finished project, then work in
a duplicate so you don't alter the reference version.

### An Arpeggio: Suggesting a Chord with One Channel

A chord normally plays several notes at the same time. An **arpeggio** plays them in sequence.
Very quickly, this creates the “sparkling chord” sound of 8-bit computers.

On a copy of PLUCK, ARP page, OWN source:

- length: **3**;
- values: **0, 3, 7**;
- loop: **step 0**;
- speed: **0**.

Play `A-4`: the offsets give **A, C, E**, which is A minor.
For a major chord, the formula would be **0, 4, 7**.

This is not a universal transposition: if you reuse this instrument on an F that is supposed to be major,
`0, 3, 7` would give you F minor. Use separate instruments or tables adapted to each chord.

### A Sustained Sound with a Volume Loop

On a copy of an instrument, try VOL:

- length **4**;
- values **15, 12, 9, 7**;
- speed **2**;
- loop at **step 3**.

The sound fades, then repeats the value 7. It no longer ends by itself after four steps.
In the pattern, place an `RST` on the row where it should stop.

You've created a **sustain**, but not an automatic release phase.

### The Hardware Envelope: A Different Kind of Sound

The envelopes described earlier are calculated by the player. The chip also has **a hardware envelope
generator**, which can repeat a volume shape very quickly and produce a buzzing timbre.

On a copy of an instrument:

1. open HW ENV with ARP;
2. set LINK to **SOFT→HARD**; the hardware envelope becomes active;
3. set RATIO to **0** to start with;
4. choose SHAPE R13 **8**, a repeating downward ramp;
5. enable RETRIGGER to restart the shape with each note;
6. play a few notes, then compare with SHAPE **10**, a triangular shape.

With SOFT→HARD, the hardware period is derived from the tone period:
so the PERIOD field is not the useful setting for this experiment.
RATIO changes the relationship between the two and transforms the timbre significantly.

The YM2149 has **only one hardware envelope shared by all three channels**.
To start with, reserve it for a single instrument played on a single channel.
The unlooped VOL software envelope still determines when the instrument ends.

## 14. Troubleshooting Common Problems

| Problem | Check |
|---|---|
| No sound | MASTER, connections, playback, muted or soloed channel, instrument volume |
| The first web click does nothing | dismiss the intro, then click PLAY to enable sound |
| The sound never stops | Is VOL length 0 or is there a loop point? Add an ending or an RST |
| The hi-hat plays a pitched note | LINK must be NOSOFT and NOISE must contain non-zero values |
| The melody plays the bass sound | check the instrument number in the cells with K2; PRESET alone doesn't fix them |
| One edit changes several passages | several positions use the same pattern, or several notes use the same instrument |
| Notes change in another pattern | check track sharing; prefer duplicating via ORDERS with a brief LFO press |
| The cursor moves after ENV | that's EDIT STEP; move it back or use a block selection to clear |
| The music is too slow | TEMPO is in Hz; a higher SPEED means more ticks per row |
| The song starts again after the ending | that's the LOOP TO point; stop with PLAY |
| `NO ROOM` | save to a computer before freeing up slots you don't need |
| `PLAYER BUSY` | stop playback, wait, then start the export again |
| Python doesn't detect an FM-1 | use Windows Python for Windows ports, a data cable, close other MIDI software, check `--port` |
| AT3 can't edit the YM | use the FM1C project and the experimental AKS converter |

### Your Completion Checklist

- [ ] I can tell the difference between a note, an instrument, a pattern, and a position.
- [ ] I've made a plucked sound, a bass, and two percussion sounds.
- [ ] I know how to change a decay using volume steps and their speed.
- [ ] I've written four bars and a variation.
- [ ] I've built an introduction, a theme, and an ending in ORDERS.
- [ ] My song is saved in an FM-1 slot.
- [ ] I have an editable copy, `petit_voyage.fm1c`, on my computer.
- [ ] I've created, validated, and listened to `petit_voyage.ym`.

**Congratulations: you've composed a complete three-channel piece of music!**
For your next song, change just one thing first: the melody, the rhythm, or the timbre.
That's the best way to hear what each choice adds.

To find all the commands: [User Guide](GUIDE-UTILISATEUR.md) (in French).
To understand the engine: [Developer Guide](GUIDE-DEVELOPPEUR.md) (in French).
