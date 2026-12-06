#!/usr/bin/env python3
"""Extract a retail PS3 .pkg (base game or update) into a folder.

usage: pkg_extract.py <file.pkg> <out_dir>

Files from later packages overwrite earlier ones, so extracting the base game and
then the update into the same folder gives the patched game.
"""
import os
import struct
import sys

from Crypto.Cipher import AES
from Crypto.Util import Counter

PS3_PKG_KEY = bytes.fromhex('2E7B71D7C9C9A14EA3221F188828B8F8')
PSP_PKG_KEY = bytes.fromhex('07F2C68290B50D2C33818D709B60E62B')


class Pkg:
    def __init__(self, path):
        self.f = open(path, 'rb')
        h = self.f.read(0xC0)
        if h[:4] != b'\x7fPKG':
            raise SystemExit(f'{path}: not a PKG file')
        rev, = struct.unpack('>H', h[4:6])
        if rev & 0x8000 == 0:
            raise SystemExit(f'{path}: debug PKG, not supported')
        self.item_count, = struct.unpack('>I', h[0x14:0x18])
        self.data_off, self.data_size = struct.unpack('>QQ', h[0x20:0x30])
        self.content_id = h[0x30:0x60].rstrip(b'\0').decode()
        self.riv = int.from_bytes(h[0x70:0x80], 'big')

    def read(self, rel, size, key=PS3_PKG_KEY):
        """Read `size` decrypted bytes at offset `rel` inside the encrypted data area."""
        start = rel & ~0xF
        skip = rel - start
        self.f.seek(self.data_off + start)
        raw = self.f.read(size + skip)
        ctr = Counter.new(128, initial_value=(self.riv + start // 16) % (1 << 128))
        return AES.new(key, AES.MODE_CTR, counter=ctr).decrypt(raw)[skip:skip + size]

    def items(self):
        table = self.read(0, self.item_count * 32)
        for i in range(self.item_count):
            name_off, name_size, off, size, flags, _ = struct.unpack('>IIQQII', table[i * 32:(i + 1) * 32])
            key = PSP_PKG_KEY if (flags >> 24) == 0x90 else PS3_PKG_KEY
            name = self.read(name_off, name_size, key).decode('utf-8', 'replace')
            yield name, off, size, flags, key


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    pkg = Pkg(sys.argv[1])
    out = sys.argv[2]
    print(f'{pkg.content_id}: {pkg.item_count} items')
    for name, off, size, flags, key in pkg.items():
        kind = flags & 0xFF
        dest = os.path.join(out, *name.split('/'))
        if kind == 4 or (kind == 0x12 and size == 0):   # directory
            os.makedirs(dest, exist_ok=True)
            continue
        os.makedirs(os.path.dirname(dest), exist_ok=True)
        with open(dest, 'wb') as o:
            pos = 0
            while pos < size:
                n = min(16 << 20, size - pos)
                o.write(pkg.read(off + pos, n, key))
                pos += n
        print(f'  {name}  ({size} bytes)')


if __name__ == '__main__':
    main()
