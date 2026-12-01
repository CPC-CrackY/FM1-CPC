# FM1-CPC-Tracke

Custom firmware that turns the M-VAVE FM-1 into a **tracker for the YM2149F / AY-3-8910**, the sound chip
of the Amstrad CPC, the Atari ST and the ZX Spectrum (128K). It emulates the chip (three square-wave
channels, noise, the hardware envelope) and gives you a pattern tracker in the style of
[Arkos Tracker 3](https://www.julien-nevo.com/arkostracker/), played from the FM-1's own keys and knobs. Songs
export to **YM6**, and a converter turns them into Arkos Tracker 3 songs.

FM1-CPC-Tracker is derived from [FM1-TRAX](https://github.com/jartificer/fm1-trax) (a Mega Drive tracker fo
the same hardware): the platform, the screen framework, the controls, the storage and the installer are kept;
the sound engine, the song model, the player and the screens are new.

> **Status: experimental.** The chip emulation, the song model, the player, the YM6 export, the Arkos
> Tracker 3 bridge and the whole app (screens and controls, in a host simulator) are tested by
> `tests/run_tests.sh`. The device package has been built with the JieLi toolchain under WSL, including
> the image and memory-budget checks, but **has not been tried on a real FM-1 yet**. The firmware comes with no
> warranty: see [No warranty](#no-warranty) before you install it.

![Views of the FM1-CPC-Tracker firmware: pattern, mixer, orders, instrument, hardware envelope, song](docs/fm1cpc-collage.png)

## What it does

- **The chip, register by register.** Three tone channels A, B and C (12-bit periods), the noise generato
  (5 bits) mixable per channel with the tone, the 16 volume levels, and the **hardware envelope** with all
  16 shapes of R13 (attack, decay, sustain, repeat; shapes 0 to 3 act as 9 and 4 to 7 as 15, as on the chip).
  The state is kept as registers **R0 to R13** (`YM2149State`): what you hear and what the YM6 file holds
  are the same frames. Clocks: CPC 1 MHz, ZX 1.77 MHz, Atari ST 2 MHz, MSX and Pentagon; stereo ABC, ACB o
  mono; any replay frequency from 1 to 300 Hz (50 Hz on a CPC).
- **Instruments as in Arkos Tracker 3.** Four software envelopes of variable length with a loop point and
  their own speed (**volume, pitch, arpeggio, noise**), the hardware envelope (shape, period, ratio,
  retrigger) and the links between tone and envelope (software, hardware, software to hardware, hardware
  to software, both). 64 instruments per song (63 usable), 64 factory presets (leads, basses, arpeggios,
  plucks, drums, buzz sounds, effects, pads) and 128 user instruments in 8 library banks.
- **Arpeggio and pitch tables.** 31 arpeggio tables and 15 pitch tables of up to 48 values in a song, with
  major, minor, seventh, suspended, power chord and other retro chords from the factory, and your own
  sequences.
- **A tracker with Arkos Tracker 3's model.** A song is a list of **positions** (up to 256), each playing a
  **pattern** of three **tracks** (A, B, C) of 1 to 128 rows (64 by default), with a height and a
  transposition per channel, a loop point and markers. A cell holds a note, an instrument and up to fou
  effects (the sixteen of Arkos Tracker 3: arpeggio table, 3- and 4-note arpeggios, pitch slides, fast
  slides, glide, volume slides, pitch table, envelope speeds, track volume, reset; plus `T`, the speed).
  Tracks can be shared between patterns.
- **Four editors.** PATTERN (`ROW | A | B | C`), INSTRUMENT (volume, pitch, arpeggio, noise and hardware
  envelope pages, with graphs), ORDERS (the song's list of positions) and MIXER (the three channel volumes
  and the noise, in real time).
- **Lots of songs.** 256 song slots in the flash, compressed and saved power-safe (a song is replaced
  only once its new copy is complete).
- **Export.** **YM6** (uncompressed, interleaved, as Arkos Tracker 3 writes it), made by playing the song
  virtually and recording the registers of every frame. It goes to a computer through the USB MIDI SysEx
  link (the device has no file system) with `tools/fm1cpc_link.py`, which speaks the link protocol of
  `firmware/src/app/link.c`. A converter, `tools/fm1c2aks.py`, writes an Arkos Tracker 3 `.aks` song (the
  faithful route into Arkos Tracker 3; it reports what cannot be mapped one to one).
- **Fun to look at.** The FM-1's screen framework from FM1-TRAX: six colour themes, CRT scanlines, screen
  wipes, button lights.

An example song, **NEON CPC** (A minor, CPC clock, 8 positions of 64 rows, one minute), is in
[assets/songs/](assets/songs/): `neon_cpc.fm1c` (the tracker's own format, and the song every FM-1 starts
with), `neon_cpc.ym` (YM6) and `neon_cpc.aks` (Arkos Tracker 3).

## Documentation

| | |
|---|---|
| [INSTALL.md](INSTALL.md) | Installing the firmware (English) |
| [BUILDING.md](BUILDING.md) | Building and testing (English) |
| [docs/GUIDE-UTILISATEUR.md](docs/GUIDE-UTILISATEUR.md) | User guide: views, controls, effects, YM6 export (French) |
| [docs/GUIDE-DEVELOPPEUR.md](docs/GUIDE-DEVELOPPEUR.md) | Developer guide: sources, APIs, tests, how to extend (French) |
| [docs/ARCHITECTURE-ANALYSIS.md](docs/ARCHITECTURE-ANALYSIS.md) | FM1-TRAX and Arkos Tracker 3 compared, merge strategy, class diagrams, files, migration phases (French) |
| [docs/DESIGN.md](docs/DESIGN.md) | Design of the firmware as built (French) |
| [docs/AT3-MAPPING.md](docs/AT3-MAPPING.md) | Mapping to Arkos Tracker 3, `.aks` and YM6 routes (French) |

## Try it in your browse

`web/` is a static site: the firmware compiled to WebAssembly, running on a drawing of the FM-1's panel, played
with the mouse or the computer keyboard (press PLAY), and an installer for a connected FM-1 (Chrome, Edge o
Opera). Serve it with any static server, for example:

```
python3 -m http.server -d web 8000
```

and open `http://localhost:8000/`. Songs saved in the emulator stay in the browser. (The emulator of
[FM1-TRAX](https://joakimeriksson.github.io/fm1-emu/?fw=fm1trax&mhz=100) shows the FM-1's interface that this
firmware keeps.)

## No warranty

FM1-CPC-Tracker is provided "as is", without warranty of any kind, express or implied, including the implied
warranties of merchantability and fitness for a particular purpose. Installing custom firmware can leave a
device unable to start ("bricked") and may void its warranty. You install it at your own risk: the authors
are not responsible for a bricked or damaged device, lost songs or data, or any other harm that comes from
using it. This is the same disclaimer as sections 15 and 16 of the [GPL-3.0](LICENSE), which governs. Know
the [recovery steps](#recovery) before you install.

## Installing

Build `build/fm1cpc.fwsc` (see [BUILDING.md](BUILDING.md)) or take a package someone built. Then, with the FM-1
connected over USB:

```
pip install mido python-rtmidi
python3 tools/fm1_install.py build/fm1cpc.fwsc
```

python-rtmidi comes ready-built for Python 3.8 to 3.12 on Windows, macOS and Linux. With a newer Python, pip
has to compile it, which needs a C++ compiler (and on Linux the ALSA headers, `libasound2-dev`); installing
Python 3.12 alongside is simpler. [INSTALL.md](INSTALL.md) has the steps for Windows, macOS and Linux, and
`tools/make_bundle.sh` packs it with the firmware and the installer into one zip.

This works from the stock firmware or any Felucca-based firmware (FM1-GM, X0X, FoMni, FM1-TRAX). To go back,
install M-VAVE's stock package the same way, or with M-VAVE's updater. The installers take M-VAVE's official
V15 and V16 files (`FM-1.fwsc` from m-vave.com/download) unchanged, over either version's boot area.

FM1-CPC-Tracker keeps its songs and instruments in its own format. It **cannot read the projects, patterns,
presets or samples of other firmwares** (including FM1-TRAX's), and its song store may overwrite data anothe
firmware left in the flash, so back up anything you want to keep before you install it. Likewise, othe
firmwares cannot read its songs: export them to a computer first (`.fm1c` to keep editing, YM6 to play).

Holding OCT- and OCT+ for 5 seconds puts the firmware into update mode, for an installer that cannot reach it
otherwise.

### Recovery

After two failed starts in a row the firmware comes up in a safe mode with USB on and no audio, so an
installer can reach it; PLAY tries the firmware again. After four, it enters the chip's own update mode, the
last resort: `tools/fm1_rescue.py` writes the stock firmware (V15, or V16 on an FM-1 that has V16's boot
area) back through it (see the script's header and
[FM-1-transporter](https://github.com/kurogedelic/FM-1-transporter)).

## Getting a song out

On the FM-1: SEQ twice (the song view), then SEL on the `EXPORT YM6` row. The song is played virtually (a few
seconds, with progress on the screen) and the file is kept in flash until a computer reads it over the link
(object 257 of `firmware/src/app/link.c`'s protocol). The computer's side is `tools/fm1cpc_link.py` (needs
`pip install mido python-rtmidi`; it asks for the export itself, so the row is not needed):

```
python3 tools/fm1cpc_link.py export song.ym          # the YM6 of the song now in the FM-1
python3 tools/fm1cpc_link.py list                    # the saved songs; also: info, get, put, delete
```

It is tested against the firmware's own `link.c` in the host simulator (`tests/link_test.py`: the file it reads
back is byte for byte the one the exporter writes) but **not on a real FM-1**. On a computer, the same exporte
is in a command-line tool:

```
sh host/build_tool.sh
build/host/fm1cpc_tool ym song.fm1c song.ym         # YM6 (add --loops 2 to repeat the loop part)
python3 tools/ym6tool.py validate --strict song.ym   # an independent reader of the file
python3 tools/fm1c2aks.py song.fm1c song.aks         # an Arkos Tracker 3 song
```

Arkos Tracker 3 has no importer for YM songs: it reads them only in its "Streamed Music Analyzer", which turns
one channel into an instrument. To bring a whole song into Arkos Tracker 3, open the `.aks`. See
[docs/AT3-MAPPING.md](docs/AT3-MAPPING.md) (the converter is experimental and has not been opened in the
real Arkos Tracker 3).

## Controls

The four knobs always edit four things side by side. In the pattern they are the cell's note, instrument,
effect type and effect value. In the instrument editor they are the value, the length, the loop and the speed
of the envelope.

| Button | |
|---|---|
| HOME | Pattern view; again: the mixer |
| SEQ | Order list; again: song settings and export |
| EDIT | Instrument editor (pages 1 to 5: EDIT, ENV, LFO, FX, ARP); its SEL: the library |
| GLO | Songs (load, save, new, FX: the demo song); again: setup |
| PLAY | Play and stop; held: play from the top |
| REC | Edit mode: the keys write notes |
| SAVE | Save the song |
| ARP | Undo; again: redo |
| PRESETS | The instrument the keys play |
| SELECT / ALGORITHM | Row / channel in the pattern |
| FX | Tap: effect slot 1 to 4; held 1 s: make the tracks unique |
| SEL | Hold and turn SELECT or ALGORITHM to mark a block. Tap: copy. Hold 1 s: paste |
| ENV | RST (note off); with a block marked: clear it |
| LFO | Mute the channel; held: solo |

The full control map, view by view, is in [docs/GUIDE-UTILISATEUR.md](docs/GUIDE-UTILISATEUR.md).

New to trackers? Follow the first-song tutorial in [English](docs/TUTORIAL-FIRST-SONG.md),
[French](docs/TUTORIEL-PREMIER-MORCEAU.md) or [Spanish](docs/TUTORIAL-PRIMERA-CANCION.md):
create instruments, compose and arrange a complete piece, save it and export YM6.

## Building

See [BUILDING.md](BUILDING.md).

## Credits and licence

FM1-CPC-Tracker is GPL-3.0-only (see `LICENSE`). It is built on [FM1-TRAX](https://github.com/jartificer/fm1-trax)
and [FM1-GM](https://github.com/jartificer/fm1-gm)'s platform, which comes from
[Felucca](https://github.com/hugelton/Felucca), [X0X](https://github.com/charlesvestal/fm1-x0x) and
[FoMni](https://github.com/charlesvestal/fm1-fomni): the hardware layer, the update loader, the USB stack,
the flash store, the installer and the screen framework. The chip emulation, the song model, the player, the
instruments and tables, the YM6 export, the Arkos Tracker 3 bridge, the editors and the example song are new.

The song model and the player follow [Arkos Tracker 3](https://www.julien-nevo.com/arkostracker/) by Julien
Nevo (MIT licence, Copyright (c) 2016-2024 Julien Nevo): its names, its effects, the arithmetic of its
`ChannelPlayer`, and its `.aks` format. The code here is a C reimplementation, written from reading its
sources; `docs/AT3-MAPPING.md` cites the files and lists what differs.

M-VAVE, Amstrad, Atari, Sinclair, Yamaha and General Instrument are trademarks of their owners. This project
is not affiliated with them.
