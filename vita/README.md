# StarDroid sur PS Vita : dossier de reprise

Portage de StarDroid (moteur OpenBW) sur PS Vita, graphismes **Classic** uniquement.
Base : StarDroid 1.9.38, commit `8b3b430`. Branche : `portage-vita`.

## Compiler

```
vdpm pacman -- -S --noconfirm sdl2     # une seule fois
python vita/build.py                   # -> build-native/vita/StarDroid.vpk
```

LiveArea (icône, fond, image de démarrage) : `art_test DONNEES build-native/vita/livearea-src`
avant `build.py`, qui appelle alors `vita/livearea.py` (Pillow). Sans cette image, le VPK n'a pas
de LiveArea. Avec elle, il contient des images de Blizzard : il reste pour le joueur seul.

`python vita/build.py --public` -> `StarDroid-public.vpk` : sans ces images, le seul à donner à
d'autres. Le programme ne contient plus aucun chemin du PC (`-ffile-prefix-map`).

VitaSDK est attendu dans `C:/vitasdk` (ou `VITASDK`). Testé avec la série 2026.08,
GCC 15.2, SDL2 2.32.8. Ni CMake ni make ne sont nécessaires.

`vita-elf-create` ajoute environ 3 Ko de tables juste après le code et plante (corruption du tas)
si les données commencent trop près. `build.py` mesure cet espace après l'édition des liens et, s'il
manque, ajoute un remplissage qui repousse les données de 64 Ko.

## Installer sur la console

1. Vita avec HENkaku/Ensō, VitaShell, homebrews « unsafe » autorisés.
2. Copier `STARDAT.MPQ`, `BROODAT.MPQ` et `patch_rt.mpq` dans `ux0:data/StarDroid/`.
   Cartes : le dossier `Maps` du jeu (avec ses sous-dossiers) en `ux0:data/StarDroid/maps/`
   (23 Mo pour les 206 cartes d'origine) ; Weave reste en tête de la liste.
3. Pour la campagne : `python vita/campaign_mpq.py CD_STARCRAFT/INSTALL.EXE CD_BROODWAR/INSTALL.EXE
   build-native/vita/campaign.mpq` (151 Mo au lieu de 1,1 Go), puis copier `campaign.mpq` dans
   `ux0:data/StarDroid/`. À défaut : l'`INSTALL.EXE` de chaque CD dans `ux0:data/StarDroid/starcraft/`
   et `ux0:data/StarDroid/broodwar/` (ou `StarCraft.mpq` / `BroodWar.mpq` dans `ux0:data/StarDroid/`).
   Musique : `python vita/music_mpq.py CD_STARCRAFT/INSTALL.EXE CD_BROODWAR/INSTALL.EXE
   build-native/vita/music.mpq` (156 Mo), à copier aussi dans `ux0:data/StarDroid/` ; à défaut,
   les `INSTALL.EXE` des CD ci-dessus servent aussi.
4. Installer `StarDroid.vpk` (identifiant `STDR00001`).
5. Après l'essai, récupérer `ux0:data/StarDroid/log.txt`.

Commandes : écran tactile = clic, stick gauche = pointeur, START = pause (aide complète),
SELECT + START = quitter.

## Données du jeu

`python vita/check_data.py DOSSIER` vérifie (en lecture seule) que les trois MPQ contiennent
ce que le moteur charge. Contrôle du 2026-12-03 sur l'installation locale, patchée de 1.05
en **1.16.0** : 73 fichiers sur 73, formats corrects. `Patch_rt.mpq` fournit désormais les
tables d'unités, d'armes et de scripts.

- OpenBW reproduit la 1.16.1. Passer l'installation en 1.16.1 avant tout essai de replay ou
  de multijoueur ; inutile pour le prototype contre l'IA.
- Campagne : les archives des CD d'origine, lues directement dans leur `INSTALL.EXE` (voir
  « Campagne »). Musique : `music.mpq`, voir « Musique ». Vidéos : pas encore.
- Jeu en français (voix, briefings, noms d'unités) : données faites depuis les CD français,
  voir « Données en français ».

## État

| Étape | État |
|---|---|
| 1. Chaîne VitaSDK + SDL2 | **fonctionne sur console** |
| 2. Cœur sans Android | le code JNI était déjà sous `#ifdef __ANDROID__` ; **exécuté sur PC en 32 bits**, voir « Essai sur PC » |
| 3. Moteur compilé pour la Vita | **fonctionne sur console** |
| 4. Hôte minimal | **fonctionne sur console** |
| 5. Contrôles et son | **fonctionne sur console** (essai du 2026-12-04) ; testés sur PC (`tests/controls_test.cpp`) |
| 6. Performances et mémoire | mesures dans `log.txt` toutes les 5 s (lignes `PERF`) ; **60 images/s sur console, vitesse 100 %** ; grosse bataille : SELECT + CARRÉ, à mesurer sur console |
| 7. Interface en C++ | console classique (`src/hud/`) **fonctionne sur console** (log 5) ; portraits animés **fonctionnent sur console** ; campagne (menu, briefings, transmissions) **fonctionne sur console** ; sauvegardes, langues et données françaises **fonctionnent sur console** ; musique, cartes, scénarios, écrans de chargement, menus en entonnoir et plein écran **fonctionnent sur console** (essai du 2026-12-09) ; vidéos du briefing, replays **testés sur PC** |
| 8. Réseau local | Vita à Vita en Wi-Fi (jusqu'à 8 joueurs, ordinateurs compris) **fonctionne entre une console et un PC** ; à essayer sur deux consoles |
| 9. Packaging | icône et LiveArea tirées de l'image titre du joueur (`livearea.py`), à voir sur console ; à faire : mentions de tiers |

## Essai sur PC (2026-12-03)

`tests/host_smoke.cpp` joue la même partie que l'hôte Vita, sans fenêtre. Compilé avec
w64devkit x86 2.11.0 (GCC 16.2, `i686` ; à retélécharger si le dossier temporaire a été nettoyé), pile de 8 Mo, `tests/win32` dans les includes,
`-static -lpsapi`.

| Carte | Pas | Résultat | Unités IA | Pas moyen / pire | Rendu | Mémoire |
|---|---|---|---|---|---|---|
| Weave | 24 000 | en cours | 131 | 0,13 / 6,1 ms | 2,3 ms | non mesurée |
| Challenger | 19 811 | défaite du joueur inactif | 109 | 0,02 / 1,4 ms | 2,3 ms | 65 Mo |
| Astral Balance | 23 941 | défaite du joueur inactif | 139 | 0,03 / 2,4 ms | 2,3 ms | 65 Mo |

Sélection, déplacement et chargement des sons vérifiés (le mixage n'a pas été écouté).
Sauvegarde, restauration puis 48 pas rejoués : état identique. Sur Weave l'IA n'attaque pas :
limite déjà documentée par StarDroid (`docs/FIXES-0.45.md`).

## Premier essai sur console (2026-12-03)

Le jeu démarre, s'affiche et répond, mais il est lent (constat de l'utilisateur, sans mesure :
le journal ne contenait que la ligne `openbw_init`, cause non élucidée, journal réécrit).

Profil du rendu sur PC : brouillard 38 %, conversions RGBA et recopies 46 %, tuiles 11 %.
`src/fast_draw.h` remplace ces boucles ; l'hôte lit l'image à palette et l'écrit directement
dans la texture. Dessin sur PC : 2,3 ms -> 0,2 ms, plus la conversion finale, hors de ces 0,2 ms.

Vérifié par empreinte de toutes les images (3 cartes, caméra balayant la carte) :
`host_smoke ... compare [direct]`, à comparer avec un moteur préparé sans `use_fast_drawing`.
Deux empreintes sont possibles sur Weave, aussi avec l'ancien dessin : le moteur utilise
l'horloge réelle pour certains effets.

## Mesures sur console, rendu optimisé (2026-12-03)

Weave, début de partie, 95 s, 19 relevés :

| Mesure | Valeur | Limite |
|---|---|---|
| Vitesse de la partie | 23,6 à 24,0 pas/s | 23,8 pas/s (atteinte) |
| Affichage | 35,7 à 39,8 images/s | 60 images/s |
| Simulation, par pas | 0,36 à 0,76 ms, pire 18,8 ms | 42 ms |
| Dessin, par image | 13 à 15,7 ms, pire 44 ms (premières secondes) | 16,7 ms pour le total |
| Conversion palette -> RGBA | 11,6 ms | |
| Présentation | 0,18 ms | |
| Tas | 60 à 61 Mo | 224 Mo |

Le coût est dans le dessin et la conversion, sur un seul coeur. La simulation ne pèse presque
rien à ce stade. Grosse bataille et sons : non mesurés.

## Dessin sur trois coeurs

`src/workers.h` répartit tuiles, brouillard et envoi de l'image sur les coeurs 0, 1 et 2 (le fil
principal est fixé sur le coeur 0). La mini-carte ne divise plus par pixel et ne relit plus les
tables de tuiles ; le fond n'est effacé que si la vue dépasse la carte.

Images identiques à l'ancien dessin sur Weave, Challenger et Astral Balance (4 896 pas, caméra
balayant la carte, threads actifs). PC : 0,21-0,24 -> 0,14-0,15 ms.

