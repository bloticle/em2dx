"""Regression checks for capture attribution and the isolated x86 replay."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from ground_report import role_times
from ground_bias_report import candidates, replay


def row(frame, player=2, ai=1, **overrides):
    fields = dict(frame=frame, player=player, ai=ai, dt=1/120, before=0, after=0, wantJump=0,
                  support=2, nx=0, ny=1, nz=0, excess=.02, axisLR=1, axisUD=0,
                  x=frame/120, y=0, z=0, surfaceX=1, surfaceY=0, surfaceZ=0,
                  outX=1, out=-9.8/120, outZ=0)
    fields.update(overrides)
    return fields


class GroundReport(unittest.TestCase):
    def test_roles(self):
        for player, ai, role in [(1, 0, "mickey"), (2, 1, "oswald_ai"), (2, 0, "oswald_player")]:
            times = role_times([row(0, player, ai), row(1, player, ai)])
            self.assertAlmostEqual(times[role + "_ground_s"], 1/120)
            self.assertAlmostEqual(times[role + "_driven_slow_s"], 1/120)
            self.assertAlmostEqual(times[role + "_relative_xz"], 0)

    def test_discontinuities(self):
        for second in (row(1, 1, 0), row(1, 2, 0), row(1, 0, 0), row(4), row(1, x=19), row(1, after=1)):
            self.assertFalse(role_times([row(0), second]))
        self.assertFalse(role_times([{}, {}]))

    def test_support(self):
        for change in [dict(excess=0), dict(wantJump=1), dict(ny=.5), dict(after=1),
                       dict(support=1), dict(gx=0, gy=1, gz=0)]:
            self.assertFalse(list(candidates([row(0, **change)])))

    def test_projection(self):
        exe = Path(__file__).resolve().parents[1]/"build-x86/tests/Release/em2dx_ground_test.exe"
        if not exe.exists():
            self.skipTest("x86 executable required")
        rows = [row(0), row(1, gx=0, gy=-8, gz=0, out=-8/30),
                row(2, dt=1/30, out=-9.8/30), row(3, out=2)]
        self.assertEqual(replay(exe, rows),
                         "samples=4 native_only=1 corrected_only=1 indistinguishable=1 other=1")


if __name__ == "__main__":
    unittest.main()
