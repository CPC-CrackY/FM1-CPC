# FM1-CPC-Tracker — analyse FM1-TRAX / Arkos Tracker 3 et stratégie de fusion

Ce document précède toute modification de code (livrables 1 à 4 : architecture détaillée, diagrammes de
classes, liste des fichiers, phases de migration). Il décrit les deux projets tels qu'ils ont été lus
dans les sources, compare leurs modèles et fixe les décisions de conception du nouveau firmware.

---

## 1. FM1-TRAX tel qu'il est

### 1.1 Plateforme (conservée telle quelle)

| Couche | Fichiers | Rôle |
|---|---|---|
| Boot / OTA | `firmware/loader/`, `crt0.S`, `app.ld`, `ota.c` | Loader JieLi, mise à jour, secours |
| HAL | `firmware/hal/` | Registres AC79, DMA audio, SPI LCD, USB, MIDI UART |
| Pilotes | `lcd.c`, `gfx.c`, `usb.c`, `midi_uart.c`, `libc.c`, `lz4.c` | ST7789 240×240 en 3 bandes de 80 lignes, USB-MIDI/SysEx, LZ4 |
| Stockage | `storage.c` | Magasin d'objets par chunks en flash : 256 slots de morceaux + banques de bibliothèque |
| Plate-forme app | `app/plat.h`, `plat_fm1.c`, `plat_store.c`, `panel.c` | Interface machine ↔ app (boutons, encodeurs, 27 touches, LEDs) |