Console, Weave, 120 s : dessin **15 -> 6,5 ms** (tuiles 1,05, sprites 1,85, brouillard 2,4,
mini-carte 0,86), mais conversion **11,6 -> 19,8 ms**, donc toujours 37 images/s. Les textures SDL
sont en mémoire vidéo (CDRAM), écrite sans cache : des écritures de 4 octets y coûtent plus cher
que celles de 16 octets d'avant, et trois coeurs ne vont pas plus vite que le bus.

## Texture à palette

`Screen` transforme la texture SDL en texture GXM `P8_ABGR` : 1 octet par pixel au lieu de 4, les
couleurs sont cherchées par le GPU, la palette est rangée après les pixels. SDL n'offre pas ce
format : `gxm_texture()` lit ses structures internes et refuse tout ce qui ne correspond pas à ce
qui est attendu (repli sur la conversion par le CPU, en écritures de 64 octets). Le journal dit
`UPLOAD palette` ou `UPLOAD rgba`. Vérifié avec SDL 2.32.8 : à revoir si SDL change.

Console, compteur lu par l'utilisateur : **60 images/s, vitesse 100 %, couleurs correctes**.
Journal (13 relevés) : dessin 6,0 à 6,4 ms, envoi 3,2 ms, présentation 6,6 à 7,2 ms dont l'attente
de l'écran, soit environ 6 ms libres par image. Grosse bataille : pas encore mesurée.

## Contrôles et son (étape 5, 2026-12-03)

`src/controls.h` traduit manette et écran tactile avant en entrées du moteur, sans SDL. Le schéma
suit les réglages par défaut d'Android (`GamepadControls.java`), adapté aux boutons de la Vita ;
la liste complète s'affiche avec START (pause). L sert de Maj (ajouter à la sélection, ordre à la
suite) et enregistre les groupes 1 à 4 avec les flèches. Les commandes sont retrouvées par leur
type (`C_ATTACK`...), pas par leur raccourci clavier, qui dépend de la langue des données.

`src/panels.h` dessine ce que l'hôte pose sur le jeu (voir « Pause et messages »). Les libellés des
commandes viennent des données du joueur. Le cadre de sélection est dessiné par l'hôte.

Son : mixage par blocs de 128 échantillons, pour ne pas bloquer le jeu qui lance un son. Le journal
donne `AUDIO` au démarrage et `SOUND` toutes les 5 s (temps de mixage, voix actives). Musique :
voir « Musique » (2026-12-07).

`controls_test DATA_DIR MAP PREFIX` joue une partie avec la manette et le doigt : 42 vérifications
(bataille de test et console comprises), 0 échec sur Weave, Challenger et Astral Balance. Il écrit des images de l'interface et le son joué
(voix présentes, aucun écrêtage ; pas écouté).

## Bataille de test (étape 6, 2026-12-04)

SELECT + CARRÉ fait apparaître deux armées de 104 unités (48 marines, 16 lance-flammes, 12 Goliath,
12 tanks, 16 Wraith) à gauche et à droite du centre de l'écran, qui attaquent l'autre côté :
`src/battle.h`. On peut répéter pour en ajouter. Le compteur affiche les unités, le journal ajoute
`BATTLE made=...` et, dans chaque ligne `PERF`, `units=` et `bullets=` (tirs en vol).

Sur PC (32 bits, 30 s de combat, 208 unités créées sur les 3 cartes) : pas de jeu 0,30 à 0,37 ms
en moyenne, pire 2,9 à 8,8 ms ; jusqu'à 100 tirs en vol. Sur console : à mesurer. Critère de
l'étape 6 : `VITESSE` reste à 100 % (pas de jeu sous 42 ms) et l'image ne tombe pas sous 30.

**VPK « pire cas »** (`build.py --worst-case` → `StarDroid-worst-case.vpk`, titre « StarDroid Vita
(pire cas) ») : 3 s après le début, la bataille démarre seule au milieu de la carte et la caméra y
va ; un camp tombé sous 52 unités reçoit une nouvelle armée (`Arena`, journal `BATTLE wave=...`),
et la partie ne peut plus se terminer. Premier essai sur console : la bataille était lancée à côté
de la base, les vainqueurs l'ont détruite et la défaite a arrêté la partie. Sur PC, 2 minutes sur
les 3 cartes : 14 ou 15 vagues, 103 à 295 combattants en permanence, pas de fin de partie.

Premier essai du pire cas sur console (`build-native/vita-logs/log-pire-cas.txt`) : vitesse tenue
(23,5 pas/s), mais 16 à 32 images/s. Tout passait sur un cœur : pas de jeu 16 à 25 ms (0,5 ms en
partie normale), dessin 12 à 23 ms dont 15 ms pour les unités. Sur PC, la moitié du pas part dans
les chemins courts autour des autres unités (`pathfinder_find_short_path`), puis la recherche de
cibles (10 %) ; `-O3` n'y change rien.

Optimisations :
- les unités se dessinent en 8 bandes horizontales sur les 3 cœurs (`prepare.py band_sprites`,
  `fast_draw.h Band`) : chaque bande dessine tous les sprites découpés à ses lignes, l'image est
  identique au pixel près (comparé sur PC, 3 cartes × 178 images, avec sélection, cercles et
  barres de vie ; seule la minicarte diffère d'un dessin à l'autre, même sans bandes) ;
- le mixage du son quitte le cœur du jeu pour ceux des aides (`audio_cores` dans le journal) ;
- le VPK « pire cas » chronomètre les parties d'un pas (ligne `SIM` : `units`, dont `path`,
  `bullets`, `thingies`, `triggers`).

Deuxième essai (`log-pire-cas-2.txt`, unités sur un cœur / en bandes toutes les 15 s) : unités
10,6 à 13,1 ms sur un cœur, 6,2 à 8,3 ms en bandes ; 20 à 24 images/s sans bandes, 26 à 35 avec.
Le pas de jeu reste à 16 à 23 ms, dont 8 à 15 ms de chemins courts. Ensuite :
- chaque bande saute les sprites hors de ses lignes (hauteur pré-calculée : images, cercle de
  sélection, barres de vie) ;
- un sprite coupé par une bande ne perd que des lignes : `draw_frame` garde sa boucle rapide,
  le test pixel par pixel ne sert qu'aux coupes à gauche et à droite. Sur PC (Challenger, 60 s),
  unités 0,267 → 0,212 ms, 0,40 ms sur un cœur ; pixels identiques sur les 3 cartes ;
- couper les bandes là où les sprites pèsent autant a été essayé : plus lent, le partage
  dynamique équilibre déjà les bandes égales ;
- la copie de l'image vers la texture (`upload`, ~4 ms) part sur les 2 autres cœurs pendant que
  le cœur du jeu calcule les pas suivants (`workers.h launch/join`, `fast_draw.h IndexedUpload`) ;
  l'image s'affiche donc après ces pas. Le VPK « pire cas » alterne toutes les 15 s copie en
  parallèle des pas / copie attendue tout de suite (`async=1/0` dans `SIM`), et donne le temps
  cumulé des bandes et ce qu'en tirent 3 cœurs (`bands work=… span=…`).

