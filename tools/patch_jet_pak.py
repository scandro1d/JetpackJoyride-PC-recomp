#!/usr/bin/env python3
"""Edits to jet.pak for this port.

The real-money coin store (PSN purchases no longer work):
  * UI layout 52aabe4a, the "Not Enough Coins" popup: its three coin packs
    with BUY buttons are switched off, leaving the message and CLOSE (node
    "NoThanks"). The panel keeps its size (the game sizes it itself).
  * The Stash: the GET COINS tile is greyed out. Pressing it already does
    nothing (the PSN store cannot open). The Stash tiles are built from the
    shop category files (xml/shop/Premium.xml for this one), not from the
    TheStashMainScreen layout (1c929a85), whose edits change nothing on
    screen; the tile's icon is CategoryGlow, textures/menus/shop/
    buttonGetCoinsGlow.tex (17df62b2), an uncompressed 128x128 BGRA DDS. Its
    pixels are made grey, darker and more transparent.

Clothing (the item list a2de7d13; see patch_clothing):
  * Barry's Stitched Up Suit (SLEEVES_BODY) was unlocked by watching a video
    in an in-game YouTube player, which cannot work here. Its <watchable>
    flag is set false: an ordinary item with no price, FREE and the player's
    as soon as it is selected.
  * The S.A.M. Mystery Reward was a PSN purchase or the prize for using
    S.A.M. (an online daily challenge) five days running, and handed out one
    of the S.A.M. prize costumes at random. Those costumes are made ordinary
    FREE items instead. The Mystery Reward itself is still listed, as N/A.

The title screen's sign, 'Connect to "PSN" for S.A.M.', says SIGN_TEXT
instead (in every string table that has the English text). A string table
(big-endian): u32 2, a 64-byte id, u32 size of the rest of the file (minus
the 72 bytes before it), u32 text size, the NUL-terminated texts, u32 count
and per string {u32 offset, u32 bytes, u32 characters}. The key table
(948892a9) has the same layout with 40-byte records. The new text is
appended to the texts and the string's record pointed at it.

(The title menu's LEADERBOARDS / GET COINS / FACEBOOK buttons are handled in
code: patches/insn_patches.json and project/port/jj_shop.cpp.)

Layout format (big-endian, read as a stream): a node is `UICH`, a header
(ends with its node id), u32 name length (with NUL) and the name, then `SPMC`
and one property block per component. A property is u32 name length, name,
0007DEE1, FFFFFFFF, u32 0, u32 1, u32 0, u32 value.

Layout edits must not change the file's size: inserting a property broke
every node after it. The coin packs have no `enabled`, so their
`strictSorting` property (14-byte name) is overwritten in place by `enabled`
= false, its name NUL-padded to the same 14 bytes. Changed entries are recompressed with LZMA like every other
entry (the loader always decompresses; a raw entry is dropped).

Rewrites the pak in place (the decrypted copy the game reads, made by
scripts\\prepare_game.ps1); running it twice changes nothing more.

usage: patch_jet_pak.py <jet.pak.edat>
"""
import lzma
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from pak_unpack import entries, read_entry  # noqa: E402

VALUE_HDR = bytes.fromhex('0007DEE1FFFFFFFF000000000000000100000000')


def prop(name, value):
    return struct.pack('>I', len(name)) + name + VALUE_HDR + struct.pack('>I', value)


SORT_KEY = struct.pack('>I', 14) + b'strictSorting\0' + VALUE_HDR
SORT_OFF = prop(b'enabled'.ljust(14, b'\0'), 0)

COIN_POPUP = 0x52AABE4A
POPUP_EDITS = [(n, SORT_OFF, SORT_KEY, SORT_OFF) for n in (b'CoinPack1', b'CoinPack2', b'CoinPack3')]
GET_COINS_ICON = 0x17DF62B2                      # textures/menus/shop/buttonGetCoinsGlow.tex


def find_node(d, name):
    tag = struct.pack('>I', len(name) + 1) + name + b'\0'
    pos = 0
    while True:
        i = d.find(b'UICH', pos)
        if i < 0:
            raise SystemExit(f'node {name.decode()} not found')
        if d[i + 4:i + 40].find(tag) >= 0:
            return i
        pos = i + 4


def apply(d, name, done, old, new):
    i = find_node(d, name)
    end = d.find(b'UICH', i + 4)
    if d.find(done, i, end) >= 0:
        return d, False                           # already off
    j = d.find(old, i, end)
    if j < 0:
        raise SystemExit(f'{name.decode()}: expected property not found')
    return d[:j] + new + d[j + len(new):], True


