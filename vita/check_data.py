#!/usr/bin/env python3
"""Check that a classic StarCraft folder holds what the engine loads (read only).

    python vita/check_data.py D:/Jeux/Starcraft
"""
import struct
import sys
from pathlib import Path

ARCHIVES = ('patch_rt.mpq', 'BrooDat.mpq', 'StarDat.mpq')  # engine search order
TILESETS = ('badlands', 'platform', 'install', 'AshWorld', 'Jungle', 'Desert', 'Ice', 'Twilight')
FILES = ['arr/units.dat', 'arr/weapons.dat', 'arr/upgrades.dat', 'arr/techdata.dat',
         'arr/flingy.dat', 'arr/sprites.dat', 'arr/images.dat', 'arr/orders.dat',
         'arr/sfxdata.dat', 'arr/sfxdata.tbl', 'arr/images.tbl', 'scripts/iscript.bin',
         'scripts/aiscript.bin', 'scripts/bwscript.bin', 'rez/stat_txt.tbl',
         'triggers/Melee.trg', 'game/tunit.pcx', 'game/tselect.pcx', 'game/tminimap.pcx',
         'game/thpbar.pcx', 'game/tblink.pcx', 'game/twire.pcx',
         'unit/wirefram/grpwire.grp', 'unit/wirefram/wirefram.grp',
         'unit/wirefram/tranwire.grp']
FILES += ['Tileset/%s.%s' % (t, e) for t in TILESETS for e in ('vr4', 'vx4', 'wpe', 'vf4', 'cv5', 'grp')]


def crypt_table():
    table, seed = [0] * 0x500, 0x100001
    for i in range(0x100):
        for j in range(5):
            seed = (seed * 125 + 3) % 0x2AAAAB
            high = (seed & 0xFFFF) << 16
            seed = (seed * 125 + 3) % 0x2AAAAB
            table[i + j * 0x100] = high | (seed & 0xFFFF)
    return table


TABLE = crypt_table()


def hash_name(name, kind):
    a, b = 0x7FED7FED, 0xEEEEEEEE
    for char in name.upper().replace('/', chr(92)).encode('latin-1'):  # MPQ names use backslashes
        a = TABLE[kind * 0x100 + char] ^ ((a + b) & 0xFFFFFFFF)
        b = (char + a + b + (b << 5) + 3) & 0xFFFFFFFF
    return a


def decrypt(data, key):
    seed, out = 0xEEEEEEEE, []
    for value in struct.unpack('<%dI' % (len(data) // 4), data):
        seed = (seed + TABLE[0x400 + (key & 0xFF)]) & 0xFFFFFFFF
        value ^= (key + seed) & 0xFFFFFFFF
        key = (((~key << 21) + 0x11111111) | (key >> 11)) & 0xFFFFFFFF
        seed = (value + seed + (seed << 5) + 3) & 0xFFFFFFFF
        out.append(value)
    return out


class Mpq:
    def __init__(self, path):
        with open(path, 'rb') as source:
            magic, _, _, version, _, ht, bt, hn, bn = struct.unpack('<4sIIHHIIII', source.read(32))
            if magic != b'MPQ\x1a' or version:
                raise ValueError('not a classic MPQ archive')
            source.seek(ht)
            self.hashes = decrypt(source.read(hn * 16), hash_name('(hash table)', 3))
            source.seek(bt)
            self.blocks = decrypt(source.read(bn * 16), hash_name('(block table)', 3))
        self.count, self.size = hn, path.stat().st_size

    def find(self, name):
        """Uncompressed size of a present file, or None."""
        start, a, b = (hash_name(name, k) for k in (0, 1, 2))
        for step in range(self.count):
            at = ((start + step) % self.count) * 4
            block = self.hashes[at + 3]
            if block == 0xFFFFFFFF:
                return None
            if block != 0xFFFFFFFE and self.hashes[at] == a and self.hashes[at + 1] == b:
                offset, packed, size, flags = self.blocks[block * 4:block * 4 + 4]
                if not flags & 0x80000000:
                    continue
                if offset + packed > self.size:
                    raise ValueError(name + ': truncated archive')
                return size
        return None


def main():
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    present = {p.name.lower(): p for p in Path(sys.argv[1]).iterdir()}
    archives = []
    for name in ARCHIVES:
        if name.lower() not in present:
            raise SystemExit('missing archive: ' + name)
        archives.append((name, Mpq(present[name.lower()])))
    missing = 0
    for name in FILES:
        found = [(label, size) for label, size in ((l, m.find(name)) for l, m in archives) if size is not None]
        if not found:
            missing += 1
            print('MISSING  ' + name)
        elif not name.startswith('Tileset'):
            print('%-30s %s' % (name, ', '.join('%s=%d' % f for f in found)))
    print('%d files checked, %d missing' % (len(FILES), missing))
    raise SystemExit(1 if missing else 0)


if __name__ == '__main__':
    main()
