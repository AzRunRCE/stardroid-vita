#!/usr/bin/env python3
"""The Vita's LiveArea pictures: the port's own, or some made from the game's title picture.

The port's own are in vita/art/, drawn by vita/art/art.cpp: the public VPK has them.
`python vita/livearea.py --own DIR` makes them again from the .ppm files it wrote in DIR.

The others: the picture comes from the player's own data: vita/tests/art_test.cpp writes it to
build-native/vita/livearea-src/title.ppm. This writes build-native/vita/livearea/sce_sys/
(icon0, pic0, the LiveArea's background, gate picture and template), which build.py puts in
the VPK. Those pictures are Blizzard's: a VPK made with them is for the player alone.
Needs Pillow. The Vita wants 8-bit indexed PNGs.
"""
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'build-native/vita/livearea-src/title.ppm'
OUT = ROOT / 'build-native/vita/livearea'
OWN = ROOT / 'vita/art'
PLACES = {'icon0': 'sce_sys/icon0.png', 'pic0': 'sce_sys/pic0.png',
          'bg': 'sce_sys/livearea/contents/bg.png', 'startup': 'sce_sys/livearea/contents/startup.png'}

TEMPLATE = '''<?xml version="1.0" encoding="utf-8"?>
<livearea style="a1" format-ver="01.00" content-rev="1">
  <livearea-background>
    <image>bg.png</image>
  </livearea-background>
  <gate>
    <startup-image>startup.png</startup-image>
  </gate>
</livearea>
'''

# Where each picture lies in the 640x480 title: the face in its middle for the icon, the
# top (the logo, then the faces) for the others.
ICON_FACE = (200, 150, 440, 390)


def top(picture, width, height):
    """The picture widened to `width`, its top `height` lines."""
    from PIL import Image
    scaled = picture.resize((width, picture.height * width // picture.width), Image.LANCZOS)
    return scaled.crop((0, 0, width, height))


def indexed(picture, path):
    path.parent.mkdir(parents=True, exist_ok=True)
    picture.convert('RGB').quantize(colors=256).save(path, optimize=True)


def make_own(folder):
    """The port's own pictures, from art.cpp's .ppm files; dithered, for their gradients."""
    from PIL import Image
    for name in PLACES:
        picture = Image.open(Path(folder) / (name + '.ppm')).convert('RGB')
        palette = picture.quantize(colors=256)
        picture.quantize(palette=palette, dither=Image.Dither.FLOYDSTEINBERG).save(OWN / (name + '.png'), optimize=True)


def own_files():
    """As files(), for the port's own pictures."""
    template = OWN / 'template.xml'
    return [(OWN / (name + '.png'), place) for name, place in PLACES.items()] + [(template, 'sce_sys/livearea/contents/template.xml')]


def make():
    """Writes the pictures; False (nothing written) without the title picture."""
    if not SOURCE.exists():
        return False
    from PIL import Image
    title = Image.open(SOURCE).convert('RGB')
    sce = OUT / 'sce_sys'
    indexed(title.crop(ICON_FACE).resize((128, 128), Image.LANCZOS), sce / 'icon0.png')
    indexed(top(title, 960, 544), sce / 'pic0.png')
    indexed(top(title, 840, 500), sce / 'livearea/contents/bg.png')
    indexed(top(title, 280, 158), sce / 'livearea/contents/startup.png')
    (sce / 'livearea/contents/template.xml').write_text(TEMPLATE, encoding='utf-8')
    return True


def files():
    """The VPK's (file on disk, path in the package) pairs; none without the pictures."""
    sce = OUT / 'sce_sys'
    return [(p, p.relative_to(OUT).as_posix()) for p in sorted(sce.rglob('*')) if p.is_file()] if sce.exists() else []


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == '--own':
        make_own(sys.argv[2])
        (OWN / 'template.xml').write_text(TEMPLATE, encoding='utf-8', newline='\n')
        for path, name in own_files():
            print('%-45s %7d bytes' % (name, path.stat().st_size))
        sys.exit(0)
    if not make():
        raise SystemExit('%s missing: run art_test DATA_DIR %s first' % (SOURCE, SOURCE.parent))
    for path, name in files():
        print('%-45s %7d bytes' % (name, path.stat().st_size))
    sys.exit(0)
