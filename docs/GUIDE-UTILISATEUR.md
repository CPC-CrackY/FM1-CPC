# FM1-CPC-Tracker — guide utilisateur

FM1-CPC-Tracker transforme le M-VAVE FM-1 en tracker pour la puce sonore **YM2149F / AY-3-8910**
(Amstrad CPC, Atari ST, ZX Spectrum, MSX). Trois voies (A, B, C), un générateur de bruit, une enveloppe
matérielle, des enveloppes logicielles et des tables d'arpèges, comme dans Arkos Tracker 3. Un morceau
s'exporte en **YM6**.

> **État.** Le firmware est expérimental. Le logiciel (puce, éditeurs, export) est testé sur ordinateur et
> dans l'émulateur web ; le paquet appareil se compile avec JieLi sous WSL et ses budgets mémoire sont
> vérifiés, mais le firmware n'a pas été essayé sur un vrai FM-1. Gardez une copie de vos morceaux (§10) et sachez revenir au
> firmware d'origine (`INSTALL.md`, « Recovery »).

Les noms entre `[crochets]` sont ceux des boutons, touches et encodeurs de la face avant.

Vous débutez ? Le [tutoriel du premier morceau](TUTORIEL-PREMIER-MORCEAU.md) explique les notions et vous
accompagne de la création des instruments jusqu'à l'export YM6.

---

## 1. Premier démarrage

1. Branchez le FM-1 (USB ou piles). L'intro défile ; une pression sur un bouton la saute.
2. À la première mise en route, le morceau de démonstration **NEON CPC** est chargé (A mineur, 50 Hz,
   8 positions de 64 lignes). Appuyez sur `[PLAY]` : il joue. Rappuyez : il s'arrête.
3. `[PLAY]` tenu 1 s lance depuis le début ; dans la vue ORDERS il lance depuis la position du curseur.
4. `[HOME]` bascule entre la vue **PATTERN** et la vue **MIXER** (niveaux, registres, oscilloscopes).
5. Réglez le volume avec le potentiomètre `MASTER`. **Baissez-le avant de brancher un casque** : le YM2149
   est un son franc, plein de partiels aigus.

Dans l'émulateur web (`python3 -m http.server -d web 8000`, puis `http://localhost:8000/`), le premier appui sur
un bouton termine l'intro ; appuyez ensuite sur **PLAY** (touche `Espace`) : le navigateur n'active le son
qu'après un geste de l'utilisateur, et le morceau part au premier PLAY.

## 2. Les vues

| Bouton | Vue | À quoi elle sert |
|---|---|---|
| `[HOME]` | PATTERN ↔ MIXER | écrire les notes ; voir la puce en direct |
| `[SEQ]` | ORDERS ↔ SONG (appuis successifs) | ordre des patterns ; titre, timing, puce, export YM6 |
| `[EDIT]` | INSTRUMENT | éditer l'instrument courant (5 pages) |
| `[GLO]` | SONGS ↔ SETUP | 256 emplacements de morceaux ; réglages |
| `[SAVE]` | — | enregistre le morceau (maintenu dans INSTRUMENT : nom) |
| `[ARP]` | — | annuler ; rappuyer : rétablir |
| `[REC]` | — | active l'**écriture** : les touches inscrivent des notes dans le pattern |

`[REC]` ne « mémorise » rien en temps réel : il autorise seulement les touches à écrire dans la cellule sous
le curseur. Jouer sur les touches pendant la lecture n'enregistre pas ce que vous jouez.

L'encodeur `[PRESET]` choisit l'instrument courant (il est utilisé par le clavier et par les notes que
vous saisissez).

## 3. Vue PATTERN

```
ROW │ A            │ B            │ C
 00 │ A-4 01 p001  │ A-2 02 ....  │ C-3 05 ....
 01 │ --- .. ....  │ --- .. ....  │ --- .. ....
```

