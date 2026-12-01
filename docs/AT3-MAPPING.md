# FM1-CPC-Tracker ↔ Arkos Tracker 3 — table de correspondance

Ce document fixe, concept par concept, ce que **FM1-CPC-Tracker** (« fm1cpc ») et **Arkos Tracker 3** (« AT3 »)
se disent l'un à l'autre : de quoi préparer un convertisseur sans aucune décision de conception restante.
Il décrit ce que calculent `firmware/src/trk/at3_compat.c/.h` (cœur C, sans malloc ni stdio) et son port
`tools/fm1c2aks.py` (convertisseur expérimental « FM1C » → `.aks`), et il cite, pour chaque règle, le fichier
source d'AT3 qui la justifie. Les chemins AT3 sont relatifs à `ArkosTracker3_main/arkostracker3/source/`.

Le contexte (stratégie de fusion, différences structurantes) est dans `docs/ARCHITECTURE-ANALYSIS.md`.

## 0. Ce qui a été vérifié, et ce qui ne l'a pas été

| Élément | Statut |
|---|---|
| `at3_compat.c` : cellules d'instrument déroulées = `ins_cell()` du joueur, pour tous les préréglages et de nombreux ticks ; tables, effets, piste de vitesse, positions, patterns, limites, rapport | **testé** (`tests/host/at3_test.c`, ASan/UBSan) |
| `fm1c2aks.py` produit exactement la même vue qu'`at3_compat.c` (dump texte identique octet pour octet sur 4 morceaux) | **testé** (`tests/at3_aks_test.py`) |
| Le `.aks` produit est relu par un lecteur indépendant qui reproduit la logique du chargeur d'AT3 telle que lue dans ses sources (erreurs, rejets silencieux, corrections) | **testé** — mais ce lecteur n'est **pas** AT3 |
| `FX_IGNORED` : port règle pour règle de `CellEffectsChecker::checkEffects` (C et Python, identiques sur 4 morceaux dont 101 effets effacés dans un morceau aléatoire ; 47 cas écrits à la main, un par règle) | **testé** contre ma lecture de la fonction, pas contre AT3 |
| Le `.aks` est ouvert par AT3 3.x | **non vérifié** : AT3 n'a pas pu être exécuté là où ceci a été écrit |
| Le son d'un `.aks` converti est identique à celui du firmware | **non vérifié** (les cellules sont égales ; la comparaison audio dans AT3 reste à faire) |
| Le schéma `.aks` couvre-t-il les versions d'AT3 autres que celle des sources fournies ? | **non vérifié** |

Règle d'usage : ouvrir le `.aks` dans AT3 et lire son rapport d'erreurs avant de s'y fier.

## 1. Les trois couches

```
song_t (firmware, song.h)                                    ┌──────────────────────────┐
   │  at3_compat.c : at3_song / at3_ins_info / at3_psg_instrument_cell / at3_expression_* /
   │                 at3_cell / at3_speed / at3_position / at3_pattern / at3_report
   ▼                                                         │ vue AT3 : calculée à la demande,│
« vue AT3 » ── tools/fm1c2aks.py (même vue, en Python) ─────▶ │ aucune copie de 150 Ko          │
   │                                                         └──────────────────────────┘
   ▼
song.aks  (XML, formatVersion 3.0)  ── AT3 : import/at3/At3SongImporter.cpp
```

* **Déterminisme.** Les fonctions sont pures : même `song_t`, même réponse. Rien n'est laissé au
  convertisseur : il n'a qu'à écrire ce que renvoient les accesseurs.
* **Entrée du convertisseur Python** : le fichier « FM1C » (`song_write()` de `song.c`, format 1), relu par un
  analyseur autonome qui reprend les contrôles de `song_read()` (§ 8).
* **Sortie** : un `.aks` AT3 (§ 6), plus un **rapport de pertes** sur stderr (§ 5).

## 2. Correspondance concept par concept

### 2.1 Morceau, sous-morceau, PSG

| fm1cpc (`song_t`) | AT3 | Règle / source AT3 |
|---|---|---|
| `title`, `author`, `comment` | `<title>`, `<author>`, `<comment>` du `<song>` ; `<composer>` vide ; `<creationDateMs>` et `<modificationDateMs>` = 0 | `export/at3/SongExporter.cpp` (écriture) ; ordre d'écriture et de lecture dans `import/at3/At3SongImporter.cpp` |
| un seul morceau | **un seul sous-morceau** (« Main ») | `import/at3/At3SongImporter.cpp` (boucle `<subsong>`) ; le convertisseur n'en écrit qu'un |
| `rows` (taille des pistes, ≤ 128) | capacité des pistes ; AT3 n'a pas de champ : la hauteur est celle de chaque position | `song/subsong/Subsong`, `TrackConstants::maximumCapacity` = 128 |
| `speed` | `<initialSpeed>` (1..255, défaut 6) | `song/subsong/SubsongConstants.cpp` ; lu par `DetermineSpeed::determineSpeed` (`business/song/tool/speed/DetermineSpeed.cpp`) |
| `tempo` (Hz) | `<replayFrequencyHz>` (flottant, 5..5000, défaut 50) | `song/psg/PsgFrequency.cpp` ; hors plage : écrêté, compté en perte `TEMPO` |
| `clock` (5 horloges) | `<frequencyHz>` du `<psg>` (5000..8 000 000) | voir 2.2 |
| `ref_hz` (100..1000) | `<referenceFrequencyHz>` (100..1000, défaut 440) | `PsgFrequency.cpp` ; hors plage : AT3 prend 440 avec un avertissement ; le convertisseur écrête et compte `REF_HZ` |
| `stereo` MONO / ABC / ACB | `<mixingOutput>` `center` / `ABC` / `ACB` | `song/psg/PsgMixingOutput.cpp` (9 valeurs acceptées ; autre : ABC + avertissement) |
| (la puce) | `<type>` `ay` ou `ym` | `ym` ssi l'horloge est celle de l'Atari ST — la règle de `reader/ym/YmReader.cpp:62` ; sans effet sur les périodes |
| `hl[0]`, `hl[1]` (lignes) | `<highlightSpacing>` (lignes) et `<secondaryHighlight>` (**en multiples** du premier, défaut 4) | `SubsongConstants.cpp` ; voir 2.5 |
| `loop` (position) | `<loopStartPosition>` ; `<endPosition>` = `nord − 1` | `business/song/validation/CheckLoopStartEnd.cpp` corrige les valeurs invalides |
| — | `<digiChannel>` = 1 ; `<samplePlayerFrequencyHz>` = 8000 | valeurs neutres : pas de digidrum ni d'échantillon dans fm1cpc |
| — | 1 seul `<psg>` | `SubsongBuilder.cpp` refuse un sous-morceau sans PSG |