Aucune de ces couches ne connaît le YM2612. Elles restent inchangées (sauf noms et chaînes d'identité).

### 1.2 Moteur audio (remplacé)

- `dsp/opn2.c` (YM2612) + `dsp/psg.c` (SN76489) sont mixés, ré-échantillonnés, filtrés et envoyés aux
  oscilloscopes par `dsp/mdsnd.c` (`md_t`, `md_render`). Le code chaud tourne en RAM (`dsp_hot.h`).
- `trk/player.c` s'exécute **dans l'interruption audio** (`player_render`, blocs de 256 trames). La boucle
  principale ne touche jamais l'état du joueur : elle poste des commandes dans un anneau (`player_post`)
  et lit `player_t` pour l'écran. Un verrou (`player.lock`) protège les opérations qui déplacent des données.
- Un « tick » (60/50 Hz ou fréquence du morceau) lit la ligne, applique les effets, déroule les macros et
  écrit les registres des puces. Garde-fous : écrêtage, `PLAYER_GUARD`, remise à zéro automatique.
- L'export VGM rejoue le joueur hors ligne en journalisant chaque écriture de registre (`md_t.log`).

### 1.3 Modèle musical (remplacé)

- `song_t` : 13 voies (FM1-6, SQ1-3, NOI, OP2-4 de FM3 étendu), `order[256][NCH]` donne **un numéro de
  pattern par voie et par position**, `pat[NCH][256]` pointe vers des blocs de lignes d'un pool de 16384
  `cell_t` ; `song.rows` (1..128) commun à tous les patterns ; `ins_t ins[256]`.
- `cell_t` : note, instrument, volume, 2 effets (octet + octet), commandes inspirées du tracker Amiga/FT2.
- `ins_t` : FM (registres YM2612), PSG (4 macros), DAC ; `macro_t` = `len`, `loop`, `rel`, `int8 v[32]`.
- Octets : flux « FM1D » (en-tête, instruments utilisés, ordres, patterns avec lignes vides sautées),
  compressé en LZ4 dans la flash ; lien USB SysEx `F0 7D 46 44 …` pour songs/bibliothèque.

### 1.4 Interface (conservée, vues réécrites)

- `ui.c` : thèmes (6), en-tête 24 px, pied 224, lignes de 12 px, bandes 80 lignes, CRT/copper/wipes,
  énumération des vues (PAT, STAGE, ORD, SONG, INS, LIB, SONGS, SETUP, INTRO), saisie des touches/encodeurs.
- `ui_pat.c` : vue pattern, `ui_views.c` : ordre, réglages morceau, éditeur d'instrument (FM + macros),
  bibliothèque, morceaux, setup, scène (journal des registres), intro.
- Mapping des boutons : HOME pattern / SEQ ordre / EDIT instrument / GLO morceaux / PLAY / REC / SAVE /
  ARP (undo) / FX colonnes d'effets / SEL bloc / ENV note-off / LFO mute-solo ; SELECT = ligne,
  ALGORITHM = voie, K1-K4 = champs de cellule.

### 1.5 Tests

`tests/run_tests.sh` : moteur contre Nuked-OPN2, tracker, fuzz, hash doré (`golden.txt`), stockage, LZ4,
installateur, secours, simulateur `drive_host` avec scénarios `.fd` (captures PNG), versions ASan/UBSan,
tests web (node) et contrôle `fmhub`.

---

## 2. Arkos Tracker 3 tel qu'il est

### 2.1 Modèle

```
Song ─┬─ Subsong ─┬─ Position  (patternIndex, height 1..128, marker, transposition par canal)
      │           ├─ Pattern   (trackIndex par canal, speedTrack, eventTrack)
      │           ├─ Track     (cellules creuses : ligne → Cell)
      │           └─ paramètres : vitesse initiale, fréquence de replay, boucle (début/fin),
      │                           PSG[] (horloge, fréquence de référence 440, mixage), digiChannel
      ├─ Instrument PSG  (cellules « par tick »)
      ├─ Instrument Sample
      └─ Expressions (tables d'arpèges et de pitch : nom, loopStart, end, speed 0..255, valeurs)
Cell : note 0..127 (C-0 = 0, C-5 = 60, RST), instrument, 4 emplacements d'effets (nom + valeur 12 bits)
```

### 2.2 Instrument PSG

Une liste de cellules, une par tick. Chaque cellule porte un **lien** (`noSoftNoHard`, `softOnly`,
`hardOnly`, `softToHard`, `hardToSoft`, `softAndHard`), volume 0..15, bruit 0..31, période primaire
(0 = auto) ou arpège (note + octave) + pitch, rapport matériel 0..7, enveloppe matérielle (8..15), valeurs
secondaires, retrig. Au niveau de l'instrument : vitesse (0 = chaque tick), début/fin de boucle, retrig.

### 2.3 Effets (lettres et chiffres hexadécimaux)

`u` pitch up (3), `d` pitch down (3), `g` glide (3), `p` pitch table (2), `v` volume (1), `i` volume in (3),
`o` volume out (3), `a` arpeggio table (2), `b` arpège 3 notes (2), `c` arpège 4 notes (3), `r` reset (1),
`s` vitesse d'instrument (2), `w` vitesse d'arpège (2), `x` vitesse de pitch table (2), `e` fast pitch up (3),
`f` fast pitch down (3). Les glissements sont en virgule fixe 8.8.

### 2.4 Lecteur (`ChannelPlayer`)

Par tick et par canal : arpège → note de piste ; glissements de pitch/volume/glide ; table de pitch ;
cellule d'instrument. Période logicielle = `getPeriod(note + arpège) + pitch − table − pitch cellule`.
Période matérielle (`softToHard`) = `période >> rapport` (arrondi) − pitch matériel ; (`hardToSoft`) =
`période_hw << rapport`. Débordements comme sur Z80 (12 bits logiciel, 16 bits matériel). Volume de piste
soustrait (`vol −= 15 − volumePiste`). Mixage : tonalité si lien ∈ {soft, softAndHard, softToHard},
bruit si valeur > 0 ; R6 prend le bruit du dernier canal qui en demande.

### 2.5 Exports

Export YM : trames de 14 registres ; R13 n'est écrit que sur retrig ou changement de forme, sinon 0xFF ;
en-tête `YM6!LeOnArD!`. Le lecteur YM d'AT3 (`YmDecoder456`) accepte le YM5/YM6 non compressé, mais
**uniquement pour l'outil « Streamed music analyzer »** (une voie → un instrument) : AT3 n'a pas
d'importateur de morceau YM (`SongLoader.cpp` ne connaît que At3, At2, Starkos, Furnace, Midi, Vt2, Chp, At1,
Wyz, Mod, Stk128). Le seul chemin fidèle vers AT3 est donc le `.aks` (`tools/fm1c2aks.py`, voir
`docs/AT3-MAPPING.md` § 7) ; le YM6 sert à écouter ailleurs et à récupérer un son.

---

## 3. Différences structurantes

