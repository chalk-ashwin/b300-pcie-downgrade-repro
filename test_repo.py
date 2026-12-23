import csv
import subprocess as sp
import sys
import tempfile
import unittest
import runpy
from pathlib import Path
from unittest.mock import patch

BASE = Path(__file__).resolve().parent
device = "0000:dd:00.0"


class TestRepo(unittest.TestCase):
    def run_py(self, *args):
        return sp.run(
            [sys.executable, "-I", "-S", *args],
            cwd=BASE,
            text=True,
            capture_output=True,
            check=True,
        ).stdout

    def test_recorded_traces(self):
        for case, rc in [("A", 1), ("B", 0)]:
            r = sp.run(
                ["./repro", "--replay", f"examples/vfio-{case}"],
                cwd=BASE,
                capture_output=True,
                text=True,
            )
            self.assertEqual(r.returncode, rc, r.stdout + r.stderr)
            self.assertEqual(r.stdout.splitlines()[-1], "RED" if rc else "GREEN")

    def test_delayed_drop(self):
        evaluate = runpy.run_path(str(BASE / "verdict.py"))["evaluate"]
        samples = [
            (i, ("64.0" if i < 16 else "2.5") + " GT/s PCIe x16")
            for i in range(-75, 70)
        ]
        self.assertEqual(evaluate(samples, [0], -70, 0)[0], "RED")
        for rows in (
            samples[:-20],
            samples[:90] + samples[96:],
            samples + [(70, "64.0 GT/s PCIe x16")],
        ):
            self.assertEqual(evaluate(rows, [0], -70, 0)[0], "INCONCLUSIVE")

    def test_host_probe(self):
        import shutil

        if not shutil.which("gcc") or not Path("/usr/include/linux/iommufd.h").exists():
            self.skipTest("gcc and Linux UAPI headers needed for mocked C probe")
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "test"
            sp.run(
                [
                    "gcc",
                    "-Wall",
                    "-Wextra",
                    "-Werror",
                    "-O2",
                    "vfio/test.c",
                    "-o",
                    binary,
                    "-Wl,--wrap=open,--wrap=close,--wrap=ioctl,--wrap=sleep",
                ],
                check=True,
                cwd=BASE,
            )
            result = sp.run(
                [binary], capture_output=True, text=True, timeout=5, check=True
            )
            self.assertIn("Offline session tests passed", result.stdout)

    def test_readiness_check_stops_before_trial(self):
        from unittest.mock import Mock
        from contextlib import redirect_stdout
        from io import StringIO

        probe = runpy.run_path(str(BASE / "repro"))
        target = Path(device)
        idle = Mock()
        trial = Mock()
        output = StringIO()
        with (
            redirect_stdout(output),
            patch.object(sys, "argv", ["repro", "--check"]),
            patch("os.geteuid", return_value=0),
            patch("os.umask"),
            patch("fcntl.flock"),
            patch("os.open", return_value=42),
            patch("subprocess.run") as run,
            patch.dict(
                probe["main"].__globals__,
                {"discover": lambda: [target], "idle": idle, "trial": trial},
            ),
        ):
            self.assertIsNone(probe["main"]())
        idle.assert_called_once_with([target])
        trial.assert_not_called()
        run.assert_called_once()
        self.assertIn("-fsyntax-only", run.call_args.args[0])
        self.assertIn("READY " + device, output.getvalue())

    def test_host_probe_no_match(self):
        probe = runpy.run_path(str(BASE / "repro"))
        with (
            patch.object(sys, "argv", ["repro", "--gpu", "no-such-device"]),
            patch("os.geteuid", return_value=0),
            patch("os.umask"),
            patch("fcntl.flock"),
            patch("os.open", return_value=42),
            patch.dict(probe["main"].__globals__, {"discover": lambda: []}),
        ):
            with self.assertRaisesRegex(RuntimeError, "no matching"):
                probe["main"]()

    def test_no_false_pass(self):
        evaluate = runpy.run_path(str(BASE / "verdict.py"))["evaluate"]
        rows = [(i, "64.0 GT/s PCIe x16") for i in range(-20, 70)]
        for samples, events in [
            (rows, []),
            (rows, [0, 1]),
            (rows[:-10], [0]),
            (rows[:30] + rows[40:], [0]),
            (rows + [(70, "2.5 GT/s PCIe x16")], [0]),
        ]:
            self.assertEqual(evaluate(samples, events, -18, 0)[0], "INCONCLUSIVE")

    def test_sampler(self):
        with tempfile.TemporaryDirectory() as d:
            p = Path(d) / device
            p.mkdir()
            (p / "current_link_speed").write_text("64.0 GT/s PCIe")
            rows = list(
                csv.DictReader(
                    self.run_py(
                        "capture/links.py", "--root", d, "--seconds", "0.1", device
                    ).splitlines()
                )
            )
            self.assertEqual(rows[0]["speed"], "64.0 GT/s PCIe")


if __name__ == "__main__":
    unittest.main()
