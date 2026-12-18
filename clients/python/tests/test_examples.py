"""Runs the scripts in examples/ against a headless kst, so they stay working.

The examples connect with ``connect(start=True)``; $KST_SESSION points them
at a private headless kst started here, so no window opens.
"""

from __future__ import annotations

import os
import shutil
import subprocess
import sys
import tempfile
import time
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, "..", "src")
EXAMPLES = os.path.join(HERE, "..", "examples")
sys.path.insert(0, SRC)

import pykst  # noqa: E402

KST = os.environ.get("KST_BINARY") or shutil.which("kst")


@unittest.skipUnless(KST, "no kst binary (set KST_BINARY)")
class TestExamples(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        cls.dir = tempfile.mkdtemp(prefix="pykst-examples-")
        cls.k = pykst.start(kst=KST, headless=True, keep=False)

    @classmethod
    def tearDownClass(cls):
        cls.k.close()
        shutil.rmtree(cls.dir, ignore_errors=True)

    def run_example(self, name, *args):
        env = dict(os.environ, KST_SESSION=self.k.socket, KST_BINARY=KST,
                   PYTHONPATH=os.pathsep.join(filter(None, [SRC, os.environ.get("PYTHONPATH")])))
        result = subprocess.run([sys.executable, os.path.join(EXAMPLES, name), *args],
                                cwd=self.dir, env=env, capture_output=True, text=True, timeout=120)
        self.assertEqual(result.returncode, 0, f"{name} failed:\n{result.stdout}\n{result.stderr}")
        return result.stdout

    def test_first_plot(self):
        self.assertIn("1000 samples", self.run_example("first_plot.py"))

    def test_data_file(self):
        self.assertIn("10000 samples", self.run_example("data_file.py"))

    def test_live_sine(self):
        out = self.run_example("live_sine.py", "3")
        self.assertIn("wrote", out)

    def test_simulation(self):
        out = self.run_example("simulation.py", "2")
        self.assertIn("sent 2000 frames; kst has 2000", out)
        self.assertIn("show the last 2000 samples", out)

    def test_alert(self):
        out = self.run_example("alert.py", "6")
        self.assertIn("1 alarm(s)", out)
        self.assertEqual(self.k.objects(name="alert: last 5 s"), [])   # temporary: gone with the script

    def test_batch_save(self):
        out = self.run_example("batch_save.py", "damped.kst")
        self.assertTrue(os.path.getsize(os.path.join(self.dir, "damped.kst")) > 0, out)

    def test_image_viewer(self):
        # The test's private kst, not a kept window named "imgview" left behind.
        out = self.run_example("image_viewer.py", "5", self.k.socket)
        self.assertIn("showed 5 images of 500x400; view (10.0, 40.0) by (0.0, 30.0)", out)

    def test_batch_export(self):
        out = self.run_example("batch_export.py", self.dir)
        self.assertIn("report.pdf, report_Thermal.png, report_Power.png", out)
        for name in ("report.pdf", "report_Thermal.png", "report_Power.png"):
            self.assertGreater(os.path.getsize(os.path.join(self.dir, name)), 1000)
        self.assertIn("bytes of png", out)

    def test_fit_gaussian(self):
        out = self.run_example("fit_gaussian.py")
        values = dict(line.split(" = ") for line in out.splitlines() if " = " in line)
        self.assertAlmostEqual(float(values["x_o".rjust(8)]), 0.7, delta=0.05)
        self.assertAlmostEqual(float(values["A".rjust(8)]), 3.0, delta=0.1)
        self.assertIn("reduced chi^2", out)

    def test_boxcar_filter(self):
        out = self.run_example("boxcar_filter.py")
        lines = [line for line in out.splitlines() if "rms error" in line]
        self.assertEqual(len(lines), 2, out)
        self.assertTrue(lines[0].startswith("25 samples, 2 stages"), out)
        self.assertTrue(lines[1].startswith("50 samples, 2 stages"), out)
        for line in lines:   # the filter removes most of the noise
            rms, noise = (float(x) for x in line.replace(")", "").split()[-3::2])
            self.assertLess(rms, noise / 2, line)

    def test_battery_session(self):
        # Use case iii: a session that starts its own script.
        session_dir = os.path.join(self.dir, "battery")
        out = self.run_example("battery_session.py", session_dir)
        session = os.path.join(session_dir, "battery.kst")
        self.assertIn("wrote " + session, out)
        env = dict(os.environ, PYTHONPATH=os.pathsep.join(filter(None, [SRC, os.environ.get("PYTHONPATH")])))
        old = os.environ.copy()
        os.environ.update(env)   # kst passes its environment on to the script
        try:
            k = pykst.start(kst=KST, headless=True, keep=False, run_session_scripts=True, args=[session])
        finally:
            os.environ.clear()
            os.environ.update(old)
        try:
            deadline = time.monotonic() + 30
            while not k.objects(name="alert: last 5 s") and time.monotonic() < deadline:
                time.sleep(0.1)
            self.assertTrue(k.objects(name="alert: last 5 s"), k.session_scripts())
            script = k.session_scripts()[0]
            self.assertEqual((script["command"], script["state"]), ("python3 battery_alert.py", "running"))
            pid = script["pid"]
            # The battery writes: kst reads more data.
            length = k.objects(name="battery time")[0].length
            deadline = time.monotonic() + 10
            while k.objects(name="battery time")[0].length <= length + 5 and time.monotonic() < deadline:
                time.sleep(0.1)
            self.assertGreater(k.objects(name="battery time")[0].length, length + 5)
        finally:
            k.close()
        # kst stopped the script when it ended.
        deadline = time.monotonic() + 10
        while time.monotonic() < deadline:
            try:
                os.kill(pid, 0)
            except ProcessLookupError:
                break
            time.sleep(0.1)
        with self.assertRaises(ProcessLookupError):
            os.kill(pid, 0)

    def test_pyplot_demo(self):
        png = os.path.join(self.dir, "pyplot_demo.png")
        out = self.run_example("pyplot_demo.py", png)
        self.assertIn("saved " + png, out)
        self.assertGreater(os.path.getsize(png), 10000)
        self.assertIn("image plot", out)

    def test_every_example_is_tested(self):
        tested = {"first_plot.py", "data_file.py", "live_sine.py", "batch_save.py", "image_viewer.py",
                  "batch_export.py", "fit_gaussian.py", "battery_session.py", "battery_alert.py",
                  "boxcar_filter.py", "alert.py", "simulation.py", "pyplot_demo.py"}
        present = {f for f in os.listdir(EXAMPLES) if f.endswith(".py")}
        self.assertEqual(present, tested)


if __name__ == "__main__":
    unittest.main()
