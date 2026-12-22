#!/usr/bin/env python3
"""Builds music.mpq: the music of the CDs, for the Vita.

    python vita/music_mpq.py STARCRAFT_CD BROODWAR_CD OUTPUT.mpq

Each CD archive is its INSTALL.EXE (the MPQ follows the installer) or StarCraft.mpq /
BroodWar.mpq. The game streams its music from the CD; the Vita reads it from
ux0:data/StarDroid/music.mpq instead (vita/src/music.h).

Inside: StarCraft's 19 tracks as music\\NAME.wav, and the tracks of Brood War that are other
music (the first theme of each race: longer, newly composed) as broodwar\\music\\NAME.wav. The
other 16 of Brood War's CD are StarCraft's recordings compressed again (a few per cent of
the samples differ by the ADPCM rounding), left out. About 156 MB. Stored as they are on the
CDs (22 kHz 16-bit stereo, ADPCM): encrypted entries are encrypted again for their new place.

Reads the player's own files and writes the output on this computer only: never put the
result in the repository or share it.
"""
import argparse
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from campaign_mpq import Archive, moved, write  # noqa: E402

TRACKS = [f'{race}{n}' for race in ('terran', 'protoss', 'zerg') for n in (1, 2, 3)] + [
    'trdyroom', 'prdyroom', 'zrdyroom', 'tvict', 'pvict', 'zvict', 'tdefeat', 'pdefeat', 'zdefeat', 'title']
EXPANSION = 'broodwar\\'  # where Brood War's own tracks go (music.h looks there first)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('starcraft', type=Path, help='the StarCraft CD\'s INSTALL.EXE (or StarCraft.mpq)')
    parser.add_argument('broodwar', type=Path, help='the Brood War CD\'s INSTALL.EXE (or BroodWar.mpq)')
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    starcraft, broodwar = Archive(args.starcraft), Archive(args.broodwar)
    if starcraft.shift != broodwar.shift:
        raise SystemExit('the archives have different sector sizes')
    sector_size = 512 << starcraft.shift

    entries, payload, own = [], bytearray(), []
    offset = 32

    def add(name, source, found):
        nonlocal offset
        old_offset, packed, size, flags = found
        payload.extend(moved(name, source.read(old_offset, packed), size, flags, old_offset, offset, sector_size))
        entries.append((name, offset, packed, size, flags))
        offset += packed

    for track in TRACKS:
        name = f'music\\{track}.wav'
        found = starcraft.find(name)
        if not found:
            raise SystemExit(f'{args.starcraft}: no {name}: is it the StarCraft CD?')
        add(name, starcraft, found)
        other = broodwar.find(name)
        if not other:
            raise SystemExit(f'{args.broodwar}: no {name}: is it the Brood War CD?')
        if other[2] != found[2]:  # another length: another piece of music
            # The file key comes from the name without its folders: the same as on the CD.
            add(EXPANSION + name, broodwar, other)
            own.append(track)

    total = write(args.output, starcraft.shift, entries, payload)
    print(f'{args.output}: {len(entries)} tracks, {total / 1e6:.1f} MB; Brood War\'s own: {", ".join(own) or "none"}')


if __name__ == '__main__':
    main()
