#!/usr/bin/env python3
"""Builds the game data in a CD's language (French CDs: French voices and texts).

    python vita/localized_data.py STARCRAFT_CD BROODWAR_CD INSTALLED_DIR OUTPUT_DIR [--language fr]

STARCRAFT_CD, BROODWAR_CD: a CD image (.iso, or .bin in 2352-byte sectors) or its INSTALL.EXE.
INSTALLED_DIR: an installed StarCraft: Brood War 1.16 (any language): its StarDat.mpq and
Patch_rt.mpq.
OUTPUT_DIR receives what goes to ux0:data/StarDroid/ in place of the English files:
- StarDat.mpq and BrooDat.mpq, stored in each CD's archive as the installer copies them; the
  fonts the patches added to StarDat.mpq (FONTS) are added again from the installed one;
- Patch_rt.mpq, the installed one: it holds its texts (unit names...) and dialogs in English,
  German, Spanish, French, Italian and Portuguese, and the engine reads the first version of a
  file it finds; only the CDs' language's is kept;
- campaign.mpq, the missions and their voices (see campaign_mpq.py).

Reads the player's own files and writes on this computer only: never put the result in the
repository or share it.
"""
import argparse
from pathlib import Path
import shutil
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import campaign_mpq  # noqa: E402
from campaign_mpq import Archive, cipher, hash_name  # noqa: E402

DELETED = 0xfffffffe
LOCALES = {'de': 1031, 'es': 1034, 'fr': 1036, 'it': 1040, 'pt': 1046}  # the patch's languages besides English
FONTS = ['font\\font.gid'] + [f'font\\font{size}.fnt' for size in (8, 10, 12, 14, 16, 32, 50)] + ['font\\font16x.fnt']


