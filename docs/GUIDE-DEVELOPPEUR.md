# FM1-CPC-Tracker — guide développeur

Ce guide explique comment le firmware est organisé, comment le modifier sans le casser et comment le
tester. Il complète trois documents :

- [`ARCHITECTURE-ANALYSIS.md`](ARCHITECTURE-ANALYSIS.md) : l'analyse FM1-TRAX / Arkos Tracker 3, la stratégie de
  fusion, les **diagrammes de classes** (§5), la **liste des fichiers** (§6), les **phases de migration** (§7) et
  les risques (§8) ;
- [`DESIGN.md`](DESIGN.md) : la conception du firmware tel que construit ;
- [`AT3-MAPPING.md`](AT3-MAPPING.md) : la correspondance concept par concept avec Arkos Tracker 3.

Les en-têtes `firmware/src/trk/*.h` sont la référence des API : leurs commentaires décrivent les invariants.

---

## 1. Vue d'ensemble

```mermaid
flowchart LR
    UI["UI (firmware/src/app/ui*.c)"] -- "édite" --> SONG["song_t (trk/song.h)"]
    UI -- "player_post()" --> PL["player (trk/player.c)"]
    SONG --> PL
    PL -- "R0..R13" --> ST["ymstate_t (trk/ymstate.c)"]
    ST -- "ymstate_commit" --> CHIP["ym_t (dsp/ym2149.c)"]
    CHIP -- "player_render()" --> DMA["DMA audio / WAV"]
    ST -- "ymstate_frame" --> YM6["ym6_export (trk/ym6.c)"]
    SONG --> AT3["at3_compat (trk/at3_compat.c)"]
    AT3 -.-> AKS["tools/fm1c2aks.py → .aks"]
    YM6 --> FILE[".ym (YM6)"]
```

Principe de la « coque FM1-TRAX, noyau Arkos » : la plateforme (écran, encodeurs, boutons, stockage, USB-MIDI,
mise à jour) est celle de FM1-TRAX ; la puce, le modèle de morceau, le lecteur et les vues sont nouveaux, et le
lecteur reprend le `ChannelPlayer` d'Arkos Tracker 3. **Une seule source de vérité** : le lecteur construit les
registres R0–R13 dans `ymstate_t` ; la puce émulée et l'export YM6 lisent ces mêmes trames. Ce que l'on entend
et ce que le fichier contient ne peuvent donc pas diverger.

## 2. Carte des fichiers

| Dossier | Contenu |
|---|---|
| `firmware/src/dsp/ym2149.{c,h}` | puce YM2149 émulée (entiers seulement) |
| `firmware/src/trk/ins.{c,h}` | instrument `ins_t` (`InstrumentYM`), enveloppes, liens |
| `firmware/src/trk/song.{c,h}` | `song_t`, positions, patterns, pistes, effets, flux **FM1C** |
| `firmware/src/trk/ymstate.{c,h}` | `ymstate_t` : registres R0–R13 (`YM2149State`) |
| `firmware/src/trk/player.{c,h}` | lecteur (ChannelPlayer d'AT3 en C), commandes, rendu audio |
| `firmware/src/trk/presets_ym.{c,h}` | instruments et tables d'usine |
| `firmware/src/trk/demo_song.{c,h}` | morceau d'exemple NEON CPC |
| `firmware/src/trk/ym6.{c,h}` | export YM6 en flux |
| `firmware/src/trk/at3_compat.{c,h}` | « que contiendrait AT3 ici ? » (hôte seulement) |
| `firmware/src/trk/fm1cpc.{hpp,cpp}` | façade C++17 `YM2149State`, `Song`, `ExportYM6` (hôte seulement) |
| `firmware/src/app/` | plateforme et interface : `panel.c`, `plat_fm1.c`, `plat_store.c`, `settings.c`, `ui*.c`, `link.c`, `main_fm1.c` |
| `firmware/src/*.c` | pilotes FM-1 conservés : `lcd.c`, `gfx.c`, `usb.c`, `storage.c`, `lz4.c`, `ota.c`, `midi_uart.c`, `libc.c` |
| `host/` | simulateur (`drive_host.c`), module web (`drive_web.c`), `fm1cpc_tool.c`, scripts `build_*.sh` |
| `tools/` | `build.py` (paquet appareil), `ym6tool.py`, `fm1c2aks.py`, `fm1cpc_link.py` (client de la liaison USB-MIDI), installateur, secours |
| `tests/` | tests unitaires (`tests/host/`), scénarios (`tests/scenarios/*.fd`), tests Python/Node, `run_tests.sh` |
| `web/` | page émulateur + installateur (`fm1cpc.wasm`) |
| `assets/songs/` | NEON CPC en `.fm1c`, `.ym`, `.aks` |

Pour l'appareil, `main.c` inclut en *unity build* `panel.c`, `plat_fm1.c`, `settings.c`, `ui.c` (qui inclut les
`ui_*.c`), `link.c` et `main_fm1.c`. `dsp/ym2149.c` et `trk/{ins,song,ymstate,player,presets_ym,demo_song,ym6}.c`
sont des unités séparées en `-O2`. `at3_compat.c` et `fm1cpc.*` ne sont **pas** dans l'image.

