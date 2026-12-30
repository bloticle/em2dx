"""Replay only the ground normal term through the built x86 hook.

This is a single-step calculation. No position, collision, or AI simulation.
Older captures have no gravity vector. Report the -9.8 Y assumption explicitly.
"""
import argparse
import math
import subprocess
from pathlib import Path

from ground_report import load


def candidates(rows):
    for row in rows:
        if (row["before"] or row["after"] or row["wantJump"] or row["support"] != 2
                or row["excess"] <= .0001 or row["ny"] <= .6):
            continue
        n = [row["n" + a] for a in "xyz"]
        if abs(math.hypot(*n) - 1) > .001:
            continue
        gravity = [row["g" + a] for a in "xyz"] if "gy" in row else [0, -9.8, 0]
        projected = sum(g * v for g, v in zip(gravity, n))
        if projected >= 0:
            continue
        output = sum((row[k] - row["surface" + a]) * v
                     for k, a, v in zip(("outX", "out", "outZ"), "XYZ", n))
        yield row["dt"], projected, output, row["ny"]


def replay(exe, rows):
    data = list(candidates(rows))
    if not data:
        return
    result = subprocess.run([str(exe.resolve()), "--samples"], check=True,
                            input="".join(f"2 {g:.9g} {dt:.9g}\n" for dt, g, _, _ in data),
                            text=True, capture_output=True)
    old = corrected = both = neither = 0
    for (dt, g, output, ny), value in zip(data, result.stdout.splitlines(), strict=True):
        new = float(value)
        old_value = g * dt
        expected = g / 30 if .001 <= dt < 1/30 else old_value
        if not math.isclose(new, expected, rel_tol=2e-6, abs_tol=1e-7):
            raise ValueError(f"hook mismatch at {dt=} {g=} {new=} {expected=}")
        # Use the same tolerance for the two hypotheses, including 30 Hz ties.
        tolerance = .01 * dt * ny
        stock_match = abs(output - old_value) < tolerance
        new_match = abs(output - new) < tolerance
        old += stock_match and not new_match
        corrected += new_match and not stock_match
        both += stock_match and new_match
        neither += not (stock_match or new_match)
    return (f"samples={len(data)} native_only={old} corrected_only={corrected} "
            f"indistinguishable={both} other={neither}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("inputs", type=Path, nargs="+")
    parser.add_argument("--exe", type=Path, default=Path("build-x86/tests/Release/em2dx_ground_test.exe"))
    args = parser.parse_args()
    for path in args.inputs:
        owners = load(path)
        first = next(iter(owners.values()))[0]
        print(path, "recorded gravity" if "gy" in first else "assuming gravity (0, -9.8, 0)")
        if not {"nx", "excess", "outX"}.issubset(first):
            print("No support vectors in this capture")
            continue
        for owner, rows in owners.items():
            line = replay(args.exe, rows)
            if line:
                print(owner, line)


if __name__ == "__main__":
    main()