Troisième essai (`log-pire-cas-3.txt`, 260 à 380 unités, vitesse tenue à 23 à 24 pas/s) :
- copie en parallèle des pas : 39,5 images/s en moyenne (28 à 56), contre 32 (24 à 38) quand elle
  est attendue ; elle ne coûte plus que 1,6 ms au cœur du jeu au lieu de 4,2 (les images sans pas
  de jeu l'attendent encore) ;
- unités 1,8 à 8,8 ms (6,2 à 8,3 avant) ; les 3 cœurs tirent 2,65 fois plus vite des bandes
  (`span` ≈ `work` / 2,65), il reste ~1,3 ms hors bandes (tri, hauteurs, synchronisation) ;
- le pas de jeu reste à 13 à 25 ms, dont 5 à 14 ms de chemins courts : c'est lui qui fait tomber
  l'image vers 25 à 28 dans les pires fenêtres. Les pointes à 80-250 ms tombent sur la création
  d'une vague de 100 unités (le banc d'essai, pas le jeu).

Chemins courts (`prepare.py fast_short_paths`, `src/short_path.h`), mêmes étapes et mêmes
chemins : sur PC, après 240 s de bataille sur les 3 cartes, l'état de la partie est identique
(checksum du banc), les tests de contrôle passent. Une recherche faisait ~42 expansions de nœud
et ~120 allocations ; maintenant :
- plus d'allocation (682 → 80 par pas) : les zones visitées s'arrêtent déjà à 129 colonnes de
  10 intervalles, les autres tampons gardent leur mémoire d'une recherche à l'autre ;
- les unités autour d'un nœud viennent de ce que la recherche a déjà lu dans le unit finder
  (il ne change pas pendant une recherche), au lieu de relire chaque unité de la bande ;
- insérer une colonne visitée déplace 8 octets par colonne, plus ses intervalles ;
- un nœud se retrouve par sa position dans une table, plus en parcourant les 250.
Challenger, 90 s : chemins courts 0,442 → 0,330 ms par pas (−25 %), unités 0,616 → 0,502.
Sur console (`log-pire-cas-4.txt`, 223 à 385 unités, vitesse tenue) : chemins courts 9,9 → 7,4 ms
par pas en moyenne (−26 %), pas de jeu 17,9 → 15,9 ms (−11 %) ; 38,9 images/s avec la copie en
parallèle, 33,7 sans. Les fenêtres les plus basses (22 à 25 images/s) tombent sur deux vagues
créées d'affilée (pointes à 90-98 ms). La console prenait 2,3 à 4 ms au lieu de 1,1 dans une
partie des fenêtres (`hud=`).

Console plus légère (2026-12-06), mêmes pixels : sur PC, l'image du HUD est identique (empreinte
du canevas) sans sélection, avec 1 unité, 12 unités et un bâtiment, à la première image comme
aux suivantes. Avec une sélection, la console faisait ~220 allocations par image (6 à 30 maintenant) :
- les textes du moteur (`text_query`) ne sont redécoupés que s'ils changent (`Parsed`) ;
- les cases de la grille de commandes sont gardées tant que la carte, le type, le mode et la page
  ne changent pas ; une case copiée partage sa commande au lieu de la recopier ;
- `Font::draw` réutilise ses lignes ; les armes se trient sans tampon ;
- les images (`Image::draw`, fils de fer) coupent les bords une fois par ligne et sautent ou
  copient 4 pixels d'un coup ;
- le moteur ne fait plus la version RGBA des fils de fer pour la console (`wire_rgba_wanted`,
  gardée pour les tests).
Sur PC : 0,081 → 0,046 ms avec 12 unités (−41 %), 0,069 → 0,039 avec une (−43 %), 0,063 → 0,035
avec un bâtiment (−44 %). Tests de contrôle : 0 échec sur les 3 cartes.