Le numéro de ligne est en hexadécimal. Chaque voie affiche la **note**, l'**instrument** (hexadécimal, `..` si
la cellule n'en nomme pas) et **un effet** : sa lettre suivie de trois chiffres hexadécimaux (`....` : aucun).
Le curseur est au milieu ; treize lignes sont visibles ; la ligne qui joue brille. Au-dessus des colonnes :
le numéro de piste de chaque voie (`T003*` : une étoile marque une piste partagée entre plusieurs patterns),
son niveau et sa sourdine (`M`) ou son solo (`S`). Au-dessous : les quatre effets de la cellule, l'octave du
clavier, l'instrument courant et la liste des positions.

Un pattern a 64 lignes par défaut (1 à 128, réglable dans SONG). Chaque cellule porte une note, un
instrument et **quatre effets** ; on en voit un à la fois, `[FX]` choisit lequel (1 à 4).

| Commande | Action |
|---|---|
| `[SELECT]` | ligne |
| `[ALGO]` | voie (A, B, C) |
| `[SEL]` maintenu + `[SELECT]`/`[ALGO]` | sélection d'un bloc |
| `[K1]` | note (avec un bloc sélectionné : transpose le bloc) |
| `[K2]` | instrument |
| `[K3]` | type d'effet |
| `[K4]` | valeur de l'effet |
| touches (avec `[REC]`) | écrivent la note jouée |
| `[FX]` appui | effet 1 → 4 |
| `[FX]` maintenu 1 s | rend les pistes uniques (coupe le partage) |
| `[ENV]` | note de silence `RST` ; deux fois : cellule vide ; avec un bloc : l'efface |
| `[LFO]` appui / maintenu | sourdine de la voie / solo |
| `[SEL]` appui / maintenu 1 s | copier / coller le bloc (sans bloc marqué : la piste du curseur) |
| `[OCT-]` `[OCT+]` | octave du clavier (0 à 7) |

Les notes se nomment `C-4`, `C#4`, … ; `A-4` = 440 Hz (réglable dans SONG, « REF A-4 »). `RST` est la note
de silence d'Arkos Tracker : elle coupe la voie.

### Effets

Les lettres sont celles d'Arkos Tracker 3. « xxx » = trois chiffres hexadécimaux.

| Lettre | Effet | Valeur |
|---|---|---|
| `a` | table d'arpège | `xx` : numéro (0 = aucune) |
| `b` | arpège de 3 notes | `xy` : note, +x, +y demi-tons |
| `c` | arpège de 4 notes | `xyz` : note, +x, +y, +z |
| `d` | glissando vers le grave | `xxx` : période, 8.8 par tick |
| `u` | glissando vers l'aigu | `xxx` |
| `e` | glissando rapide vers l'aigu | `xxx` (16 × plus rapide que `u`) |
| `f` | glissando rapide vers le grave | `xxx` (16 × plus rapide que `d`) |
| `g` | glide vers la note suivante | `xxx` : vitesse |
| `i` | volume : montée | `xxx` : 8.8 par tick |
| `o` | volume : descente | `xxx` |
| `p` | table de pitch | `xx` : numéro (0 = aucune) |
| `s` | vitesse des enveloppes de l'instrument | `xx` (une valeur dure `xx + 1` ticks) |
| `w` | vitesse de l'arpège | `xx` |
| `x` | vitesse de la table de pitch | `xx` |
| `v` | volume de la piste | `x` : 0 à F |
| `r` | reset : volume `15 − x`, coupe glissandos, arpèges et pitch | `x` |
| `T` | **vitesse** : ticks par ligne à partir d'ici | `xx` |

