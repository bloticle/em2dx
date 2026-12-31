"""Check matched game and helper frame traces from the 1440p two-part motion run."""
import argparse
import csv
import math
from pathlib import Path
from statistics import mean


def read_pair(folder, name, spans=None, require_shared=False):
    def load(suffix):
        with (folder / (name + suffix)).open(encoding="utf-8-sig", newline="") as f:
            return list(csv.DictReader(f))

    game, helper = load(".csv"), load("-h.csv")
    if len(game) != 1200 or len(helper) != 1200:
        raise ValueError(f"{name} incomplete capture")
    first = int(game[0]["frame"])
    times = []
    dense = 0
    for i, (a, b) in enumerate(zip(game, helper)):
        if int(a["frame"]) != first+i or int(b["frame"]) != first+i:
            raise ValueError(f"{name} mismatched frame at {i}")
        if int(a["lit"]) != 1 or int(a["miss"]) != 0:
            raise ValueError(f"{name} lost enhanced rendering at {i}")
        if require_shared and b.get("shared") != "1":
            raise ValueError(f"{name} lost GPU sharing at frame {first+i}")
        dt = float(a["dt"])
        if not math.isfinite(dt) or dt <= 0:
            raise ValueError(f"{name} invalid interval at {i}")
        times.append(dt)
        dense += int(b["draws"]) > 310
        if spans is not None:
            # The game and helper execute concurrently. Keep GPU activity
            # separate from CPU spans, including time waiting on the fence.
            gpu = sum(float(b[k]) for k in ("prepare", "shadow", "surface",
                                           "bloom", "composite", "copy"))
            spans.append((dt, name, first+i, float(a["firstDip"]),
                          float(a["engineMesh"]), float(a["bridge"]),
                          float(a["prepareFence"]), gpu))
    # This route's busy turn submits about 350 scene commands. Require
    # at least one full tail's worth per run. Never filter individual times.
    if dense < math.ceil(len(times)/100):
        raise ValueError(f"{name} missed dense turn ({dense} frames above 310 draws)")
    return times


def measure(folder, scene, tags, timings=False, absolute=False):
    spans = [] if timings else None
    times = sorted(t for tag in tags for t in read_pair(folder, scene + "-" + tag, spans, absolute))
    worst = times[-math.ceil(len(times)/100):]
    low = 1000 / mean(worst)
    print(f"{scene} {','.join(tags)}   {1000/mean(times):.2f} FPS   "
          f"{low:.2f} low   {mean(worst):.3f} ms slowest 1%   "
          f"{times[-1]:.2f} ms worst   {sum(x > 20 for x in times)} over 20 ms")
    if spans:
        tail = sorted(spans, reverse=True)[:len(worst)]
        labels = ("first draw", "native mesh setup", "draw hook", "fence within hook", "helper GPU")
        print("  Slowest 1% in ms (spans overlap)  " + "  ".join(
            f"{label} {mean(row[i] for row in tail):.2f}" for i, label in enumerate(labels, 3)))
        print(f"  Worst interval in {tail[0][1]} at frame {tail[0][2]}")
    if absolute:
        return 1000 / mean(times) >= 120 and low >= 90
    return low


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--baseline", nargs="+")
    mode.add_argument("--absolute", action="store_true",
                      help="require continuous GPU sharing, 120 FPS average and 90 FPS 1%% low")
    parser.add_argument("--candidate", nargs="+", required=True)
    parser.add_argument("--timings", action="store_true", help="report overlapping spans in the same slowest frames")
    args = parser.parse_args()
    tags = (args.baseline or []) + args.candidate
    if len(set(t.casefold() for t in tags)) != len(tags):
        parser.error("supply distinct runs")
    if args.absolute and len(args.candidate) < 2:
        parser.error("supply at least two complete runs")
    if args.baseline and (len(args.baseline) != len(args.candidate) or len(args.baseline) < 2):
        parser.error("supply equal groups of at least two runs")
    passed = True
    for scene in ("cross", "fight"):
        try:
            if args.absolute:
                passed &= measure(args.folder, scene, args.candidate, args.timings, True)
                continue
            before = measure(args.folder, scene, args.baseline, args.timings)
            after = measure(args.folder, scene, args.candidate, args.timings)
        except ValueError as error:
            parser.error(str(error))
        print(f"1% low gain {after-before:+.2f} FPS   goal {before+30:.2f} FPS")
        passed &= after >= before + 30
    return 0 if passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
