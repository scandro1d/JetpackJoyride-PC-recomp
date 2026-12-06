#!/usr/bin/env python3
"""Unpack the game's .pak archives (jet.pak, sound.pak) for inspection.

usage: pak_unpack.py <file.pak> <out_dir>

Layout (big-endian):  u32 count, then count x {u32 name_hash, u32 size,
u32 stored_size, u32 offset}, then the data (offsets relative to its start).
An entry with stored_size < size is 5 bytes of LZMA properties followed by a
raw LZMA1 stream. Names are only hashes, so files are written as
<hash>.<guessed extension>.
"""
import lzma
import os
import struct
import sys

MAGICS = [
    (b'\x89PNG', 'png'), (b'DDS ', 'dds'), (b'RIFF', 'riff'), (b'OggS', 'ogg'),
    (b'\x00\x01\x00\x00', 'ttf'), (b'OTTO', 'otf'), (b'true', 'ttf'), (b'<?xml', 'xml'),
    (b'GTF', 'gtf'), (b'\x02\x01\x01\xff', 'gtf'), (b'BMF', 'fnt'), (b'info face', 'fnt'),
    (b'MSF', 'msf'), (b'SSND', 'snd'), (b'\x7fELF', 'elf'), (b'{', 'json'), (b'RIFF', 'wav'),
]


def guess(data):
    for m, ext in MAGICS:
        if data.startswith(m):
            return ext
    head = data[:256]
    if head and all(32 <= b < 127 or b in (9, 10, 13) for b in head):
        return 'txt'
    return 'bin'


def entries(d):
    n, = struct.unpack('>I', d[:4])
    base = 4 + n * 16
    for i in range(n):
        h, size, stored, off = struct.unpack('>4I', d[4 + i * 16:20 + i * 16])
        yield h, size, stored, base + off


def read_entry(d, size, stored, off):
    raw = d[off:off + stored]
    if stored == size:
        return raw
    props = raw[:5]
    lc, lp, pb = props[0] % 9, (props[0] // 9) % 5, props[0] // 45
    dict_size, = struct.unpack('<I', props[1:5])
    filt = [{'id': lzma.FILTER_LZMA1, 'dict_size': dict_size, 'lc': lc, 'lp': lp, 'pb': pb}]
    dec = lzma.LZMADecompressor(format=lzma.FORMAT_RAW, filters=filt)
    return dec.decompress(raw[5:], max_length=size)


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    d = open(sys.argv[1], 'rb').read()
    out = sys.argv[2]
    os.makedirs(out, exist_ok=True)
    counts = {}
    for h, size, stored, off in entries(d):
        data = read_entry(d, size, stored, off)
        if len(data) != size:
            print(f'{h:08x}: got {len(data)} of {size} bytes')
        ext = guess(data)
        counts[ext] = counts.get(ext, 0) + 1
        with open(os.path.join(out, f'{h:08x}.{ext}'), 'wb') as o:
            o.write(data)
    print(sys.argv[1], counts)


if __name__ == '__main__':
    main()
