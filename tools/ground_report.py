"""Measure ground contact from EM2DX controller captures. No input is injected.

Run after recording an eight-second walk with em2dx_jump.flag. Supply one
controller CSV per route. IDs change when DEM2 restarts, so use --owner only
for a known context in the same session. A controller ID alone cannot name an AI.
"""
import argparse
import csv
import math
from collections import defaultdict
from pathlib import Path


def load(path):
    with path.open(newline="") as source:
        rows = list(csv.DictReader(source))
    if not 0 < len(rows) < 32768:
        raise ValueError(f"{path} empty or possibly truncated")
    owners = defaultdict(list)
    for row in rows:
        values = {k: float(v) for k, v in row.items() if k != "owner"}
        if not all(math.isfinite(v) for v in values.values()) or values["dt"] <= 0:
            raise ValueError(f"{path} invalid sample in frame {row['frame']}")
        if values["support"] not in (0, 1, 2):
            raise ValueError(f"{path} invalid support in frame {row['frame']}")
        owners[row["owner"].upper()].append(values)
    return owners


def measure(rows):
    # Consecutive samples belonging to the same controller, regardless of
    # render rate. Never integrate across missing frames or a jump transition.
    total = sum(s["dt"] for s in rows)
    details = "surfaceY" in rows[0]
    walking = sliding = free = gaps = losses = 0
    discontinuities = 0
    largest_residual = continuous_step = continuous_distance = 0.
    worst_frame = None
    horizontal = 'outX' in rows[0] and 'outZ' in rows[0]
    travelled = rise = largest = max_error = moving = slope = separation = drive = 0.
    for a, b in zip(rows, rows[1:]):
        if b["frame"] - a["frame"] not in (0, 1):
            gaps += 1
            continue
        if a["before"] != 0 or a["after"] == 1 or a.get("wantJump"):
            continue
        if a["support"] == 2 and b["support"] == 0 and b["after"] != 1 and not b.get("wantJump"):
            losses += 1
        if a["support"] == 0:
            free += a["dt"]
            continue
        if a["support"] == 1:
            sliding += a["dt"]
            continue
        if a["after"] != 0 or b["before"] != 0:
            continue
        walking += a["dt"]
        dx, dy, dz = (b[k] - a[k] for k in "xyz")
        # Keep raw totals. A warp can dominate a whole stair route, so
        # also report the largest displacement unexplained by this step.
        if horizontal:
            residual = math.hypot(dx-a['outX']*a['dt'], dy-a['out']*a['dt'], dz-a['outZ']*a['dt'])
            if residual > largest_residual:
                largest_residual, worst_frame = residual, int(a['frame'])
            if residual > 1.:
                discontinuities += 1
            else:
                continuous_distance += math.hypot(dx, dz)
                continuous_step = max(continuous_step, abs(dy))
        travelled += math.hypot(dx, dz)
        rise += dy
        largest = max(largest, abs(dy))
        max_error = max(max_error, abs(dy - a["out"] * a["dt"]))
        if details:
            if math.hypot(a["axisLR"], a["axisUD"]) > .01:
                drive += a["dt"]
            if math.hypot(a["surfaceX"], a["surfaceY"], a["surfaceZ"]) > .001:
                moving += a["dt"]
            slope = max(slope, math.degrees(math.atan2(math.hypot(a["nx"], a["nz"]), a["ny"])))
            separation = max(separation, a["excess"])
    return dict(hz=len(rows)/total, elapsed_s=total, ground_s=walking, slide_s=sliding,
                unsupported_ground_s=free, losses=losses, missing_spans=gaps, xz_path=travelled,
                rise=rise, max_step_y=largest, max_y_residual=max_error,
                residual_gt_1=discontinuities if horizontal else None, worst_frame=worst_frame,
                worst_residual=largest_residual if horizontal else None,
                xz_under_1=continuous_distance if horizontal else None,
                max_step_y_under_1=continuous_step if horizontal else None,
                input_s=drive if details else None, moving_support_s=moving if details else None,
                max_slope_deg=slope if details else None, max_excess=separation if details else None)


def role_times(rows):
    """Summarize direct identity matches only. A context can change hands."""
    times = defaultdict(float)
    for a, b in zip(rows, rows[1:]):
        player = a.get("player", 0)
        if not player or (b.get("player"), b.get("ai")) != (player, a["ai"]):
            continue
        if a["before"] or a["after"] or b["before"] or b["after"]:
            continue
        if b["frame"] - a["frame"] not in (0, 1) or a["support"] != 2:
            continue
        role = {(1, 0): "mickey", (2, 0): "oswald_player", (2, 1): "oswald_ai"}[player, a["ai"]]
        delta = [b[k] - a[k] for k in "xyz"]
        dt = a["dt"]
        if math.hypot(*(d - dt*a[k] for d, k in zip(delta, ("outX", "out", "outZ")))) > 1:
            continue
        times[role + "_ground_s"] += dt
        # Relative to support, so a stationary platform rider isn't walking.
        distance = math.hypot(delta[0] - dt*a["surfaceX"], delta[2] - dt*a["surfaceZ"])
        times[role + "_relative_xz"] += distance
        if math.hypot(a["axisLR"], a["axisUD"]) > .1 and distance < .05*dt:
            times[role + "_driven_slow_s"] += dt
    return times


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("inputs", nargs="+", type=Path)
    parser.add_argument("--owner", help="Only report this hex controller address")
    args = parser.parse_args()
    for path in args.inputs:
        groups = load(path)
        if args.owner:
            groups = {args.owner.upper(): groups[args.owner.upper()]}
        print(path)
        for owner, rows in groups.items():
            start = ",".join(f"{rows[0][k]:.3f}" for k in "xyz")
            metrics = measure(rows)
            metrics.update(role_times(rows))
            if 'rampAdjusted' in rows[0]:
                adjusted = [r for r in rows if r['rampAdjusted']]
                if any(r['support'] != 2 or r['before'] != 0 for r in adjusted):
                    raise ValueError('ground ramp outside supported movement')
                metrics['ramp_updates'] = len(adjusted)
                metrics['ramp_s'] = sum(r['dt'] for r in adjusted)
            print(f"{owner} start=({start})", " ".join(
                f"{k}={v:.5g}" for k, v in metrics.items() if v is not None))


if __name__ == "__main__":
    main()