### 2.2 Horloges et accord

| `clock` | Hz | AT3 (`song/psg/PsgFrequency.cpp`) | Type écrit |
|---|---|---|---|
| CPC | 1 000 000 | `psgFrequencyCPC` | ay |
| ZX | 1 773 400 | `psgFrequencySpectrum` | ay |
| ST | 2 000 000 | `psgFrequencyAtariST` | **ym** |
| MSX | 1 789 773 | `psgFrequencyMsxAndSvi` | ay |
| PENTAGON | 1 750 000 | `psgFrequencyPentagon128K` | ay |

* La **période** d'une note est celle de `PsgPeriod` (`player/PsgPeriod.cpp`) : même formule dans
  `ymstate.c`, donc une note de piste donne le même registre des deux côtés pourvu que horloge et fréquence de
  référence soient égales (le convertisseur les recopie).
* Pas de *wrap* côté AT3 sur les notes matérielles trop hautes alors que le joueur fm1cpc enroule : seul cas
  où deux lecteurs divergent sur une note hors plage (constat de lecture des sources, non vérifié à l'écoute).
  Le convertisseur ne le corrige pas.

### 2.3 Positions

| fm1cpc (`pos_t`) | AT3 `<position>` | Règle |
|---|---|---|
| `pat` | `<patternIndex>` | identique ; ≥ 0 sinon **le chargeur abandonne toute la liste sans message** |
| `height` (0 = `rows`) | `<height>` (≥ 0 ; 1..128 valide) | `song_pos_height()` : `height` si 1..`rows`, sinon `rows` |
| `transpose[3]` | `<transpositions>` : une `<transposition>` (`channel`, `value`) par voie **non nulle** | `business/serialization/song/PositionSerializer.cpp` ; une transposition sans `channel` ou sans `value` abandonne aussi toute la liste |
| `marker` (0 = aucun) | `<markerName>` = le numéro en décimal (« » si 0) ; `<markerColor>` | `markerColor` **ne doit pas valoir 0** : le chargeur rejette silencieusement toutes les positions ; le convertisseur écrit toujours `0xFF404080` |

La transposition est appliquée à la note lue, **RST compris** (RST est la note 48) :
`player/channel/ChannelPlayer.cpp:230` (`readNote = note + transposition`), identique à `read_cell` de `player.c`.

### 2.4 Patterns et pistes

| fm1cpc | AT3 | Règle |
|---|---|---|
| `pat[p].trk[c]` (3 pistes par pattern, **partageables**) | `<pattern>` avec 3 `<trackIndexes>` (un par voie) : `<trackIndex>` = `3p + c` et, si `trk[c]` diffère, `<linkedTrackIndex>` = `trk[c]` | un morceau natif `.aks` conserve les pistes liées : `SubsongBuilder::buildSubsong` n'applique `PatternUnoptimizer` qu'aux formats non natifs |
| piste `song.trk[t]` (pool de lignes) | `<track>` : `<index>` + `<cell>`s creuses | `export/at3/SongExporter.cpp` ; seules les pistes avec au moins une cellule sont écrites ; le chargeur crée les autres vides (`createReferencedInPatternsButNotPresentTracks`) |
| (aucun) | `<speedTrackIndex>` et `<eventTrackIndex>` **obligatoires** dans chaque `<pattern>` | `PatternSerializer.cpp` : sans eux, toute la liste de patterns est abandonnée, puis erreur « No Patterns » |
| T (vitesse) | **piste de vitesse** du pattern (`<speedTracks>`, cellule `<index>`/`<value>`) | 2.9 |
| (aucun) | **piste d'événements** vide, index = celui du pattern | fm1cpc n'a pas d'événements |
| nombre de patterns | `max(dernier pattern utilisé par une position, dernier pattern non vide) + 1`, au moins 1 | tous les patterns 0..n−1 sont écrits : sinon `SubsongBuilder::checkAndRepairHolesInPatterns` duplique le premier pattern dans chaque trou |
| nombre de pistes | `max(3 × patterns, plus grand index référencé + 1)` | |

Une piste partagée par plusieurs patterns est écrite **une fois** ; la piste de vitesse d'un pattern collecte
les T de ses trois pistes, **liées comprises**.

### 2.5 Cellules et notes

| fm1cpc (`cell_t`) | AT3 `<cell>` | Règle |
|---|---|---|
| `note` 1..128 | `<note>` = `note − 1` (0..127 ; C-0 = 0) | `song/cells/CellConstants.h` : `maximumNote` = 127 |
| `NOTE_RST` (0xFE) | `<note>` **48**, `<instrument>` **0** | `CellConstants.h` : `rstNote` = 4 × 12, `rstInstrument` = 0 — « seulement une convention » : on l'écrit comme AT3 |
| RST avec un numéro d'instrument | idem : instrument **0** (info `RST_INS`) | le numéro est perdu ; sans conséquence sonore |
| `ins` 0..63 avec note | `<instrument>` = `ins` | `ins` 0 = l'instrument vide d'AT3 |
| `ins` sans note | **non écrit** (perte `INS_ALONE`) | `CellSerializer.cpp` : un `<instrument>` n'est écrit qu'avec sa `<note>` ; le joueur fm1cpc ignore aussi un instrument seul |
| `INS_NONE` (0xFF) | pas de `<instrument>` (note legato) | |
| `fx[4]` | `<effect>` : `<index>` (emplacement 0..3), `<name>`, `<logicalValue>` | 2.8 ; AT3 a aussi **4** effets par cellule (`CellConstants::effectCount`) : 1:1 |
| cellule vide | pas de `<cell>` | une cellule avec seulement un instrument n'est **pas** vide pour fm1cpc, mais l'instrument n'est pas exportable (ci-dessus) |

Hauteurs : les lignes de surbrillance sont `hl[0]` (pas de la grille) et `hl[1]` (grille large) en **lignes** ;
AT3 stocke `highlightSpacing` et `secondaryHighlight` **en multiple** : `secondary = hl[1] / hl[0]`.
Si `hl[1]` n'est pas un multiple (≥ 2) de `hl[0]`, le convertisseur écrit 4 et compte `HIGHLIGHT`.

### 2.6 Instruments

**Numérotation.** `ins[0]` est l'instrument vide d'AT3 (une cellule `noSoftwareNoHardware`, volume 0, vitesse
255, boucle (0,0)). Les instruments 1..63 portent le même numéro des deux côtés ; AT3 lit la liste
**positionnellement depuis l'index 0** (`business/song/tool/builder/SongBuilder.cpp`, `setInstruments(0, …)`) :
un trou doit donc être **rempli**. Un emplacement fm1cpc est exporté s'il est utilisé par une cellule ou n'est
pas « vierge » (`song_ins_used`, ou nom/enveloppes/matériel non par défaut) ; sinon c'est un trou = l'instrument
vide. Un instrument utilisé mais absent du flux = `ins_init` : une note pure, volume 15, nom vide.
Nombre écrit = 1 + le plus grand instrument exporté.

**Instrument PSG.** fm1cpc : quatre enveloppes indépendantes (volume, arpège, pitch, bruit), chacune avec sa
longueur (0..48), sa boucle, sa vitesse ; + matériel (`useHardwareEnvelope`, forme, période, ratio, `hwArp`,
`hwPitch`, lien, `retrig`) ; AT3 : **une liste de cellules** jouées ensemble, une par tick. Le déroulement
(`at3_ins_info` / `at3_psg_instrument_cell`) calcule la cellule à l'indice *i* comme le joueur calcule
`ins_cell()` au tick correspondant (c'est ce que teste `at3_test.c`).

Champs de l'instrument :

| AT3 `<instrument>` | Valeur |
|---|---|
| `<type>` | `psg` (seul type écrit ; sans cela le chargeur abandonne toute la liste) |
| `<name>` | `name` |
| `<colorArgb>` | `0xFFC0C0C0` |
| `<speed>` | `g − 1`, voir ci-dessous (0..255) ; 255 pour l'instrument vide |
| `<isRetrig>` | `retrig != 0` |
| `<isLooping>` | faux si l'enveloppe de volume s'arrête (alors AT3 joue l'instrument vide : silence) |
| `<loopStartIndex>`, `<endIndex>` | début de boucle, dernière cellule |
| `<isSfxExported>` | vrai |
| `<cells>` | **obligatoire** (sinon erreur), une `<cell>` par tick déroulé |

Déroulement (`at3_compat.c`, repris à l'identique en Python) :

1. `sp_k` = ticks par valeur de l'enveloppe *k* = `ins_env_speed + 1` (`speed` d'instrument s'il est non nul,
   sinon celui de l'enveloppe).
2. Une enveloppe est **pertinente** si elle a au moins 2 valeurs, ou si c'est le volume avec 1 valeur et sans
   boucle valide. `g` = PGCD des `sp_k` des enveloppes pertinentes (à défaut : `sp_vol` si le volume existe, sinon 1).
   **La vitesse d'AT3 est `g − 1`** ; une valeur de l'enveloppe *k* dure `d_k = sp_k / g` cellules.
3. Position de l'enveloppe *k* à la cellule *i* : `s = ⌊i / d_k⌋` ; avec boucle valide :
   `s < loop ? s : loop + (s − loop) mod (len − loop)` ; sinon `min(s, len − 1)`.
4. Fin : si le volume existe **sans boucle**, l'instrument s'arrête à la fin du volume : `full = d_vol × len`,
   `loopStart = 0`, `isLooping = faux`. Sinon `pre = max(d × loop)` (ou `d × (len − 1)` sans boucle) sur les
   enveloppes pertinentes, `per = PPCM(d × (len − loop))` (saturé à 0x100000), `full = pre + per`,
   `loopStart = pre`, `isLooping = vrai`.
5. Plus de 1024 cellules : tronqué (perte `INS_TRUNCATED`), `loopStart = min(loopStart, end)`.

Si un instrument mélange des vitesses (`d_k ≠ 1`, drapeau `SPEED_MIXED`), il est exact tel quel, mais l'effet `s`
(« vitesse d'instrument ») ne peut plus le piloter : perte `INS_SPEED_FX` s'il est utilisé.

### 2.7 Cellule PSG, liens, formes, ratios

`at3_psg_cell_t` = champs de `PsgInstrumentCell` (`song/instrument/psg/PsgInstrumentCell.cpp`) tels que
`InstrumentSerializer.cpp` les écrit. Les champs inutilisés par un lien valent les défauts d'AT3
(`ratio` 4, `hardwareEnvelope` 8, le reste 0) : deux sons égaux donnent deux cellules égales.

| fm1cpc `LINK_*` (`ins_link`) | AT3 `<link>` (chaîne) |
|---|---|
| `LINK_NOSOFT` | `noSoftwareNoHardware` |
| `LINK_SOFT` | `softwareOnly` |
| `LINK_HARD` | `hardwareOnly` |
| `LINK_SOFT_TO_HARD` | `softwareToHardware` |
| `LINK_HARD_TO_SOFT` | `hardwareToSoftware` |
| `LINK_SOFT_AND_HARD` | `softwareAndHardware` |

Une chaîne inconnue fait abandonner **toute la liste d'instruments** (erreur « Instruments could not be
deserialize »).

Remplissage d'une cellule `c = ins_cell(...)` (voir `ins.h` pour `ins_cell_t`) :

| Lien | `volume` | `primary_*` | `secondary_*` | `ratio` | `hardwareEnvelope` |
|---|---|---|---|---|---|
| NOSOFT, SOFT | `c.vol` | SOFT : `sw_arp`, `sw_pitch` | — | 4 | 8 |
| SOFT_TO_HARD | 0 | `sw_arp`, `sw_pitch` | `secondary_pitch = hw_pitch` | `c.ratio` | forme |
| SOFT_AND_HARD | 0 | `sw_arp`, `sw_pitch` | `period = force_hw ? hw_period : 0`, `hw_arp`, `hw_pitch` | 4 | forme |
| HARD | 0 | `period = force_hw ? hw_period : 0`, `hw_arp`, `hw_pitch` | — | 4 | forme |
| HARD_TO_SOFT | 0 | idem HARD | — | `c.ratio` | forme |

* `noise` = `c.noise` (0..31) dans tous les cas.
* La **porte** (volume d'enveloppe = 0 avec un lien matériel) est déjà, côté fm1cpc, une cellule NOSOFT de
  volume 0 : AT3 reçoit la même.
* `retrig` : au niveau de l'instrument (`isRetrig`), jamais au niveau de la cellule (0).
  Si la note legato relance la phase à un autre tick, perte `INS_RETRIG`.
* **Formes** : AT3 n'accepte que 8..15 (`CorrectInstrument` écrête, `PsgValues::minimumHardwareEnvelope` = 8).
  Les formes fm1cpc 0..3 agissent comme 9, 4..7 comme 15 sur la puce (`ins_hw_shape`) : le convertisseur écrit
  9 ou 15 (**information** `SHAPE`, exact pour le son).
* **Ratio** 0..7 (fm1cpc : `hwRatio & 7`).
* **Arpège** : `arp = 12 × octave + note_dans_l_octave`, `octave = ⌊arp / 12⌋` (−10..10),
  `note_dans_l_octave` 0..11. Limites AT3 : arpège ±119, pitch ±0xFFF (`song/ExpressionConstants.h`, appliquées par `CorrectInstrument.cpp`).
  Hors plage → écrêté et compté (`INS_ARP`, `INS_PITCH`). Les valeurs fm1cpc (arpège ±64, pitch −2048..2047)
  restent dans la plage, sauf `hwArp` + arpège d'enveloppe (`HARD`, `HARD_TO_SOFT`) qui s'additionnent.
* **Périodes** : primaire/secondaire `0` = « calculée depuis la note » (AT3 et fm1cpc), maxima 0xFFF
  (logicielle) et 0xFFFF (matérielle).

### 2.8 Expressions (tables d'arpèges et de pitch)

| fm1cpc | AT3 `<expression>` | Règle |
|---|---|---|
| `song.arp[i]`, `i` = 1..31 | liste `<arpeggios>`, **index = i** | AT3 lit positionnellement depuis 0 ; l'index 0 est l'expression vide |
| `song.pit[i]`, `i` = 1..15 | liste `<pitches>`, **index = i** | idem |
| `name` | `<name>` | |
| `isArpeggio` | `true` / `false` | `CorrectExpression` : le type est imposé par la liste |
| valeurs | `<values>` (**obligatoire**) → `<value>` | arpège ±119 ; pitch ±0xFFF (`song/ExpressionConstants.h`) |
| `speed` (0..255) | `<speed>` | une valeur dure `speed + 1` ticks, comme l'instrument |
| — | `<shift>` = 0 | décalage AT3 (0..32), inutilisé |
| `loop` valide | `<loopStartIndex>` = `loop`, `<endIndex>` = `len − 1` | |
| `loop` = `MACRO_NONE` | `<loopStartIndex>` = `<endIndex>` = `len − 1` | une expression AT3 boucle toujours : « pas de boucle » = rester sur la dernière valeur |
| trou, ou table vide | « Empty », une valeur 0, vitesse 0 | nombre écrit = plus grand index non vide + 1 (au moins 1) |

`CorrectExpression.cpp` écrête les valeurs et ramène boucle/fin dans `[0, len − 1]` sans rien dire : le
convertisseur écrit toujours des valeurs valides, et le lit-comme-AT3 du test vérifie qu'**aucune correction**
n'est nécessaire. Valeurs hors plage → écrêtées, perte `TABLE` (inatteignable depuis un flux valide, qui
borne déjà l'arpège à ±64).

### 2.9 Effets

Lettres et noms identiques dans les deux outils (`song/cells/Effect.cpp` pour les noms sérialisés). Le champ
`<logicalValue>` est la **valeur numérique** de l'effet, sur autant de chiffres hexadécimaux que
`EffectUtil::getDigitCount` (= `fx_digits()`). Le chargeur masque la valeur à ce nombre de chiffres
(`CellSerializer.cpp`) : le convertisseur masque lui-même (perte `FX_VALUE` si la valeur dépassait).

| Lettre | fm1cpc | `<name>` AT3 | Chiffres | Sens de la valeur |
|---|---|---|---|---|
| a | `FX_ARPTAB` | `arpeggioTable` | 2 | numéro de table (0 = aucune) ; l'effet relance la table (`ChannelPlayer::manageEffectArpeggioTable`) |
| b | `FX_ARP3` | `arpeggio3Notes` | 2 | demi-tons `0, hi, lo` (nibbles) |
| c | `FX_ARP4` | `arpeggio4Notes` | 3 | demi-tons `0, n2, n1, n0` |
| d | `FX_PITCH_DN` | `pitchDown` | 3 | glissement **8.8** : `0x100` = 1 période par tick vers le bas |
| e | `FX_FAST_UP` | `fastPitchUp` | 3 | comme `u`, valeur × 16 (`ChannelPlayer::manageEffectFastPitchUp`) |
| f | `FX_FAST_DN` | `fastPitchDown` | 3 | comme `d`, valeur × 16 |
| g | `FX_GLIDE` | `pitchGlide` | 3 | vitesse 8.8 vers la note **de la même cellule** ; traité à la lecture de la cellule, avant les autres effets (`ChannelPlayer.cpp:229–267` et `:944`) |
| i | `FX_VOL_IN` | `volumeIn` | 3 | glissement de volume **8.8** par tick, montée |
| o | `FX_VOL_OUT` | `volumeOut` | 3 | idem, descente |
| p | `FX_PTAB` | `pitchTable` | 2 | numéro de table de pitch, relancée |
| s | `FX_SPEED_INS` | `forceInstrumentSpeed` | 2 | vitesse forcée de l'instrument |
| u | `FX_PITCH_UP` | `pitchUp` | 3 | glissement 8.8 vers le haut (`FpFloat::setFromDigits` : octet haut = partie entière, bas = fraction) |
| v | `FX_VOL` | `volume` | 1 | volume de piste 0..15 |
| w | `FX_SPEED_ARP` | `forceArpeggioSpeed` | 2 | vitesse forcée de l'arpège |
| x | `FX_SPEED_PIT` | `forcePitchTableSpeed` | 2 | vitesse forcée de la table de pitch |
| r | `FX_RESET` | `reset` | 1 | **volume inversé** : le volume devient `15 − (v & 15)` ; efface glissements, arpège et table (`ChannelPlayer.cpp:821`) |
| T | `FX_SPEED` | *(aucun)* | 2 | **piste de vitesse** (ci-dessous) |

Points délicats :

* **Emplacements.** Un effet garde son numéro d'emplacement (0..3). `FX_NONE` et T ne sortent pas de la
  cellule ; les trous entre emplacements sont permis.
* **Glissements 8.8.** La valeur est écrite telle quelle : fm1cpc et AT3 interprètent le même entier
  (`player.c` : `pitch_slide = v & 0xFFFF`, `fast` : `(v << 4) & 0xFFFF`).
* **Glide** (`g`) : sans note dans la cellule, ou avec RST, il n'y a pas de cible : le joueur fm1cpc le sait
  (`glide && !rst`), AT3 également. **Mais** AT3 interdit aussi le glide sur une cellule qui porte un
  instrument, et efface l'effet : voir « Effets corrigés par le joueur d'AT3 » ci-dessous.
* **Reset** (`r`) : valeur = volume **inversé** (0 = volume 15).
* **Tables par effet** : les numéros d'arpège/pitch sont identiques côté AT3 (listes positionnelles, 2.8).
  Un numéro ≥ `NARP`/`NPIT` ou non défini retombe sur l'expression 0 côté fm1cpc ; côté AT3 le comportement
  n'a pas été relu : le convertisseur écrit le numéro tel quel.
* **`s` / `w` / `x` (vitesses forcées)** : valeur brute 0..255 ; `s` n'a de sens exact que si l'instrument ne
  mélange pas de vitesses (2.6).
* **T (vitesse) → piste de vitesse.** `<speedTrack>` du pattern `p` (index = `p`) : une `<cell>` `<index>` =
  ligne, `<value>` = vitesse (1..255) pour chaque ligne qui porte un T ≥ 1 sur l'une des trois pistes
  (liées comprises). Deux T différents sur la même ligne : **le dernier canal gagne**, perte `SPEED_CONFLICT`.
  T 0 ne fait rien (aucune cellule). Mécanisme AT3 : `SongPlayer.cpp:385–393` (la cellule de vitesse est lue
  au premier tick de la ligne) ; `DetermineSpeed.cpp` ne sert qu'au positionnement (démarrage, saut).
  La vitesse courante **persiste** au bouclage en lecture normale dans les deux lecteurs (constat de lecture,
  non vérifié à l'écoute).

**Effets corrigés par le joueur d'AT3 (`CellEffectsChecker`).** Avant de jouer une cellule,
`ChannelPlayer::readCellAndSetStates` (`player/channel/ChannelPlayer.cpp:221`) appelle
`CellEffectsChecker::correctEffects(cell)` (`business/song/cells/CellEffectsChecker.cpp`) : les effets que cette
fonction juge fautifs sont **effacés** (l'éditeur les souligne ; `ErrorChecker.cpp` ; l'exporteur linéaire
les normalise de même). Un `.aks` qui contient une telle combinaison est donc joué *sans* l'effet par AT3. Le
convertisseur écrit les effets tels quels et **compte** les effets visés (perte `FX_IGNORED`,
`at3_cell_ignored()` : un bit par emplacement d'effet ; le rapport donne le premier pattern concerné, une fois par
piste partagée). Règles, dans
l'ordre des emplacements ; une cellule a « note » et « instrument » au sens AT3 (RST = note 48 *et*
instrument 0 : les deux sont présents) :

| Règle | Effacé |
|---|---|
| tout effet placé avant (emplacement plus bas que) un `r` | cet effet |
| un 2ᵉ `r` | le 2ᵉ |
| `v` : un 2ᵉ `v`, ou après un glissement de volume (`i`/`o`), ou après un `r` | ce `v` |
| `i`/`o` : un 2ᵉ glissement de volume ; valeur 0 après un `r` | ce glissement |
| `a`/`b`/`c` : un 2ᵉ arpège ; après un `w` ; valeur 0 après un `r` | cet arpège |
| `u`/`d`/`e`/`f`/`g` : un 2ᵉ effet de pitch ; valeur 0 après un `r` ; `g` après un `r` ; **`g` sur une cellule avec note et instrument** ; valeur 0 avec note et instrument ; `g` de valeur 0 avec note sans instrument | cet effet |
| `p` : une 2ᵉ table de pitch ; après un `x` ; valeur 0 après un `r` | cette table |
| `w`, `s`, `x` : un 2ᵉ du même ; valeur 0 après un `r` | cet effet |

Le compteur d'un effet est incrémenté même si l'effet est effacé (un 3ᵉ `v` est aussi effacé). Les effets
`FX_SPEED` (T) ne sont pas dans la cellule (piste de vitesse) et ne comptent pas.

**Écart avec le firmware.** `firmware/src/trk/player.c` n'a **pas** d'équivalent : il joue les effets
de la cellule tels qu'écrits. Les deux lecteurs diffèrent donc sur ces cellules : le cas le plus probable est
un glide `g` écrit sur une note *avec* instrument (le firmware glisse, AT3 n'en tient pas compte) ; un `g 0`
sur une note sans instrument (le firmware garde la période, AT3 le supprime) ; un effet répété ou masqué (le
firmware applique les deux, dans l'ordre des emplacements). Le RST + glide est le seul cas déjà
identique (le firmware ignore le glide sur un RST). Choix du convertisseur : ne rien changer au morceau
(« le même morceau, deux joueurs ») et rendre l'écart visible par `FX_IGNORED`. Pour que le firmware joue
comme AT3, il faut porter cette fonction dans `player.c` (non fait ici).

### 2.10 Tempo, vitesse, fréquence de replay

* AT3 : `replayFrequencyHz` ticks par seconde, une ligne dure `speed` ticks (`SongPlayer.cpp:657` : le tick
  est remis à 0 quand `++tick >= speed`, `speed` 1..255).
* fm1cpc : `tempo` = ticks par seconde (50 par défaut), `speed` = ticks par ligne : **identiques**. Aucun
  facteur de conversion.
* `tempo < 5` : AT3 refuse en dessous de 5 Hz → écrêté à 5 (`TEMPO`). Au-delà de 5000 : écrêté (le flux borne à 300).

### 2.11 Ce qui n'existe que d'un côté

| Côté | Élément | Traitement |
|---|---|---|
| AT3 seulement | instruments d'échantillon, digidrums, SID, 2e PSG et plus, sous-morceaux multiples, pistes d'événements, effet `legato` (jamais encodé, réservé au moteur : `Effect.h`) | jamais écrits ; ignorés à la lecture par fm1cpc (la lecture `.aks` → fm1cpc n'existe pas) |
| fm1cpc seulement | rien de musical qu'AT3 ne sache représenter, hormis T (vitesse) exprimé en piste | voir 2.9 |

## 3. Limites chiffrées

| Quantité | fm1cpc | AT3 | Consequence |
|---|---|---|---|
| Notes | 1..128 | 0..127 | décalage de 1, 1:1 |
| Effets par cellule | 4 | 4 (`CellConstants::effectCount`) | 1:1 |
| Valeur d'effet | 12 bits (8 pour `r`, `T`) ; la valeur écrite peut dépasser les chiffres de l'effet | masquée aux chiffres de l'effet | `FX_VALUE` |
| Combinaisons d'effets d'une cellule | aucune règle | `CellEffectsChecker` efface les effets fautifs à la lecture | `FX_IGNORED` (compté, écrit tel quel) |
| Instruments | 0..63 | pas borné à 64 | 1:1 |
| Cellules d'instrument déroulées | — | pas de limite fixe | tronqué à 1024 (`INS_TRUNCATED`) |
| Vitesse d'instrument | une par enveloppe (0..255) | une par instrument (0..255) | PGCD + déroulement (2.6) |
| Forme matérielle | 0..15 | 8..15 | 0..3 → 9, 4..7 → 15 (info `SHAPE`) |
| Arpège d'instrument | ±64 (+ `hwArp` ±128) | ±119 | écrêté (`INS_ARP`) |
| Pitch d'instrument | −2048..2047 (+ `hwPitch` ±32768) | ±0xFFF | écrêté (`INS_PITCH`) |
| Tables d'arpèges / de pitch | 31 / 15, 48 valeurs | illimité | 1:1 |
| Hauteur de position | 1..128 | 1..128 | 1:1 |
| Positions / patterns | 256 / 256 | illimité | 1:1 |
| Fréquence de référence | 100..1000 | 100..1000 | 1:1 |
| Fréquence de replay | 1..300 (flux) | 5..5000 | `TEMPO` sous 5 |
| Sous-morceaux, PSG | 1, 1 | n, n | 1, 1 |

## 4. API C (`firmware/src/trk/at3_compat.h`)

Aucune allocation, aucun `stdio`, aucune copie : chaque accesseur calcule sa réponse à partir du `song_t`.

| Fonction | Rôle |
|---|---|
| `at3_song(s, &out)` | `at3_song_t` : type de PSG, horloge, fréquence de référence et de replay, mixage, vitesse initiale, surbrillances, boucle, fin, et les **nombres** à écrire (positions, patterns, pistes, instruments, arpèges, pitches) |
| `at3_link_name(link)`, `at3_link_from(link)`, `at3_effect_name(fx)` | chaînes sérialisées d'AT3 (liens, effets) ; `NULL` pour `FX_NONE` et `FX_SPEED` |
| `at3_ins_count(s)`, `at3_ins_info(s, ins, &info)` | nombre d'instruments à écrire ; `at3_ins_info_t` : nom, trou, vitesse, boucle, retrig, longueur, début de boucle, fin, longueur fidèle, **drapeaux** `AT3_IF_*` |
| `at3_psg_instrument_cell(s, ins, i, &cell)` | la cellule *i* : `at3_psg_cell_t` (lien, volume, bruit, primaire, ratio, forme, secondaire, retrig) ; renvoie les drapeaux d'écrêtage |
| `at3_expression_count(s, is_arp)`, `at3_expression_info(...)`, `at3_expression_value(...)` | une expression AT3 : nom, trou, vitesse, décalage, longueur, boucle, fin, écrêtage ; la valeur *k* |
| `at3_cell(s, trk, row, &cell)`, `at3_track_used(s, trk)` | la cellule AT3 d'une piste : note, instrument, jusqu'à 4 effets (`slot`, `type`, valeur masquée) ; 1 s'il y a quelque chose à écrire |
| `at3_cell_ignored(&cell)` | les emplacements d'effets (un bit chacun) qu'AT3 efface à la lecture : `CellEffectsChecker` (2.9) |
| `at3_speed(s, pat, row)` | la piste de vitesse : la valeur 1..255 posée par la ligne, 0 sinon |
| `at3_position(s, i, &pos)`, `at3_marker_name(m, buf)` | une position (pattern, hauteur, transpositions non nulles, marqueur) ; nom du marqueur |
| `at3_pattern(s, p, &pat)` | `trackIndex` (= `3p + c`), `linkedTrackIndex` (ou −1), index de piste de vitesse et d'événements |
| `at3_report(s, &r)`, `at3_report_name(cat)` | le **rapport de pertes** (§ 5) |

Constantes : `AT3_FORMAT_VERSION` (« 3.0 »), `AT3_NOTE_COUNT`, `AT3_RST_NOTE` (48), `AT3_RST_INSTRUMENT` (0),
`AT3_EFFECT_COUNT`, `AT3_MARKER_COLOR`, `AT3_PATTERN_COLOR`, `AT3_MAX_CELLS`, limites d'AT3…

Squelette d'un exportateur (celui de `fm1c2aks.py`) :

```c
at3_song_t a;  at3_song(&song, &a);
for (i = 0; i < a.instruments; i++) {
    at3_ins_info_t ii;  at3_ins_info(&song, i, &ii);
    for (k = 0; k < ii.length; k++) { at3_psg_cell_t c; at3_psg_instrument_cell(&song, i, k, &c); /* <cell> */ }
}
for (t = 0; t < a.tracks; t++)
    if (at3_track_used(&song, t))
        for (r = 0; r < song.rows; r++) { at3_cell_t c; if (at3_cell(&song, t, r, &c)) /* <cell> */; }
```

## 5. Rapport de pertes et conduite du convertisseur

`at3_report()` compte, par catégorie, les points qui ne passent pas 1:1 (`count`) et le premier (`first` :
instrument, pattern, table ou position). `fm1c2aks.py` l'imprime sur stderr ; `--strict` en fait une erreur
(code de sortie 2). Les catégories « information » sont des conversions exactes que l'on signale.

| Catégorie | Type | Cause | Le convertisseur… |
|---|---|---|---|
| `INS_ARP` | perte | arpège d'instrument hors ±119 | écrête |
| `INS_PITCH` | perte | pitch d'instrument hors ±0xFFF | écrête |
| `INS_TRUNCATED` | perte | instrument déroulé > 1024 cellules | tronque ; le son diverge après la coupe |
| `INS_SPEED_FX` | perte | effet `s` sur un instrument à vitesses mélangées | écrit l'effet tel quel (il ne reproduit plus le son) |
| `INS_RETRIG` | perte | retrig sur une note legato, à un autre tick | écrit `isRetrig` de l'instrument |
| `INS_ALONE` | perte | instrument sans note | l'instrument est ignoré (le joueur fm1cpc aussi) |
| `SPEED_CONFLICT` | perte | deux T différents sur une ligne | le dernier canal gagne |
| `TABLE` | perte | valeur de table hors plage | écrête |
| `REF_HZ` | perte | référence hors 100..1000 | écrête |
| `TEMPO` | perte | replay < 5 Hz | 5 Hz |
| `HIGHLIGHT` | perte | surbrillances qui ne sont pas *n* et *m × n* | 4 et 4 |
| `FX_VALUE` | perte | valeur d'effet au-delà des chiffres de l'effet | masque, comme le chargeur d'AT3 |
| `FX_IGNORED` | perte | effet qu'AT3 efface à la lecture de la cellule (`CellEffectsChecker`, 2.9) ; le firmware, lui, le joue | écrit l'effet tel quel ; compté une fois par piste partagée |
| `SPEED_MOVED` | info | T devenus cellules de vitesse | — |
| `RST_INS` | info | RST avec instrument → instrument 0 | — |
| `MARKER` | info | marqueur devenu nom | — |
| `SHAPE` | info | forme 0..7 écrite 9 ou 15 | — |

## 6. Le `.aks` : schéma, chargeur d'AT3, pièges

Vérifié **par lecture** des sources (`export/at3/SongExporter.cpp` pour l'écriture ;
`import/at3/At3SongImporter.cpp`, `business/song/tool/builder/SubsongBuilder.cpp`,
`business/serialization/**` et `business/song/validation/**` pour la lecture).

### 6.1 Structure

```
<song xmlns:aks="…" xmlns:xsi="…" xsi:schemaLocation="…">
  <formatVersion>3.0</formatVersion>           ← doit valoir exactement « 3.0 »
  <title/> <author/> <composer/> <comment/> <creationDateMs/> <modificationDateMs/>
  <instruments>
    <instrument> name colorArgb type speed isRetrig loopStartIndex endIndex isLooping isSfxExported
      <cells><cell> volume noise primaryPeriod primaryArpeggioNoteInOctave primaryArpeggioOctave
        primaryPitch link ratio hardwareEnvelope secondaryPeriod secondaryArpeggioNoteInOctave
        secondaryArpeggioOctave secondaryPitch isRetrig
  <arpeggios><expression> name isArpeggio speed shift loopStartIndex endIndex <values><value/>…
  <pitches>   (même forme)
  <subsongs><subsong>
       title initialSpeed digiChannel highlightSpacing secondaryHighlight
       loopStartPosition endPosition replayFrequencyHz
       <psgs><psg> type frequencyHz referenceFrequencyHz samplePlayerFrequencyHz mixingOutput
       <tracks><track> index <cell> index note instrument <effect> index name logicalValue
       <speedTracks><speedTrack> index <cell> index value
       <eventTracks>   (vide)
       <positions><position> patternIndex height markerName markerColor
                 <transpositions><transposition> channel value
       <patterns><pattern>
                 <trackIndexes> trackIndex [linkedTrackIndex]      ← un <trackIndexes> par voie (×3)
                 <speedTrackIndex><trackIndex/>  <eventTrackIndex><trackIndex/>  colorArgb
```

L'ordre des éléments est celui de `SongExporter` ; le chargeur, lui, retrouve chaque champ par son nom et ne
dépend pas de l'ordre. Tout est en éléments à contenu texte ; booléens `true`/`false`, nombres en décimal ;
`replayFrequencyHz` et `referenceFrequencyHz` avec une décimale. Le fichier écrit est de l'UTF-8, fins de ligne LF ; les caractères
de contrôle des noms deviennent `?` et `& < > " '` sont échappés.

### 6.2 Ce que fait le chargeur (et qui surprend)

| Situation | Réaction d'AT3 | Précaution du convertisseur |
|---|---|---|
| `formatVersion` ≠ « 3.0 » | le format n'est pas reconnu | écrit « 3.0 » |
| `<instruments>` absent ou vide | erreur | l'instrument 0 est toujours écrit |
| `<instrument>` sans `<cells>` | erreur, **toute la liste est abandonnée** | toujours écrit |
| lien inconnu dans une cellule | idem | chaînes du tableau 2.7 |
| instruments et expressions | **positionnels depuis 0**, l'index 0 remplacé | trous remplis par des instruments / expressions « Empty » |
| `markerColor` = 0, hauteur ou pattern négatifs, transposition incomplète | **toute la liste de positions est abandonnée, sans erreur** : le morceau se charge avec 0 position | couleur toujours non nulle |
| `<speedTrackIndex>` ou `<eventTrackIndex>` absent d'un pattern | liste de patterns abandonnée → erreur « No Patterns » plus loin | toujours écrits |
| piste référencée mais absente, piste de vitesse ou d'événements absente | créée vide (`createReferencedInPatternsButNotPresentTracks`) | seules les pistes non vides sont écrites |
| position sur un pattern inexistant | erreur | jamais produit |
| valeurs hors plage (volume, bruit, arpège, forme, ratio, boucle…) | `CorrectInstrument` / `CorrectExpression` corrigent **sans rien dire** | le test de lecture vérifie qu'aucune correction ne se déclenche |
| valeur d'effet plus large que ses chiffres | masquée | masquée par le convertisseur (`FX_VALUE`) |
| index de cellule < 0, d'effet < 0 | erreur / mis à 0 | jamais produit |

## 7. Route YM6 : ce qu'AT3 en tire

Le firmware sait exporter un YM6 non compressé (`ym6.c`, « YM6!LeOnArD! »). **AT3 n'a pas d'importateur de
morceau YM** :

* `import/loader/SongLoader.cpp` n'enregistre que At3, At2, Starkos, Furnace, Midi, Vt2, Chp, At1, Wyz, Mod
  et Stk128.
* Les fichiers YM/VGM ne sont lus que par `reader/ym/YmReader.cpp` (YM 1!/2!/3!, 3b, 4!/5!/6! « LeOnArD! » ;
  `reader/ym/decoder/YmDecoder*.cpp`) et `reader/vgm/VgmReader.cpp`, uniquement pour l'outil
  **« Streamed music analyzer »** (`ui/tools/streamedMusicAnalyzer/StreamedMusicAnalyzer.cpp`).
  Aucune décompression LHA n'a été trouvée dans les sources lues : le fichier doit être non compressé.
* Cet outil exporte **une voie à la fois, en un seul instrument** (`InstrumentStreamExporter` →
  `PsgRegistersConverter::encodeAsInstrumentCells` → `InstrumentOptimizer`) : les trames de registres de la voie
  deviennent des cellules d'instrument, optimisées.

| | Route `.aks` (ce document) | Route YM6 → AT3 |
|---|---|---|
| Instruments | conservés, nom, boucle, retrig, matériel | **un instrument par voie extraite**, reconstruit des registres |
| Patterns, positions, pistes | conservés | **perdus** (pas de pattern ni de position) |
| Effets, vitesses, transpositions | conservés | **perdus** (baked dans les registres) |
| Tables d'arpèges / pitch | conservées | **perdues** |
| Marqueurs, titres, surbrillances | conservés | perdus |
| Bruit/mixage | par cellule | tels que dans les registres |

La route YM6 ne sert donc qu'à **réutiliser un son** (une voie) dans AT3 ; la seule voie fidèle est le `.aks`.
AT3 sait en revanche **exporter** du YM (`export/ym/YmExporter.cpp`), ce qui permet de comparer le rendu.

> Correction à `docs/ARCHITECTURE-ANALYSIS.md` § 2.5 : « rend possible l'import d'un fichier produit par le
> firmware » n'est vrai que pour l'analyseur de flux, pas pour l'ouverture d'un morceau.

## 8. Entrée du convertisseur : le flux « FM1C »

Écrit par `song_write()` (`firmware/src/trk/song.c`, format 1) ; `fm1c2aks.py` en est un second lecteur
indépendant. Petit-boutiste.

```
"FM1C", u8 format = 1, title[32], author[32], comment[64],
rows u8, speed u8, tempo u16, clock u8, stereo u8, ref_hz u16, hl0 u8, hl1 u8, nord u16, loop u16
u16 n ; n × { u8 idx (1..63), name[32], flags u8 (bit0 useHW, bit1 retrig), mode u8, hwRatio u8, hwArp i8,
              hwPitch i16, hwShape u8, hwPeriod u16, speed u8, 4 enveloppes : vol, pitch, arp, noise }
u8 n ; n × { idx (1..31), name[16], enveloppe }        arpèges
u8 n ; n × { idx (1..15), name[16], enveloppe }        pitches
nord × { pat u8, height u8, transpose i8 ×3, marker u8 }
u16 n ; n × { p u8, trk u16 ×3 }                       (patterns non listés : pistes 3p+c)
u16 n ; n × { t u16, lignes } ; lignes : masque (0x40 = fin ; 0x80|k = saute k+1 lignes ;
              bit0 note, bit1 instrument, bits 2..5 effets) puis octets
0xEE
```

Une enveloppe : `len` u8 (≤ 48) ; si `len > 0` : `loop` u8 (0xFF = aucune), `speed` u8, `len` × i16. Les
instruments vierges ne sont pas écrits. Tout préfixe strict d'un flux valide est refusé (`Fm1cError`) : le
marqueur de fin est obligatoire.

## 9. Convertisseur Python

```
python3 tools/fm1c2aks.py song.fm1c [song.aks] [--dump] [--strict] [-q]
```

* Sortie par défaut : `song.aks`. Code de sortie 0 ; 1 en cas de flux invalide ; 2 avec `--strict` s'il y a
  une perte.
* `--dump` écrit la **vue AT3 en texte**, identique à ce que `at3_test.c` écrit : c'est ainsi que le port
  Python est comparé octet pour octet à la version C.
* Choix que rien d'AT3 ne dicte : sous-morceau « Main », dates 0 (fichier reproductible), couleurs par défaut
  d'AT3, marqueur = son numéro avec une couleur fixe non nulle, pistes d'événements vides.
* API (module) : `read_song(bytes)`, `At3View(song)` (mêmes accesseurs que le C : `instrument`, `expression`,
  `cell`, `speed`, `position`, `pattern`, `song`, `report`, `dump`), `to_aks(song)`, `report_lines(view)`.

## 10. Tests

| Test | Contrôle |
|---|---|
| `tests/host/at3_test.c` (≈ 7 360 contrôles ; aussi sous ASan/UBSan) | chaque cellule d'instrument déroulée égale `ins_cell()` du joueur, pour tous les préréglages, de nombreux ticks et 64 instruments aléatoires ; tables ; chaque effet ; les 47 cas de `CellEffectsChecker` ; piste de vitesse ; positions, boucle, transpositions ; limites ; rapport ; écrit les fixtures `build/host/at3_{fixture,demo,default,random}.fm1c/.txt` |
| `tests/at3_aks_test.py` (≈ 2 000 contrôles) | port Python identique au C (dont les effets effacés : mêmes 47 cas) ; flux construit à la main ; relecture du `.aks` par un lecteur qui suit le chargeur d'AT3 ; rigueur du lecteur (mutations qui doivent faire échouer) ; troncatures et 400 mutations aléatoires du flux ; ligne de commande |

```
tests/host/at3_test build/host         # écrit aussi les fixtures
python3 tests/at3_aks_test.py build/host
```

## 11. Points ouverts

* Aucun `.aks` n'a été chargé par AT3 lui-même.
* **`player.c` n'applique pas `CellEffectsChecker`** (2.9) : tant qu'il n'est pas porté, une cellule que le
  rapport marque `FX_IGNORED` ne sonne pas pareil dans le firmware et dans AT3. À décider : porter la
  correction dans `player.c`, ou faire refuser/corriger ces cellules par l'éditeur du firmware.
* AT3 conserve-t-il la vitesse au bouclage ? Le lecteur lu le fait en lecture normale (`DetermineSpeed` ne
  sert qu'au positionnement), comme fm1cpc : à confirmer à l'écoute.
* La limite de pitch des expressions n'est pas confirmée dans les sources lues ; les valeurs fm1cpc
  (−2048..2047) sont dans la plage ±0xFFF quoi qu'il en soit.
* Les limites de transposition d'AT3 ne sont pas vérifiées ; fm1cpc les écrit telles quelles (−128..127).
* La conversion d'un `.aks` d'AT3 vers fm1cpc (sens inverse) n'existe pas ; le modèle fm1cpc, plus petit,
  perdrait notamment les cellules d'instrument arbitraires.
