# StarDroid Vita

![StarDroid Vita](vita/art/pic0.png)

Unofficial PS Vita port of [StarDroid](https://github.com/kinopiowarrior/StarDroid) by ToadWarrior,
which plays classic StarCraft and Brood War with the [OpenBW](https://github.com/OpenBW/openbw) engine.

**No game data is included.** You need your own PC copy of StarCraft and Brood War.

## Features

- StarCraft and Brood War campaigns, with briefings and saves
- Custom games against the computer, on the original maps
- Local Wi-Fi multiplayer, up to 8 players, computers included
- Replays
- Classic console with animated unit portraits, sound and music
- Button and touch controls, with quick unit selection
- Interface in English, French, German and Spanish

Tested on a real console: skirmish, campaign, sound, and a network game between a Vita and a PC.
Not tested yet: a game between two Vitas.

## Changes

- **0.02** (2026-12-23): the Zerg mission "The New Dominion" starts with the English CDs (its briefing
  stopped with an error); icon and LiveArea pictures.
- **0.01** (2026-12-22): first version.

## Install

1. A Vita with HENkaku or Enso, unsafe homebrew enabled, and VitaShell.
2. Download [StarDroid-Vita.vpk](https://github.com/AzRunRCE/stardroid-vita/raw/main/download/StarDroid-Vita.vpk)
   (version 0.02) and install it with VitaShell.
3. Copy these files from your PC copy (classic version, patched to 1.16.x; StarCraft: Remastered
   files do not work) to `ux0:data/StarDroid/`:

| File | For |
|---|---|
| `StarDat.mpq`, `BrooDat.mpq`, `Patch_rt.mpq` | the game (required) |
| the `Maps` folder, as `maps/` | the original maps |
| `INSTALL.EXE` of the StarCraft CD, in `starcraft/` | its campaign and music |
| `INSTALL.EXE` of the Brood War CD, in `broodwar/` | its campaign and music |

`vita/campaign_mpq.py` and `vita/music_mpq.py` make much smaller `campaign.mpq` and `music.mpq` files
from the two `INSTALL.EXE`, to copy instead of them. For a network game, the three required files must
be the same on every console.

START opens the pause menu, where "Controls" lists every button.

## Build

Needs Git, Python 3 and [VitaSDK](https://vitasdk.org) with SDL2 (`vdpm pacman -- -S --noconfirm sdl2`).
This repository holds the port only; it is added to StarDroid 1.9.38. On Windows, run these
in Git Bash; `core.autocrlf=false` matters, because StarDroid checks the hash of its own files.

```
git clone -c core.autocrlf=false https://github.com/kinopiowarrior/StarDroid
git clone https://github.com/AzRunRCE/stardroid-vita
cd StarDroid
git checkout 8b3b430
git apply ../stardroid-vita/patches/stardroid-1.9.38-native.patch
cp -r ../stardroid-vita/vita .
python vita/build.py --public
```

The package is `build-native/vita/StarDroid-public.vpk`. Set `VITASDK` if the SDK is not in
`C:/vitasdk` (Windows) or `/usr/local/vitasdk`. Development notes, in French: [vita/README.md](vita/README.md).

## Credits

- [OpenBW](https://github.com/OpenBW/openbw) and its contributors: the engine
- ToadWarrior: [StarDroid](https://github.com/kinopiowarrior/StarDroid), the base of this port
- Greg Kennedy and contributors: libsmacker, LGPL 2.1 or later. Its source is in StarDroid
  (`vendor/libsmacker`); the steps above rebuild the program with a modified version
- Alexandre Coderre-Chabot: the [Weave](https://github.com/acodcha/sc) map, included in the package
  unmodified, [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)
- [VitaSDK](https://vitasdk.org) and SDL2

The icon and the LiveArea pictures are original: `vita/art/art.cpp` computes them, with nothing taken
from the game or from an image library.

StarDroid's own notices: [THIRD_PARTY.md](https://github.com/kinopiowarrior/StarDroid/blob/main/THIRD_PARTY.md).

Unofficial fan project, not affiliated with or endorsed by Blizzard Entertainment. StarCraft and
Brood War are trademarks of Blizzard Entertainment.