Le monde n'est plus dessiné sous la console (`prepare.py stop_above_console`) : la console
calcule la première ligne qu'elle cache d'un bord à l'autre, ses pixels opaques plus le cadre de
la mini-carte que le moteur remplit à chaque image (`Hud::hidden_from`, ligne 439 sur 544), et la
donne au moteur (`vita_drawn_height`) ; tuiles, sprites et brouillard s'arrêtent là. Ce qui reste
dessous date de l'image d'avant et la console le recouvre en entier ; rien de ce qu'elle dessine
ne relit l'image. Vérifié sur PC sur les 3 cartes, 480 images chacune, caméra en haut, au milieu,
en bas et dans les coins : l'image finale (monde et console) est la même qu'avec tout le monde
dessiné, sur un canevas rempli de déchets avant (seule la mini-carte n'est pas comparée : le
moteur la refait en entier à chaque image, et elle change d'un rendu au suivant). Sur PC, tuiles
et brouillard −13 % en moyenne (rien à gagner en bas de la carte, où le monde s'arrête déjà
au-dessus de la console). Tests de contrôle : 0 échec.

Sur console (`log-pire-cas-5.txt`, `StarDroid-2026-12-06-pire-cas-console.vpk`, HUD et coupe,
comparé au log 4 ; parties jouées à la main, 284 unités en moyenne contre 297) : console 3,21 →
2,23 ms avec une sélection (−31 %), 1,34 → 0,97 sans (−28 %) ; tuiles 1,93 → 1,73 ms (−10 %),
brouillard 2,35 → 1,99 (−15 %), dessin 13,6 → 11,6 ms (−14 %) ; 44,4 images/s avec la copie en
parallèle (38,9 avant), 38,8 sans (33,7). Pire fenêtre : 21 images/s juste après une 9e vague
(382 unités, pas de jeu 22 ms).

## Console classique (étape 7, 2026-12-04)

`src/hud/hud.h` porte `NativeHud.java` : console de la race du joueur, ressources en haut à droite,
fil de fer et vie de la sélection (unité seule ou groupe), file de production et barre de
progression, armes et armures, passagers d'un transport, grille de commandes avec les icônes
d'origine, messages du moteur au-dessus de la console. `src/hud/art.h` lit les PCX, GRP, BIN, TBL
et les polices FNT, chiffrées dans les données classiques (clé tirée de `font/font.gid`, comme
`ClassicFontCipher.java`).

Dessin : par le CPU, dans l'image indexée du moteur, après son rendu et avant l'envoi au GPU,
à l'échelle 1:1. La mise en page d'origine (640x480) est posée en bas de l'écran ; le milieu de la
console est prolongé comme sur Android. Le monde s'arrête 104 pixels plus haut (commande 21). Les
couches fixes sont préparées une fois et copiées par segments opaques : sur PC, moins de 0,1 ms
par image ; la ligne `PERF` donne `hud=` sur console.

Deux crochets dans le moteur (`prepare.py`, `add_hud_hooks`) : la mini-carte dessinée et cliquée
dans le cadre de la console, et les fils de fer aussi en indices de palette. Les positions des
commandes viennent de `commands.json`, converti en `native-engine/vita_commands.h`.

Commandes : toucher un bouton de la console, ou y amener le pointeur et CROIX ; R + FLÈCHES encadre
une commande et affiche sa description (coût, prérequis), CROIX la lance ; MENU met en pause.
Une commande qui attend un lieu ou une cible (construire, déplacer, attaquer, point de
ralliement, atterrir) ôte le cadre même si R reste enfoncé : le pointeur apparaît là où il était,
CROIX la donne sur le terrain, ROND ou TRIANGLE l'annule, les flèches ne rappellent pas de groupe ;
le cadre revient ensuite tant que R est tenu (2026-12-07 ; avant, il fallait lâcher R pour valider).
`controls_test` : dépôt posé et point de ralliement du centre de commandement donnés R tenu.
Sticks (2026-12-07, jugés trop lents sur console) : pointeur 1 000 px/s à fond (640 avant), caméra
1 300 (900 avant) ; poussés au bout, ils accélèrent jusqu'à 1,75 fois en 0,35 s ; courbe moins
creuse à mi-course. `controls_test` : l'écran traversé en 37 images (0,6 s, 89 avant), une poussée
d'un quart déplace de 22 px en une demi-seconde.

## Captures et version 0.02 (2026-12-22)

- `tests/shots.cpp` (PC) : des ordinateurs jouent entre eux, l'image est prise du côté d'une race au plus
  fort des tirs. `shots DONNEES CARTE SORTIE GRAINE MINUTES RACE` ; une partie de 20 minutes : moins de 3 s.
  Captures choisies, en anglais : `dist/vita/captures/`. Elles montrent les images du jeu de Blizzard.
- Corrigé : « The New Dominion » (Zergs 3) avec les CD anglais. Un bloc d'une voix du briefing contient plus
  d'échantillons que sa place et le moteur refusait le fichier ; il s'arrête maintenant au bloc plein
  (`stop_full_sound_blocks`, `prepare.py`). Les CD français passaient déjà par `campaign.mpq`.
- `campaign_test` sur les 64 missions, CD anglais : 0 échec. `controls_test` : chars et Goliaths pris sans
  leur tourelle.
- VPK : `StarDroid-2026-12-22-v0.02.vpk` (pour soi) et `StarDroid-Vita-public.vpk` (0.02).
- Images du VPK public (icône, fond, LiveArea) : `vita/art/`, dessinées par le calcul par `vita/art/art.cpp`,
  sans rien prendre au jeu ni à une banque d'images. Pour les refaire : `g++ -O2 -std=c++17 vita/art/art.cpp -o art`,
  `art DOSSIER` (30 s ; `art DOSSIER .6` pour un essai rapide), puis `python vita/livearea.py --own DOSSIER` (PNG de 256 couleurs, demandés par la Vita).

## Sélection rapide (2026-12-22)

`src/selection.h` et `src/controls.h`. Seule la sélection locale change, comme par un clic : le moteur
l'envoie avec l'ordre suivant, donc rien de nouveau pour le réseau ni les replays. Toujours 12 unités.

- **Aimant** : CROIX prend l'unité sous le pointeur, sinon la plus proche à moins de 28 px (les siennes
  d'abord, les unités avant les bâtiments). Le pointeur ralentit sur une unité mobile pas encore
  choisie : 0,55 fois sa vitesse, 0,8 stick à fond.
- **Cercle** : CROIX maintenue 0,3 s sans bouger, un cercle grandit (24 à 200 px, 240 px/s) et
  sélectionne à mesure les combattants, sinon les ouvriers, sinon le reste ; il s'arrête à 12.
  Le stick en fait le cadre d'avant, depuis le point de départ ; L tenu ajoute.
- **R + CARRÉ** : 12 combattants à l'écran, du milieu vers les bords ; encore : les suivants, puis de
  nouveau les premiers. Combattant : attaque ou a de l'énergie ; ni ouvriers, ni transports,
  Overlords, Observers ou mines.
- **R + TRIANGLE** : l'ouvrier inactif suivant, la caméra sur lui (« Aucun ouvrier inactif. » sinon) ;
  quand une commande attend, l'annule comme avant.
- Réglages à revoir sur console : `kReach`, `kRingMs`, `kRingSpeed`, et les deux ralentissements.
- Tests : `controls_test` (16 marines près de la base, image `-circle`).

## Pause et messages (2026-12-22)

`src/panels.h` remplace le petit texte vert en capitales de l'hôte (`overlay.h`, supprimé) : des
panneaux dans les polices du jeu et les cadres des écrans multijoueur (`campaign/skin.h`, commun avec
`Menu`), composés par le processeur seulement quand leur contenu change, puis gardés en texture.

- **Pause** (START, ou MENU de la console) : le jeu assombri et un menu, HAUT/BAS et CROIX ou le
  doigt : Reprendre, Sauvegarder, Commandes, Quitter la partie (Menu des missions en campagne, avec
  les objectifs). ROND ou START reprend : ROND ne quitte plus la partie. En réseau : pas de
  sauvegarde, et la partie continue. Pendant un replay : la vitesse et la vue (GAUCHE DROITE aussi).
- **Sauvegarder** : les emplacements ; CROIX enregistre, au doigt toucher deux fois la ligne.
- **Fin** : victoire, défaite, fin du replay, réseau perdu : un panneau, CROIX et ROND ou le doigt.
- Annonces en haut (en bas pendant la pause), état du replay en haut, texte des chargements.
- Le compteur (images/s, vitesse, dessin, envoi, unités) est caché au départ : SELECT + TRIANGLE
  l'affiche. Les lignes `PERF` du journal ne changent pas.
- Écrans bleus : les deux verts de `palnl` (`tfont.pcx`) deviennent bleu clair et blanc
  (`Style::load_blue`). Le menu principal, la campagne et les ressources gardent le vert d'origine.
- Tests : `controls_test` (navigation, doigt, images `-pause`, `-slots`, `-help`, `-replay`,
  `-victory`, `-lost`), `campaign_test` (les objectifs tiennent), `save_test` (largeur des textes
  dans les 4 langues), `art_test` (chargements).

Portraits animés (2026-12-06) : `src/hud/portrait.h` porte `NativePortrait.java`. Vidéos d'attente
tirées selon les poids de `arr/portdata.dat`, vidéos parlantes quand l'unité parle, le portrait de
l'unité qui vient de sortir pendant sa voix, et le bruit de réglage (180 ms) à chaque nouvelle
sélection. Les vidéos SMK (60x56, `vendor/libsmacker`) ont leur propre palette, faite des couleurs
du jeu : 93 à 100 % des pixels gardent le même indice, les autres prennent la couleur la plus
proche. Chaque vidéo est ouverte et décodée une fois, à sa première lecture, puis gardée en indices
(~34 Ko, 24 au plus) : un portrait change de vidéo toutes les secondes environ. Le bruit est une
part de pixels gris qui décroît (Android pose un voile gris par-dessus). La pause fige la vidéo.
Les icônes de commande prennent les couleurs de `ticon.pcx` comme sur Android (sans effet visible
sur les cases vides de la console terrane, dont c'est le dessin). Le moniteur des transmissions de
mission n'est pas encore là.
Sur PC, à 60 images/s : la console coûte en moyenne la même chose qu'avant (0,039 ms avec une unité
contre 0,038, 0,051 avec 12 contre 0,050, 0,041 avec un bâtiment contre 0,039). Tests de contrôle :
0 échec sur les 3 cartes.
Sur console (`log-pire-cas-6.txt`, `StarDroid-2026-12-06-pire-cas-portraits.vpk`, comparé au log 5 ;
partie jouée à la main jusqu'à la 10e vague, 281 unités en moyenne contre 284) : console 2,17 ms
avec une sélection contre 2,23, 0,96 sans contre 0,97, donc rien de mesurable ; mémoire +0,5 Mo
à la même image (vidéos gardées) ; 43,2 images/s en moyenne (41,8), 47,0 avec la copie en
parallèle (44,4), 39,4 sans (38,8). Pire fenêtre : 25,6 images/s après la 9e vague (21 avant),
sprites 7,7 ms. Aucun plantage ; affichage vérifié à l'œil sur la Vita.

## Campagne (étape 7, 2026-12-06)

Données : les missions sont dans les archives des CD. L'`INSTALL.EXE` de chaque CD contient
l'archive MPQ après le programme d'installation ; `src/archive_vita.h` la cherche (en-tête
`MPQ\x1a` sur une limite de 512 octets, dans les 4 premiers Mo) et lit à partir de là : pas
d'extraction. L'archive du CD va dans l'emplacement 3 et le moteur lance la mission par son code
(`openbw_init_campaign`), comme sur Android. `prepare.py` convertit `missions.json` en
`native-engine/vita_missions.h` (64 missions, dont les cachées).

`campaign_mpq.py` ne garde que les fichiers des missions, listés par l'application Android
(`app/src/main/assets/missions/*-files.txt`) : 1 346 fichiers, 151 Mo, copiés tels quels (même
compression), les fichiers chiffrés selon leur position l'étant à nouveau pour leur nouvelle place.
42 noms de ces listes sont cités par les cartes mais absents des CD eux-mêmes. Vérifié sur PC : les
1 346 fichiers lus par le moteur sont identiques à ceux des CD, et `campaign_test` donne les mêmes
résultats. Une voix, `zerg03/.../z3b01uza.wav`, n'est décodée ni depuis le CD ni depuis
`campaign.mpq` (`decompress_adpcm: attempt to write past end`). L'hôte prend `campaign.mpq`
avant les fichiers des CD. Le fichier produit contient des données de Blizzard : il reste sur le PC
et la console du joueur, jamais dans le dépôt (`build-native/` est ignoré).

Écrans (`src/campaign/`), dessinés en 640x480 puis agrandis à la hauteur de l'écran (voir « Plein
écran »), avec la palette de chaque écran (la texture à palette change de couleurs à la volée) :
- **menu** (`menu.h`) : voir « Menus en entonnoir » ; une race ouvre les missions de son épisode,
  une case cochée par mission gagnée (`ux0:data/StarDroid/campaign.txt`), et toutes jouables comme
  sur Android. Sans le CD, ses missions sont grisées avec la marche à suivre.
- **briefing** (`briefing.h`, `story.h`) : la mise en page `rez/glurdy?.bin` de la race, les quatre
  portraits derrière la vitre des moniteurs (doublés, une ligne sur deux assombrie, plus sombres
  quand ils se taisent), le cadre allumé de celui qui parle, le texte qui défile avec la voix, les
  objectifs. CROIX/START commencer, ROND retour, TRIANGLE rejouer ; les boutons se touchent aussi.
  Les vidéos de la mise en page (`glue/ready?/*.smk`) jouent où elle les place : le projecteur
  terran s'allume (`proj.smk`, une fois), puis son faisceau (`proloop.smk`) et la planète
  (`start.smk`, en fondu) ; le cristal zerg (`start.smk`), sa lueur quand « Commencer » est choisi
  (`starton.smk`) et les gouttes (`Drip.smk`) ; le cristal protoss (`Glow.smk`) et son anneau
  (`Ring.smk`). Dessinées dans l'ordre de la mise en page, donc sous le cadre d'« Annuler » ;
  « Commencer » vient des données.
- **en mission** : les transmissions (voix, portrait de celui qui parle dans la console, texte
  au-dessus), les messages des déclencheurs, le compte à rebours des missions chronométrées. En
  pause : les objectifs et le menu (voir « Pause et messages »).
- **fin** : victoire → CROIX mission suivante (celle que nomme la carte, sinon la suivante de
  l'épisode) ; défaite → CROIX recommencer ; ROND menu.

Sur PC (`tests/campaign_test.cpp`, archives lues dans les `INSTALL.EXE`) : navigation du menu,
progression, enchaînement des missions, puis 7 missions (une par épisode et le tutoriel) : briefing
complet avec ses voix (Boot Camp 166 s, Wasteland 68 s...), 3 minutes de jeu, image en pause.
Transmissions vues en jeu sur 4 des 7. Contrôles : 0 échec sur les 3 cartes. Sur console : fonctionne
(`StarDroid-2026-12-06-campagne-mpq.vpk` avec `campaign.mpq`). Le build « pire cas » va toujours droit à sa bataille.

## Sauvegardes (étape 7, 2026-12-06)

Six emplacements, `ux0:data/StarDroid/saves/slot1.sav` à `slot6.sav` (`src/campaign/saves.h`).
En mission ou en escarmouche : START (pause), puis Sauvegarder ouvre la liste ; HAUT/BAS choisit,
CROIX enregistre, ROND annule. Au menu, « Charger une partie » liste les emplacements (titre, temps
de jeu, date) ; la partie chargée reprend en pause (« Partie chargée. »), Reprendre la relance.

Contenu : l'instantané du moteur (`native/save_state.h`, comme sur Android : monde, hôte,
caméra), plus ce que la Vita ajoute pour la campagne (`Story::save`) : objectifs, messages,
portraits, voix en cours et sa position. Au chargement, la même mission (ou la même carte) est
relancée, puis l'instantané restauré, sans briefing. Fichier : `SDVSAVE1`, version, champs,
puis une empreinte FNV-64 : un fichier abîmé est refusé, jamais chargé. Écriture dans un `.new`
puis renommage : une coupure ne casse pas l'ancien.

Sur PC (`tests/save_test.cpp`, 28 vérifications, 0 échec) : missions 1, 101, 401 et la bataille
rapide ; chaque partie est enregistrée après 75 s, relue, continuée 40 s ; puis rechargée et
continuée 40 s : monde identique octet pour octet, même empreinte de simulation, même caméra.
Aussi : la liste du menu, le refus d'un fichier abîmé. Sur console : à essayer.

## Langues (étape 7, 2026-12-06)

L'interface de la Vita (menu, briefing, aide, pause, messages, compteur) existe en anglais,
français, allemand et espagnol (`src/text.h`, 199 textes ; `tr()` rend le texte en cp1252 pour les
polices du jeu, qui ont les accents). Par défaut : la langue de la console ; sinon la ligne
« Langue » du menu principal (CROIX ouvre la liste), gardée dans `ux0:data/StarDroid/settings.txt`
(`language=fr`). Les textes du jeu lui-même (briefings, transmissions, unités) restent dans la
langue des données, ici l'anglais, comme les titres des missions (`missions.json`). Pas de russe :
il faudrait des caractères cyrilliques dans les polices et des données russes.
Sur PC : tous les textes présents et affichables dans les 4 langues, lignes de la pause dans leur
cadre, menu en français vérifié à l'œil. Sur console : à essayer.

## Données en français (2026-12-06)

Les voix (unités et campagne) et les textes du jeu viennent des données, pas de l'interface de la
Vita. `localized_data.py` les fait depuis les CD d'une autre langue :

    python vita/localized_data.py STARCRAFT.ISO BROODWAR.BIN D:/Jeux/Starcraft SORTIE [--language fr]

Les CD : image `.iso`, image `.bin` (secteurs de 2352 octets, mode 1 ou mode 2) ou leur
`INSTALL.EXE`. Le troisième argument : une installation 1.16, quelle que soit sa langue. Dans SORTIE,
les quatre fichiers à mettre à la place des anglais dans `ux0:data/StarDroid/` (214 Mo) :
- `StarDat.mpq`, `BrooDat.mpq` : rangés tels quels dans l'archive de chaque CD (l'installateur les
  copie). Les patchs avaient ajouté à `StarDat.mpq` les polices (`font\font*.fnt`, `font.gid`) :
  elles sont reprises de l'installation, puisque le menu en a besoin.
