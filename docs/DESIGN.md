# FM1-CPC-Tracker — conception du firmware tel que construit

Ce document décrit le firmware **tel qu'il est**. Pour le « pourquoi » (comparaison FM1-TRAX / Arkos Tracker 3,
stratégie de fusion, diagrammes de classes), voir [ARCHITECTURE-ANALYSIS.md](ARCHITECTURE-ANALYSIS.md) ; pour la
correspondance avec Arkos Tracker 3 (AT3), [AT3-MAPPING.md](AT3-MAPPING.md) ; pour l'usage,
[GUIDE-UTILISATEUR.md](GUIDE-UTILISATEUR.md) ; pour le code, [GUIDE-DEVELOPPEUR.md](GUIDE-DEVELOPPEUR.md).

## 1. Plateforme

Reprise de FM1-TRAX (donc de FM1-GM / Felucca), sans changement de fond :

- **Matériel** : SoC JieLi AC79 (pi32v2, FPU simple précision, **pas de libc ni de libm**), écran ST7789
  240×240 écrit par bandes de 80 lignes, DMA audio, USB-MIDI, clavier de touches, encodeurs et boutons.
  `firmware/hal/`, `firmware/loader/`, `crt0.S`, `app.ld` sont inchangés.
- **Frontière machine / app** : `firmware/src/app/plat.h` (boutons, encodeurs, touches, LEDs, flash,
  horloge, lien SysEx). `plat_fm1.c` l'implémente sur l'appareil, `host/drive_host.c` sur le PC, `host/drive_web.c`
  en WebAssembly. L'application (`settings.c`, `ui*.c`, `link.c`) est la même partout.
- **Unité de compilation** : `main.c` inclut tout ce qui touche au HAL (`panel.c`, `plat_fm1.c`, `settings.c`,
  `ui.c`, `link.c`, `main_fm1.c`). `dsp/ym2149.c` et `trk/{ins,song,presets_ym,ymstate,player,demo_song,ym6}.c`
  sont des unités séparées (compilées en `-O2`, `O2_UNITS` dans `tools/build.py`).
- **Flash** : `storage.c`, deux familles d'objets — A/B pour les réglages et l'étalonnage, magasin de chunks pour
  256 morceaux et 8 banques de bibliothèque. Sauvegardes à l'épreuve des coupures de courant.
- **Mise à jour / secours** : `ota.c`, le loader, `fm1_install.py`, `fm1_rescue.py` : inchangés.

## 2. Le circuit : `dsp/ym2149.c`

Émulation du YM2149F / AY-3-8910, entièrement en entiers (pas de libm, pas de flottant dans la boucle
d'échantillons) :

- 3 générateurs de tonalité (période 12 bits, `f = horloge / (16 P)`), 1 générateur de bruit partagé (5 bits,
  LFSR 17 bits, taps 0 et 3), 1 générateur d'enveloppe (période 16 bits, **les 16 formes de R13**, 32 pas) ;
- DAC logarithmique 32 niveaux (1,5 dB par pas ; les volumes fixes 1..15 utilisent un niveau sur deux, comme la
  puce) ;
- mixeur R7 : tonalité et bruit sont combinés par ET ; une voie sans tonalité ni bruit reste à l'état haut (le
  « digidrum ») ;
- la puce avance à `horloge / 8` ; le rendu est un **filtre boîte exact** (moyenne des pas couverts par chaque
  échantillon de sortie) : pas de repliement des carrés. Sortie stéréo ABC, ACB ou mono, filtre passe-bas doux
  optionnel (~9 kHz) et bloqueur de continu ;
- horloges : CPC 1 MHz, ZX 1,7734 MHz, ST 2 MHz, MSX 1,789773 MHz, Pentagon 1,75 MHz ;
- code chaud exécuté en RAM (`dsp_hot.h`, `ym_render_far`).

Les formes 0 à 3 se comportent comme 9, les formes 4 à 7 comme 15 (comportement de la puce). L'éditeur affiche
la forme telle que la puce la dessine (`env_graph`, `ym_env_level`).

## 3. Les registres : `trk/ymstate.c` (classe `YM2149State`)

