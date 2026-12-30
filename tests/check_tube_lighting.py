"""Pass the real Rainbow Falls masks and tube mesh streams to the CPU harness.

From a VS developer shell build tests/tube_lighting_test.cpp with
cl /std:c++20 /O2 /EHsc /DNOMINMAX, then run
python tests/check_tube_lighting.py path/to/tube_lighting_test.exe [packfiles]
    [--pipe-now build-x64/pipe-now.fluid]

The optional v36 replay fixture uses the 10 static wall/floor draws in
pipe-now.txt. The 18 animated arm draws are omitted because the original
trace predates per-draw bone matrices. The NIF endpoint palette is evaluated
at full reveal. The runtime path reads actual animated constants instead.
"""
import argparse
from pathlib import Path
import struct
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from pak_bsq_scan import PAK_DIR, iter_pak_entries


def nifs(archive):
    data = archive.read_bytes()
    offset = 32 + struct.unpack_from('<I', data, 16)[0]
    for i, _, _, name, size, _ in iter_pak_entries(data):
        if name.lower().endswith('.nif'):
            yield name, data[offset:offset+size]
        offset += struct.unpack_from('<I', data, 36+24*i+8)[0]


def blocks(data, strings):
    assert data.startswith(b'Gamebryo File Format, Version 20.6.5.0\n')
    offset = 48

    def read(fmt):
        nonlocal offset
        values = struct.unpack_from('<' + fmt, data, offset)
        offset += struct.calcsize('<' + fmt)
        return values

    def string():
        return read(f"{read('I')[0]}s")[0]

    count, types = read('IH')
    names = [string() for _ in range(types)]
    ids, sizes = read(f'{count}H'), read(f'{count}I')
    for _ in range(read('II')[0]):
        strings.append(string())
    groups, = read('I')
    offset += 4 * groups
    for type_id, size in zip(ids, sizes):
        yield names[type_id], data[offset:offset+size]
        offset += size


def placements(records, strings):
    # NiAVObject stores the translation, column-vector rotation and uniform
    # scale. Compose with every ancestor, including MayaToEngineScaleNode.
    import numpy as np
    parents = {}
    mesh = None
    colors = {}
    for i, (kind, data) in enumerate(records):
        word = lambda index: struct.unpack_from('<I', data, index)[0]
        if kind in (b'NiNode', b'NiMesh'):
            offset = 14 + 4*word(4)
            local = np.frombuffer(data, '<f', 13, offset)
            transform = np.eye(4)
            transform[:3, :3] = local[3:12].reshape(3, 3).T * local[12]
            transform[3, :3] = local[:3]
            world = transform @ parents.get(i, np.eye(4))
            if kind == b'NiNode':
                offset += 52
                offset += 8 + 4*word(offset)
                for child in np.frombuffer(data, '<I', word(offset), offset+4):
                    parents[child] = world
            else:
                mesh = world.astype('<f').tobytes()
                colors = {}
        elif kind == b'NiColorExtraData':
            colors[strings[word(0)]] = data[4:16]
        elif kind.startswith(b'NiDataStream\x010'):
            yield i, mesh + colors[b'Color_R3MT_0'] + colors[b'Color_R3MT_1']


# Machine-room NIF block numbers. Each group was identified by its
# consecutive NiMesh sequence, vertex and triangle counts, and projection
# of the tube centerline with pipe-now.slot's captured camera.
WALL = {'RBC_falls_01a_pipeOrange_inert_01a.nif': (66, 89, 112),
        'RBC_falls_01a_pipeRed_inert_01a.nif': (43, 66, 89),
        'RBC_falls_01a_pipePurple_inert_01a.nif': (43, 89, 112, 135)}


def payload(root, fixture=False):
    room = dict(nifs(root / 'rbc_falls_machineroom.pak'))
    falls = dict(nifs(root / 'rbc_falls_32.pak'))
    for image, fmt, count in [(room['G3_GBL_electricMesh_01a_tex.nif'], 6, 16384),
                              (falls['G3_GBL_caustics_01a_D_tex.nif'], 1, 65536)]:
        kind, tex = list(blocks(image, []))[-1]
        assert kind == b'NiPersistentSrcTextureRendererData' and tex[0] == fmt
        assert struct.unpack_from('<4I', tex, 63)[::2] == (8, 128)
        assert struct.unpack_from('<I', tex, 75)[0] == 128
        yield tex[183:183+count]
    for name in (WALL if fixture else room):
        data = room[name]
        if b'Gen3_FX_PaintTubesTransition' not in data:
            continue
        strings = []
        records = list(blocks(data, strings))
        world = dict(placements(records, strings)) if fixture else {}
        for i, (kind, indices) in enumerate(records):
            if fixture and i not in WALL[name]:
                continue
            if not kind.startswith(b'NiDataStream\x010') or i+3 >= len(records):
                continue
            positions, uvs, colors = (r[1] for r in records[i+1:i+4])
            n = struct.unpack_from('<I', positions, 16)[0]
            if (len(positions), len(uvs), len(colors)) != (12*n+29, 20*n+33, 4*n+29):
                continue
            assert indices[24] == 0x15 and positions[24] == 0x37 and colors[24] == 0x10, name
            tris, rem = divmod(len(indices)-29, 6)
            assert not rem
            prefix = struct.pack('<I', n) + world.get(i, b'') + struct.pack('<I', tris)
            yield prefix + positions[28:-1] + colors[28:-1] + indices[28:-1]


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('exe', type=Path)
    parser.add_argument('packfiles', type=Path, nargs='?', default=PAK_DIR)
    parser.add_argument('--pipe-now', type=Path)
    args = parser.parse_args()
    exe, directory = args.exe.resolve(), args.packfiles
    result = subprocess.check_output([exe, '--assets'], input=b''.join(payload(directory)))
    draws = [tuple(map(int, line.split())) for line in result.splitlines()]
    assert len(draws) == 31
    assert (30, 32, 2) in draws  # Two outlet sheets with a common, fading centerline.
    assert sum(segments for n, tris, segments in draws) == 49
    print('Verified two texture masks, 31 geometry streams and 49 light segments.')
    if args.pipe_now:
        import numpy as np
        packet = b''.join(payload(directory, fixture=True))
        result = subprocess.check_output([exe, '--fluid'], input=packet)
        sources = np.frombuffer(result, '<f').reshape(-1, 12)
        assert sources.shape == (11, 12) and np.isfinite(sources).all()
        assert np.all(sources[:, 3] > 0) and np.all(sources[:, 7] > 0)
        assert np.all(sources[:, 11] == 0)
        slot = (Path(__file__).resolve().parents[1] / 'build-x64/pipe-now.slot').read_bytes()
        assert struct.unpack_from('<I', slot, 20)[0] == 36
        vp = np.frombuffer(slot, '<f', 16, 232).reshape(4, 4)
        near = sources[6].reshape(3, 4)[:2].copy()
        near[:, 3] = 1
        clip = near @ vp
        screen = (clip[:, :2] / clip[:, 3:] * [.5, -.5] + .5) * [960, 540]
        assert np.max(np.abs(screen - [[198, 199], [248, 297]])) < 1
        args.pipe_now.write_bytes(result)
        print(f'{args.pipe_now} contains 11 world-space light segments at full reveal.')