def patch_popup(d):
    changed = False
    for edit in POPUP_EDITS:
        d, c = apply(d, *edit)
        changed |= c
    return d, changed


def grey_icon(d):
    """128-byte DDS header, then B, G, R, A bytes per pixel."""
    if d[:4] != b'DDS ' or struct.unpack('<5I', d[88:108]) != (32, 0xFF0000, 0xFF00, 0xFF, 0xFF000000):
        raise SystemExit('GET COINS icon: not the uncompressed BGRA texture expected')
    px = d[128:]
    if all(px[i] == px[i + 1] == px[i + 2] for i in range(0, len(px), 4)):
        return d, False                           # already grey
    out = bytearray(d)
    for i in range(128, len(d), 4):
        b, g, r, a = d[i:i + 4]
        v = int((0.299 * r + 0.587 * g + 0.114 * b) * 0.55)
        out[i:i + 4] = bytes((v, v, v, int(a * 0.6)))
    return bytes(out), True


SIGN_OLD = b'Connect to\n"PSN" for S.A.M.'
SIGN_TEXT = b'RECOMP BY\nscandro1d'
STRING_TABLE_ID = bytes.fromhex('0000000234a98cd4')


def patch_strings(d):
    """None if d is not a string table holding SIGN_OLD; else (data, changed)."""
    if d[:8] != STRING_TABLE_ID or len(d) < 76:
        return None
    total, tsize = struct.unpack('>II', d[68:76])
    if total != len(d) - 72:
        return None
    texts = d[76:76 + tsize]
    p = 76 + tsize
    n, = struct.unpack('>I', d[p:p + 4])
    if p + 4 + 12 * n != len(d):
        return None                               # the key table, not texts
    recs = [list(struct.unpack('>III', d[p + 4 + 12 * i:p + 16 + 12 * i])) for i in range(n)]
    hit = [r for r in recs if texts[r[0]:r[0] + r[1]] in (SIGN_OLD, SIGN_TEXT)]
    if not hit:
        return None
    if all(texts[r[0]:r[0] + r[1]] == SIGN_TEXT for r in hit):
        return d, False
    at = len(texts)
    texts += SIGN_TEXT + b'\0'
    texts += b'\0' * (-len(texts) % 4)
    for r in hit:
        r[:] = [at, len(SIGN_TEXT), len(SIGN_TEXT)]
    body = texts + struct.pack('>I', n) + b''.join(struct.pack('>III', *r) for r in recs)
    out = d[:68] + struct.pack('>II', len(body) + 4, len(texts)) + body
    return out, True


CLOTHING = 0xA2DE7D13                             # xml/shop/clothing item list (bxml)
SUIT_ITEM = 'SLEEVES_BODY'                        # Barry's Stitched Up Suit


def parse_bxml(d):
    """bxml (little-endian): 'bxml', u32 version, u32 string-table size, the
    NUL-terminated strings, then nodes: u8 type; 0 document (u32 count,
    children), 1 element (u32 name, u32 attribute count, name/value pairs,
    u32 child count, children), 4 text (u32 string). Names and texts are
    offsets into the string table. Returns the top-level nodes and a function
    giving a string's offset. Elements are dicts with the file positions of
    their name, attribute values and text, so a value can be re-pointed at
    another string already in the table without changing the size."""
    if d[:4] != b'bxml':
        raise SystemExit('clothing list: not a bxml file')
    tsize, = struct.unpack('<I', d[8:12])
    tab = d[12:12 + tsize]
    s = lambda o: tab[o:tab.index(b'\0', o)].decode('latin1')

    def offset(text):
        o = tab.find(b'\0' + text.encode() + b'\0') + 1
        if o <= 0:
            raise SystemExit(f'clothing list: no "{text}" string')
        return o
    p = 12 + tsize

    def u32():
        nonlocal p
        v, = struct.unpack('<I', d[p:p + 4]); p += 4; return v

    def node():
        nonlocal p
        t = d[p]; p += 1
        if t == 0:
            return {'kids': [node() for _ in range(u32())]}
        if t == 1:
            el = {'name_at': p, 'name': s(u32()), 'attrs': {}}
            for _ in range(u32()):
                an = s(u32())
                el['attrs'][an] = (s(u32()), p - 4)
            el['kids'] = [node() for _ in range(u32())]
            texts = [k for k in el['kids'] if 'text' in k]
            if len(texts) == 1:
                el['text'], el['text_at'] = texts[0]['text'], texts[0]['text_at']
            return el
        if t == 4:
            at = p; return {'text': s(u32()), 'text_at': at}
        raise SystemExit(f'clothing list: bxml node type {t} at {p - 1:#x}')

    return [node() for _ in range(u32())], offset