Le joueur **n'écrit jamais dans la puce** : il remplit un `ymstate_t`, les registres **R0 à R13** tels qu'une
routine de lecture CPC / ST / ZX les aurait dans son tampon. En fin de tick, `ymstate_commit` les pousse vers la
puce émulée et l'exporteur YM6 lit les **mêmes** trames (`ymstate_frame`) : ce qu'on entend et ce que le fichier
contient ne peuvent pas diverger. R13 est particulier : l'écrire, même avec la même valeur, relance l'enveloppe ;
une trame dit donc si R13 a été écrit (le format YM utilise `0xFF` pour « non écrit »).

`fm1cpc::YM2149State` (`fm1cpc.hpp`) est le même objet côté C++ (hôte uniquement).

## 4. Le modèle musical : `trk/song.h`, `trk/ins.h`

Modèle d'Arkos Tracker 3, avec ses noms :

| Concept | Ici |
|---|---|
| Song | `song_t` (~150 Ko) : titre, auteur, commentaire, `rows` (1..128, 64 par défaut), `speed`, `tempo` (fréquence de replay, 1..300 Hz), `clock`, `stereo`, `ref_hz`, `loop` |
| Position | `pos_t` : `pat`, `height` (lignes jouées), `transpose[3]`, `marker` — jusqu'à 256 |
| Pattern | `pat_t` : une piste par voie (`trk[3]`), jusqu'à 256 patterns |
| Track | `song.rows` cellules dans un **pool** de 12 288 lignes (`POOL_ROWS`) ; une piste peut être partagée par plusieurs patterns |
| Cell | `cell_t` : `note`, `ins`, `fx[4]` (type + valeur 12 bits) |
| Expressions | `tab_t` : 31 tables d'arpèges (`song.arp`) et 15 tables de pitch (`song.pit`) |
| Instrument | `ins_t` = `InstrumentYM`, 64 par morceau (0 = vide réservé, 63 utilisables) |

Notes : 1..128 (la note AT3 *n* est la cellule *n+1* ; A-4 = cellule 58 = 440 Hz), `NOTE_RST` (0xFE) arrête le
son. Instrument 0 = instrument vide d'AT3 ; `INS_NONE` (0xFF) = la cellule ne nomme pas d'instrument.

### 4.1 Instrument (`InstrumentYM`)

Quatre enveloppes logicielles indépendantes (`env_t` : `len` ≤ 48, `loop`, `speed`, valeurs `int16`) :
**volume** (0..15), **pitch** (unités de période, positif = plus aigu), **arpège** (demi-tons, −64..63),
**bruit** (0 = pas de bruit, 1..31 = R6) ; plus l'enveloppe matérielle (`useHardwareEnvelope`,
`hwEnvelopeShape`, `hwEnvelopePeriod`), le **lien** (`LINK_NOSOFT`, `SOFT`, `HARD`, `SOFT_TO_HARD`,
`HARD_TO_SOFT`, `SOFT_AND_HARD` : `PsgInstrumentCellLink` d'AT3), `hwRatio`, `retrig`, `hwArp`, `hwPitch` et
une `speed` globale. `ins_cell()` assemble, à chaque tick, les valeurs des quatre enveloppes selon le lien en
une cellule d'instrument à la AT3 ; le joueur la joue et `at3_compat.c` la déroule pour l'export `.aks`.

La structure demandée dans le cahier des charges est conservée (`name[32]`, `volumeEnv`, `pitchEnv`,
`arpEnv`, `noiseEnv`, `useHardwareEnvelope`, `hwEnvelopeShape`, `hwEnvelopePeriod`) et complétée de ce que les
cellules d'instrument AT3 portent en plus.

### 4.2 Effets

Les seize effets d'AT3 (mêmes lettres) et une extension :

| Lettre | Effet | Valeur |
|---|---|---|
| `a` | table d'arpèges | xx (0 = aucune) |
| `b` | arpège de 3 notes | xy |
| `c` | arpège de 4 notes | xyz |
| `d` / `u` | glissando de période vers le grave / l'aigu | xxx (8.8 par tick) |
| `f` / `e` | idem, 16 fois plus vite | xxx |
| `g` | glissé vers la note suivante | xxx |
| `i` / `o` | volume : montée / descente | xxx (8.8 par tick) |
| `p` | table de pitch | xx |
| `s` / `w` / `x` | force la vitesse des enveloppes de l'instrument / de l'arpège / de la table de pitch | xx |
| `v` | volume de la piste | x |
| `r` | reset : volume 15−x, glissés, arpèges et pitch coupés | x |
| `T` | **extension** : ticks par ligne à partir d'ici (la piste de vitesse d'AT3) | xx |