- `Patch_rt.mpq` : celui de l'installation. Il contient ses textes et ses dialogues en anglais,
  allemand, espagnol, français, italien et portugais (une entrée par langue), et le moteur lit la
  première trouvée, quelle qu'elle soit : seules les versions de la langue choisie sont gardées
  (23 fichiers). Sans ça, les noms d'unités sortaient en allemand.
- `campaign.mpq` : comme `campaign_mpq.py`, depuis les CD de la langue.

Vérifié sur PC avec les CD français : les 1 156 voix citées par les cartes françaises sont dans
`campaign.mpq` (mêmes 42 absents qu'en anglais, absents des CD) ; les 678 + 156 répliques d'unités
diffèrent toutes de l'anglais ; `save_test`, `campaign_test` et `controls_test` : 0 échec ; briefings,
transmissions, objectifs et console (« Centre de Commandement ») en français, vérifiés à l'œil.

Titres des missions (`src/campaign/titles.h`) : `missions.json` les donne en anglais. Chaque carte
écrit le sien en tête de ses objectifs, dans sa langue et en capitales (`TERRAN 1: "LES TERRES
DESERTIQUES"`) ; les cartes de Brood War l'ont aussi comme nom de carte (SPRP), avec casse et
accents (« Coup d'Envoi »). Celles de StarCraft gardent un nom laissé par l'éditeur (« T1)
Wasteland », « Untitled Scenario »), même sur le CD français. Règle : le titre des objectifs, ou
le nom de la carte s'il dit la même chose ; sans titre d'objectifs, le nom d'une carte de Brood
War (Ground Zero, Birds of War, Dark Origin) ; le tutoriel, qui n'a ni l'un ni l'autre, est
traduit par l'interface. Une archive dont la plupart des titres sont ceux de `missions.json` est
anglaise et garde ces derniers. Les 64 cartes sont lues à l'ouverture du menu, une fois par
archive (emplacement 9) : 71 ms sur PC, 63 ms sur console (`TITLES` dans `log.txt`, 2026-12-07).
Utilisés par le menu, le haut du briefing et les sauvegardes. `campaign_test` : 63 titres des
cartes françaises (épisodes I à III en capitales, IV à VI comme « La Fuite d'Aiur ») ; avec les
données anglaises, les 64 de `missions.json`, inchangés.

## Musique (étape 7, 2026-12-07)

Le jeu lit sa musique sur le CD : 19 pistes `music\*.wav` (22 kHz, 16 bits, stéréo, ADPCM dans
l'archive), de 2 à 47 Mo une fois décodées. Décodées entières en `float` comme les sons, une piste
prendrait jusqu'à 94 Mo : elles sont lues pendant qu'elles jouent.

- `vita/music_mpq.py CD_STARCRAFT CD_BROODWAR SORTIE` : `music.mpq`, 22 pistes, 156 Mo, copiées
  telles quelles (rechiffrées pour leur nouvelle place). Les 19 de StarCraft, plus les trois de
  Brood War qui sont une autre musique : le premier thème de chaque race (45 à 47 Mo), rangés sous
  `broodwar\music\`. Les 16 autres du CD de Brood War sont les enregistrements de StarCraft
  recompressés (0,8 à 9 % des octets diffèrent par l'arrondi ADPCM) : laissés de côté.
- `src/music.h` : un fil à lui (pile de 256 Ko, cœurs 1 et 2 comme le mixeur) lit 4 s d'avance
  dans un anneau, par morceaux de 16 Ko ; le fil du son l'ajoute au mélange par blocs de 128, à
  48 kHz (interpolation linéaire), volume `naudio::music` (0,65). Elle continue pendant la pause,
  comme dans l'original. Une même demande ne la relance pas : le titre passe d'un écran à l'autre.
- `src/music_archive.h` : `music.mpq` (emplacement 8, à ce fil seul), sinon les archives des CD
  (`starcraft/INSTALL.EXE`, `broodwar/INSTALL.EXE`, `StarCraft.mpq`, `BroodWar.mpq`). Pour une
  mission de Brood War, sa propre piste d'abord.
- Quoi et quand : `title` au menu ; `trdyroom` / `prdyroom` / `zrdyroom` au briefing selon la
  race de la mission ; en partie, les trois thèmes de la race du joueur en boucle (ceux de Brood
  War pour ses missions et la partie rapide) ; à la fin, `?vict` ou `?defeat` une fois.
- Journal : `MUSIC music.mpq=found CDs=…` au démarrage, puis `MUSIC music\terran1.wav` à chaque
  piste (ou la raison d'un échec).

`music_test MUSIC_MPQ [CD_STARCRAFT CD_BROODWAR]` (18 vérifications, 0 échec, 10 s) : les 22 pistes
se décodent ; lues par morceaux (16 Ko, 7 777 o, retours en arrière), mêmes octets que décodées
entières ; jouées à 22 kHz, les échantillons exacts puis la fin ; à 48 kHz, deux pistes à la
suite sans trou ; répétition, même demande qui continue, nouvelle demande, piste absente
passée, arrêt silencieux, ajout borné aux sons ; depuis les CD seuls, la bonne version de
chaque piste. Sur console : fonctionne (essai du 2026-12-09).

## Cartes et scénarios (étape 7, 2026-12-08)

Les cartes du joueur, rangées comme dans le dossier `Maps` du jeu, en `ux0:data/StarDroid/maps/`
(quatre niveaux de sous-dossiers au plus).

- `src/maps.h` : chaque `.scm` / `.scx` est lu une fois (son `scenario.chk`, emplacement 10) ;
  son résumé (nom, joueurs, départs, taille, Brood War, scénario ou non) est gardé dans
  `ux0:data/StarDroid/maps.txt` selon le chemin et la taille. Ensuite seuls les dossiers sont
  relus à chaque retour au menu : une carte copiée par FTP apparaît sans relancer.
- Tri : une carte est un **scénario** (jouée avec ses réglages) si elle place des ordinateurs,
  des joueurs à secourir ou neutres, ou si ses déclencheurs font autre chose que ceux des
  cartes melee (victoire, défaite, ressources, objectifs, scénario suivant, commentaire, sous
  les conditions commande, amener, temps écoulé, adversaires, morts, toujours, jamais). Sinon,
  avec au moins deux départs, elle va dans la **bataille rapide**. Sur les 206 cartes d'origine :
  184 melee, 21 scénarios (`scenario/`, la campagne Enslavers de `campaign/`, six de
  `BroodWar/`), une illisible (`WebMaps/(2)Jacobs Ladder.scm`).
- **Partie personnalisée** : trois étapes, carte, partie, joueurs (voir « Créer une partie »).
  Départs tirés au hasard, IA d'Android (`configured_init`) ; règles de Brood War sauf en mode
  StarCraft avec une carte StarCraft.
- **Scénarios** : la carte comme une mission de la campagne (`custom_game.h`) : ses
  déclencheurs, forces, textes, voix et objectifs, son briefing s'il en a un, sa musique selon
  StarCraft ou Brood War. Le joueur prend le premier emplacement humain ; une race laissée au
  choix prend celle du menu. Les autres emplacements humains gardent leurs unités, inactives ;
  les ordinateurs de la carte suivent ses déclencheurs. Victoire : le scénario que la carte nomme
  (Set Next Scenario) s'il est dans le même dossier — la campagne Enslavers s'enchaîne —, sinon
  le menu.
- Les choix, l'onglet des cartes et la dernière carte jouée sont gardés dans `settings.txt` (les anciennes
  clés `opponents`, `computer_race` et `melee_map` se lisent encore).
- Sauvegardes : version 2, avec la façon dont la partie a été lancée (« skirmish me=1 race=2
  level=1 ai=2:2,0:2,3:1 ffa=1 », « teams=12121111 » par équipes, ou « scenario race=1 ») ; les fichiers de la version 1 se lisent encore.
- Journal : `MAPS 206 files, 185 melee, 21 scenarios, N read, T ms`, puis `SKIRMISH` ou
  `SCENARIO` au lancement.

`maps_test DATA_DIR DOSSIER_MAPS SORTIE` (34 vérifications, 0 échec) : le tri des 206 cartes
(325 ms la première fois, 5 ms avec `maps.txt`) ; la partie personnalisée (dossiers, réglages,
emplacements, chacun pour soi écrit et relu, carte gardée quand la liste change, mode StarCraft
sans les cartes Brood War, images `-custom.ppm` et `-scenarios.ppm`) ; une bataille rapide sur
Lost Temple contre trois ordinateurs (chacun passe de 5 à 15-17 unités en 2 min, alliés entre eux),
sauvée puis rechargée ; Enslavers 1 (briefing lu, ses déclencheurs donnent 1 000 minerais), sauvé
puis rechargé ; Wakka Wakka à deux. `save_test` et `campaign_test` : 0 échec.

## Chargements et LiveArea (2026-12-08)

- **Écrans de chargement** (`src/wallpaper.h`) : une image 640x480 du jeu, lue dans les données
  du joueur, élargie à 960 pixels (un quart de la hauteur coupé, moitié en haut, moitié en bas),
  avec « CHARGEMENT » et le nom de la mission ou de la carte par-dessus. Lecture des cartes au
  démarrage : l'image titre (logo gardé en haut). Campagne, bataille rapide, scénario et partie
  rechargée : l'écran de victoire puis de défaite de la race jouée, en alternance
  (`glue/pal{z,t,p}{v,d}/backgnd.pcx`). Écran noir si l'image manque.
- **LiveArea** (`livearea.py`) : `art_test` écrit l'image titre en `livearea-src/title.ppm` ;
  `livearea.py` en tire `sce_sys/icon0.png` (128x128, le visage du milieu), `pic0.png` (960x544),
  `livearea/contents/bg.png` (840x500) et `startup.png` (280x158), en PNG 8 bits à palette, avec
  un `template.xml` minimal (style `a1`, fond et image de la porte). `build.py` les ajoute au VPK.
- `art_test DONNEES SORTIE` (17 vérifications, 0 échec) : les sept fonds dessinés comme sur la
  console (`wall-*.ppm`), une image absente qui ne dessine rien, puis l'image titre entière.

## Menus en entonnoir (2026-12-08, retouchés le 2026-12-09)

Comme le jeu d'origine, un écran mène au suivant (`src/campaign/menu.h`), avec les mises en page
`rez/glu*.bin`, les fonds, les images et les boutons animés tirés des données du joueur. Les
vidéos d'un bouton (`glue_video.h`, `.smk` lues avec libsmacker) viennent aussi du `.bin` : chaque
contrôle y chaîne ses vidéos (nom, décalage, drapeaux : en boucle, assombrie hors choix, lueur
seulement sur le choix), d'où la lueur à sa place (`SingleOnFR.smk` à +46,+66), dans la langue des
données (`…OnFr.smk`), et les disques violets (`disk.smk`) sous les races.

1. **Menu principal** (`glumain`) : Un seul joueur, Multijoueur (le réseau local, plus bas), Éditeur de campagne (grisé), Quitter ; « Langue » en bas à gauche, à la place de
   « Revoir l'intro » (sans les panneaux `pintro` / `pcredit`, cachés dans l'original), qui ouvre
   la liste des quatre langues.
2. **Choisissez le type de partie** (`glugamemode`) : l'image d'origine `palmm/retail_ex.pcx`
   (cadre rouge et les deux logos) sur le menu assombri.
3. **Campagne** (`glucmpgn`) : les trois races en vidéo sur leur disque, assombries sauf la
   choisie ; StarCraft : Zerg, Terran, Protoss ; Brood War : Terran (V), Protoss (IV, plus bas),
   Zerg (VI) avec `glue/expcampaign/x*.smk` — les données n'ont pas `gluexpcmpgn.bin`, les places
   sont relevées sur une capture de l'original. Légendes d'origine (race, épisode), la race du
   premier épisode pas fini choisie d'office ; les flèches vont de gauche à droite. Puis Charger
   Partie, Jeu Personnalisé, Charger Replay (grisé), Annuler. Une race ouvre ses missions dans le
   dialogue d'origine (`campaign/phist.pcx`, « Choisir une Mission de Départ : », OK, Annuler) ;
   sans le CD, la bande de droite dit quoi copier.
4. **Partie personnalisée** : depuis le 2026-12-20, trois écrans à nous à la place de `glucustm`
   (voir « Créer une partie »), sur le fond d'origine `palnl`.

Les autres cadres (langues) ont l'intérieur assombri et transparent des dialogues d'origine.

**Plein écran** (`src/campaign/fit.h`) : les écrans d'origine (menus et briefing) sont dessinés en
640x480 puis agrandis à la hauteur de la Vita (725x544, ×1,13, chaque pixel pris au plus proche).
Les bandes de 117 px sur les côtés montrent le fond de l'écran agrandi à la largeur, flou et au
tiers de sa lumière (calculé une fois par fond, couleurs cherchées dans la palette à la demande),
ou du noir pour la campagne. Sur le fond `palnl` (listes, création de partie), pas de bandes : l'image
couvre tout l'écran (`wide_background`, 2026-12-21). Les messages vont en haut de la bande de droite
(plus d'aide des touches en bas à gauche), le titre de la mission en haut à gauche du briefing ; le toucher est ramené aux
coordonnées 640x480.

Touches : FLÈCHES choisir, CROIX valider, ROND revenir d'un écran. Au doigt : toucher choisit,
toucher hors d'un cadre revient.

`campaign_test` (19 vérifications), `maps_test` (34) et `save_test` (28) parcourent ces écrans :
0 échec ; images `camp-main`, `camp-expansion`, `camp-races`, `camp-menu`, `camp-races-bw`,
`camp-missions-bw`, `maps-custom`, `maps-scenarios`, `save-menu*` vérifiées à l'œil et comparées
à des captures de l'original. Sur console : fonctionne (`StarDroid-2026-12-09-pleinecran.vpk`, essai du 2026-12-09).

## Essais sur console (2026-12-09)

Menus plein écran, toucher, vidéos des menus, écrans de chargement, LiveArea, cartes, musique,
grosse bataille et R tenu : fonctionnent (retour du joueur). Journal d'une partie rapide de 10 min
sur Ashrigo (4 joueurs, 100 à 239 unités) :
- `MAPS` : 206 fichiers (184 cartes, 21 scénarios) en 367 ms, 217 ms au retour au menu (`maps.txt`).
- `TITLES` : les 63 titres relus dans les cartes des CD en 1 647 ms à chaque lancement. Ils sont
  maintenant gardés dans `titles.txt`, tant que les archives gardent leur nom et leur taille.
- `PERF` : 60,3 images/s en médiane, 55,6 au pire relevé ; dessin 8,8 ms, pas de jeu 2,3 ms ; tas
  de 64 à 84 Mo. Saccades isolées : une image de plus de 34 ms dans 41 des 322 relevés de 5 s
  (jusqu'à 78 ms, 186 ms au tout début), un pas de jeu de plus de 34 ms dans 27 (jusqu'à 86 ms).
- `SOUND` : mixage de 1,7 ms en médiane par appel (21 ms de son), 6,4 ms au pire avec 29 voix.
- `MUSIC` : `music.mpq` trouvé ; titre, puis les trois musiques terranes enchaînées.

## Compteur à l'écran

En haut à gauche, rafraîchi chaque seconde ; SELECT + TRIANGLE le masque.
`VITESSE` passe sous 100 % quand le CPU ne suit plus et que du temps de jeu est abandonné.

## Choix techniques

- **Archives** : `mmap` n'existe pas sur Vita. `src/archive_vita.h` lit le fichier à la
  demande (`sceIoPread`) ; charger les MPQ entiers en RAM serait trop coûteux.
- **Code partagé modifié** : seulement `native/runtime.cpp` et `native/multiplayer.h`,
  sous `#ifdef __vita__` (plus une méthode `ready()` commune). Pour les tests PC, l'archive de
  `runtime.cpp` sait aussi sauter le programme d'un `INSTALL.EXE`, seulement sous
  `STARDROID_MPQ_BASE` : rien ne change pour Android.
- **`uint_fast8_t`** vaut 32 bits avec newlib/ARM. Les nombres à virgule fixe de la
  simulation en dépendent : `prepare.py` impose 8 bits exacts, comme ailleurs.
- **Édition de liens** : `pthread` en entier, sinon `std::mutex` ne verrouille rien ;
  `-u sceUserMainThreadStackSize`, sinon la pile de 8 Mo est perdue.

## Replays (étape 7, 2026-12-10)

- Chaque escarmouche (et chaque partie en réseau) quittée après au moins 30 s est gardée dans
  `ux0:data/StarDroid/replays/`, nommée par sa date et sa carte (`2026-12-10 14h05 The Lost
  Temple.rep`, ligne `REPLAY kept` du journal). Pas de replay après la bataille de test (`R` tenu),
  qui crée des unités hors des commandes, ni pour la campagne.
- **Charger Replay** (écran des races) : la liste, la plus récente en haut ; pour celle choisie, la
  carte, la durée et les joueurs. CROIX la regarde.
- Pendant le replay : les mêmes contrôles pour regarder ; la pause (START) change la
  vitesse (x1, x2, x4, x8) et la vue (tous, puis chaque joueur). En haut : temps, durée,
  vitesse, vue. À la fin, « Fin du replay », CROIX revient au menu.
- Test PC (`maps_test`) : le replay enregistré rejoue la même partie (même empreinte à la frame
  2880), s'arrête à sa fin, et un fichier abîmé est refusé.

## Créer une partie (2026-12-20)

Les mêmes trois étapes seul et en réseau (`campaign/menu.h`), leurs noms en haut de l'écran, les
choix à gauche, l'aperçu de la carte à droite, « Retour » et « Suite » en bas. CROIX avance, ROND
recule, TRIANGLE (ou un doigt sur l'aperçu) montre la carte en plein écran, START vaut CROIX.

1. **Carte** : seulement celles que ce mode sait jouer. Seul : les 184 cartes de mêlée et les 5
   scénarios faits pour un joueur (Enslavers) ; les 16 scénarios à plusieurs joueurs humains sont
   cachés (leurs déclencheurs attendent des gens). En réseau : les cartes de mêlée. Onglets par
   nombre de joueurs (L R ou au doigt) à la place des dossiers, liste par nom, GAUCHE DROITE une page.
   En mode StarCraft, sans les cartes Brood War ; en réseau toutes, la version se règle ensuite.
2. **Partie** : le type, expliqué dessous, la difficulté, et en réseau la version (Brood War
   d'office pour ses cartes).
   - Mêlée : les ordinateurs alliés contre le joueur ; Chacun pour soi ; Un contre un (seul type
     proposé sur une carte à deux) ; Par équipes (1 à 4) : alliés à la vue partagée, victoire commune.
   - Un scénario garde « Utiliser les réglages de la carte ».
3. **Joueurs** : race (ou Fermé) avec GAUCHE DROITE, équipe avec CARRÉ. Il faut un ordinateur, et
   deux équipes au moins. En réseau, c'est le salon.

- Cadres (2026-12-21) : les pièces des boutons multijoueur d'origine (`glue/palnl/dlg.grp`, images 103
  à 111 : éteint, normal, allumé ; l'allumé à demi-lumière pour les panneaux), étirées depuis leur
  milieu (`Style::frame`) et dessinées à la résolution de la Vita après l'agrandissement (`Menu::draw_marks`), comme
  la barre de la ligne choisie et les signes des touches (croix, rond, triangle, carré, L R) posés sur ce
  qu'elles font. Les listes (sauvegardes, replays, réseau) ont les mêmes ; les dialogues du menu
  principal gardent leur cadre rouge d'origine.
- `map_picture.h` dessine la carte vue de haut sans la charger : `MTXM` du `scenario.chk`, puis
  `cv5`, `vx4`, `vr4` et `wpe` du décor, un pixel par bloc de 8x8 (sa couleur moyenne), minerais en
  bleu, geysers en vert, départs en jaune (scénario : vous en vert, les ordinateurs en rouge). Le
  menu la donne en vraies couleurs (`Menu::shown`), l'hôte la dessine par-dessus avec une texture à
  elle. Dans la liste, elle est lue quand le curseur s'arrête 250 ms. Journal : `PICTURE carte drawn, N ms`.
- Les équipes passent par `configured_init` (celles d'Android) ; les sauvegardes et les replays les gardent.
- Tests PC : `maps_test` parcourt les écrans au bouton et au doigt, dessine les 189 cartes, joue une
  partie par équipes jusqu'à la victoire et la recharge ; avec `MAPS_ALL=1`, chaque carte proposée
  démarre et joue 10 s contre des ordinateurs à toutes ses places (189 sur 189) ; `MAPS_LANGUAGE=fr`
  donne les images en français. `net_test` : équipes au salon, et `NET_TYPE=3` pour l'hôte d'une
  partie par équipes (trois processus : même empreinte à la frame 6000).

## Réseau local (étape 8, 2026-12-10)

Vita à Vita sur le même Wi-Fi (`src/net/`) ; les règles de jeu sont celles d'Android (lockstep par
tours de 4 images, `native/multiplayer.h`), mais pas le transport : Android passe par le Bluetooth,
que la Vita n'a pas pour ça. Les parties ne se mélangent donc pas avec Android.

- **Multijoueur** (menu principal) ouvre « Réseau local » : « Créer une partie », puis les parties
  entendues sur le réseau (annonce UDP toutes les secondes, port 6113) ; en bas, l'adresse de la
  console et son nom d'utilisateur.
- **Créer une partie** : la carte puis la partie (voir « Créer une partie »), puis « Créer le
  salon » : toutes les places sont ouvertes.
- **Salon** (l'étape des joueurs) : les places, la race et l'équipe de chacun, « reçoit la carte »
  tant que la carte n'est pas arrivée (l'hôte l'envoie, TCP port 6112), son aperçu dès qu'elle est
  là. L'hôte change les places : ouverte, fermée, ordinateur ; renvoyer un joueur demande deux
  appuis. Chacun choisit sa race avec GAUCHE DROITE, son équipe avec CARRÉ, puis CROIX : « prêt »
  (CROIX encore l'annule) ; START ou CROIX lance quand tout le monde a la carte et est prêt (le
  pair PC aussi attend). Les races « Aléatoire » et les positions de départ sont tirées par l'hôte.
  ROND : l'hôte revient aux réglages de la partie, un joueur à la liste des parties.
- **En partie** : chaque joueur envoie ses ordres de tour en tour (2 tours d'avance, 336 ms),
  l'hôte réunit ceux de tous et renvoie le tour complet. Tous les 8 tours, chacun envoie une
  empreinte de sa partie, que l'hôte compare : si elles diffèrent, la partie s'arrête (« Les
  parties ne sont plus identiques »). La pause ne fige rien (la partie continue) ; pas de
  sauvegarde ni de bataille de test en réseau. Un joueur qui part (ou ne répond plus pendant 20 s)
  quitte la partie pour tous, au même tour ; si l'hôte part, la partie s'arrête pour les autres.
  « En attente de … » quand un tour tarde.
- Les données de jeu (tailles des trois archives) doivent être les mêmes partout.
- **Micro-lags** (premier essai Vita + pair PC, 2026-12-10 : 1 449 images en 76 s au lieu de
  61) : le Wi-Fi de la Vita économise l'énergie et retient les paquets jusqu'à quelques dixièmes de
  seconde, plus que les 2 tours d'avance (336 ms). Maintenant l'avance de chacun grandit d'un tour
  quand il a dû attendre (jusqu'à 8 tours, 1,3 s) et redescend après 30 s sans attente, et le temps
  attendu n'est plus rattrapé d'un coup. Simulé sur PC (réseau lent de 125 à 375 ms) : avance à 3
  tours, une attente de 40 ms par 10 s, vitesse normale. Ligne `NET` du journal toutes les 10 s :
  avance, attentes, ping. Sur console contre le pair PC (2026-12-10) : 5 417 images en 239 s
  (chargement compris), ping de 10 à 20 ms, une attente au début puis plus aucune, avance revenue à
  2 tours.
- Nom du joueur : celui de la console, ou celui tapé avec TRIANGLE sur « Réseau local » (le clavier
  de la console, 16 lettres), gardé dans `ux0:data/StarDroid/name.txt` (sa première ligne).
- Tests PC (`tests/net_test.cpp`, avec le code de la Vita et winsock) : `self` joue le salon et
  60 tours à trois sans moteur (départ d'un joueur, empreintes différentes, données différentes) ;
  `host` / `join` jouent une vraie partie à trois processus sur Lost Temple (un hôte, deux joueurs,
  un ordinateur ; un joueur part à la frame 2400) : même empreinte à la frame 6000 chez l'hôte et
  le joueur restant.
- **Pair PC** pour essayer avec une seule Vita : sur le PC du même réseau,
  `dist/vita/net-peer.exe DOSSIER_DONNÉES "CARTE.scm" host 0 2` ouvre une partie (Windows
  demande d'ouvrir le pare-feu : réseau privé seulement ; le PC donne quelques ordres
  tout seul, un ordinateur zerg en plus) ; la Vita la voit dans « Réseau local » et la rejoint ; la
  partie commence dès qu'elle est prête, et le PC s'arrête quand la Vita part. Le pair et le VPK
  doivent avoir le même protocole (« StarDroid net 4 » depuis le 2026-12-20).

## Points à surveiller

- Sauvegardes : les tailles (`size_t`) sont écrites telles quelles, donc 4 octets ici
  contre 8 sur Android. Les fichiers ne sont **pas échangeables** en l'état ; ceux de la Vita
  ajoutent aussi l'état de la campagne.
- Réseau local : essayé avec une Vita et le pair PC, pas encore entre deux Vita.
  Lignes `HOST`, `JOIN`, `LOBBY`, `NETWORK` du journal.
- Mémoire : `native/audio.h` garde les sons décodés en `float` (4 octets par échantillon).
- Accès non alignés en ARMv7 : à surveiller dans les premiers rapports de plantage.
- Journal : `log_line()` vers `log.txt` ; messages du moteur dans `engine.txt`. Logs réseau à faire.
- Le rectangle de sélection (RGBA) n'est plus dessiné en lecture directe : à refaire avec SDL
  quand les commandes de sélection arriveront (étape 5).

## Suite immédiate

1. Essayer sur console la sélection rapide (réglages ci-dessus), la pause, les panneaux et leurs touches
   au doigt (`StarDroid-2026-12-22-selection.vpk`).
2. La première image de la console coûte ~5 ms sur PC (préparation des couches) : à étaler si elle
   se voit sur console.
3. Essayer sur console les vidéos du briefing et les titres gardés
   (`StarDroid-2026-12-22-selection.vpk`) : au deuxième lancement, la ligne `TITLES ... from
   titles.txt` du journal.
4. Saccades isolées en partie (voir « Essais sur console ») : à chercher si elles se sentent.
5. Essayer sur console les trois étapes de création, l'aperçu des cartes (temps des lignes
   `PICTURE`), les parties par équipes et le clavier du nom (`StarDroid-2026-12-22-selection.vpk`) ;
   les replays : une escarmouche de plus
   de 30 s, puis Charger Replay.
6. Essayer le réseau local : deux Vita, ou une Vita et le pair PC (voir « Réseau local »).
7. Plus tard : le salon avec les écrans d'origine (`glucreat`, `glujoin`, `gluchat`) et le chat,
   les cartes « Use Map Settings » en réseau, la reprise d'une partie en réseau.

Les fichiers de Blizzard ne doivent jamais être versionnés ni distribués. OpenBW et
StarDroid ne déclarent pas de licence : usage personnel, pas de redistribution.
