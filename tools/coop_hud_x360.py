"""Build a separate PC HUD pack from local Steam and Xbox 360 game data.

python tools/coop_hud_x360.py game.iso original/UIhud.pak build-x86/cam2/UIhud.pak

Does not install anything or change either source. No artwork is bundled.
"""
import argparse
from pathlib import Path
import struct
import zlib

from coop_x360 import disc_file


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def u16(b, offset=0):
    return struct.unpack_from('<H', b, offset)[0]


def word(n):
    return struct.pack('<H', n)


def pack_assets(data, endian):
    def integer(i):
        return struct.unpack_from(endian + 'I', data, i)[0]
    require(integer(0) == 0x204b4150 and integer(4) == 2, 'expected PAK version 2')
    pos = 32 + integer(16)
    names = 36 + 24 * integer(32)
    require(names < pos <= len(data) and data[names:names+13] == b'ui/flash/hud\0', 'unexpected directory')
    assets = {}
    for entry in range(36, names, 24):
        size, stored, reserved, directory = struct.unpack_from(endian+'4I', data, entry)
        i = names + integer(entry+20)
        name = data[i:data.index(b'\0', i)].decode('ascii')
        require(name not in assets and directory == 0 and stored <= reserved and
                pos+stored <= len(data) and size < 8*1024*1024, 'unexpected entry '+name)
        v = data[pos:pos+stored]
        assets[name] = zlib.decompress(v) if stored != size else v
        require(len(assets[name]) == size, 'truncated '+name)
        pos += reserved
    return assets


def pack_pc(assets):
    def align(n):
        return (n+31) & ~31
    names = bytearray(b'ui/flash/hud\0')
    entries = bytearray()
    payload = bytearray()
    for name, data in assets.items():
        movie = name == 'hud.gfx'
        require(movie or name.endswith('.nif'), 'unexpected asset type')
        stored = zlib.compress(data, 9) if movie else data
        entries.extend(struct.pack('<IIII4sI', len(data), len(stored), align(len(stored)),
                                   0, b'\0XFG' if movie else b'\0FIN', len(names)))
        names.extend(name.encode('ascii')+b'\0')
        payload.extend(stored.ljust(align(len(stored)), b'\0'))
    start = align(36+len(entries)+len(names))
    header = struct.pack('<4s8I', b'PAK ', 2, 0, 32, start-32, 0, 0, 0, len(assets))
    return (header+entries+names).ljust(start, b'\0') + payload