`T` est une extension propre à ce firmware (la « speed track » d'Arkos Tracker) : elle change la vitesse du
morceau en cours de route et se convertit en piste de vitesse AT3.

## 4. Vue MIXER

Une bande par voie : note et instrument, drapeaux **tonalité / bruit / enveloppe**, niveau avec pic ;
puis le bruit, la forme de l'enveloppe matérielle avec sa phase, les registres **R0 à R13** en
hexadécimal, trois oscilloscopes et les quatre dernières secondes en piano roll.

| Commande | Action |
|---|---|
| `[K1]` `[K2]` `[K3]` | sourdine A / B / C |
| `[K4]` | remet les pics à zéro |
| `[ALGO]` | voie courante |
| `[LFO]` appui / maintenu | sourdine / solo de la voie courante |
| touches | jouent la voie courante avec l'instrument courant |

## 5. Vue ORDERS (positions)

Un morceau est une liste de **positions**. Chaque position désigne un pattern (donc une piste par voie),
combien de lignes jouer, une **transposition par voie** et un repère éventuel.

Colonnes : `PAT` · `HGT` (lignes jouées) · `TA` `TB` `TC` (transposition de chaque voie) · `KA` `KB` `KC`
(numéro de la piste de chaque voie : deux patterns peuvent en partager une, comme dans Arkos Tracker).

| Commande | Action |
|---|---|
| `[SELECT]` | position |
| `[ALGO]` | colonne |
| `[K1]` | valeur de la colonne |
| `[K2]` | pattern de la position |
| `[K3]` | longueur du morceau (nombre de positions) |
| `[K4]` | point de bouclage |
| `[ENV]` | nouvelle position avec un pattern vide |
| `[LFO]` appui / maintenu | dupliquer / supprimer la position |
| `[FX]` appui / maintenu | nouveau pattern / pistes uniques |
| `[SEL]` appui / maintenu | éditer dans PATTERN / poser un repère |

La hauteur d'une position ne peut pas dépasser le nombre de lignes du morceau (réglage de la vue SONG).

## 6. Vue SONG

Une liste de réglages : **TITLE**, **AUTHOR**, **TEMPO** (fréquence de lecture en Hz, 50 sur CPC),
**SPEED** (ticks par ligne), **ROWS** (lignes par pattern), **PSG CLOCK**, **REF A-4**, **STEREO**,
**BEAT**, **BAR** (surlignage des lignes), **LOOP TO**, puis des compteurs (instruments, lignes de pool, pistes)
et l'action **EXPORT YM6**.

| Horloge (affichée) | Fréquence | Usage |
|---|---|---|
| `CPC 1MHZ` | 1 000 000 Hz | Amstrad CPC (défaut) |
| `ZX 1.77MHZ` | 1 773 400 Hz | ZX Spectrum 128 |
| `ST 2MHZ` | 2 000 000 Hz | Atari ST |
| `MSX 1.79MHZ` | 1 789 773 Hz | MSX |
| `PENTAGON` | 1 750 000 Hz | clones Pentagon |

L'horloge change les périodes calculées pour chaque note (donc le fichier YM6 : l'horloge y est écrite) ; la
hauteur entendue reste la même.

Stéréo : `ABC`, `ACB` ou `MONO` (la répartition des trois voies sur la sortie du FM-1).