## 3. Le modèle (`trk/song.h`, `trk/ins.h`)

Limites : `MAX_ORD` 256 positions, `MAX_PAT` 256 patterns, `MAX_TRK` 768 pistes, `MAX_ROWS` 128 lignes (64 par
défaut), `POOL_ROWS` 12 288 lignes de cellules, `NARP` 32 tables d'arpège (31 utilisables), `NPIT` 16 tables de
pitch (15 utilisables), `MAX_INS` 64 instruments (0 = vide), `MACRO_LEN` 48 valeurs par enveloppe, `FX_SLOTS` 4.

```
song_t
 ├─ title/author/comment, rows, speed, tempo (Hz), clock (CLK_*), stereo, ref_hz, hl[2], nord, loop
 ├─ ord[MAX_ORD]  : pos_t { pat, height, transpose[3], marker }
 ├─ pat[MAX_PAT]  : pat_t { trk[3] }              → index dans trk[]
 ├─ trk[MAX_TRK]  : première ligne dans pool[] (TRK_NONE = vide)
 ├─ arp[NARP], pit[NPIT] : tab_t { name, env_t }
 ├─ ins[MAX_INS]  : ins_t
 └─ pool[POOL_ROWS] : cell_t { note, ins, fx[4] }
```

Cela suit Arkos Tracker : **piste** (track) séparée du **pattern** qui la référence (deux patterns peuvent partager
une piste), **position** avec hauteur et transposition, **tables d'expression** partagées (arpèges, pitchs).

- **Cellule** : `note` 0 = aucune, n+1 pour la note AT3 n, `NOTE_RST` 0xFE ; `ins` `INS_NONE` 0xFF = « garde l'instrument ».
  `A-4` = cellule 58 = 440 Hz.
- **Effet** (`uint16_t`) : `fx_make(type, valeur)`, `fx_type`, `fx_value`. Les types 1 à 15 sont codés
  `type << 12 | valeur (12 bits)` ; les types suivants (`FX_RESET`, `FX_SPEED`) en `0x0800 | n << 8 | valeur (8 bits)`,
  pour que 0 reste « pas d'effet ». Il reste de la place pour les types 18 à 23.
- **Instrument** : `ins_t` = `InstrumentYM` de la demande (quatre `env_t` : volume, pitch, arpège, bruit ; `useHardwareEnvelope`,
  `hwEnvelopeShape`, `hwEnvelopePeriod`) plus `mode` (`LINK_*`), `hwRatio`, `retrig`, `hwArp`, `hwPitch` et `speed`.
  Une enveloppe a une longueur, un point de bouclage (`MACRO_NONE` = aucun) et une vitesse (une valeur dure
  `speed + 1` ticks). `ins_cell()` déplie un instrument en la « cellule » du tick courant : c'est la même fonction
  qui sert au lecteur et au pont AT3.
- **Formes de l'enveloppe matérielle** : les 16 valeurs de R13 sont acceptées ; 0–3 agissent comme 9 et 4–7 comme 15
  (`ins_hw_shape`). Une seule enveloppe matérielle existe pour toute la puce : la dernière voie qui la demande gagne.