| Axe | FM1-TRAX | Arkos Tracker 3 | Conséquence pour la fusion |
|---|---|---|---|
| Puces | YM2612 + SN76489 (13 voies) | 1..n PSG AY/YM (3 canaux chacun) | **1 PSG, 3 voies** ; toutes les hypothèses 6 FM/DAC disparaissent |
| Position | N° de pattern **par voie** | 1 pattern par position, pattern = 1 piste par voie | Adopter Position → Pattern → Pistes ; la piste devient l'unité du pool |
| Hauteur | `rows` global | `height` par position | `rows` = taille des pistes (≤128), `height` par position (≤ rows) |
| Cellule | note, ins, vol, 2 effets (8 bits) | note, ins, **4 effets** (nom + 12 bits) | Cellule AT3 : effets codés `type 4 bits + valeur 12 bits`, 4 emplacements dans le modèle, 2 visibles à la fois à l'écran |
| Notes | 1..96, C-0 = 1 | 0..127, C-0 = 0 (32,7 Hz à 440) | **Numérotation AT3** (0..127) ; conversion de période identique à `PsgPeriod` |
| Instrument | macros indépendantes (vol/arp/pitch/bruit), PSG 4 macros | liste de cellules (lien, vol, bruit, arp, pitch, ratio, hw) | Garder 4 macros indépendantes (`InstrumentYM`, demandé) **et** une couche `at3_unroll` qui les déroule en cellules AT3 |
| Enveloppe matérielle | n'existe pas | par cellule : forme 8..15, ratio, période | Champs d'instrument : `useHardwareEnvelope`, `hwEnvelopeShape`, `hwEnvelopePeriod`, + `mode` (lien AT3), `hwRatio`, `retrig` |
| Tables | arpèges via effet 0xy fixe | **Expressions** partagées (arp/pitch) | Table d'arpèges de morceau (`arptab[]`) = Expressions AT3 (loop, end, speed) |
| Effets | portamento, vibrato, retrig, saut… | pitch/volume slides, glide, arpèges, resets | Jeu d'effets **AT3** (16) + extensions marquées `FX1` (vitesse, coupure) mappées vers speedTrack / pas d'équivalent |
| Vitesse | `speed[2]` (swing) + `tick_hz` | `initialSpeed` + speedTrack | Vitesse initiale + effet de vitesse ; réplay 50 Hz par défaut |
| Joueur | ISR audio, anneau de commandes | `SongPlayer` / `ChannelPlayer` (tick) | **Garder l'infrastructure FM1-TRAX**, réécrire le corps du tick avec la sémantique `ChannelPlayer` |
| Rendu | OPN2 + SN76489 + filtres MD | émulation côté PC (Z80/AKG), pas d'AY sur cible | **Nouvelle émulation YM2149** (`ym2149.c`) : générateurs, LFSR 17 bits, enveloppe 32 pas, DAC log |
| Export | VGM (journal des écritures) | YM (trames de registres) | **Rejouer le morceau hors ligne**, capturer R0..R13 par trame → YM6 |
| Format de fichier | « FM1D », LZ4 | XML (.at3) / .aks | Nouveau magic « FM1C » ; `at3_compat` fournit le pont |
| Langage | C, pas de libc | C++ / JUCE | Cœur en **C** (embarqué) + en-tête C++ (`YM2149State`, `ExportYM6`) pour l'hôte/outils |

---

## 4. Stratégie de fusion retenue

**« Coque FM1-TRAX, noyau Arkos »** : on garde tout ce qui fait le FM-1 utilisable (plateforme, anneau de
commandes, interface, stockage, lien USB) et on remplace ce qui a du sens musicalement par le modèle
Arkos, sous la forme la plus compacte compatible avec 3 voies et un écran 240×240.

Décisions :

- **D1** — Un seul PSG, trois voies A/B/C. `NCH = 3`. Pas de DAC, pas de FM.
- **D2** — Modèle Song → Positions → Patterns → Pistes → Cellules, identique à AT3 (hauteur par position,
  transposition par canal, marqueur). Pistes allouées dans un pool de cellules (comme FM1-TRAX).
- **D3** — Numéros de notes AT3, formule de période AT3, horloge sélectionnable (1 MHz CPC, 2 MHz ST,
  1,7734 MHz ZX) ; fréquence de référence 440 Hz.
- **D4** — `InstrumentYM` = quatre macros indépendantes à longueur variable (volume, pitch, arpège, bruit) +
  enveloppe matérielle + champs de compatibilité AT3 (`mode`, `hwRatio`, `retrig`, `speed`).
- **D5** — Effets : jeu AT3 complet (16) pour que le format interne soit isomorphe ; effets d'édition
  supplémentaires clairement marqués.
