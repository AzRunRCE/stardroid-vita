#!/usr/bin/env python3
"""Builds campaign.mpq: only the campaign's files, taken from the CDs' archives.

    python vita/campaign_mpq.py STARCRAFT_CD BROODWAR_CD OUTPUT.mpq

Each CD archive is its INSTALL.EXE (the MPQ follows the installer) or StarCraft.mpq /
BroodWar.mpq. The files are those of app/src/main/assets/missions/*-files.txt: every
mission's scenario.chk and voices. Their bytes are copied as stored (same compression);
encrypted entries are encrypted again for their new place. The result goes to
ux0:data/StarDroid/campaign.mpq on the Vita instead of the two INSTALL.EXE.

Reads the player's own files and writes the output on this computer only: never put the
result in the repository or share it.
"""
import argparse
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'scripts'))
from rebuild_mission_mpq import cipher, hash_name  # noqa: E402

LISTS = Path(__file__).resolve().parent.parent / 'app' / 'src' / 'main' / 'assets' / 'missions'
ENCRYPTED, FIX_KEY, COMPRESSED, SECTOR_CRC, SINGLE_UNIT = 0x10000, 0x20000, 0x300, 0x04000000, 0x01000000
EMPTY, MASK = 0xffffffff, 0xffffffff


def crypt_words(data, key, encrypt):
    """The MPQ cipher over the whole words; trailing bytes stay as they are."""
    whole = len(data) & ~3
    return bytes(cipher(bytes(data[:whole]), key, encrypt)) + bytes(data[whole:])


class Archive:
    def __init__(self, path):
        self.path = path
        self.file = open(path, 'rb')
        self.base = None
        for at in range(0, 4 << 20, 512):  # a CD's INSTALL.EXE: after the installer
            self.file.seek(at)
            if self.file.read(4) == b'MPQ\x1a':
                self.base = at
                break
        if self.base is None:
            raise SystemExit(f'{path}: no MPQ archive found')
        self.file.seek(self.base)
        (_, header_size, _, version, self.shift, hash_pos, block_pos, hash_count,
         block_count) = struct.unpack('<4sIIHHIIII', self.file.read(32))
        if version != 0 or header_size != 32:
            raise SystemExit(f'{path}: not a classic StarCraft archive')
        self.hashes = cipher(self.read(hash_pos, hash_count * 16), hash_name('(hash table)', 3))
        self.blocks = cipher(self.read(block_pos, block_count * 16), hash_name('(block table)', 3))
        self.hash_count = hash_count

    def read(self, offset, size):
        self.file.seek(self.base + offset)
        data = self.file.read(size)
        if len(data) != size:
            raise SystemExit(f'{self.path}: truncated')
        return data

    def find(self, name):
        """(offset, packed size, size, flags) of a file, or None."""
        index, a, b = hash_name(name, 0) % self.hash_count, hash_name(name, 1), hash_name(name, 2)
        for _ in range(self.hash_count):
            ha, hb, _, _, block = struct.unpack_from('<IIHHI', self.hashes, index * 16)
            if block == EMPTY:
                return None
            if block != 0xfffffffe and ha == a and hb == b:
                return struct.unpack_from('<IIII', self.blocks, block * 16)
            index = (index + 1) % self.hash_count
        return None


def file_key(name, offset, size, flags):
    key = hash_name(name.replace('/', '\\').rsplit('\\', 1)[-1], 3)
    return ((key + offset) ^ size) & MASK if flags & FIX_KEY else key


def moved(name, data, size, flags, old_offset, new_offset, sector_size):
    """The stored bytes of a file encrypted again for its new offset."""
    if not flags & ENCRYPTED or not flags & FIX_KEY:
        return data  # the key does not depend on where the file is
    if flags & (SECTOR_CRC | SINGLE_UNIT):
        raise SystemExit(f'{name}: unsupported MPQ entry')
    old, new = file_key(name, old_offset, size, flags), file_key(name, new_offset, size, flags)
    out = bytearray(data)
    sectors = (size + sector_size - 1) // sector_size
    if flags & COMPRESSED:
        table_bytes = 4 * (sectors + 1)
        table = crypt_words(data[:table_bytes], (old - 1) & MASK, False)
        bounds = struct.unpack(f'<{sectors + 1}I', table)
        out[:table_bytes] = crypt_words(table, (new - 1) & MASK, True)
    else:
        bounds = [min(i * sector_size, len(data)) for i in range(sectors)] + [len(data)]
    for i in range(sectors):
        start, end = bounds[i], bounds[i + 1]
        plain = crypt_words(data[start:end], (old + i) & MASK, False)
        out[start:end] = crypt_words(plain, (new + i) & MASK, True)
    return bytes(out)


def names():
    seen, result = set(), []
    for listing in sorted(LISTS.glob('*-files.txt')):
        for line in listing.read_text(encoding='utf-8').splitlines():
            name = line.strip()
            if name and name.upper() not in seen:
                seen.add(name.upper())
                result.append(name)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('archives', type=Path, nargs='+', help='the CDs\' INSTALL.EXE (or StarCraft.mpq, BroodWar.mpq)')
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    build(args.archives, args.output)


def build(archives, output):
    sources = [Archive(path) for path in archives]
    if len({source.shift for source in sources}) != 1:
        raise SystemExit('the archives have different sector sizes')
    shift = sources[0].shift
    sector_size = 512 << shift

    entries, missing, payload = [], [], bytearray()
    offset = 32
    for name in names():
        for source in sources:
            found = source.find(name)
            if found:
                old_offset, packed, size, flags = found
                data = moved(name, source.read(old_offset, packed), size, flags, old_offset, offset, sector_size)
                entries.append((name, offset, packed, size, flags))
                payload += data
                offset += packed
                break
        else:
            missing.append(name)

    total = write(output, shift, entries, payload)
    print(f'{output}: {len(entries)} files, {total / 1e6:.1f} MB')
    if missing:
        print(f'{len(missing)} files not found (give both CDs), first: {missing[0]}')


def write(output, shift, entries, payload):
    """The archive of entries (name, offset, packed, size, flags) whose stored bytes, already
    encrypted for their offset, are payload (from offset 32). Returns its size."""
    offset = 32 + len(payload)
    hash_count = 16
    while hash_count < len(entries) * 2:
        hash_count *= 2
    hashes = bytearray(struct.pack('<IIHHI', EMPTY, EMPTY, 0xffff, 0xffff, EMPTY) * hash_count)
    blocks = bytearray()
    for block, (name, at, packed, size, flags) in enumerate(entries):
        index = hash_name(name, 0) % hash_count
        while struct.unpack_from('<I', hashes, index * 16 + 12)[0] != EMPTY:
            index = (index + 1) % hash_count
        struct.pack_into('<IIHHI', hashes, index * 16, hash_name(name, 1), hash_name(name, 2), 0, 0, block)
        blocks += struct.pack('<IIII', at, packed, size, flags)
    hash_pos = offset
    block_pos = hash_pos + len(hashes)
    total = block_pos + len(blocks)
    header = struct.pack('<4sIIHHIIII', b'MPQ\x1a', 32, total, 0, shift, hash_pos, block_pos, hash_count, len(entries))
    with open(output, 'wb') as out:
        out.write(header)
        out.write(payload)
        out.write(cipher(bytes(hashes), hash_name('(hash table)', 3), True))
        out.write(cipher(bytes(blocks), hash_name('(block table)', 3), True))
    return total


if __name__ == '__main__':
    main()