def pc_texture(src, template):
    """Unswizzle 16-byte BC3 blocks. Keep every texel and mip value verbatim."""
    w, h, origin, stored, linear = struct.unpack_from('>5I', src, 242)
    require(src[171:175] == b'\0\0\0\6' and origin == 0 and linear == w*h and
            w % 4 == h % 4 == 0 and stored+278 == len(src), 'expected single-mip BC3')
    header = bytearray(template[:270])
    struct.pack_into('<I', header, 119, linear+99)
    struct.pack_into('<IIIII', header, 242, w, h, 0, linear, linear)
    blocks = src[270:-8]
    pitch = (w//4+31)//32
    seen = set()
    for y in range(h//4):
        for x in range(w//4):
            macro = ((x >> 5) + (y >> 5)*pitch) << 11
            micro = ((x & 7) + ((y & 6) << 2)) << 5
            n = macro + micro + ((y & 8) << 7) + ((y & 1) << 4)
            bank = (((y & 8) >> 2) + (x >> 3)) & 3
            i = ((n & ~511) << 3) + ((n & 448) << 2) + (n & 63) + ((y & 16) << 7) + (bank << 6)
            require(i not in seen and i+16 <= stored, 'invalid tiled texture address')
            seen.add(i)
            header.extend(blocks[i:i+16])
    return bytes(header) + template[-8:]


def tags(data, start):
    while start < len(data):
        pos = start
        value = u16(data, pos)
        pos += 2
        size = value & 63
        if size == 63:
            size = struct.unpack_from('<I', data, pos)[0]
            pos += 4
        require(pos+size <= len(data), 'truncated GFx tag')
        yield value >> 6, start, pos, pos+size
        start = pos+size


def tag(t, data):
    return struct.pack('<HI', t << 6 | 63, len(data))+data


def shape_bitmaps(t, data):
    """Walk the SWF SHAPEWITHSTYLE, including StateNewStyles on any edge."""
    bit = 16  # skip CharacterId

    def bits(count):
        nonlocal bit
        value = 0
        for _ in range(count):
            value = (value << 1) | ((data[bit//8] >> (7-bit%8)) & 1)
            bit += 1
        return value

    def align():
        nonlocal bit
        bit = (bit+7) & ~7

    def count():
        size = bits(8)
        if size == 255 and t != 2:
            size = bits(8) + (bits(8) << 8)
        return size

    def matrix():
        for _ in range(2):  # scale then skew
            if bits(1):
                bits(2*bits(5))
        bits(2*bits(5))  # translation
        align()

    bits(4*bits(5))  # ShapeBounds
    color_bits = 32 if t == 32 else 24
    while True:
        align()
        for _ in range(count()):
            style = bits(8)
            if style == 0:
                bits(color_bits)
            elif 0x40 <= style <= 0x43:
                if u16(data, bit//8) != 0xffff:
                    yield bit//8
                bits(16)
                matrix()
            else:
                raise ValueError(f'unsupported HUD fill {style:#x}')
        for _ in range(count()):
            bits(16+color_bits)  # LineStyle
        fill_bits, line_bits = bits(4), bits(4)
        while True:
            if bits(1):  # straight or curved edge
                straight, width = bits(1), bits(4)+2
                if not straight:
                    bits(4*width)
                elif bits(1):
                    bits(2*width)
                else:
                    bits(1+width)
                continue
            flags = bits(5)
            if not flags:
                align()
                require(bit == len(data)*8, 'unparsed shape records')
                return
            if flags & 1:
                bits(2*bits(5))
            if flags & 2:
                bits(fill_bits)
            if flags & 4:
                bits(fill_bits)
            if flags & 8:
                bits(line_bits)
            if flags & 16:
                require(t in (22, 32), 'NewStyles on DefineShape')
                break


def references(t, data):
    """Offsets of CharacterId fields for the verified Xbox display list."""
    if t == 39:
        for op, _, i, _ in tags(data, 4):
            require(op in (0, 1, 12, 26, 28, 43, 70), 'unexpected nested tag')
            if op in (26, 70) and data[i] & 2:
                yield i + (4 if op == 70 else 3)
    elif t in (2, 22, 32):
        yield from shape_bitmaps(t, data)
    else:
        require(t == 1009, 'unexpected GFx dependency')


def import_movie(pc, xbox):
    require(zlib.crc32(pc) == 0x071241dc and zlib.crc32(xbox) == 0x315864a8,
            'unrecognized Steam or Xbox 360 HUD revision')
    # Xbox ControllerButton is imported. Use the linked PC class so prompts
    # follow the current input device. Photo text uses the matching PC font.
    mapping = {155: 272, 333: 437}
    pc_images = {}
    pc_defs = set()
    pc_class = stage = None
    class_match = False
    for t, _, i, end in tags(pc, 21):
        if t in (2, 22, 32, 37, 39, 1009):
            pc_defs.add(u16(pc, i))
        if t == 1009:
            pc_images[pc[i+2:end]] = u16(pc, i)
        if t == 59 and u16(pc, i) == 497:
            pc_class = pc[i+2:end]

    # Status and original animated life/electricity meters, camera overlays,
    # unavailable marker and cursor. Preserve authored matrices, frame labels,
    # masks, actions and placement depths inside each clip.
    wanted = {8, 9, 10, 11, 12, 13, 160, 161, *range(239, 268),
              *range(334, 348), 355, 356, 357, 364, 365, 366}
    source = {}
    exports = []
    binds = []
    for t, _, i, end in tags(xbox, 21):
        data = xbox[i:end]
        if t == 56:
            require(u16(data) == 1, 'unexpected export table')
            exports.append(data)
        elif t == 59:
            if u16(data) == 390:
                require(pc_class and data[2:] == pc_class, 'OswaldStatus bindings differ')
                class_match = True
            elif u16(data) in (267, 347):
                binds.append(data)
        elif t in (2, 22, 32, 39, 1009):
            idx = u16(data)
            if idx == 367:
                stage = data
            if idx in wanted:
                if t == 1009 and data[2:] in pc_images:
                    mapping[idx] = pc_images[data[2:]]
                else:
                    mapping[idx] = idx+512
                    source[idx] = t, data
    require(stage and class_match and wanted <= mapping.keys() and len(binds) == 2,
            'incomplete Xbox dependencies')
    require(not pc_defs.intersection(i+512 for i in source), 'GFx id conflict')
    inserted = bytearray()
    for idx, (t, data) in source.items():
        remap = bytearray(data)
        for offset in (0, *references(t, data)):
            struct.pack_into('<H', remap, offset, mapping[u16(data, offset)])
        inserted.extend(tag(t, remap))
        for entry in exports:
            # Character linkage for LifeMeter already exists in the PC HUD.
            if u16(entry, 2) == idx and idx != 265:
                inserted.extend(tag(56, entry[:2]+word(mapping[idx])+entry[4:]))
    children = {}
    for t, _, i, end in tags(stage, 4):
        if t != 26:
            continue
        obj = stage[i:end]
        idx = u16(obj, 3)
        if idx in (267, 347, 357, 366):
            # PC questtimer occupies Xbox Oswald's depth 133.
            depth = 79 if idx == 267 else u16(obj, 1)
            children[depth] = tag(26, obj[:1]+word(depth)+word(mapping[idx])+obj[5:])
    require(len(children) == 4, 'missing stage placements')
    output = bytearray(pc[:21])
    for t, start, i, end in tags(pc, 21):
        if t == 39 and u16(pc, i) == 461:
            layer = pc[i:end]
            for op, _, j, _ in tags(layer, 4):
                if op == 26:
                    require(u16(layer, j+1) not in children, 'stage depth conflict')
            require(layer[-4:] == b'\x40\0\0\0', 'unexpected PC HUD timeline')
            output.extend(inserted)
            output.extend(tag(39, layer[:-4]+b''.join(children.values())+layer[-4:]))
            continue
        if t == 59 and u16(pc, i) == 411:
            for entry in binds:
                output.extend(tag(59, word(mapping[u16(entry)]) + entry[2:]))
        output.extend(pc[start:end])
    struct.pack_into('<I', output, 4, len(output))
    offset = output.index(pc[0x291c4:0x2beb5])
    # Verify the exact preconditions enforced by coop_hud.hpp before writing
    # a pack. A PC menu revision can change class offsets independently.
    require((len(output), zlib.crc32(output), offset-0x291c4) ==
            (195904, 0x014f156e, 0x2c06), 'unexpected merged movie revision')
    # The second style table of DefineShape2 253 references the boomerang,
    # Xbox image #8. Leaving this as 8 would bind the PC player_pause texture.
    require(u16(output, 0xe1d6) == mapping[8] == 520, 'boomerang remap failed')
    result = {u16(output, i): output[i:end] for t, _, i, end in tags(output, 21)
              if t in (2, 22, 32, 37, 39, 1009)}
    for idx, (t, data) in source.items():
        restored = bytearray(result[mapping[idx]])
        for off in (0, *references(t, restored)):
            dst = u16(restored, off)
            require(dst in result and dst == mapping[u16(data, off)], 'unresolved display reference')
            restored[off:off+2] = data[off:off+2]
        require(restored == data, 'authored data changed')
        if t == 39:
            frames = sum(op == 1 for op, *_ in tags(restored, 4))
            require(frames == u16(restored, 2), 'timeline frame mismatch')
    print(f'Imported {len(source)} display definitions. Movie {len(output)}, '
          f'CRC {zlib.crc32(output):08x}, Hud class shift {offset-0x291c4:#x}')
    return bytes(output)


def build(iso, original):
    xbox = pack_assets(disc_file(iso, 'packfiles/uihud.pak'), '>')
    pc = pack_assets(original.read_bytes(), '<')
    movie = import_movie(pc['hud.gfx'], xbox['hud.gfx'])
    template = pc['mickey_bust_tex.nif']
    checks = 0
    additions = {}
    for name, src in xbox.items():
        if not name.endswith('_tex.nif'):
            continue
        if name in pc and pc[name][171] == 6:
            require(pc_texture(src, template) == pc[name], 'shared texture mismatch '+name)
            checks += 1
        if 'oswald' in name:
            require(name not in pc, 'unexpected texture collision')
            additions[name] = pc_texture(src, template)
    require(checks == 45 and len(additions) == 9, 'unexpected Xbox texture inventory')
    print(f'Verified {checks} shared textures. Converted {len(additions)} Xbox NIFs.')
    outputs = {}
    for name, v in pc.items():
        if name == 'hud.gfx':
            outputs.update(additions)
            v = movie
        outputs[name] = v
    rebuilt = pack_pc(outputs)
    require(pack_assets(rebuilt, '<') == outputs, 'pack readback mismatch')
    return rebuilt


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ('iso', 'original', 'output'):
        parser.add_argument(key, type=Path)
    args = parser.parse_args()
    data = build(args.iso, args.original)
    with args.output.open('xb') as f:
        f.write(data)
    print(f'Wrote {args.output} ({len(data)} bytes)')
