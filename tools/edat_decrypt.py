#!/usr/bin/env python3
"""Decrypt an NPDRM .edat with the owner's .rap license file.

usage: edat_decrypt.py <file.edat> <license.rap> <out_file>

Every block's hash is checked before it is written, so a wrong key stops with an
error instead of producing garbage. Algorithm follows ps3recomp's libs/filesystem/edat.c
(which takes a RIF key) plus the standard RAP -> RIF key conversion.
"""
import hashlib
import hmac
import struct
import sys

from Crypto.Cipher import AES
from Crypto.Hash import CMAC

RAP_KEY = bytes.fromhex('869F7745C13FD890CCF29188E3CC3EDF')
RAP_PBOX = [0x0C, 0x03, 0x06, 0x04, 0x01, 0x0B, 0x0F, 0x08, 0x02, 0x07, 0x00, 0x05, 0x0A, 0x0E, 0x0D, 0x09]
RAP_E1 = bytes.fromhex('A93E1FD67C55A329B75FDDA62A95C7A5')
RAP_E2 = bytes.fromhex('67D45DA3296D006A4E7C537BF5538C74')
EDAT_KEY_0 = bytes.fromhex('BE959CA8308DEFA2E5E180C63712A9AE')
EDAT_KEY_1 = bytes.fromhex('4CA9C14B01C95309969BEC68AA0BC081')
NP_OMAC_KEY_2 = bytes.fromhex('6BA52976EFDA16EF3C339FB2971E256B')
ZERO_IV = bytes(16)

COMPRESSED, F10, ENC_KEY, F20, SDAT, DEBUG = 0x01, 0x10, 0x08, 0x20, 0x01000000, 0x80000000


def rap_to_rif(rap):
    key = bytearray(AES.new(RAP_KEY, AES.MODE_ECB).decrypt(rap))
    for _ in range(5):
        for i in range(16):
            p = RAP_PBOX[i]
            key[p] ^= RAP_E1[p]
        for i in range(15, 0, -1):
            p, pp = RAP_PBOX[i], RAP_PBOX[i - 1]
            key[p] ^= key[pp]
        o = 0
        for i in range(16):
            p = RAP_PBOX[i]
            kc = (key[p] - o) & 0xFF
            ec2 = RAP_E2[p]
            if o != 1 or kc != 0xFF:
                o = 1 if kc < ec2 else 0
                key[p] = (kc - ec2) & 0xFF
            else:
                key[p] = kc
    return bytes(key)


def cmac(key, data):
    c = CMAC.new(key, ciphermod=AES)
    c.update(data)
    return c.digest()


def aes_ecb_enc(key, block):
    return AES.new(key, AES.MODE_ECB).encrypt(block)


def aes_cbc_dec(key, iv, data):
    return AES.new(key, AES.MODE_CBC, iv=iv).decrypt(data)


def decrypt(edat_path, rap_path, out_path):
    with open(edat_path, 'rb') as f:
        data = f.read()
    hdr = data[:0x100]
    if hdr[:4] != b'NPD\0':
        raise SystemExit(f'{edat_path}: not an NPD/EDAT file')
    version, license = struct.unpack('>II', hdr[4:12])
    digest, dev_hash = hdr[0x40:0x50], hdr[0x60:0x70]
    flags, block_size, file_size = struct.unpack('>IIQ', hdr[0x80:0x90])
    print(f'{edat_path}: version={version} license={license} flags=0x{flags:08X} '
          f'block=0x{block_size:X} size={file_size}')
    if flags & (COMPRESSED | DEBUG | SDAT):
        raise SystemExit('compressed / debug / SDAT files are not supported')

    key = rap_to_rif(open(rap_path, 'rb').read(16))

    total = (file_size + block_size - 1) // block_size
    meta_size = 0x20 if flags & F20 else 0x10
    meta_leads = bool(flags & F20)
    data_base = 0x100 + total * meta_size
    hash_alg = 2 if not flags & F10 else (4 if not flags & F20 else 1)
    erk = EDAT_KEY_1 if version == 4 else EDAT_KEY_0

    out = bytearray()
    for b in range(total):
        if meta_leads:
            meta_off = 0x100 + b * (meta_size + block_size)
            data_off = meta_off + meta_size
        else:
            meta_off = 0x100 + b * meta_size
            data_off = data_base + b * block_size
        meta = data[meta_off:meta_off + meta_size]
        block_hash = bytes(x ^ y for x, y in zip(meta[:16], meta[16:32])) if meta_size == 0x20 else meta[:16]

        length = block_size
        if b == total - 1 and file_size % block_size:
            length = file_size % block_size
        padded = (length + 15) & ~15
        enc = data[data_off:data_off + padded]

        bk = (dev_hash[:12] if version > 1 else bytes(12)) + struct.pack('>I', b)
        kres = aes_ecb_enc(key, bk)
        hseed = aes_ecb_enc(key, kres) if flags & F10 else kres
        if flags & ENC_KEY:
            ckey = aes_cbc_dec(erk, ZERO_IV, kres)
            hkey = aes_cbc_dec(erk, ZERO_IV, hseed)
        else:
            ckey, hkey = kres, hseed

        if hash_alg == 2:
            mac = cmac(hkey, enc)
        else:
            mac = hmac.new(hkey + bytes(4) if hash_alg == 1 else hkey, enc, hashlib.sha1).digest()
        if mac[:16] != block_hash:
            raise SystemExit(f'block {b}: hash mismatch (wrong .rap for this file?) - nothing written')

        out += aes_cbc_dec(ckey, ZERO_IV if version <= 1 else digest, enc)[:length]

    with open(out_path, 'wb') as o:
        o.write(out)
    print(f'  -> {out_path} ({len(out)} bytes, {total} blocks verified)')


if __name__ == '__main__':
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    decrypt(*sys.argv[1:])