Sur la machine : 4 emplacements d'effets par cellule (`FX_SLOTS`), un seul affiché à la fois (bouton FX).

## 5. Le joueur : `trk/player.c`

- Tourne **dans l'interruption audio** (`player_render`, blocs de 256 trames). La boucle principale ne touche pas
  à l'état : elle poste des commandes (`player_post` : PLAY, STOP, JAM_ON/OFF, MUTE, RESET, INS) dans un anneau et
  lit `player_t` pour l'écran. `player.lock` protège les opérations qui déplacent des données.
- Un **tick** (fréquence de replay du morceau, 50 Hz sur CPC) lit la ligne tous les `speed` ticks, applique les
  effets, avance les enveloppes d'instrument, construit R0..R13 (`ymstate`) et les pousse à la puce. La
  longueur du tick est en Q16 (`tick_len`), sans division 64 bits.
- Chaque voie suit `ChannelPlayer` d'AT3 : mêmes états, même ordre de travail, même arithmétique (virgule fixe
  8.8 pour les glissés, glissé, tables, périodes des instruments).
- **Une seule enveloppe matérielle pour toute la puce** (comme le matériel) : la dernière voie qui en demande une
  gagne. R13 n'est écrit que sur retrig ou changement de forme.
- **Simplifications par rapport à AT3** (documentées dans `AT3-MAPPING.md`) : pas de contexte d'effets quand on
  démarre au milieu du morceau, pas de `CellEffectsChecker`, R6 et R11..R13 « tenus ».
- **Jeu en direct** (touches) : la touche tenue la plus récente joue sur la voie courante (ALGORITHM), avec
  l'instrument choisi (PRESET) et les mêmes enveloppes que dans le morceau.
- **Filet de sécurité** (hérité de FM1-TRAX) : échantillons écrêtés à `PLAYER_CLIP` ; un bloc dont le niveau
  dépasse `PLAYER_GUARD` est jeté et le joueur et la puce sont remis à zéro (`player_guard_trips`). Les tests le
  déclenchent à dessein et vérifient qu'il ne se déclenche jamais sur un vrai morceau.

## 6. Interface

Cadre de FM1-TRAX conservé : 6 thèmes, en-tête 24 px, lignes de 12 px, rendu en 3 bandes, scanlines CRT, volets,
lumières des boutons, saisie par touches / encodeurs / MIDI. Les vues sont nouvelles :

| Vue | Fichier | Contenu |
|---|---|---|
| PATTERN | `ui_pat.c` | `ROW \| A \| B \| C` : note, instrument, effets ; blocs, copier/coller, annuler/rétablir |
| MIXER | `ui_mix.c` | une bande par voie (note, instrument, drapeaux tonalité / bruit / enveloppe, niveau avec pic), le bruit, la forme de l'enveloppe matérielle avec sa phase, les registres R0..R13, les trois oscilloscopes et les quatre dernières secondes en piano roll |
| ORDERS | `ui_ord.c` | positions : pattern, hauteur, transpositions, marqueurs, boucle, longueur |
| SONG | `ui_views.c` | titre, auteur, lignes, vitesse, tempo, horloge, stéréo, `EXPORT YM6` |
| INSTRUMENT | `ui_ins.c` | 5 pages : volume, pitch, arpège, bruit, enveloppe matérielle (graphe de la forme) |
| LIBRARY, SONGS, SETUP | `ui_views.c` | bibliothèque (usine / utilisateur), 256 emplacements, réglages |

`ui_nav.c` : navigation entre vues, transport, annulation. Le détail des commandes est dans le guide utilisateur.

## 7. Stockage et lien

