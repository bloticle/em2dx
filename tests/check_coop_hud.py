"""Run python tests/check_coop_hud.py path/to/converted/UIhud.pak."""
from pathlib import Path
import argparse
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from coop_hud_x360 import pack_assets, shape_bitmaps, tags, u16


def check(path):
    assets = pack_assets(path.read_bytes(), '<')
    movie = assets['hud.gfx']
    names = {}
    shapes = {}
    for t, _, start, end in tags(movie, 21):
        if t == 1009:
            count = movie[start+10]
            names[u16(movie, start)] = movie[start+11:start+11+count].decode('ascii')
        elif t in (2, 22, 32) and u16(movie, start) >= 512:
            shapes[u16(movie, start)-512] = t, movie[start:end]

    # The first table of Xbox shape 253 contains the backdrop. A second
    # table in the same shape owns the boomerang. Its *source* ID of 8
    # also happens to be a valid PC asset, so checking for dangling IDs
    # alone would miss the permanent pause badge.
    assert names[8] == 'player_pause'
    assert names[520] == 'oswald_boomerang'
    kind, status = shapes[253]
    assert kind == 22
    assert list(shape_bitmaps(kind, status)) == [22, 65]
    assert u16(status, 65) == 520
    expected = {
        253: ['meters_background', 'oswald_boomerang'],
        254: ['oswald_bust'],
        335: ['reticle_corner'],
        337: ['oswald_reticle'],
        338: ['oswald_reticle_quest'],
        342: ['reticle_square'],
        344: ['reticle_bracket'],
        356: ['no_oswald'],
        365: ['cursor_generic_oswald'],
    }
    resolved = {}
    for idx, (kind, shape) in shapes.items():
        images = [names[u16(shape, i)] for i in shape_bitmaps(kind, shape)]
        if images:
            resolved[idx] = images
            for name in images:
                assert name+'_tex.nif' in assets, name
    assert resolved == expected, resolved
    print(f'Passed {len(shapes)} shapes, {sum(map(len, resolved.values()))} bitmap bindings')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('pack', type=Path)
    check(parser.parse_args().pack)