class Image:
    """The files of an ISO 9660 image, plain or raw (mode 1, or mode 2 form 1)."""

    def __init__(self, path):
        self.file = open(path, 'rb')
        self.raw = self.file.read(12) == b'\x00' + b'\xff' * 10 + b'\x00'
        self.size = 2352 if self.raw else 2048

    def read(self, lba, count=1):
        out = bytearray()
        for i in range(count):
            self.file.seek((lba + i) * self.size)
            sector = self.file.read(self.size)
            if self.raw:
                start = 16 if sector[15] == 1 else 24
                sector = sector[start:start + 2048]
            out += sector
        return bytes(out)

    def find(self, wanted):
        """(first sector, size) of a file of the root directory."""
        descriptor = self.read(16)
        if descriptor[1:6] != b'CD001':
            raise SystemExit('not an ISO 9660 image')
        root = descriptor[156:190]
        lba, size = int.from_bytes(root[2:6], 'little'), int.from_bytes(root[10:14], 'little')
        data, at = self.read(lba, (size + 2047) // 2048), 0
        while at < size:
            length = data[at]
            if length == 0:
                at = (at // 2048 + 1) * 2048
                continue
            record = data[at:at + length]
            name = record[33:33 + record[32]].decode('latin-1').split(';')[0]
            if name.upper() == wanted.upper():
                return int.from_bytes(record[2:6], 'little'), int.from_bytes(record[10:14], 'little')
            at += length
        raise SystemExit(f'{wanted}: not on the CD')

    def extract(self, name, output):
        lba, left = self.find(name)
        with open(output, 'wb') as out:
            while left > 0:
                chunk = self.read(lba, min(1024, (left + 2047) // 2048))
                out.write(chunk[:left])
                left -= len(chunk)
                lba += 1024


def install_exe(cd, work, name):
    """The CD's INSTALL.EXE: the given file itself, or taken out of the image."""
    with open(cd, 'rb') as f:
        head = f.read(2)
    if head == b'MZ':
        return cd
    out = work / name
    print(f'{cd}: INSTALL.EXE -> {out}')
    Image(cd).extract('INSTALL.EXE', out)
    return out


def stored_archive(exe, output):
    """The largest archive stored as is inside a CD's archive: StarDat.mpq or BrooDat.mpq."""
    archive = Archive(exe)
    best = None
    for i in range(len(archive.blocks) // 16):
        offset, packed, size, flags = struct.unpack_from('<IIII', archive.blocks, i * 16)
        if flags == 0x80000000 and packed == size and size > 32 and archive.read(offset, 4) == b'MPQ\x1a':
            if not best or size > best[1]:
                best = (offset, size)
    if not best:
        raise SystemExit(f'{exe}: no data archive inside')
    with open(output, 'wb') as out:
        done = 0
        while done < best[1]:
            n = min(1 << 24, best[1] - done)
            out.write(archive.read(best[0] + done, n))
            done += n
    print(f'{output}: {best[1] / 1e6:.1f} MB')


def append_files(target, source, names):
    """Adds files of an installed archive to a CD's one, as the patches did (same sector size)."""
    data = bytearray(Path(target).read_bytes())
    (magic, header_size, _, version, shift, hash_pos, block_pos, hash_count,
     block_count) = struct.unpack_from('<4sIIHHIIII', data)
    source = Archive(source)
    if magic != b'MPQ\x1a' or header_size != 32 or version != 0 or shift != source.shift:
        raise SystemExit(f'{target}: not an archive like {source.path}')
    hashes = bytearray(cipher(bytes(data[hash_pos:hash_pos + hash_count * 16]), hash_name('(hash table)', 3)))
    blocks = bytearray(cipher(bytes(data[block_pos:block_pos + block_count * 16]), hash_name('(block table)', 3)))
    end = max(hash_pos + hash_count * 16, block_pos + block_count * 16)
    del data[end:]
    for name in names:
        found = source.find(name)
        if not found:
            raise SystemExit(f'{source.path}: no {name}')
        old_offset, packed, size, flags = found
        offset = len(data)
        data += campaign_mpq.moved(name, source.read(old_offset, packed), size, flags, old_offset, offset, 512 << shift)
        index = hash_name(name, 0) % hash_count
        while True:
            ha, hb, _, _, block = struct.unpack_from('<IIHHI', hashes, index * 16)
            if block in (0xffffffff, DELETED):
                break
            if ha == hash_name(name, 1) and hb == hash_name(name, 2):
                raise SystemExit(f'{target}: already has {name}')
            index = (index + 1) % hash_count
        struct.pack_into('<IIHHI', hashes, index * 16, hash_name(name, 1), hash_name(name, 2), 0, 0, len(blocks) // 16)
        blocks += struct.pack('<IIII', offset, packed, size, flags)
    hash_pos = len(data)
    data += cipher(bytes(hashes), hash_name('(hash table)', 3), True)
    block_pos = len(data)
    data += cipher(bytes(blocks), hash_name('(block table)', 3), True)
    struct.pack_into('<4sIIHHIIII', data, 0, magic, 32, len(data), 0, shift, hash_pos, block_pos, hash_count, len(blocks) // 16)
    Path(target).write_bytes(data)
    print(f'{target}: {len(names)} files of {source.path} added')


def patch_in_language(patch, output, locale):
    """A copy of Patch_rt.mpq keeping, of each translated file, only its version in the locale.

    The patch holds its texts and dialogs in several languages (one hash entry per locale) and
    the engine reads the first entry of a name, whatever its locale: the others are deleted."""
    data = bytearray(Path(patch).read_bytes())
    if data[:4] != b'MPQ\x1a':
        raise SystemExit(f'{patch}: not an MPQ archive')
    hash_pos, hash_count = struct.unpack_from('<I', data, 16)[0], struct.unpack_from('<I', data, 24)[0]
    key = hash_name('(hash table)', 3)
    table = bytearray(cipher(bytes(data[hash_pos:hash_pos + hash_count * 16]), key))
    names = {}
    for index in range(hash_count):
        ha, hb, entry_locale, _, block = struct.unpack_from('<IIHHI', table, index * 16)
        if block < DELETED:
            names.setdefault((ha, hb), []).append((index, entry_locale))
    translated = 0
    for entries in names.values():
        if any(entry_locale == locale for _, entry_locale in entries):
            translated += 1
            for index, entry_locale in entries:
                if entry_locale != locale:
                    struct.pack_into('<I', table, index * 16 + 12, DELETED)
    if not translated:
        raise SystemExit(f'{patch}: nothing in locale {locale}')
    data[hash_pos:hash_pos + hash_count * 16] = cipher(bytes(table), key, True)
    Path(output).write_bytes(data)
    print(f'{output}: {translated} files kept in locale {locale}')


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('starcraft', type=Path)
    parser.add_argument('broodwar', type=Path)
    parser.add_argument('installed', type=Path, help='the folder of an installed StarCraft 1.16')
    parser.add_argument('output', type=Path)
    parser.add_argument('--language', choices=sorted(LOCALES), default='fr', help='the CDs\' language (default fr)')
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    work = args.output / 'cd'
    work.mkdir(exist_ok=True)
    starcraft = install_exe(args.starcraft, work, 'starcraft-INSTALL.EXE')
    broodwar = install_exe(args.broodwar, work, 'broodwar-INSTALL.EXE')
    stored_archive(starcraft, args.output / 'StarDat.mpq')
    append_files(args.output / 'StarDat.mpq', args.installed / 'StarDat.mpq', FONTS)
    stored_archive(broodwar, args.output / 'BrooDat.mpq')
    patch_in_language(args.installed / 'Patch_rt.mpq', args.output / 'Patch_rt.mpq', LOCALES[args.language])
    campaign_mpq.build([starcraft, broodwar], args.output / 'campaign.mpq')
    shutil.rmtree(work)


if __name__ == '__main__':
    main()
