# Mon premier morceau avec FM1-CPC-Tracker

English: [TUTORIAL-FIRST-SONG.md](TUTORIAL-FIRST-SONG.md) · Español: [TUTORIAL-PRIMERA-CANCION.md](TUTORIAL-PRIMERA-CANCION.md)

Un atelier pour découvrir le **M-VAVE FM-1**, comprendre un **tracker**, fabriquer ses sons et composer
une petite musique complète, puis l'exporter en **YM6**.

Vous n'avez besoin ni de savoir lire une partition, ni de connaître la synthèse sonore.
Comptez une à deux heures pour la première séance ; vous pouvez enregistrer et reprendre à chaque étape.

Nous allons créer **PETIT VOYAGE**, un morceau rétro d'environ **46 secondes**, avec :

- une mélodie sur la voie **A** ;
- une basse sur la voie **B** ;
- une grosse caisse et un charleston sur la voie **C** ;
- une introduction, un thème, une variation et une conclusion.

> **Important : ce tutoriel concerne FM1-CPC-Tracker, pas le firmware M-VAVE d'origine ni FM1-TRAX.**
> Le paquet du firmware se compile et ses budgets mémoire sont vérifiés, mais son fonctionnement sur un
> vrai FM-1 reste à valider. L'installation et le retour au firmware d'origine sont expliqués dans
> [INSTALL.md](../INSTALL.md). N'installez rien sans avoir lu ces précautions.

## Sommaire