- **Flux « FM1C »** (`song_write` / `song_read`) : en-tête `FM1C` + version (`SONG_FORMAT`, 1), petit-boutien ;
  chaînes, paramètres, instruments non vides, tables, positions, patterns, puis les pistes utilisées. Les lignes
  vides sont sautées par séries, chaque ligne a un octet de masque, la piste se termine par `0x40`.
  `song_read` rejette un flux abîmé et laisse un morceau neuf. `tools/fm1c2aks.py` relit ce flux : à modifier avec
  le C.

## 4. Puce, registres et lecteur

### 4.1 `dsp/ym2149.c`

Émulation à l'entier : la puce avance à `horloge / 8`, filtre « boîte » exact vers le taux de sortie, DAC
logarithmique à 32 niveaux (pas de 1,5 dB), LFSR de bruit sur 17 bits, 16 formes d'enveloppe, passe-bas
optionnel d'environ 9 kHz avec blocage du continu. Le code chaud est placé en RAM (`dsp_hot.h`). API :
`ym_reset`, `ym_write(reg, val)`, `ym_render`, `ym_set_stereo`, `ym_set_filter`, `ym_mute`, `q16_div`.

### 4.2 `trk/ymstate.c` — `YM2149State`

Tampon de registres R0–R13 comme en aurait un lecteur CPC/ST/ZX : `ymstate_tone`, `_noise`, `_mix`, `_volume`
(16 = enveloppe matérielle), `_env_period`, `_env_shape(shape, retrig)`. Écrire R13 relance l'enveloppe : une trame
indique donc si R13 a été écrit, et `ymstate_frame` y met `0xFF` sinon (convention des fichiers YM).
`ymstate_commit` ne pousse à la puce que les registres modifiés. La façade C++ `fm1cpc::YM2149State` en fait
une classe (liste de trames incluse).

### 4.3 `trk/player.c`

Les noms de l'état (`cs_t`) reprennent ceux de `ChannelPlayer.cpp` d'AT3 : mêmes glissandos en 8.8, glide,
tables d'arpège/pitch, ordre des opérations. `tick()` lit la ligne si besoin (`read_row`), passe les effets
(`apply_fx`), calcule l'instrument (`instrument_frame` → `ins_cell`), construit les registres
(`build_registers`) et les commit.

**Fils d'exécution** : `player_render()` tourne dans l'interruption audio et possède la puce et l'état de lecture.
La boucle principale lui parle par `player_post(PC_PLAY / PC_STOP / PC_JAM_ON / PC_JAM_OFF / PC_MUTE / PC_RESET / PC_INS)`
(anneau de commandes) et lit `player.*` pour l'écran. Elle modifie les cellules directement (une cellule n'est
lue qu'une fois par ligne) ; tout ce qui déplace patterns ou instruments prend `player.lock`. Un garde-fou
écrête à `PLAYER_CLIP` et réinitialise le lecteur si un niveau dépasse `PLAYER_GUARD`.

Pour les exports et les tests : `player_run_commands()` puis `player_step()` avancent d'un tick **sans audio**,
de façon déterministe. `player.frame_hook` reçoit les 16 registres de chaque tick et `player.row_hook` chaque
nouvelle ligne.

Différences connues avec AT3 (voir `AT3-MAPPING.md`) : pas de contexte d'effets en démarrant au milieu du
morceau, pas de `CellEffectsChecker`, R6 et R11–R13 conservés d'un tick à l'autre.

## 5. Export YM6 (`trk/ym6.{c,h}`)

```c
int ym6_export(ym6_sink_fn sink, void *ctx, const ym6_opts_t *opts, ym6_info_t *info);
int ym6_measure(const ym6_opts_t *opts, ym6_info_t *info);   /* trames, bouclage et taille, sans écrire */
```

