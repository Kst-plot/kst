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

    def test_every_example_is_tested(self):
        tested = {"first_plot.py", "data_file.py", "live_sine.py", "batch_save.py", "image_viewer.py",
                  "batch_export.py", "fit_gaussian.py"}
        present = {f for f in os.listdir(EXAMPLES) if f.endswith(".py")}
        self.assertEqual(present, tested)


if __name__ == "__main__":
    unittest.main()
