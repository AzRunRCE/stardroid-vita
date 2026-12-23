#!/usr/bin/env python3
"""Build the PS Vita package (build-native/vita/StarDroid.vpk).

Needs VitaSDK (VITASDK, default C:/vitasdk) with the sdl2 package:
    vdpm pacman -- -S --noconfirm sdl2
Options: --skip-prepare reuses native-engine/ as it is.
         --worst-case builds StarDroid-worst-case.vpk, which starts the test battle
         (battle.h) by itself 3 s into the game, for the step 6 measurement.
         --public builds StarDroid-public.vpk, with the port's own pictures (vita/art/) and
         nothing from the game: the only one that may be given to others.
The other's LiveArea comes from livearea.py, when build-native/vita/livearea-src/title.ppm exists
(vita/tests/art_test.cpp writes it from the player's data).
"""
import os
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SDK = Path(os.environ.get('VITASDK', 'C:/vitasdk' if os.name == 'nt' else '/usr/local/vitasdk'))
OUT = ROOT / 'build-native/vita'
TITLE_ID = 'STDR00001'
TITLE = 'StarDroid Vita'
EXE = '.exe' if os.name == 'nt' else ''

COMMON = ['-O2', '-g1', '-mtune=cortex-a9', '-mfpu=neon', '-ffunction-sections', '-fdata-sections',
          '-ffile-prefix-map=%s=.' % ROOT]  # no path of this computer in the program
CXX = ['-std=c++17', '-Wno-deprecated-declarations',
       '-DOPENBW_ENABLE_UI', '-DOPENBW_NO_SDL_IMAGE', '-DOPENBW_NO_SDL_MIXER']
LIBS = ['-lSDL2', '-lSceGxm_stub', '-lSceDisplay_stub', '-lSceCtrl_stub', '-lSceAppMgr_stub',
        '-lSceAppUtil_stub', '-lSceAudio_stub', '-lSceAudioIn_stub', '-lSceSysmodule_stub',
        '-lSceIofilemgr_stub', '-lSceCommonDialog_stub', '-lSceTouch_stub', '-lSceHid_stub',
        '-lSceMotion_stub', '-lScePower_stub', '-lSceProcessmgr_stub', '-lSceRtc_stub',
        '-lSceNet_stub', '-lSceNetCtl_stub',
        # libstdc++ only references pthread weakly: without the whole archive, mutexes
        # shared with the audio thread would silently do nothing.
        '-Wl,--whole-archive', '-lpthread', '-Wl,--no-whole-archive', '-lm']


def tool(name):
    return str(SDK / 'bin' / (name + EXE))


def run(*arguments):
    subprocess.run([str(a) for a in arguments], check=True, cwd=ROOT)


def room_after_code(elf):
    """Bytes between the end of the code segment and the data segment. vita-elf-create
    appends its module tables (about 3 KB) there and crashes when they do not fit."""
    data = Path(elf).read_bytes()
    phoff = struct.unpack_from('<I', data, 28)[0]
    size, count = struct.unpack_from('<HH', data, 42)
    loads = sorted(struct.unpack_from('<IIIIII', data, phoff + i * size)[2:6:3]
                   for i in range(count) if struct.unpack_from('<I', data, phoff + i * size)[0] == 1)
    (code, length), (start, _) = loads[0], loads[1]
    return start - (code + length)


def main():
    if not Path(tool('arm-vita-eabi-g++')).exists():
        raise SystemExit('VitaSDK not found in %s (set VITASDK)' % SDK)
    if '--skip-prepare' not in sys.argv:
        run(sys.executable, ROOT / 'vita/prepare.py')
    OUT.mkdir(parents=True, exist_ok=True)
    stage = ROOT / 'native-engine'
    include = ['-I%s' % p for p in (stage, stage / 'ui', stage / 'web')]
    sdl = '-I%s' % (SDK / 'arm-vita-eabi/include/SDL2')
    worst = '--worst-case' in sys.argv
    variant = ['-DVITA_WORST_CASE'] if worst else []
    title = TITLE + (' (pire cas)' if worst else '')
    public = '--public' in sys.argv
    vpk = OUT / ('StarDroid-worst-case.vpk' if worst else 'StarDroid-public.vpk' if public else 'StarDroid.vpk')

    run(tool('arm-vita-eabi-gcc'), *COMMON, '-c', ROOT / 'vendor/libsmacker/smacker.c',
        '-o', OUT / 'smacker.o')
    run(tool('arm-vita-eabi-g++'), *COMMON, *CXX, *include, '-c',
        ROOT / 'native/generated/wasm_backend.cpp', '-o', OUT / 'wasm_backend.o')
    run(tool('arm-vita-eabi-g++'), *COMMON, *CXX, *variant, *include, sdl, '-c',
        ROOT / 'vita/src/main.cpp', '-o', OUT / 'main.o')
    elf = OUT / 'StarDroid.elf'

    def link(*extra):
        run(tool('arm-vita-eabi-g++'), '-Wl,-q', '-Wl,--gc-sections',
            # Read by vita-elf-create only, so --gc-sections would drop it.
            '-Wl,-u,sceUserMainThreadStackSize', OUT / 'main.o',
            OUT / 'wasm_backend.o', OUT / 'smacker.o', *extra, *LIBS, '-o', elf)

    link()
    room = room_after_code(elf)
    if room < 0x4000:
        # The data segment starts at the next 64 KB boundary: push the code past it.
        pad = OUT / 'pad.c'
        pad.write_text('const unsigned char vita_sce_room[%d] = {1};\n' % (room + 0x1000))
        run(tool('arm-vita-eabi-gcc'), '-c', pad, '-o', OUT / 'pad.o')
        link(OUT / 'pad.o', '-Wl,-u,vita_sce_room')
        room = room_after_code(elf)
    print('room after code: %d bytes' % room)
    if room < 0x4000:
        raise SystemExit('No room for the module tables after the code')
    # Keep the symbols for crash dumps; package a stripped copy.
    stripped = OUT / 'StarDroid.stripped.elf'
    run(tool('arm-vita-eabi-strip'), '-g', elf, '-o', stripped)
    run(tool('vita-elf-create'), stripped, OUT / 'StarDroid.velf')
    run(tool('vita-make-fself'), '-c', OUT / 'StarDroid.velf', OUT / 'eboot.bin')
    # ATTRIBUTE2=12 asks for the extended memory budget.
    run(tool('vita-mksfoex'), '-s', 'TITLE_ID=' + TITLE_ID, '-s', 'APP_VER=00.02',
        '-d', 'ATTRIBUTE2=12', title, OUT / 'param.sfo')
    # The LiveArea (livearea.py), when the title picture was taken from the player's data.
    sys.path.insert(0, str(ROOT / 'vita'))
    import livearea
    if public:
        print('LiveArea: the port\'s own pictures (public VPK)')
    elif livearea.make():
        print('LiveArea: the game\'s title picture (this VPK is for the player alone)')
    else:
        print('LiveArea: none (%s missing)' % livearea.SOURCE)
    pictures = [a for path, name in (livearea.own_files() if public else livearea.files()) for a in ('-a', '%s=%s' % (path.as_posix(), name))]
    run(tool('vita-pack-vpk'), '-s', OUT / 'param.sfo', '-b', OUT / 'eboot.bin',
        '-a', '%s=map.scx' % (ROOT / 'app/src/main/assets/native/weave.scx').as_posix(),
        *pictures, vpk)
    print(vpk)


if __name__ == '__main__':
    main()