| Commande | Action |
|---|---|
| `[SELECT]` | ligne |
| `[K1]` | valeur |
| `[K2]` | valeur par grands pas |
| `[ALGO]` | caractère du titre / de l'auteur |
| `[SEL]` sur `EXPORT YM6` | exporte (arrête d'abord le morceau) |

## 7. Vue INSTRUMENT

`[EDIT]` ouvre l'éditeur de l'instrument courant. Un instrument (63 utilisables, numérotés 1 à 63) a quatre
**enveloppes logicielles** et une partie **matérielle** :

| Page | Bouton | Contenu |
|---|---|---|
| 1 VOL | `[EDIT]` | volume 0 à 15, jusqu'à 48 valeurs |
| 2 PITCH | `[ENV]` | décalage de période, −2048 à 2047 |
| 3 ARP | `[LFO]` | décalage en demi-tons, −64 à 63 |
| 4 NOISE | `[FX]` | période de bruit 1 à 31 (0 = pas de bruit pendant ce pas) |
| 5 HW ENV | `[ARP]` | enveloppe matérielle YM2149 |

Dans cette vue, `[ARP]` ouvre la page 5 au lieu d'annuler. `[ALGO]` passe d'une page à l'autre. Chaque
enveloppe a sa **longueur**, son **point de bouclage** et sa **vitesse** (une valeur dure `vitesse + 1`
ticks), comme les instruments d'Arkos Tracker. Une valeur de bruit non nulle ouvre le bruit sur la voie ;
sur la page VOL, le volume décide de la vie de la note.

| Commande | Action |
|---|---|
| `[SELECT]` | pas de l'enveloppe |
| `[K1]` | valeur (avec `[SEL]` maintenu : par grands pas) |
| `[K2]` | longueur |
| `[K3]` | point de bouclage |
| `[K4]` | vitesse |
| `[ENV]` (page PITCH) / `[LFO]` (page ARP), appui | source suivante : enveloppe propre à l'instrument, puis table 1, 2, … du morceau (la page édite alors cette table, partagée) |
| ce même bouton maintenu + `[SELECT]` | choisit la table (0 = enveloppe propre) |
| ce même bouton maintenu + `[ALGO]` | parcourt les tables d'usine ; la table choisie se charge au relâchement |
| `[SAVE]` maintenu | nom de l'instrument |
| `[SEL]` appui / maintenu | bibliothèque / copier |
| `[EDIT]` maintenu | coller |
| `[FX]` maintenu | effacer (confirmer deux fois) |

Un volume **sans point de bouclage** s'éteint après sa dernière valeur : c'est l'« instrument vide » d'Arkos
Tracker, idéal pour une percussion. Avec un point de bouclage, l'instrument dure tant que la note est tenue.
Les enveloppes de pitch, d'arpège et de bruit, elles, bouclent ou restent sur leur dernière valeur. Sans
enveloppe de volume (longueur 0), le volume est 15.

### Page 5 : enveloppe matérielle

La page montre le **graphe de la forme** (0 à 15, avec le détail des bits de R13 : continue, attaque,
alterne, maintien), puis les lignes :

| Ligne | Rôle |
|---|---|
| HW ON | l'instrument utilise l'enveloppe matérielle (`useHardwareEnvelope`) |
| LINK | lien tonalité / enveloppe (voir ci-dessous) |
| RATIO | 0 à 7, rapport de période entre tonalité et enveloppe |
| SHAPE | forme R13 : 0 à 15 |
| PERIOD | période de l'enveloppe (R11/R12) |
| RETRIG | relancer l'enveloppe (écrire R13) à chaque note |
| HW ARP | demi-tons ajoutés à la note pour la période de l'enveloppe |
| HW PITCH | unités de période ajoutées à celle de l'enveloppe |
| SPEED | non nul : remplace la vitesse de toutes les enveloppes |

Sur cette page, `[SELECT]` choisit la ligne, `[K1]` change la valeur (avec `[SEL]` maintenu, ou avec `[K2]` :
par grands pas). Le graphe montre la forme de R13 telle que la puce la dessine, avec ses quatre bits
(continue, attaque, alterne, maintien) et son nom ; les lignes qui n'ont pas d'effet avec le lien choisi sont
grisées.

**Formes** (les 16 valeurs de R13 sont acceptées) :

| R13 | Forme | | R13 | Forme |
|---|---|---|---|---|
| 8 | `\\\\` descente répétée | | 12 | `////` montée répétée |
| 9 | `\___` descente, puis silence | | 13 | `/¯¯¯` montée, puis maximum |
| 10 | `\/\/` triangle (descend d'abord) | | 14 | `/\/\` triangle (monte d'abord) |
| 11 | `\¯¯¯` descente, puis maximum | | 15 | `/___` montée, puis silence |

Les formes 0 à 3 se comportent comme 9, et 4 à 7 comme 15 : c'est le comportement réel de la puce, le
firmware les normalise à l'enregistrement.

**Liens** (`LINK`, d'après les « links » des instruments PSG d'Arkos Tracker) :

| Lien | Effet |
|---|---|
| NOSOFT | ni tonalité ni enveloppe : bruit seul (percussions) ou silence |
| SOFT | tonalité seule |
| HARD | enveloppe seule (« buzz ») ; sa période suit la note |
| SOFT→HARD | tonalité, avec la période d'enveloppe déduite de celle de la tonalité (÷ 2^RATIO) |
| HARD→SOFT | enveloppe, avec la période de tonalité déduite de celle de l'enveloppe (× 2^RATIO) |
| SOFT+HARD | tonalité et enveloppe, chacune avec sa période |

Le YM2149 n'a **qu'une** enveloppe matérielle pour les trois voies : quand plusieurs voies en demandent une,
la dernière voie qui la demande l'emporte (même chose sur la vraie puce). R13 n'est écrit que lorsque
l'enveloppe est relancée (écrire R13 la redémarre, même avec la même valeur).

### Tables d'arpèges et de pitch

Un morceau a jusqu'à **31 tables d'arpèges** et **15 tables de pitch** (l'indice 0 signifie « aucune »),
utilisées par les effets `a` et `p`, ou désignées comme source d'une enveloppe d'instrument (page PITCH ou
ARP). Elles sont partagées : modifier une table modifie tout ce qui l'utilise.

Tables d'usine, copiées dans le morceau quand on les charge :

- **19 arpèges** : MAJOR, MINOR, MAJ7, MIN7, SUS4, DIM, AUG, OCTAVE, POWER, UP-DOWN, MAJ 6/4, MIN7 ASC,
  5TH+OCT, VIB-OCT, les variantes lentes (MAJOR/MINOR/UPDOWN SLOW) et les accords CPC à quatre notes
  (CPC MAJ 4, CPC MIN 4) ;
- **9 tables de pitch** : VIBRATO, SLOW VIB, DEEP VIB, FALL, RISE, DETUNE +1, DETUNE −1, DRIFT, WARBLE.

### Bibliothèque d'instruments

`[SEL]` dans INSTRUMENT ouvre la **bibliothèque** : 128 instruments utilisateur (8 banques de 16) et
**64 instruments d'usine** (leads, basses, arpèges, pincés, percussions, buzz, effets, nappes).

| Commande | Action |
|---|---|
| `[ALGO]` / `[K1]` | source : USER / usine |
| `[K2]` | banque |
| `[SELECT]` | entrée |
| `[SEL]` | charge dans l'instrument courant |
| `[EDIT]` | retour |
| touches | auditionnent (instrument 63) |
| `[SAVE]` | range l'instrument courant dans l'entrée |
| `[LFO]` maintenu | supprime l'entrée |

## 8. Vue SONGS (`[GLO]`)

256 emplacements. Les morceaux sont stockés compressés (LZ4) dans la flash, avec une somme de contrôle.

| Commande | Action |
|---|---|
| `[SELECT]` | emplacement |
| `[SEL]` | charge |
| `[ENV]` | nouveau morceau (deux fois si des modifications ne sont pas enregistrées) |
| `[FX]` | morceau de démonstration |
| `[SAVE]` | enregistre |
| `[LFO]` maintenu, deux fois | supprime l'emplacement |

## 9. SETUP (`[GLO]` encore)

Thème, lignes CRT, intro, transitions, lumières des boutons, pas d'édition, suivi de la lecture, entrée MIDI,
filtre de sortie (passe-bas d'environ 9 kHz qui adoucit la sortie), version, charge audio, batterie. Les
réglages sont enregistrés en quittant la vue.

## 10. Exporter un morceau

### 10.1 Sur le FM-1

1. Ouvrez la vue SONG : `[SEQ]` deux fois.
2. Descendez sur **EXPORT YM6** (dernière ligne) et appuyez sur `[SEL]`.
3. Le morceau est rejoué virtuellement, trame par trame, et le fichier YM6 est écrit dans l'objet
   « export » de la flash. L'appareil est occupé quelques secondes. Le message `YM6 READY` s'affiche.
4. Le FM-1 n'a pas de système de fichiers : le fichier se **lit par USB-MIDI** (objet 257 du protocole
   de liaison, `docs/GUIDE-DEVELOPPEUR.md` §7) avec `tools/fm1cpc_link.py` (il faut `pip install mido python-rtmidi`) :

```
python3 tools/fm1cpc_link.py export neon.ym      # fait rendre le morceau en cours par le FM-1, puis le lit
python3 tools/fm1cpc_link.py info                # version, place libre en flash
python3 tools/fm1cpc_link.py list                # les morceaux enregistrés (emplacements 0..255)
python3 tools/fm1cpc_link.py get 3 neon.fm1c     # un morceau (ou : mem, lib0..lib7) vers un fichier
python3 tools/fm1cpc_link.py put neon.fm1c mem   # un fichier vers le FM-1 (ou vers un emplacement 0..255)
```

   `export` n'a pas besoin de l'étape 2 : l'outil demande lui-même l'export (le morceau doit être arrêté ; l'outil
   réessaie). Chaque bloc lu est contrôlé par son CRC. Le fichier est effacé de la flash après la lecture
   (`--keep` le laisse). `--port TEXTE` choisit le port MIDI si plusieurs appareils sont branchés. L'outil a été
   testé contre le code de liaison du firmware dans le simulateur (`tests/link_test.py`) ; il n'a **pas** été essayé
   sur un vrai FM-1.

Erreurs possibles : `NO ROOM` (flash pleine), `FLASH ERROR`, `PLAYER BUSY`, `EXPORT FAILED` (morceau trop
long : limite de 1 000 000 trames).

### 10.2 Sur l'ordinateur

Les mêmes morceaux se convertissent hors de l'appareil avec le même code que le firmware :

```
sh host/build_tool.sh
build/host/fm1cpc_tool ym assets/songs/neon_cpc.fm1c neon.ym              # YM6 entrelacé (celui d'AT3)
build/host/fm1cpc_tool ym assets/songs/neon_cpc.fm1c neon_flat.ym --flat  # trame après trame
build/host/fm1cpc_tool ym assets/songs/neon_cpc.fm1c neon_x2.ym --loops 2 # joue deux fois la boucle de plus
build/host/fm1cpc_tool info assets/songs/neon_cpc.fm1c
build/host/fm1cpc_tool dump assets/songs/neon_cpc.fm1c 20                 # les 20 premières trames
```

Vérification et écoute du résultat avec l'outil indépendant :

```
python3 tools/ym6tool.py info neon.ym
python3 tools/ym6tool.py validate --strict neon.ym
python3 tools/ym6tool.py dump neon.ym --from 0 --to 16
python3 tools/ym6tool.py wav neon.ym neon.wav          # rendu logiciel simple (mono, 44,1 kHz)
```

Le fichier YM6 contient les registres R0–R13 de chaque trame (R14 et R15 à 0), le nom, l'auteur, le
commentaire, l'horloge de la puce et la fréquence de lecture du morceau, et la trame de bouclage. Il est
**non compressé** ; ST-Sound, les lecteurs Atari et Amstrad et Arkos Tracker 3 lisent ce format.

### 10.3 Vers Arkos Tracker 3

Deux voies, de nature différente :

- **YM → AT3.** AT3 n'a pas d'importeur de morceaux YM : il ne sait que *analyser* une musique échantillonnée
  (le « Streamed Music Analyzer », une voie → un instrument) et en tirer des instruments. Le YM6 est donc le
  format d'**échange sonore** (ST-Sound, lecteurs réels, rendus), pas un format d'édition pour AT3.
- **FM1C → AKS (expérimental).** Pour retrouver vos patterns, instruments et arpèges dans AT3, convertissez
  le morceau en `.aks` :

  ```
  python3 tools/fm1c2aks.py assets/songs/neon_cpc.fm1c neon.aks
  python3 tools/fm1c2aks.py song.fm1c song.aks --dump     # la vue AT3 en texte
  python3 tools/fm1c2aks.py song.fm1c song.aks --strict   # échoue si quelque chose se perd
  ```

  Les instruments sont dépliés en cellules PSG d'AT3 ; les tables deviennent arpèges et pitchs d'AT3 ; l'effet
  `T` devient une piste de vitesse. Ce qui ne passe pas 1:1 est **compté et affiché** sur la sortie d'erreur
  (13 catégories). Ce convertisseur est écrit à partir de la lecture du code d'AT3, mais **le résultat n'a pas
  été ouvert dans AT3** : ouvrez-le et lisez le rapport d'erreurs d'AT3 avant de lui faire confiance.
  Le détail des correspondances est dans `docs/AT3-MAPPING.md`.

## 11. Le morceau d'exemple

`assets/songs/neon_cpc.fm1c` est **NEON CPC** : A mineur, 50 Hz, vitesse 6, horloge CPC, 8 positions de 64
lignes (59,2 s, 2960 trames, bouclage à la trame 384). Il existe sous trois formes : le morceau
(`.fm1c`, 3453 octets), son export YM6 (`.ym`, 47 471 octets) et la conversion Arkos Tracker (`.aks`).
Ils sont **reproduits par les tests** : `fm1cpc_tool demo` régénère le `.fm1c`, le `.ym` et le `.aks` s'en
déduisent octet pour octet.

Il montre, en cinq patterns (intro, couplet, refrain, pont, fin) :

- un lead carré avec la table de pitch VIBRATO (`p01`) et un lead à vibrato (VIB LEAD) ;
- des basses carrées, puis un **buzz** à enveloppe matérielle (BUZZ BASS, lien SOFT→HARD) au refrain ;
- des accords arpégés par instrument (ARP MINOR) à l'intro ;
- une batterie bruitée (KICK, SNARE, HAT, HAT OPEN, TOM, CRASH) ;
- un BUZZ LEAD avec **glide** (`g100`) au pont ;
- la **transposition par position** (+2 sur A et B) pour la reprise du couplet et du refrain ;
- un **ralentissement** final avec l'effet `T` (`T07`, `T09`, `T0C`) et une position de 32 lignes seulement.

Lisez-le cellule par cellule dans PATTERN : c'est la meilleure introduction aux effets.

## 12. Dépannage

| Symptôme | Piste |
|---|---|
| Pas de son | `MASTER` à zéro ? voie en sourdine (`[LFO]`) ? l'instrument est-il vide (écran INSTRUMENT) ? |
| La note ne s'écrit pas | `[REC]` doit être actif (message « KEYS WRITE NOTES ») |
| Notes qui s'éteignent d'elles-mêmes | le volume de l'instrument n'a pas de point de bouclage (voir §7) |
| Buzz qui ne change pas de hauteur | LINK `HARD` : période de l'enveloppe à régler (PERIOD, HW ARP, RATIO) |
| Une voie couvre l'autre en buzz | une seule enveloppe matérielle pour toute la puce (dernière voie gagnante) |
| `NO ROOM FOR MORE ROWS` | le pool de pistes est plein (SONG, « POOL ROWS ») : videz des patterns |
| L'export échoue : `PLAYER BUSY` | arrêtez la lecture et recommencez |
| L'appareil ne démarre plus | `INSTALL.md`, « Recovery » |

Pour tout autre problème, relevez le message affiché (ligne du bas) et la vue concernée : les scénarios de
test (`tests/scenarios/*.fd`) reproduisent les manipulations décrites ici et servent de référence.
