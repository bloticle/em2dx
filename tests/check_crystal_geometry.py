"""Exercise crystal_geometry_test --probe on the local Rainbow Falls captures.

Pass the standalone executable and one or more paths ending in .slot.
The test only reads local capture files and never launches the renderer.
"""
from pathlib import Path
import argparse
import struct
import subprocess

import numpy as np


def material(textures, index):
    if not 1 <= index <= 1024:
        return None
    entry = struct.unpack_from('<9I', textures, 16 + 48 * (index - 1))
    ready, tid, w, h, pitch, size, fmt, _, offset = entry
    if (ready, tid, w, h, pitch, fmt) != (2, index, 256, 512, 1024, 77):
        return None
    if size < 131072 or 49168 + offset + size > len(textures):
        raise ValueError('Truncated BC3 texture')
    fingerprint = 14695981039346656037
    for b in textures[49168 + offset:49168 + offset + 131072]:
        fingerprint = ((fingerprint ^ b) * 1099511628211) & 0xffffffffffffffff
    return {0xca67ec1c00121c2f: 'gold', 0x5cbdd2f3a112215f: 'purple'}.get(fingerprint)


def check(path, runner):
    scene = path.read_bytes()
    geo = path.with_suffix('.geo').read_bytes()
    textures = path.with_suffix('.tex').read_bytes()
    if struct.unpack_from('<I', scene, 20)[0] != 36 or (
            512 + 1152 * struct.unpack_from('<I', scene, 40)[0] != len(scene)):
        raise ValueError('Expected a complete v36 scene')
    width, height = struct.unpack_from('<II', scene, 60)
    materials, jobs, payload = {}, [], bytearray()
    for o in range(512, len(scene), 1152):
        if struct.unpack_from('<I', scene, o+416)[0] != 0x20104:
            continue
        mid, tex = struct.unpack_from('<QH', scene, o+704)
        if tex not in materials:
            materials[tex] = material(textures, tex)
        if not materials[tex]:
            continue
        first, size, base = struct.unpack_from('<IIi', scene, o+680)
        assert 1 <= mid <= 4096 and not first and not base
        entry = struct.unpack_from('<16I', geo, 16 + 64 * (mid - 1))
        ready, mesh, stride, vb, ib, wide, pos, _, _, _, vo, io, *_ = entry
        assert (ready, mesh, stride, pos) == (2, mid, 72, 0)
        assert vb % stride == 0 and ib == size * (4 if wide else 2)
        points = np.frombuffer(geo, '<f', vb//4, 262160+vo).reshape(-1, 18)[:, :3]
        ids = np.frombuffer(geo, '<u4' if wide else '<u2', size, 262160+io)
        assert ids.max() < len(points) < 65536
        payload.extend(struct.pack('<II', len(points), len(ids)))
        payload.extend(points.tobytes())
        payload.extend(ids.astype('<u2').tobytes())
        jobs.append((mid, materials[tex], o, points[ids]))
    if not jobs:
        raise ValueError('No merged crystal geometry in ' + str(path))
    lines = subprocess.run([runner, '--probe'], input=payload, stdout=subprocess.PIPE,
                           check=True).stdout.splitlines()
    assert len(lines) == len(jobs)
    total = 0
    for (mid, color, o, points), line in zip(jobs, lines):
        fields = np.fromstring(line, sep=' ')
        centers = fields[1:].reshape(-1, 4)
        total += len(centers)
        radius = centers[:, 3]
        assert 0 < len(centers) == fields[0] and np.all(radius > 0)
        relative = np.linalg.norm(centers[:, None, :3] - points, axis=2) / radius[:, None]
        # Each source touches its own cluster. All referenced points must be
        # near some source, even when the batch spans an entire cave.
        assert relative.min(1).max() < 1 and relative.min(0).max() < 1.6
        if np.ptp(points, axis=0).max() > 150:
            assert len(centers) > 1 and radius.max() < 50
        clip = np.frombuffer(scene, '<f', 16, o+784).reshape(4, 4)
        q = np.column_stack((centers[:, :3], np.ones(len(centers)))) @ clip
        q = q[(q[:, 3] > 0) & (np.abs(q[:, :2]) < q[:, 3:4]).all(1)]
        pixels = (q[:, :2] / q[:, 3:4] * [.5, -.5] + .5) * [width, height]
        print(path.stem, color, 'mesh', mid, 'centers', len(centers),
              'projected (before depth test)', pixels.round().astype(int).tolist())
    print(path.stem, 'merged draws', len(jobs), 'centers', total)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('runner', type=Path)
    parser.add_argument('snapshots', type=Path, nargs='+')
    args = parser.parse_args()
    for snapshot in args.snapshots:
        check(snapshot, args.runner.resolve())