def patch_clothing(d):
    """Two edits, both by re-pointing a name or value at a string the table
    already has (the size does not change):

    * Barry's Stitched Up Suit: its <watchable youtubeid=..>true</watchable>
      becomes false, an ordinary item with no price (FREE; the player's once
      selected).
    * The S.A.M. prize costumes (<rewardOnly value="true"> with no prereq; the
      ones with a prereq come with a paid vehicle skin and are left alone)
      become rewardOnly false: FREE, the player's once selected (GO!!).
    The S.A.M. Mystery Reward itself, which handed out one of those at random,
    stays listed (N/A, a PSN product); it has nothing left to give."""
    items = []

    def walk(n):
        if n.get('name') == 'item':
            items.append(n)
        for k in n.get('kids', []):
            walk(k)
    nodes, offset = parse_bxml(d)
    for n in nodes:
        walk(n)
    out = bytearray(d)
    changed = False

    def put(at, text):
        nonlocal changed
        v = struct.pack('<I', offset(text))
        if out[at:at + 4] != v:
            out[at:at + 4] = v
            changed = True

    def child(item, name):
        return [k for k in item['kids'] if k.get('name') == name]

    def hash_of(item):
        h = child(item, 'itemHash')
        return h[0].get('text') if h else None

    suit = [w for it in items if hash_of(it) == SUIT_ITEM for w in child(it, 'watchable')]
    if len(suit) != 1 or 'text_at' not in suit[0]:
        raise SystemExit(f'clothing list: {len(suit)} watchable flags on {SUIT_ITEM}')
    put(suit[0]['text_at'], 'false')

    prizes = 0
    for it in items:
        for r in child(it, 'rewardOnly'):
            if 'value' in r['attrs'] and 'prereq' not in r['attrs']:
                put(r['attrs']['value'][1], 'false')
                prizes += 1
    if not prizes:
        raise SystemExit('clothing list: no S.A.M. prize costumes')

    return bytes(out), changed


PATCHES = {COIN_POPUP: patch_popup, GET_COINS_ICON: grey_icon, CLOTHING: patch_clothing}


def recompress(orig, data):
    props = orig[:5]
    lc, lp, pb = props[0] % 9, (props[0] // 9) % 5, props[0] // 45
    dict_size, = struct.unpack('<I', props[1:5])
    filt = [{'id': lzma.FILTER_LZMA1, 'dict_size': dict_size, 'lc': lc, 'lp': lp, 'pb': pb}]
    return props + lzma.compress(data, format=lzma.FORMAT_RAW, filters=filt)


def main():
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    path = sys.argv[1]
    pak = open(path, 'rb').read()
    items, changed, seen, signs = [], False, set(), 0
    for h, size, stored, off in entries(pak):
        raw = pak[off:off + stored]
        res = None
        if h in PATCHES:
            seen.add(h)
            res = PATCHES[h](read_entry(pak, size, stored, off))
        elif stored > 5 and size > 76:
            data = read_entry(pak, size, stored, off)
            res = patch_strings(data)
            if res:
                signs += 1
        if res and res[1]:
            raw = recompress(raw, res[0])
            size, changed = len(res[0]), True
        items.append((h, size, len(raw), raw))
    missing = set(PATCHES) - seen
    if missing:
        raise SystemExit('entries not in pak: ' + ', '.join(f'{h:08x}' for h in missing))
    if not signs:
        raise SystemExit('no string table with the S.A.M. sign text')
    if not changed:
        print('jet.pak already patched')
        return
    index, blob, off = [], [], 0
    for h, size, stored, raw in items:
        index.append(struct.pack('>4I', h, size, stored, off))
        blob.append(raw)
        off += stored
    open(path, 'wb').write(struct.pack('>I', len(items)) + b''.join(index) + b''.join(blob))
    print(f'patched jet.pak: coin store removed, GET COINS greyed, suit and S.A.M. costumes unlocked, sign text in {signs} string tables')


if __name__ == '__main__':
    main()