1. [Prendre ses repères](#1-prendre-ses-repères)
2. [Comprendre ce qu'on va écrire](#2-comprendre-ce-quon-va-écrire)
3. [Créer et régler le morceau](#3-créer-et-régler-le-morceau)
4. [Comprendre les instruments et les enveloppes](#4-comprendre-les-instruments-et-les-enveloppes)
5. [Fabriquer nos quatre instruments](#5-fabriquer-nos-quatre-instruments)
6. [Écrire la première mesure](#6-écrire-la-première-mesure)
7. [Créer la progression musicale](#7-créer-la-progression-musicale)
8. [Préparer une variation, une introduction et une fin](#8-préparer-une-variation-une-introduction-et-une-fin)
9. [Assembler le morceau dans le séquenceur](#9-assembler-le-morceau-dans-le-séquenceur)
10. [Écouter et équilibrer](#10-écouter-et-équilibrer)
11. [Enregistrer et sauvegarder sur ordinateur](#11-enregistrer-et-sauvegarder-sur-ordinateur)
12. [Exporter en YM6](#12-exporter-en-ym6)
13. [Aller plus loin avec les arpèges et l'enveloppe matérielle](#13-aller-plus-loin-avec-les-arpèges-et-lenveloppe-matérielle)
14. [Résoudre les problèmes courants](#14-résoudre-les-problèmes-courants)

---

## 1. Prendre ses repères

### Avant de produire un son

1. Baissez le potentiomètre **MASTER**, surtout avant de brancher un casque.
2. Allumez le FM-1. Si l'introduction s'affiche, un appui sur un bouton la termine.
3. À la première utilisation, le morceau **NEON CPC** peut être chargé. Appuyez sur **PLAY** pour l'écouter,
   puis de nouveau sur **PLAY** pour l'arrêter.
4. Remontez progressivement le volume.

Les sons de puce peuvent être très aigus : un réglage modéré suffit.

### Boutons et encodeurs

Un **encodeur** est une molette qui tourne par crans. Dans ce tutoriel :

- **appuyer** signifie faire un appui bref ;
- **maintenir** signifie garder le bouton enfoncé, puis le relâcher ;
- **tourner** concerne les encodeurs, jamais un appui sur leur axe.

Selon les inscriptions de votre façade, `ALGO` peut se lire **ALGORITHM** et `PRESET`, **PRESETS**.

| Commande | Rôle principal |
|---|---|
| **HOME** | aller au PATTERN ; un autre appui affiche le MIXER |
| **SEQ** | aller à ORDERS ; un autre appui affiche SONG |
| **EDIT** | ouvrir l'éditeur de l'instrument courant |
| **GLO** | aller à SONGS ; un autre appui affiche SETUP |
| **PLAY** | démarrer ou arrêter la lecture |
| **SAVE** | enregistrer le morceau |
| **SELECT**, **ALGO** | se déplacer dans les écrans |
| **K1 à K4** | modifier les valeurs indiquées dans l'écran courant |
| **PRESET** | choisir l'instrument courant |

**Regardez toujours le nom de la vue avant d'agir.** Par exemple, **ENV** écrit un silence dans PATTERN,
mais ouvre la page PITCH dans l'éditeur d'instrument et crée une position dans ORDERS.

Pour revenir à un écran précis, appuyez jusqu'à lire son nom : ne comptez pas aveuglément les appuis.

### Sans appareil

L'émulateur du projet utilise le même éditeur. Depuis la racine du projet :

```sh
python3 -m http.server -d web 8000
```

Ouvrez `http://localhost:8000/`. Il faut disposer du module WebAssembly fourni ou construit avec
`sh host/build_web.sh`. Un premier clic termine l'introduction ; cliquez ensuite sur **PLAY** pour autoriser
le son et lancer la musique. La partie USB-MIDI de ce tutoriel concerne l'appareil physique.

## 2. Comprendre ce qu'on va écrire

### Un tracker n'est pas un enregistreur audio

Un tracker est une liste d'instructions musicales qui défile **de haut en bas** :

> « À cette ligne, joue cette note, avec cet instrument. »

Il ne stocke pas le son de votre casque. Il stocke une recette que le moteur sonore rejoue.

Dans notre cas, la puce simulée est un **YM2149 / AY-3-8910**. Elle fournit trois voies musicales.
Une voie ne joue qu'une hauteur de tonalité à la fois : un nouvel événement peut remplacer le précédent.
Pour avoir mélodie, basse et percussion ensemble, nous utilisons les trois voies.

### Note, instrument, pattern, position, morceau

| Mot | Image simple |
|---|---|
| **Note** | quelle touche du clavier jouer : grave ou aiguë |
| **Instrument** | comment cette note sonne et évolue |
| **Cellule** | une case : une voie, une ligne, avec note, instrument et effets éventuels |
| **Piste** | la colonne de cellules d'une voie dans un pattern |
| **Pattern** | un petit bloc musical contenant les trois voies |
| **Position** | une étape de la liste de lecture qui désigne un pattern |
| **Morceau** | les instruments, les patterns, leurs réglages et l'ordre dans lequel les jouer |

Une position ne contient pas nécessairement une nouvelle copie de la musique. Deux positions peuvent
pointer vers le **même pattern** : modifier ce pattern change alors tous ses passages.

### Lire les notes

Le tracker utilise les lettres internationales :

| Affichage | Français |
|---|---|
| C | do |
| D | ré |
| E | mi |
| F | fa |
| G | sol |
| A | la |
| B | si |

`A-4` signifie **la, octave 4**. `A-2` est le même nom de note, deux octaves plus bas.
`C#4` est un do dièse. Le tiret de `C-4` ne signifie pas « moins quatre ».

Nous resterons sur les touches blanches : **la mineur**, puis fa majeur, do majeur et sol majeur.

### Le temps : lignes, ticks et vitesse

Pour cet exercice :

- **TEMPO = 50 Hz** : le lecteur avance de 50 petits pas, appelés *ticks*, par seconde ;
- **SPEED = 6** : une ligne dure 6 ticks, donc **0,12 seconde** ;
- **4 lignes = 1 temps** : cela correspond ici à **125 battements par minute** ;
- **16 lignes = 1 mesure de 4 temps**, soit **1,92 seconde**.

Attention : **TEMPO n'est pas un nombre de BPM dans ce firmware**. À TEMPO constant, augmenter SPEED
ralentit le morceau.

### Les numéros hexadécimaux

Les lignes de PATTERN sont numérotées en base 16 :

```text
00 01 02 03 04 05 06 07 08 09 0A 0B 0C 0D 0E 0F
```

Après `09` viennent `0A`, `0B`, etc. Il n'y a pas de ligne `10` dans un pattern de 16 lignes :
`10` en hexadécimal vaudrait 16 en décimal.

Nos quatre temps commenceront aux lignes **00, 04, 08 et 0C**.
Les numéros d'instrument et de pattern sont également affichés en hexadécimal.

## 3. Créer et régler le morceau

### Partir d'une feuille vide

1. Arrêtez la lecture.
2. Si vous avez déjà un travail en cours, appuyez sur **SAVE** avant de continuer.
3. Ouvrez **SONGS** avec **GLO**.
4. Tournez **SELECT** jusqu'à un emplacement **vide**. Notez son numéro : ce sera votre emplacement.
5. Appuyez sur **ENV** pour créer un nouveau morceau. Si l'écran demande confirmation pour des
   modifications non enregistrées, relâchez puis appuyez de nouveau sur **ENV**.
6. Vous revenez dans PATTERN. Les notes sont vides ; des instruments d'usine peuvent déjà être présents.
7. Appuyez sur **SAVE** pour réserver ce nouvel emplacement.

> Nous allons remplacer les instruments **01 à 04 dans ce nouveau morceau seulement**.
> Ne faites pas ces manipulations dans votre morceau précédent.

### Régler SONG

Avec **SEQ**, affichez **SONG**, pas ORDERS.

- **SELECT** choisit une ligne de réglage.
- **K1** change sa valeur.
- Sur TITLE ou AUTHOR, **ALGO** choisit le caractère, **K1** change la lettre.

Réglez :

| Réglage | Valeur |
|---|---|
| TITLE | `PETIT VOYAGE` |
| AUTHOR | le nom de votre choix |
| TEMPO | `50 HZ` |
| SPEED | `6` |
| ROWS | `16` |
| PSG CLOCK | `CPC 1MHZ` |
| REF A-4 | `440 HZ` |
| STEREO | `MONO`, pour une première écoute simple |
| BEAT | `4` |
| BAR | `16` |
| LOOP TO | `00` |

Diminuez ROWS **avant** de saisir les notes. Nous choisissons 16 lignes pour rendre les premières mesures
rapides à écrire ; les patterns du firmware peuvent être plus longs.

Appuyez sur **SAVE**.

## 4. Comprendre les instruments et les enveloppes

### Une note peut changer sans qu'on rejoue une touche

Imaginez un coup sur une corde :

1. le son commence ;
2. il est fort ;
3. il diminue ;
4. il disparaît.

Cette évolution de volume est une **enveloppe**. Elle appartient à l'instrument, pas à la mélodie.
Le même instrument peut donc jouer `A-4`, puis `C-5`, avec le même type d'attaque et d'extinction.

### Attaque, decay, sustain, release

Ces mots reviennent souvent sur les synthétiseurs :

| Terme | Signification |
|---|---|
| **Attack / attaque** | temps nécessaire pour monter au volume voulu |
| **Decay / décroissance** | descente après l'attaque |
| **Sustain / maintien** | niveau ou partie répétée pendant la tenue |
| **Release / relâchement** | extinction après la fin de la note |

**Ici, ce ne sont pas quatre boutons ADSR.** Nous dessinons des suites de valeurs.
Une suite `15, 12, 9, 6, 3, 0` produit par exemple une attaque immédiate et une décroissance.
Une suite `0, 3, 7, 11, 15` produit une attaque progressive.

Le sustain se construit avec un **point de boucle**. Il n'y a pas de phase de release ADSR automatique :
pour cet atelier, les sons courts s'éteignent grâce à leur séquence de volume, et `RST` coupe une voie.

### Quatre enveloppes logicielles

| Page | Ce qui évolue | Exemple |
|---|---|---|
| VOL | volume, de 0 à 15 | son pincé ou percussion |
| PITCH | période de la tonalité | petit glissement ou vibrato |
| ARP | décalage de note en demi-tons | arpège ou chute de hauteur |
| NOISE | période de bruit, 1 à 31 ; 0 désactive le bruit | souffle, charleston, caisse claire |

Un **demi-ton** est l'écart entre deux touches voisines, touches noires comprises.
`+12` demi-tons donne une octave plus haut ; `-12`, une octave plus bas.

Le pitch de la page PITCH est un décalage de **période**, pas une valeur en demi-tons :
une période plus grande donne un son plus grave.

### Longueur, boucle et vitesse

Sur les quatre pages de séquences :

| Encodeur | Action |
|---|---|
| SELECT | choisir le pas à modifier |
| K1 | changer la valeur de ce pas |
| K2 | régler le nombre de pas, ou longueur |
| K3 | choisir le pas de boucle, ou aucune boucle |
| K4 | régler la vitesse |

Les pas commencent à **0**. Une longueur de 4 contient les pas 0, 1, 2 et 3.

La durée d'un pas vaut **vitesse + 1 ticks** :

- vitesse 0 : 20 ms à 50 Hz ;
- vitesse 1 : 40 ms ;
- vitesse 2 : 60 ms.

Une enveloppe de volume de 8 pas à vitesse 2 dure donc **480 ms**, sans boucle.
Ne confondez pas cette vitesse locale avec **SPEED = 6**, qui règle les lignes du morceau.

Sans boucle, la fin de l'enveloppe **VOL termine le son**. Sur les autres pages, la dernière valeur reste
active si aucune boucle n'est définie. Une longueur VOL de **0 n'est pas du silence** : elle donne le
volume constant 15.

## 5. Fabriquer nos quatre instruments

Nous allons modifier quatre numéros :

| Numéro | Nom proposé | Rôle |
|---|---|---|
| 01 | `PLUCK` | mélodie pincée |
| 02 | `BASSE` | notes graves |
| 03 | `KICK` | grosse caisse électronique |
| 04 | `HAT` | charleston de bruit |

### Préparer un instrument vierge

Répétez cette préparation **pour chacun des quatre instruments**, avant d'appliquer sa recette :

1. Appuyez sur **EDIT** pour ouvrir INSTRUMENT.
2. Choisissez son numéro avec **PRESET**.
3. Maintenez **FX** environ une seconde, puis relâchez. L'écran demande `CLEAR INSTRUMENT?`.
4. Maintenez **FX** une seconde fois, puis relâchez : l'instrument est remis à zéro (`CLEARED`).
5. Appuyez brièvement sur **EDIT** pour revenir à la page **VOL**.

L'effacement retire les anciennes enveloppes et désactive l'enveloppe matérielle. Il laisse un instrument
de tonalité simple, `SOFT`. Un son vierge peut rester continu tant que sa longueur VOL vaut 0 :
n'y voyez pas une panne.

Pour nommer l'instrument :

1. maintenez **SAVE** environ une seconde, puis relâchez ;
2. **SELECT** choisit la position du caractère, **K1** change la lettre ;
3. maintenez de nouveau **SAVE**, puis relâchez, pour terminer le nom.

Un appui **bref** sur SAVE enregistre le morceau ; un appui **long** dans INSTRUMENT édite le nom.

### Instrument 01 : PLUCK, une mélodie pincée

Sur la page VOL :

1. Avec **K2**, réglez la longueur à **8**.
2. Avec **K3**, descendez jusqu'à **aucune boucle**.
3. Avec **K4**, réglez la vitesse à **2**.
4. Avec SELECT et K1, saisissez :

| Pas | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 |
|---|---|---|---|---|---|---|---|---|
| Volume | 15 | 13 | 11 | 9 | 7 | 5 | 3 | 0 |

Laissez PITCH, ARP et NOISE avec une longueur de **0**. L'enveloppe matérielle reste désactivée.

Jouez une touche et écoutez. Le son doit commencer franchement puis décroître, même si vous gardez la
touche enfoncée. Rejouez la touche pour relancer l'enveloppe.

**Expérience :** passez la vitesse VOL à 0, écoutez le pincement plus court, puis revenez à **2**.
Vous venez de changer la durée du *decay* sans changer les notes de la mélodie.

### Instrument 02 : BASSE

Préparez le numéro 02 comme indiqué plus haut, puis réglez VOL :

- longueur **8** ;
- aucune boucle ;
- vitesse **1** ;
- valeurs **12, 12, 11, 10, 8, 6, 3, 0**.

Laissez les trois autres enveloppes vides et l'enveloppe matérielle désactivée.
Ce son dure environ 320 ms. Il laissera un petit espace avant le temps suivant.

Pour l'auditionner dans le grave, utilisez OCT-/OCT+ si nécessaire ; plus loin, nous saisirons directement
les notes `A-2`, `F-2`, etc. avec l'encodeur.

### Instrument 03 : KICK

La grosse caisse électronique combine une décroissance de volume et une **chute rapide de hauteur**.

Préparez le numéro 03, puis :

| Page | Longueur | Boucle | Vitesse | Valeurs, dans l'ordre |
|---|---|---|---|---|
| VOL, bouton EDIT | 6 | aucune | 0 | 15, 12, 8, 5, 2, 0 |
| ARP, bouton LFO | 6 | aucune | 0 | 12, 7, 0, -5, -12, -12 |

Sur ARP, vérifiez que la source affiche **OWN** : nous modifions l'enveloppe propre à l'instrument,
pas une table partagée. Après l'effacement, OWN est la source attendue.

Un appui sur LFO ouvre ARP ; **un autre appui lorsque cette page est déjà ouverte change de source**.
Si vous avez changé la source par erreur, maintenez LFO, tournez SELECT jusqu'à la source 0, puis relâchez.

Laissez PITCH et NOISE vides, le lien en SOFT et l'enveloppe matérielle désactivée.
Nous jouerons ce son sur `C-3` : il commencera une octave plus haut puis descendra dans le grave.
Il évoquera un petit « piou-boum » de console plutôt qu'une grosse caisse acoustique.

### Instrument 04 : HAT

Le charleston n'a pas besoin d'une hauteur de note précise : nous utiliserons le **générateur de bruit**.

Préparez le numéro 04, puis :

| Page | Longueur | Boucle | Vitesse | Valeurs, dans l'ordre |
|---|---|---|---|---|
| VOL, bouton EDIT | 4 | aucune | 0 | 9, 6, 3, 0 |
| NOISE, bouton FX bref | 4 | aucune | 0 | 2, 3, 4, 0 |

Ouvrez ensuite la page **HW ENV** avec **ARP** :

1. **SELECT** choisit la ligne **LINK**.
2. Tournez **K1** jusqu'à **NOSOFT**.
3. Vérifiez que **HARDWARE ENV** est désactivée.

NOSOFT signifie ici « pas de tonalité ». Les valeurs non nulles de NOISE ouvrent le bruit :
il reste donc un petit souffle percussif, pas une note sifflée.

Le bruit est partagé par les trois voies du YM2149. Dans cet exercice, seul HAT l'utilise.

**Point de contrôle :** vous avez quatre sons différents. Appuyez brièvement sur **SAVE** pour les conserver
dans votre morceau. Ils n'ont pas besoin d'être rangés séparément dans la bibliothèque pour être sauvegardés.

## 6. Écrire la première mesure

### Saisie lente et sûre, sans jouer du clavier

Affichez **PATTERN** avec HOME et arrêtez la lecture.
Nous allons utiliser les encodeurs, ce qui évite de devoir repérer les octaves au clavier.

Pour chaque événement :

1. **SELECT** choisit la ligne.
2. **ALGO** choisit la voie A, B ou C.
3. **PRESET** choisit l'instrument courant.
4. **K1** place ou change la note ; tournez jusqu'au nom demandé.
5. **K2** règle explicitement le numéro d'instrument de cette cellule.

Sur une cellule vide, le premier mouvement de K1 reprend la dernière note utilisée : continuez de tourner
en lisant l'écran. **K1 et K2 éditent les cellules même si REC est éteint.**

Pour cet atelier, laissez **REC éteint** et ne touchez pas K3/K4 : ils servent aux effets.
Le mode REC permet aussi d'inscrire les notes avec le clavier, mais n'est pas nécessaire ici.

### Pattern 00 : la mineur

Au départ, la position 00 utilise le pattern 00. Saisissez exactement les événements suivants.
Toutes les autres cellules restent **vides**.

| Ligne | Voie A : mélodie | Instrument | Voie B : basse | Instrument | Voie C : percussion | Instrument |
|---|---|---|---|---|---|---|
| 00 | A-4 | 01 | A-2 | 02 | C-3 | 03 |
| 02 | — | — | — | — | C-3 | 04 |
| 04 | C-5 | 01 | A-2 | 02 | — | — |
| 06 | — | — | — | — | C-3 | 04 |
| 08 | E-5 | 01 | E-2 | 02 | C-3 | 03 |
| 0A | — | — | — | — | C-3 | 04 |
| 0C | C-5 | 01 | A-2 | 02 | — | — |
| 0E | — | — | — | — | C-3 | 04 |

Dans nos tableaux, **— signifie « ne rien saisir »**, pas une note.

Les cellules vides n'arrêtent pas automatiquement le son précédent : son enveloppe continue.
Le kick et le charleston se partagent la voie C parce qu'ils ne commencent pas sur les mêmes lignes.

### Première écoute

1. Maintenez PLAY environ une seconde pour partir du début.
2. Écoutez plusieurs tours de la mesure.
3. Appuyez sur PLAY pour arrêter.

Vous devriez entendre « mélodie + basse + petit rythme ». Il n'y a qu'une position pour l'instant :
elle se répète, c'est normal.

### Corriger une erreur

- Mauvaise note : replacez le curseur dessus et changez **K1**.
- Mauvais instrument : changez **K2**, pas seulement PRESET.
- Pour vider une cellule isolée sans ambiguïté : marquez **cette cellule** en maintenant SEL et en tournant
  SELECT d'une ligne, puis en revenant sur la ligne de départ **avant de relâcher SEL**. Appuyez ensuite sur
  ENV : `BLOCK CLEARED` efface la sélection.
- Pour simplement couper une note, ENV sans sélection écrit `RST`. Le curseur peut avancer selon
  le réglage EDIT STEP : replacez-le si nécessaire.
- Dans PATTERN, **ARP** annule la dernière édition disponible ; un autre appui rétablit.
  Ce n'est pas une sauvegarde ni un historique illimité.

Appuyez sur SAVE.

## 7. Créer la progression musicale

Une suite de quatre mesures suffit à donner une direction musicale :

```text
la mineur → fa majeur → do majeur → sol majeur
   Am          F           C           G
```

Nous allons copier la première mesure, garder son rythme, puis remplacer ses notes.

### Dupliquer sans modifier l'original

1. Affichez **ORDERS** avec SEQ.
2. Avec SELECT, placez-vous sur la position 00.
3. Appuyez **brièvement** sur **LFO**, puis relâchez.
4. Le message `DUPLICATED / OWN TRACKS` indique qu'une nouvelle position et une copie indépendante du
   pattern ont été créées. Avec notre morceau neuf, cette copie est le **pattern 01**.
5. Appuyez sur **SEL** pour ouvrir cette nouvelle mesure dans PATTERN.

**Ne maintenez pas LFO : un appui long supprime une position.**

Remplacez seulement les notes des voies A et B aux quatre lignes ci-dessous. Gardez les instruments
01 et 02, et **ne changez pas la voie C**.

| Pattern | Accord | A, ligne 00 | A, ligne 04 | A, ligne 08 | A, ligne 0C | B, ligne 00 | B, ligne 04 | B, ligne 08 | B, ligne 0C |
|---|---|---|---|---|---|---|---|---|---|
| 00, déjà fait | Am | A-4 | C-5 | E-5 | C-5 | A-2 | A-2 | E-2 | A-2 |
| 01 | F | A-4 | C-5 | F-5 | C-5 | F-2 | F-2 | C-3 | F-2 |
| 02 | C | G-4 | C-5 | E-5 | C-5 | C-3 | C-3 | G-2 | C-3 |
| 03 | G | G-4 | B-4 | D-5 | B-4 | G-2 | G-2 | D-3 | G-2 |

Pour créer **02**, revenez dans ORDERS, sélectionnez la dernière position, dupliquez-la par LFO bref,
puis ouvrez-la avec SEL. Faites de même pour **03**.

À ce stade, ORDERS doit contenir quatre positions utilisant respectivement **00, 01, 02, 03**.
Lancez la lecture depuis la position 00 : vous avez votre premier thème de quatre mesures.

> Ne transposez pas simplement toute la mesure de la mineur vers fa : vous obtiendriez fa **mineur**.
> Les notes ci-dessus changent aussi la couleur de l'accord.

## 8. Préparer une variation, une introduction et une fin

Nous allons créer trois autres patterns. Pour maîtriser leur numéro, partez de cette méthode :

1. Affichez ORDERS.
2. Avec SELECT, revenez à la **position 00**, celle qui utilise le pattern 00.
3. Dupliquez avec **LFO bref** : le prochain pattern libre devient une copie de 00, insérée juste après
   cette position. Les autres positions se décalent, mais conservent leurs patterns.
4. Ouvrez la nouvelle position avec SEL et modifiez-la.

Pour chaque nouvelle copie, repartez de la **position 00**, pas de la dernière copie créée.
Gardez au moins une position qui référence chacun des patterns préparés : un pattern non référencé peut
être réutilisé comme emplacement libre lors d'une création ultérieure.
Nous réorganiserons toute la liste ORDERS à l'étape suivante.

### Pattern 04 : une réponse mélodique

Créez la copie 04 et changez uniquement la mélodie :

| Ligne | A, instrument 01 |
|---|---|
| 00 | E-5 |
| 04 | G-5 |
| 08 | E-5 |
| 0C | A-5 |

La basse et la percussion restent celles de 00.

### Pattern 05 : l'introduction

Créez une nouvelle copie de 00, qui doit être le pattern **05**.
Effacez toute sa piste A :

1. Dans PATTERN, choisissez la voie A, ligne 00.
2. Maintenez SEL et tournez SELECT jusqu'à la ligne **0F**.
3. Relâchez SEL, puis appuyez sur **ENV**.
4. `BLOCK CLEARED` confirme l'effacement.

L'introduction ne contient plus que basse et percussion.
Comme il s'agit d'une copie indépendante, la mélodie de 00 reste intacte.

### Pattern 06 : la conclusion

Créez une autre copie de 00, qui doit être le pattern **06**.
Effacez ses trois pistes, puis saisissez le tableau ci-dessous.

Pour effacer les trois pistes d'un coup : partez en A/00, maintenez SEL, allez avec SELECT en 0F
et avec ALGO en C, relâchez SEL, puis appuyez sur ENV.

| Ligne | A | Instrument | B | Instrument | C | Instrument |
|---|---|---|---|---|---|---|
| 00 | A-4 | 01 | A-2 | 02 | C-3 | 03 |
| 04 | E-5 | 01 | — | — | — | — |
| 08 | A-4 | 01 | A-2 | 02 | — | — |

Les dernières lignes restent vides. Les enveloppes non bouclées finissent d'elles-mêmes :
vous obtenez une résolution en la, puis un court silence.

Appuyez sur SAVE. Les patterns **00 à 06** existent maintenant, même si la liste des positions est provisoire.

## 9. Assembler le morceau dans le séquenceur

### Le rôle de ORDERS

ORDERS est notre liste de lecture. Réutiliser un pattern ne consomme pas une nouvelle copie de ses notes.
Pour notre arrangement, nous avons besoin de **24 positions**.

Dans ORDERS :

- SELECT choisit la position ;
- K2 choisit le pattern joué par cette position ;
- un cran positif de K3 ajoute une position en fin de liste ;
- un cran négatif de K3 retire la dernière position ;
- K4 règle le point de boucle.

Tournez K3 **lentement, un cran à la fois**, jusqu'à obtenir 24 positions, numérotées **00 à 17**
à l'écran. `17` hexadécimal vaut 23 : en comptant la position 00, cela fait bien 24.

Pour chaque position, réglez PAT avec K2 selon cette feuille de route :

| Partie | Positions, telles qu'affichées | Patterns dans l'ordre |
|---|---|---|
| Introduction | 00, 01 | 05, 05 |
| Thème, premier passage | 02, 03, 04, 05 | 00, 01, 02, 03 |
| Thème, deuxième passage | 06, 07, 08, 09 | 00, 01, 02, 03 |
| Variation, premier passage | 0A, 0B, 0C, 0D | 04, 01, 02, 03 |
| Variation, deuxième passage | 0E, 0F, 10, 11 | 04, 01, 02, 03 |
| Retour du thème | 12, 13, 14, 15 | 00, 01, 02, 03 |
| Conclusion | 16, 17 | 06, 06 |

Vérifiez aussi :

- **HGT = 16** pour toutes les positions ;
- les transpositions **TA, TB, TC = +00** ;
- le point de boucle **L** est en position **00**.

Ne modifiez pas les colonnes TRACKS : elles permettent le partage avancé de pistes, inutile ici.

### Écouter la forme complète

Dans ORDERS, choisissez la position **00**, puis maintenez PLAY environ une seconde.
Un appui bref démarre depuis la position sélectionnée ; un maintien d'environ une seconde force le départ
depuis le début du morceau.

Le morceau dure :

```text
24 positions × 16 lignes × 6 ticks ÷ 50 Hz = 46,08 secondes
```

Après la conclusion, le lecteur revient au point de boucle 00. **Il ne s'arrête pas automatiquement.**
La conclusion est musicale ; le bouclage est un réglage de lecture. Appuyez sur PLAY pour arrêter.

**Point de contrôle :** vous devez reconnaître une entrée rythmique, le thème, une réponse plus aiguë,
le retour du thème et une fin plus dépouillée.

## 10. Écouter et équilibrer

HOME permet d'afficher le **MIXER** : les niveaux et les oscilloscopes rendent visibles les trois voies.

- K1, K2 et K3 y activent/désactivent respectivement A, B et C.
- Dans PATTERN, LFO bref coupe ou réactive la voie du curseur ; un appui long la met en solo.
- Ces commandes servent à **écouter séparément**, pas à écrire une introduction ou une fin.

Avant l'écoute finale, réactivez bien les trois voies.
Notre arrangement est inscrit dans les patterns, pas dans les sourdines de contrôle.

Si la mélodie couvre tout :

1. arrêtez la lecture ;
2. ouvrez l'instrument 01 ;
3. diminuez légèrement ses valeurs VOL, par exemple `13, 11, 9, 7, 5, 3, 1, 0` ;
4. réécoutez.

Modifier l'instrument 01 change **toutes les notes qui l'utilisent**, dans tous les patterns.
C'est très pratique pour mixer un morceau entier, mais ce n'est pas une modification locale.

Pour changer le volume d'une seule note, un effet est possible :

1. dans PATTERN, placez-vous sur la note ;
2. avec FX bref, choisissez un emplacement d'effet libre parmi les quatre ;
3. K3 choisit le type **v** ;
4. K4 règle par exemple la valeur hexadécimale **C**, soit 12 sur 15.

Le champ peut afficher `v00C`. **v000 coupe le volume**, il ne signifie pas « aucun effet ».
Ce volume de voie peut persister : remettez **v00F** là où vous voulez revenir au maximum.
Cet exercice est facultatif ; le morceau principal fonctionne sans aucun effet.

## 11. Enregistrer et sauvegarder sur ordinateur

### Ne pas confondre les trois types de fichier

| Format | Contenu | Pour quoi faire ? |
|---|---|---|
| **FM1C**, extension `.fm1c` | votre projet éditable : notes, instruments, arrangement | reprendre le travail sur FM1-CPC-Tracker |
| **YM6**, extension `.ym` | les commandes de la puce, trame par trame | écouter ou réutiliser le flux sonore |
| **AKS**, extension `.aks` | un projet Arkos Tracker issu d'une conversion | tenter de poursuivre l'édition dans AT3 |

Un YM6 **ne remplace pas la sauvegarde du projet** : il ne conserve pas vos patterns sous forme éditable.

1. Arrêtez la lecture.
2. Appuyez sur SAVE.
3. Dans SONGS, vérifiez le titre et l'emplacement choisi.

### Faire une copie FM1C par USB-MIDI

Branchez un câble USB de données. Fermez les applications qui utilisent le port MIDI du FM-1
(DAW, application M-VAVE, page web MIDI).

Les commandes suivantes se lancent dans un terminal ouvert **à la racine du projet**.
Pour l'USB-MIDI, utilisez de préférence **Python directement sous Windows** ; WSL ne voit pas
automatiquement les ports MIDI USB de Windows. Pour un Python Linux ou macOS, remplacez `py` par `python3`.

```powershell
py -m pip install mido python-rtmidi
py tools\fm1cpc_link.py info
py tools\fm1cpc_link.py list
py tools\fm1cpc_link.py get mem petit_voyage.fm1c
```

`mem` lit le morceau actuellement en mémoire. Pour lire un emplacement enregistré, remplacez `mem`
par son numéro **décimal**, tel qu'annoncé par `list` :

```powershell
py tools\fm1cpc_link.py get 3 petit_voyage_slot3.fm1c
```

Ce `3` est un exemple : utilisez votre propre emplacement.
Si plusieurs appareils sont branchés, `--port` se place **avant** la commande :

```powershell
py tools\fm1cpc_link.py --port "FM-1" info
```

Conservez plusieurs copies datées de votre projet.
Pour recharger un fichier, après avoir enregistré le morceau actuellement ouvert :

```powershell
py tools\fm1cpc_link.py put petit_voyage.fm1c mem
```

**Attention : cette commande remplace le morceau en mémoire.** SAVE sera ensuite nécessaire pour
le conserver dans un emplacement du FM-1.

> Le client USB-MIDI est testé contre le code de liaison du firmware dans le simulateur,
> mais pas encore sur un vrai FM-1.

## 12. Exporter en YM6

### Méthode simple : demander le fichier depuis l'ordinateur

Arrêtez la lecture, puis :

```powershell
py tools\fm1cpc_link.py export petit_voyage.ym
```

L'outil :

1. demande au FM-1 de rejouer **virtuellement** le morceau ;
2. attend la génération du YM6 ;
3. lit le fichier par USB-MIDI en vérifiant chaque bloc ;
4. écrit `petit_voyage.ym` dans le dossier courant ;
5. efface l'objet d'export temporaire de la flash.

Cela ne supprime **ni le morceau, ni sa sauvegarde**. L'option `--keep`, placée après le nom du fichier,
conserve simplement la copie temporaire du YM6 sur l'appareil.

Le rendu virtuel n'est pas un enregistrement du casque : vous n'avez pas à jouer le morceau en temps réel,
et le potentiomètre MASTER ne règle pas le volume du fichier.

### Comprendre la commande sur l'appareil

On peut aussi ouvrir **SONG**, descendre sur **EXPORT YM6**, puis appuyer sur **SEL**.
Après quelques secondes, `YM6 READY` indique qu'un YM6 a été produit en flash.

Le FM-1 ne présente pas un disque USB et ne possède pas ici de système de fichiers utilisateur :
il faut toujours un transfert par le client pour obtenir un fichier sur l'ordinateur.
La commande `export` ci-dessus suffit à elle seule ; inutile de lancer les deux méthodes à la suite.

### Vérifier et écouter le résultat

Depuis le même terminal :

```powershell
py tools\ym6tool.py info petit_voyage.ym
py tools\ym6tool.py validate --strict petit_voyage.ym
py tools\ym6tool.py wav petit_voyage.ym petit_voyage.wav
```

Ouvrez ensuite le WAV dans votre lecteur audio.
Le rendu WAV de cet outil est simple et mono : il sert à contrôler la musique, pas à reproduire exactement
la sortie analogique du FM-1.

Sans les exercices facultatifs qui changeraient la durée, attendez-vous à :

- **2 304 trames** ;
- une fréquence de lecture de **50 Hz** ;
- une horloge PSG de **1 000 000 Hz** ;
- une durée de **46,08 secondes** ;
- un point de boucle à la **trame 0**.

Un lecteur YM peut suivre ce point et répéter la musique indéfiniment. Le fichier contient un passage
complet de notre arrangement ; c'est le lecteur qui décide de le reboucler.

### Exporter depuis le projet, sans FM-1

Si vous avez déjà récupéré `petit_voyage.fm1c`, le même exportateur fonctionne sur ordinateur.
Sous WSL/Linux, depuis la racine du projet :

```sh
sh host/build_tool.sh
build/host/fm1cpc_tool ym petit_voyage.fm1c petit_voyage.ym
python3 tools/ym6tool.py validate --strict petit_voyage.ym
```

Cette méthode ne nécessite pas l'accès USB-MIDI de WSL.

### Et Arkos Tracker 3 ?

**AT3 n'importe pas un YM6 comme morceau éditable.** Son Streamed Music Analyzer sert à analyser un flux
et à en tirer des instruments, pas à reconstruire automatiquement nos patterns.

Pour tenter de retrouver un projet éditable, utilisez la copie FM1C :

```powershell
py tools\fm1c2aks.py petit_voyage.fm1c petit_voyage.aks
```

Le convertisseur est **expérimental** : l'ouverture du résultat dans AT3 reste à valider.
Lisez les avertissements de conversion ; ne jetez jamais l'original FM1C.
Voir [AT3-MAPPING.md](AT3-MAPPING.md) pour les limites détaillées.

## 13. Aller plus loin avec les arpèges et l'enveloppe matérielle

Ces expériences sont facultatives. Faites d'abord une sauvegarde du projet terminé, puis travaillez dans
une copie pour ne pas modifier le résultat de référence.

### Un arpège : suggérer un accord avec une seule voie

Un accord joue normalement plusieurs notes ensemble. Un **arpège** les joue successivement.
Très vite, cela donne le son d'accord « qui pétille » des ordinateurs 8 bits.

Sur une copie de PLUCK, page ARP, source OWN :

- longueur : **3** ;
- valeurs : **0, 3, 7** ;
- boucle : **pas 0** ;
- vitesse : **0**.

Jouez `A-4` : les décalages donnent **A, C, E**, donc la mineur.
Pour un accord majeur, la formule serait **0, 4, 7**.

Ce n'est pas une transposition universelle : si cet instrument est réutilisé sur un fa censé être majeur,
`0, 3, 7` donnerait fa mineur. Utilisez des instruments distincts ou des tables adaptées à chaque accord.

### Un son tenu avec une boucle de volume

Sur une copie d'instrument, essayez VOL :

- longueur **4** ;
- valeurs **15, 12, 9, 7** ;
- vitesse **2** ;
- boucle au **pas 3**.

Le son descend puis répète la valeur 7. Il ne s'éteint plus tout seul après les quatre pas.
Dans le pattern, placez un `RST` à la ligne où il doit s'arrêter.

Vous venez de construire un **maintien**, mais pas une phase de release automatique.

### L'enveloppe matérielle : un autre type de son

Les enveloppes précédentes sont calculées par le lecteur. La puce possède aussi **un générateur
d'enveloppe matériel**, capable de répéter très vite une forme de volume et de produire un timbre bourdonnant.

Sur une copie d'instrument :

1. ouvrez HW ENV avec ARP ;
2. réglez LINK sur **SOFT→HARD** ; l'enveloppe matérielle devient active ;
3. mettez RATIO à **0** pour commencer ;
4. choisissez SHAPE R13 **8**, une descente répétée ;
5. activez RETRIGGER pour relancer la forme à chaque note ;
6. jouez quelques notes, puis comparez avec SHAPE **10**, une forme triangulaire.

Avec SOFT→HARD, la période matérielle est déduite de celle de la tonalité :
le champ PERIOD n'est donc pas le réglage utile pour cette expérience.
RATIO change le rapport entre les deux et transforme fortement le timbre.

Le YM2149 n'a **qu'une seule enveloppe matérielle partagée entre les trois voies**.
Pour commencer, réservez-la à un seul instrument joué sur une seule voie.
L'enveloppe logicielle VOL non bouclée continue de définir quand l'instrument se termine.

## 14. Résoudre les problèmes courants

| Problème | À vérifier |
|---|---|
| Aucun son | MASTER, branchement, lecture, voie en sourdine ou solo, volume de l'instrument |
| Le premier clic web ne lance rien | terminer l'introduction, puis cliquer sur PLAY pour activer le son |
| Le son ne s'arrête jamais | VOL a-t-elle une longueur 0 ou un point de boucle ? Ajouter une fin ou un RST |
| Le charleston joue une note | LINK doit être NOSOFT et NOISE doit contenir des valeurs non nulles |
| La mélodie joue la basse | vérifier le numéro d'instrument dans les cellules avec K2 ; PRESET seul ne les corrige pas |
| Une modification change plusieurs passages | plusieurs positions utilisent le même pattern, ou plusieurs notes le même instrument |
| Les notes changent dans un autre pattern | vérifier le partage de pistes ; préférer la duplication ORDERS par LFO bref |
| Le curseur avance après ENV | c'est EDIT STEP ; replacer le curseur ou utiliser une sélection de bloc pour effacer |
| La musique va trop lentement | TEMPO est en Hz ; SPEED élevé signifie davantage de ticks par ligne |
| Le morceau repart après la fin | c'est le point LOOP TO ; arrêter avec PLAY |
| `NO ROOM` | sauvegarder sur ordinateur avant de libérer des emplacements inutiles |
| `PLAYER BUSY` | arrêter la lecture, attendre, puis relancer l'export |
| Aucun FM-1 détecté par Python | utiliser Python Windows pour les ports Windows, câble de données, fermer les autres logiciels MIDI, vérifier `--port` |
| AT3 ne permet pas d'éditer le YM | utiliser le projet FM1C et le convertisseur AKS expérimental |

### Votre liste de réussite

- [ ] Je sais distinguer une note, un instrument, un pattern et une position.
- [ ] J'ai créé un son pincé, une basse et deux percussions.
- [ ] Je sais modifier un decay avec les pas de volume et leur vitesse.
- [ ] J'ai écrit quatre mesures et une variation.
- [ ] J'ai construit une introduction, un thème et une conclusion dans ORDERS.
- [ ] Mon morceau est enregistré dans un emplacement du FM-1.
- [ ] J'ai une copie éditable `petit_voyage.fm1c` sur l'ordinateur.
- [ ] J'ai produit, validé et écouté `petit_voyage.ym`.

**Bravo : vous avez composé une musique complète à trois voix !**
Pour votre morceau suivant, changez d'abord une seule chose : la mélodie, le rythme ou le timbre.
C'est le meilleur moyen d'entendre ce que chaque décision apporte.

Pour retrouver toutes les commandes : [guide utilisateur](GUIDE-UTILISATEUR.md).
Pour comprendre le moteur : [guide développeur](GUIDE-DEVELOPPEUR.md).