- **D6** — `YM2149State` : registres R0..R15, setters sémantiques (période, volume, mixeur, bruit,
  enveloppe), détection du retrig de R13, instantané par trame. Le joueur n'écrit jamais directement dans
  la puce : il écrit dans `YM2149State`, qui est (a) copié vers l'émulateur audio et (b) journalisé pour
  l'export. Une seule source de vérité pour le son et pour le YM6.
- **D7** — Export YM6 en mémoire (`ym6_export`) : le même joueur, en mode hors ligne, produit les trames ;
  boucle détectée par la position de bouclage ; entrelacé, `LeOnArD!`, non compressé. Sur le FM-1 (sans
  système de fichiers) le fichier sort par le lien USB ; sur l'hôte, `ExportYM6(song, filename)` l'écrit.
- **D8** — Compatibilité AT3 : `at3_compat` (déroulement d'instrument en cellules, expressions, table des
  correspondances d'effets, conversions de notes) + `docs/AT3-MAPPING.md`. Le convertisseur
  `tools/fm1c2aks.py` (expérimental) lit le format « FM1C » et écrit un `.aks`. Limite connue : AT3 corrige
  chaque cellule (`CellEffectsChecker`) ; le joueur du firmware ne le fait pas (voir § 8).
- **D9** — Interface : cadre `ui.c` conservé ; vues Pattern `ROW | A | B | C`, Instrument (5 pages),
  Ordre/Song, Mixer (VU A/B/C + bruit) ; touches inchangées là où possible.
- **D10** — Tests : moteur YM2149 (périodes, bruit, enveloppes, 16 formes), joueur (effets AT3), export
  YM6 relu par un décodeur indépendant (`tools/ym6tool.py`), format de fichier, fuzz, hash doré,
  scénarios simulateur.

---

## 5. Diagrammes de classes

```mermaid
classDiagram
    class Song {
      title, author, comment
      tempo_hz, speed, rows, clock, stereo
      positions[MAX_POS]
      patterns[MAX_PAT]
      tracks (pool)
      instruments[MAX_INS]
      arpeggios[MAX_ARP]
    }
    class Position { pattern; height; transpose[3]; marker }
    class Pattern { track[3] }
    class Track { cells[rows] }
    class Cell { note; instrument; fx[4] = type4+value12 }
    class InstrumentYM {
      name[32]
      volumeEnv; pitchEnv; arpEnv; noiseEnv
      useHardwareEnvelope; hwEnvelopeShape; hwEnvelopePeriod
      mode; hwRatio; retrig; speed
    }
    class Envelope { len; loop; speed; values[] }
    Song "1" o-- "*" Position
    Song "1" o-- "*" Pattern
    Song "1" o-- "*" Track
    Song "1" o-- "*" InstrumentYM
    Pattern "1" --> "3" Track
    Position --> Pattern
    Track "1" o-- "*" Cell
    InstrumentYM "1" *-- "4" Envelope
```

```mermaid
classDiagram
    class Player {
      ISR audio, anneau de commandes
      tick(): lit la ligne, effets, instruments
      ChannelState ch[3]
    }
    class ChannelState { note; period; volume; arp; slides; instrument line }
    class YM2149State { regs[16]; setTone(); setNoise(); setMixer(); setEnvelope(); frame() }
    class Ym2149Chip { émulation audio : tons, bruit, enveloppe, DAC }
    class Ym6Export { rejoue Song hors ligne → trames → fichier YM6 }
    class At3Compat { unroll(InstrumentYM); expressions; effect map }
    class UI { vues Pattern / Instrument / Song / Mixer / Library / Songs / Setup }
    Player --> ChannelState
    Player --> YM2149State : écrit les registres
    YM2149State --> Ym2149Chip : copie à chaque tick
    Ym6Export --> Player : mode hors ligne
    Ym6Export --> YM2149State : lit les trames
    UI --> Player : commandes
    At3Compat --> InstrumentYM
```

---

## 6. Fichiers

### 6.1 À créer

| Fichier | Contenu |
|---|---|
| `firmware/src/dsp/ym2149.c/.h` | Émulation de la puce (registres, tons, bruit, enveloppe, DAC 32 niveaux, stéréo ABC/ACB/mono) |
| `firmware/src/dsp/ymsnd.c/.h` | Équivalent de `mdsnd` : ré-échantillonnage, filtres, oscilloscopes, crêtes |
| `firmware/src/trk/ymstate.c/.h` | `YM2149State` (cœur C) et période/volume AT3 |
| `firmware/src/trk/at3_compat.c/.h` | Pont AT3 (instrument déroulé, expressions, effets) |
| `firmware/src/trk/ym6.c/.h` | Export YM6 |
| `firmware/src/trk/fm1cpc.hpp`, `ym6_cpp.cpp` | `class YM2149State`, `ExportYM6(const Song&, const char*)` côté hôte |
| `firmware/src/trk/presets_ym.c` | Instruments et tables d'arpèges de base |
| `firmware/src/trk/example_song.h` | Morceau d'exemple |
| `tools/ym6tool.py` | Lecteur/validateur indépendant de YM6 (+ rendu WAV) |
| `tests/host/ym_test.c`, `ym6_test.cpp`, … | Tests unitaires |
| `docs/USER-GUIDE.md`, `docs/DEVELOPER-GUIDE.md`, `docs/AT3-MAPPING.md` | Documentation |

### 6.2 À réécrire

`trk/song.c/.h`, `trk/ins.h`, `trk/player.c/.h`, `trk/presets*.c`, `app/ui_pat.c`, `app/ui_views.c`,
`app/settings.c`, `app/link.c`, `app/main_fm1.c` (parties dépendant de `md_t`), `host/drive_host.c`,
`host/drive_web.c`, `tests/host/*.c`, `tests/scenarios/*.fd`, `tests/run_tests.sh`.

### 6.3 À adapter (noms, chaînes, appels)

`app/ui.c`, `app/app.h`, `tools/build.py`, `build.sh`, `host/build_*.sh`, `fmhub.json`, `.github/workflows/build.yml`,
`README.md`, `INSTALL.md`, `BUILDING.md`, `docs/DESIGN.md`.

### 6.4 Supprimés ou mis de côté

`dsp/opn2.c/.h`, `dsp/mdsnd.c/.h`, `dsp/psg.c/.h`, `trk/vgm.c/.h`, `presets_fm.c`, `demo_song*`,
`tests/host/engine_test.c` (Nuked-OPN2), éditeur web FM (`web/editor.*`, `vgmimport.js`).

---

## 7. Phases de migration

1. **Puce** — `ym2149.c`, `ymsnd.c`, test du moteur (fréquences exactes, bruit, 16 formes d'enveloppe).
2. **Modèle** — `ins.h`, `song.h/.c`, flux « FM1C », tests de lecture/écriture.
3. **Joueur** — `ymstate`, `player.c` avec la sémantique AT3, commandes, jam, mute.
4. **Export** — `ym6.c`, wrapper C++, `ym6tool.py`, test aller-retour (registres rejoués = registres lus).
5. **Compatibilité AT3** — `at3_compat`, `AT3-MAPPING.md`, tests.
6. **Contenu** — préréglages, table d'arpèges, morceau d'exemple.
7. **Interface** — Pattern `ROW|A|B|C`, Instrument (5 pages), Song, Mixer ; réglages, stockage, lien.
8. **Simulateur et tests** — `drive_host`, scénarios, ASan/UBSan, captures d'écran.
9. **Identité et documentation** — README, INSTALL, BUILDING, DESIGN, guides, fmhub, build.

## 8. Risques et limites connus

- Le paquet de firmware (`.fwsc`) exige la chaîne JieLi et le SDK AC79 ; il n'est compilé ici que si ces
  outils sont disponibles. La validation principale est le simulateur hôte et les tests.
- Aucune dépendance flottante dans le chemin audio : tables en entiers (le FPU du FM-1 est en simple précision).
- Le YM6 ne transporte pas les instruments : l'export AT3 se fait par le format « FM1C » (voir AT3-MAPPING).
- AT3 n'a pas d'importateur de morceau YM (seulement l'analyseur de flux, une voie → un instrument) ; la route
  fidèle est le `.aks` de `tools/fm1c2aks.py`, qui n'a pas été ouvert dans AT3 lui-même (voir AT3-MAPPING § 0).
- AT3 corrige chaque cellule (`CellEffectsChecker::correctEffects`) : glide sur une note avec instrument, effet
  répété ou masqué, effet avant un reset, etc. sont effacés. Le joueur du firmware les joue tels qu'écrits ; le
  convertisseur les compte (`FX_IGNORED`) et le signale.