- **Morceau en flash** : `FCS1` + blocs LZ4 de 4096 octets au plus d'un flux `FM1C`. **Bibliothèque** : `FCL1`,
  8 banques de 16 instruments. **Réglages** : A/B (`SET_FORMAT` 2).
- **Flux `FM1C`** (`song_write` / `song_read`) : magie, version 1, titre/auteur/commentaire, paramètres,
  instruments non vides, tables, positions, patterns, puis chaque piste utilisée (lignes vides sautées : un octet
  pour 1..128 lignes vides, un masque, la note, l'instrument, les effets non nuls ; fin de piste `0x40`). Le
  lecteur valide tout : un fichier abîmé donne un morceau neuf, jamais un dépassement de tampon (fuzzé).
- **Lien SysEx** (`link.c`, `F0 7D 46 44 cmd … F7`, protocole 2) : HELLO, LIST, READ (avec CRC), WRITE, DATA,
  DELETE, **EXPORT**. Objets : emplacements 0..255, 256 = morceau en mémoire, **257 = fichier YM6**,
  512+n = banque de bibliothèque. Les octets sont empaquetés sur 7 bits.

## 8. Export YM6 : `trk/ym6.c`

L'appareil n'a ni système de fichiers ni RAM pour un fichier de ~50 Ko : l'export est un **flux** (`ym6_sink_fn`).
Le morceau est rejoué virtuellement (`player_step`, sans audio, déterministe) : une passe pour compter les trames
et trouver la trame de boucle, puis une passe par registre (R0..R13 ; R14 et R15 valent 0), car la disposition
**entrelacée** d'AT3 est « registre après registre ». Mémoire utilisée : un tampon de 256 octets et quelques
compteurs (ou plusieurs registres par passe si l'appelant fournit un tampon de travail).

- Fichier : `YM6!` `LeOnArD!`, nombre de trames, attributs (bit 0 = entrelacé), 0 digidrum, horloge maître,
  fréquence de replay, trame de boucle, 0 donnée additionnelle, titre / auteur / commentaire, trames de 16 octets,
  `End!`. Tout en gros-boutiste. R13 = `0xFF` dans une trame qui ne l'écrit pas.
- Rejoue le morceau une fois du début à la fin (comme l'export d'AT3) ; la trame de boucle est la première visite
  de la ligne 0 de la position de boucle ; `extra_loops` rejoue la partie bouclée.
- Sur l'appareil, le résultat est écrit en flash (objet 257) puis lu par l'ordinateur via le lien
  (`tools/fm1cpc_link.py export`) ;
  l'export bloque la boucle principale quelques secondes (chien de garde nourri, progression à l'écran).
  Sur ordinateur : `host/fm1cpc_tool`, ou la façade C++ `fm1cpc::ExportYM6(const Song&, const char*)`.

## 9. Pont vers Arkos Tracker 3

AT3 n'a **pas d'importeur de morceaux YM** (il ne lit les YM que dans son « Streamed Music Analyzer », une voie
vers un instrument). La route fidèle est `.aks` : `trk/at3_compat.c` (modèle AT3 vu depuis `song_t`, rapport de
pertes) et `tools/fm1c2aks.py` (écrit l'`.aks`). Voir [AT3-MAPPING.md](AT3-MAPPING.md).

## 10. Web

`web/` : émulateur (le module WebAssembly `fm1cpc.wasm` sur un dessin de la face avant du FM-1) et installateur
(WebMIDI). L'éditeur de bureau de FM1-TRAX n'est pas repris : il dépendait du moteur YM2612 et de l'import VGM.

## 11. Étapes

Voir [ARCHITECTURE-ANALYSIS.md](ARCHITECTURE-ANALYSIS.md) §7 pour les phases de migration. État :
cœur (YM2149, modèle, joueur, YM6, AT3), application (vues, lien), outils, tests, documentation : faits et testés
sur l'hôte. **Reste à faire** : compiler l'image pour l'appareil avec la chaîne JieLi (budget du `.pool`,
`song_t` ~150 Ko), l'essayer sur un vrai FM-1, ouvrir l'`.aks` dans Arkos Tracker 3 et comparer à l'oreille.
