#!/usr/bin/env python3
"""Copy the few game assets the port's own settings menu uses out of the
decrypted .pak archives: the menu font and the button click sound.

usage: extract_port_assets.py <jet.pak> <sound.pak> <out_dir>

The archives name files by MurmurHash2 (seed 0xDEADBEEF, words read
big-endian) of the lower-cased path, e.g. "fonts/jetpackia.ttf". The game's
button handlers play "ui_select" (xml/SoundFiles.xml), stored as
"sound/ui_select.snd": an MSF container holding ATRAC3, decoded by the port.
"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from pak_unpack import entries, read_entry  # noqa: E402

M = 0x5BD1E995


def pak_hash(name: str, seed: int = 0xDEADBEEF) -> int:
    data = name.lower().encode()
    n = len(data)
    h = (seed ^ n) & 0xFFFFFFFF
    i = 0
    while n >= 4:
        k, = struct.unpack('>I', data[i:i + 4])
        k = (k * M) & 0xFFFFFFFF
        k ^= k >> 24
        k = (k * M) & 0xFFFFFFFF
        h = ((h * M) & 0xFFFFFFFF) ^ k
        i += 4
        n -= 4
    if n >= 3:
        h ^= data[i + 2] << 16
    if n >= 2:
        h ^= data[i + 1] << 8
    if n >= 1:
        h ^= data[i]
        h = (h * M) & 0xFFFFFFFF
    h ^= h >> 13
    h = (h * M) & 0xFFFFFFFF
    h ^= h >> 15
    return h


WANT = [
    # (pak index, path inside the pak, output file name)
    (0, 'fonts/Jetpackia.ttf', 'Jetpackia.ttf'),
    (1, 'sound/ui_select.snd', 'ui_select.msf'),
    (1, 'sound/ui_scroll.snd', 'ui_scroll.msf'),
    (1, 'sound/ui_back.snd', 'ui_back.msf'),
]


def main():
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    paks = [open(p, 'rb').read() for p in sys.argv[1:3]]
    out = sys.argv[3]
    os.makedirs(out, exist_ok=True)
    index = [{h: (size, stored, off) for h, size, stored, off in entries(d)} for d in paks]
    for pi, path, name in WANT:
        h = pak_hash(path)
        if h not in index[pi]:
            raise SystemExit(f'{path} (hash {h:08x}) not found in {sys.argv[1 + pi]}')
        data = read_entry(paks[pi], *index[pi][h])
        with open(os.path.join(out, name), 'wb') as f:
            f.write(data)
        print(f'  {path} -> {name} ({len(data)} bytes)')


if __name__ == '__main__':
    main()
