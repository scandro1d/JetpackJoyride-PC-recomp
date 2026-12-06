#!/usr/bin/env python3
"""Zips the project for sharing: source, scripts and builder.exe only.

Nothing from the game goes in. The zip is built from an allow-list, so game
files (game/, vfs/, work/, 'game files/'), generated code (recompiled/,
analysis/, project/spu/, build/), the toolkit checkout (ps3recomp/, which
scripts/get_toolkit.ps1 fetches), saves (gamedata/), settings and logs stay
out whatever else is lying around.

    python tools/package_release.py [out.zip]
"""
import os
import sys
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TOP = 'JetpackJoyride-port'

FILES = ['README.txt', 'builder.exe', 'exe.ico', '.gitignore']
DIRS = ['builder', 'patches', 'project', 'scripts', 'tools']
SKIP_DIRS = {os.path.join('project', 'spu'), '__pycache__'}
SKIP_EXT = {'.log', '.pyc', '.ini', '.elf', '.ELF', '.pak', '.edat', '.pkg', '.rap', '.PUP', '.sav', '.SAV'}
SKIP_NAMES = {'builder.ini', 'builder.log'}


def wanted(rel):
    parts = rel.split(os.sep)
    for i in range(1, len(parts)):
        if os.sep.join(parts[:i]) in SKIP_DIRS or parts[i - 1] in SKIP_DIRS:
            return False
    name = parts[-1]
    return name not in SKIP_NAMES and os.path.splitext(name)[1] not in SKIP_EXT


def main():
    out = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else
                          os.path.join(os.path.dirname(ROOT), TOP + '.zip'))
    paths = []
    for f in FILES:
        if not os.path.isfile(os.path.join(ROOT, f)):
            sys.exit('missing ' + f)
        paths.append(f)
    for d in DIRS:
        for dirpath, dirnames, filenames in os.walk(os.path.join(ROOT, d)):
            dirnames.sort()
            for f in sorted(filenames):
                rel = os.path.relpath(os.path.join(dirpath, f), ROOT)
                if wanted(rel):
                    paths.append(rel)
    if os.path.exists(out):
        os.remove(out)
    total = 0
    with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for rel in paths:
            z.write(os.path.join(ROOT, rel), TOP + '/' + rel.replace(os.sep, '/'))
            total += os.path.getsize(os.path.join(ROOT, rel))
    print('%s: %d files, %.1f KB unpacked, %.1f KB zipped'
          % (out, len(paths), total / 1024, os.path.getsize(out) / 1024))


if __name__ == '__main__':
    main()