Le fichier est produit **en flux** (pas de système de fichiers ni de RAM à gaspiller sur l'appareil) : l'en-tête
contient le nombre de trames et la trame de bouclage, et le format entrelacé est « registre après registre ». Le
morceau est donc **rejoué** (`player_step`) une fois pour compter, puis une fois par registre R0–R13 (ou une fois
pour autant de registres que le tampon `work` en tient). Mémoire : un tampon de 256 octets et quelques compteurs.

- en-tête `"YM6!"` `"LeOnArD!"`, nombre de trames, attributs (bit 0 : entrelacé), 0 digidrum, horloge maître, fréquence de
  lecture, trame de bouclage, trois chaînes NT, trames de 16 octets, `"End!"` ; tout est **gros-boutien** ;
- la trame de bouclage est la **première visite** de la ligne 0 de la position de bouclage ; `extra_loops` rejoue la
  partie bouclée ;
- erreurs : `YM6_E_ARG`, `_SINK`, `_TOO_LONG` (plus de `max_frames`, 1 000 000 par défaut), `_REPLAY` (le morceau ne se
  rejoue pas à l'identique : quelque chose a perturbé le lecteur), `_CANCEL` ;
- l'export utilise le lecteur et `song` globaux : il n'est **pas réentrant**, et rien d'autre ne doit jouer ni
  éditer pendant ce temps. Il laisse le lecteur arrêté et le morceau intact ;
- sur l'appareil, le fichier va dans l'objet flash `OBJ_YM6`, que l'hôte relit par la liaison (objet 257). La boucle
  principale est bloquée quelques secondes.

**API demandée** : la façade C++ (hôte) fournit `bool fm1cpc::ExportYM6(const Song&, const char* filename, const YM6Options& = {}, YM6Result* = nullptr)`,
plus deux surcharges qui renvoient un `std::vector<uint8_t>`. Elle sérialise les appels entre eux (le noyau C
joue par état global). L'équivalent C est `ym6_export` avec un `ym6_sink_fn` de fichier, comme dans
`host/fm1cpc_tool.c`.

Le test indépendant est `tools/ym6tool.py`, **écrit à partir de la description du format** (Leonard/Oxygene), pas du
code du firmware : `validate [--strict]`, `info`, `dump`, `wav`.

## 6. Pont Arkos Tracker 3 (`trk/at3_compat.{c,h}`, `tools/fm1c2aks.py`)

`at3_compat` ne copie rien : chaque accesseur calcule ce qu'AT3 contiendrait à partir de `song_t`.
Un convertisseur n'a qu'à écrire ce que renvoient :

```c
at3_song(), at3_ins_count/at3_ins_info/at3_psg_instrument_cell,
at3_expression_count/_info/_value, at3_cell, at3_track_used, at3_speed,
at3_position, at3_pattern, at3_report
```

Un instrument d'ici (quatre enveloppes indépendantes) est **déplié** en cellules PSG d'AT3 ; les vitesses vivent
dans l'effet `T` ici et dans une piste de vitesse chez AT3 ; `RST` est une note chez AT3. Ce qui ne passe pas 1:1
est compté par `at3_report()` (13 catégories `AT3_L_*`) et affiché par le convertisseur.

`tools/fm1c2aks.py` refait la même conversion en Python, règle pour règle ; `tests/at3_aks_test.py` vérifie son
résultat avec un lecteur indépendant et le compare au pont C. **Aucun de ces tests n'est AT3** : le `.aks` n'a pas été
ouvert dans AT3 (voir `AT3-MAPPING.md` §0 et §11). Il n'existe pas d'importeur YM dans AT3 : le YM6 est un format
d'échange, le `.aks` est la voie vers l'édition.

## 7. Liaison USB-MIDI (`app/link.c`)

SysEx : `F0 7D 46 44 cmd … F7` (7D : identifiant « non commercial », `46 44` = « FD »). Les nombres passent
7 bits par octet (poids faible d'abord) ; les octets sont empaquetés 8 en 7. Réponse : `cmd | 0x40`, puis un état.
Le protocole est en version 2.

| Objet (2 octets) | Contenu |
|---|---|
| 0..255 | emplacement de morceau |
| 256 | morceau en mémoire |
| 257 | export YM6 (lecture seule ; `DELETE` autorisé) |
| 512 + n | banque n (0..7) de la bibliothèque |

| Cmd | Rôle |
|---|---|
| 01 HELLO | protocole, format de morceau, emplacements, ko libres, version |
| 02 LIST | titres des emplacements |
| 03 READ | octets d'un objet par blocs de `LK_CHUNK` (512), avec CRC-16/CCITT (poly 1021, init FFFF) |
| 04 WRITE / 05 DATA | écriture d'un objet ; le morceau est chargé une fois le lecteur arrêté |
| 06 DELETE | efface un objet |
| 08 EXPORT | rend le morceau en YM6 dans un objet de travail, puis `READ 257` le lit |

États : 0 fait, 1 requête invalide ou emplacement vide, 2 pas un morceau, 3 pas de place, 4 erreur flash, 5 occupé
(ou lecteur en marche : réessayer), 6 l'export a échoué. Rien n'est gardé en RAM : un `READ` rejoue le flux jusqu'au
décalage demandé, un `WRITE` va directement dans un objet de travail du magasin.

**Côté ordinateur : `tools/fm1cpc_link.py`.** Client en Python (`mido` + `python-rtmidi` pour un appareil ; il réutilise
`PORT_RE` et `pair_output` de `fm1_install.py` pour trouver le port) : `info`, `list`, `get`, `put`, `delete`, `export`.
La classe `Link` ne connaît qu'un transport (`send(paquet)`, `read(délai)`, `close()`) ; `SimLink` en est un
qui parle au simulateur. Détails du protocole que le client suit :

- un `EXPORT` dont l'état est 5 (lecteur en marche, que le firmware arrête) se redemande, jusqu'à 20 fois ; un
  `DATA` sans réponse est renvoyé (le firmware répond de nouveau à un envoi déjà reçu, voir `b == lk.have` dans
  `link.c`) ;
- la réponse `47` (morceau chargé) arrive **seule**, après la réponse `45` du dernier `DATA`, une fois le lecteur
  arrêté : le client l'attend et la range à part (`Link.late`) ;
- chaque bloc de `READ` est vérifié par son CRC avant d'être gardé ;
- `EXPORT` bloque la boucle principale quelques secondes : le délai de réponse est de 90 s.

**Test sans appareil** : la commande `serve` de `host/drive_host.c` met la vraie `link.c` sur stdin/stdout (une ligne
d'octets hexadécimaux par requête, une ligne `M …` par message envoyé, un `.` en fin de lot ; `wait MS` laisse tourner
l'appareil, `quit` termine). `tests/link_test.py` l'utilise : codec, HELLO/LIST, morceau vers la mémoire et vers un
emplacement et retour identique, objet YM6 en lecture seule, export relu **octet pour octet identique** au fichier
écrit directement par l'exportateur, recherche du port avec un faux système MIDI.

Stockage : un emplacement est `FCS1` + blocs LZ4 ≤ 4096 octets ; la bibliothèque `FCL1` ; réglages `SET_FORMAT` 2.

## 8. Interface (`app/ui*.c`)

`ui.c` possède l'état commun (`ui`), le dessin des primitives et l'entrée ; il inclut les vues dans cet ordre :
`ui_pat.c` (PATTERN), `ui_mix.c` (MIXER), `ui_views.c` (LIBRARY, SONGS, SETUP, intro), `ui_ord.c` (ORDERS, SONG),
`ui_ins.c` (INSTRUMENT), `ui_nav.c` (répartiteur : `*_input()` / `*_draw()` par vue). L'écran est écrit par bandes de 80
lignes : une vue dessine seulement ce que `band_has(y, h)` retient.

Règles à respecter : pas d'allocation, pas de `libc` (voir §10), un message court par action (`ui_say`), une confirmation
(`confirm`) pour toute suppression, et les gestes sont des **appuis** (tap), des **maintiens** (`hold_once`) ou un
bouton tenu pendant qu'un encodeur tourne.

## 9. Construire et tester

```
CC=clang sh tests/run_tests.sh          # toute la suite (sous Linux ou WSL)
sh host/build_host.sh                   # build/host/drive_host (l'application entière sur l'hôte)
sh host/build_tool.sh                   # build/host/fm1cpc_tool
sh host/build_web.sh                    # web/fm1cpc.wasm (clang + wasm-ld, sans libc)
build/host/drive_host tests/scenarios/export.fd build/scenarios/export
```

`run_tests.sh` construit chaque test à partir des sources du firmware, en clair puis sous AddressSanitizer + UBSan :

| Bloc | Vérifie |
|---|---|
| `ym`, `song`, `player`, `demo` | puce, modèle, lecteur (contre ChannelPlayer d'AT3), morceau d'exemple |
| `ym6`, `ym6-files` | export, puis lecture des fichiers par `ym6tool.py` (`tests/ym6_check.sh`) |
| `fm1cpc-cpp` | façade C++ (`YM2149State`, `ExportYM6`) |
| `example-song` | `assets/songs/neon_cpc.{fm1c,ym,aks}` = ce que donnent les sources (`cmp`) |
| `at3`, `at3-aks` | pont AT3 (C) et convertisseur Python |
| `link-client` | `tools/fm1cpc_link.py` contre la vraie `link.c` dans le simulateur (`tests/link_test.py`) |
| `storage`, `lz4`, `battery`, `installer`, `rescue` | magasin flash, compression, batterie, installateur, secours |
| `scenario-*`, `ui-fuzz` | l'application entière dans le simulateur, avec captures d'écran et audio |
| `web-install`, `web-build`, `web-wasm` | pages web sous Node, module WebAssembly |
| `fmhub` | fiche The Firmware Hub |

Un scénario (`.fd`) pilote le simulateur : `wait`, `tap`, `hold`, `turn`, `spin`, `key`, `expect`, `expectstr`, `shot`,
`export_ym6`, `linkexport`, `linkcopy`, `sysex`, `serve`… La liste complète est en tête de `host/drive_host.c` ; les captures
et les `.wav` vont dans `build/scenarios/<nom>/`.

**Régénérer le morceau d'exemple** après un changement du modèle ou du lecteur :

```
build/host/fm1cpc_tool demo assets/songs/neon_cpc.fm1c
build/host/fm1cpc_tool ym assets/songs/neon_cpc.fm1c assets/songs/neon_cpc.ym
python3 tools/fm1c2aks.py assets/songs/neon_cpc.fm1c assets/songs/neon_cpc.aks --strict -q
```

Drapeaux de l'hôte : `-std=c99 -O2 -g -Wall -Wextra -Wshadow -Wconversion -ffp-contract=off -DOM_HOST -Ifirmware/src`.
`-ffp-contract=off` : le FM-1 n'a pas de multiplication-addition fusionnée, l'hôte doit calculer les mêmes échantillons.
Chaque programme qui lie le noyau définit `song_t song;`.

Le paquet pour l'appareil (`./build.sh`, `tools/build.py`) demande la chaîne JieLi et le SDK AC79 : voir `BUILDING.md`.

## 10. Contraintes de l'appareil

- **C seulement**, clang 4.0.1 `pi32v2`, FPU simple précision. **Pas de `libc` ni de `libm`** (`libc.c` fournit le
  strict nécessaire) : pas de `printf`, pas de `malloc`, pas de `pow`. Les constantes sont des tables (voir
  `ROOT12` dans `song.c`).
- **Pas de division 64 bits** : utiliser `q16_div` (ou revoir l'arithmétique).
- **Mémoire** : `song_t` fait environ 150 Ko et vit dans la section `.pool` (344 Ko). C'est le point d'attention
  principal ; si vous ajoutez des champs, vérifiez la place avant tout. La compilation JieLi sous WSL vérifie
  les budgets : pool total 291 024 / 344 064 octets, `.data` + `.bss` 32 788 / 98 304 octets.
- **Code audio en RAM** : les petits helpers de `ym_render` utilisent `DSP_INLINE` (`env_advance`,
  `update_amp`, `chip_step`). Sinon le compilateur peut laisser une fonction en flash XIP et produire une
  relocation `R_PI32V2_LONG_JUMP_23M2` hors de portée. Validez ce chemin avec la compilation appareil,
  pas seulement les tests hôte.
- **Temps réel** : tout ce qui est appelé depuis `player_render` doit être borné (pas de boucle dépendant des
  données de l'utilisateur sans limite, pas d'attente). La garde `PLAYER_GUARD` n'est qu'un filet.
- **Flash** : toute écriture passe par `storage.c` ; une écriture interrompue ne doit jamais laisser un morceau à
  moitié valide (somme de contrôle, objet de travail puis bascule).

## 11. Recettes

### Ajouter un effet

1. `trk/song.h` : une valeur dans l'`enum` avant `FX_NTYPES` (**à la fin**, pour ne pas renuméroter les morceaux
   enregistrés) ; au-delà de `FX_SPEED` la valeur tient sur 8 bits (types 18..23 au plus).
2. `trk/song.c` : une ligne dans `FX_INFO` (lettre, nombre de chiffres, nom, nom court).
3. `trk/player.c` : le cas dans `apply_fx` (et `reset_effects` s'il garde un état).
4. `trk/at3_compat.c` (`at3_effect_name` et la conversion des valeurs) et `tools/fm1c2aks.py` (même règle) : l'effet
   AT3 correspondant, ou une perte comptée dans `at3_report`.
5. Tests : `tests/host/player_test.c`, `tests/host/at3_test.c`, `tests/at3_aks_test.py`, et une cellule dans un
   scénario. Mettre à jour le tableau d'effets de `GUIDE-UTILISATEUR.md` et `AT3-MAPPING.md`.

### Ajouter un lien d'instrument ou un champ d'instrument

`ins.h` (`LINK_*` ou champ de `ins_t`), `ins.c` (`ins_cell`, `env_clamp`), `player.c`, `song.c` (`ins_write` / `ins_read` :
**incrémentez `SONG_FORMAT`** si le flux change, et mettez `fm1c2aks.py` à jour), `ui_ins.c` (page 5), `presets_ym.c`,
puis le pont AT3. Régénérez le morceau d'exemple.

### Ajouter une vue

Une valeur dans `V_*` et `VIEW_NAME` (`ui.c`), une paire `xxx_input()` / `xxx_draw()` dans un nouveau `ui_xxx.c`
inclus avant `ui_nav.c`, les cas du répartiteur dans `ui_nav.c`, puis un scénario `.fd`. Ajoutez la vue au
guide utilisateur.

### Ajouter un paramètre de morceau

`song_t` + `song_init`, flux (`song_write` / `song_read`, `SONG_FORMAT`), vue SONG (`SS_*` dans `ui_ord.c`), façade C++
si utile, YM6 si le paramètre change les registres, pont AT3.

### Ajouter une commande de liaison

`link.c` (commande, état d'erreur, taille de réponse ≤ 640 octets pour `usb.c`), `host/drive_host.c` (pour le
simulateur et les scénarios), `tools/fm1cpc_link.py` et `tests/link_test.py` si le côté ordinateur doit la connaître,
et le tableau du §7.

## 12. Phases de migration et état

Les phases détaillées sont dans `ARCHITECTURE-ANALYSIS.md` §7 ; en résumé :

1. **Analyse** (livrée) puis **noyau** : puce YM2149, `YM2149State`, modèle de morceau et d'instrument.
2. **Lecteur** calé sur `ChannelPlayer`, tests contre AT3.
3. **Export YM6** en flux, vérifié par un lecteur indépendant.
4. **Interface** : PATTERN, MIXER, ORDERS, SONG, INSTRUMENT (5 pages), LIBRARY, SONGS, SETUP.
5. **Pont AT3** (`at3_compat`, `fm1c2aks.py`).
6. **Plateforme** : stockage, liaison (firmware `link.c` et client `fm1cpc_link.py`), renommage, page web (l'éditeur
   web de FM1-TRAX a été retiré : la page ne contient plus que l'émulateur et l'installateur).
7. **Documentation** et morceau d'exemple.

**Vérifié** (voir `BUILDING.md`) : construction du paquet `.fwsc` avec JieLi sous WSL et budgets mémoire.
**Non vérifié** : comportement sur un vrai FM-1, ouverture du `.aks` dans AT3 et ressemblance exacte du son.
