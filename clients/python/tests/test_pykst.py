"""pykst against a headless kst (devel-docs/ipc_protocol.md).

Needs a kst binary: $KST_BINARY, else ``kst`` on the PATH; skipped without one.
Run from clients/python:  python3 -m unittest discover -s tests
"""

from __future__ import annotations

import math
import os
import shutil
import sys
import tempfile
import threading
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src"))

import pykst  # noqa: E402
from pykst import errors  # noqa: E402

KST = os.environ.get("KST_BINARY") or shutil.which("kst")


def write_data(directory: str, rows: int = 100) -> str:
    path = os.path.join(directory, "data.dat")
    with open(path, "w") as f:
        for i in range(1, rows + 1):
            f.write(f"{i} {i * i}\n")
    return path


@unittest.skipUnless(KST, "no kst binary (set KST_BINARY)")
class TestPykst(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        cls.dir = tempfile.mkdtemp(prefix="pykst-test-")
        cls.data = write_data(cls.dir)
        cls.k = pykst.start(kst=KST, headless=True, keep=False)

    @classmethod
    def tearDownClass(cls):
        cls.k.close()
        shutil.rmtree(cls.dir, ignore_errors=True)

    def setUp(self):
        self.k.clear()

    # ---- connection

    def test_hello(self):
        self.assertEqual(self.k.protocol_version, "0.1")
        self.assertTrue(self.k.kst_version)
        info = self.k.session_info()
        self.assertTrue(info["private"])
        self.assertTrue(info["headless"])
        self.assertEqual(info["socket"], self.k.socket)

    def test_private_session_is_not_listed(self):
        self.assertNotIn(self.k.socket, [s.socket for s in pykst.sessions()])

    # ---- objects

    def test_data_vectors_and_curve(self):
        k = self.k
        ds = k.data_source(file=self.data)
        self.assertIsInstance(ds, pykst.DataSource)
        self.assertEqual(ds.fields[:2], ["INDEX", "Column 1"])
        x = k.data_vector(data_source=ds, field="Column 1")
        y = k.data_vector(data_source=ds, field="Column 2", name="squares")
        k.wait_for_data()
        self.assertEqual(y.length, 100)
        self.assertEqual(y.max, 10000.0)
        self.assertEqual(y.name, "squares")
        self.assertEqual(y.data_source, ds)
        y.num_frames = 10
        k.wait_for_data()
        self.assertEqual(y.length, 10)
        c = k.curve(x=x, y=y, color="red", line_width=2)
        self.assertEqual(c.color, "#ff0000")
        self.assertEqual(c.x, x)
        self.assertIsNone(c.y_error)
        c.y_error = y
        self.assertEqual(c.y_error, y)
        c.y_error = None
        self.assertIsNone(c.y_error)
        self.assertEqual(k[c.handle], c)
        self.assertIsInstance(k[c.handle], pykst.Curve)

    def test_existing_data_source_is_reused(self):
        a = self.k.data_source(file=self.data)
        b = self.k.data_source(file=self.data)
        self.assertEqual(a, b)

    def test_relative_paths_are_the_scripts(self):
        cwd = os.getcwd()
        os.chdir(self.dir)
        try:
            ds = self.k.data_source(file="data.dat")
        finally:
            os.chdir(cwd)
        self.assertEqual(ds.file, self.data)

    def test_floats(self):
        s = self.k.scalar(value=math.nan)
        self.assertTrue(math.isnan(s.value))
        s.value = math.inf
        self.assertEqual(s.value, math.inf)
        s.value = 2.5
        self.assertEqual(s.value, 2.5)
        self.assertTrue(s.editable)

    def test_keyword_property_names(self):
        g = self.k.generated_vector(from_=-1, to=1, num_samples=5)
        self.assertEqual(g.from_, -1.0)
        g.from_ = -2
        self.assertEqual(g.get("from", "to"), {"from": -2.0, "to": 1.0})

    def test_data_objects(self):
        k = self.k
        x = k.generated_vector(from_=0, to=1, num_samples=11)
        e = k.equation(equation="x^2", x=x)
        k.wait_for_data()
        self.assertEqual(e.x, x)
        self.assertEqual(e.y_out.max, 1.0)
        self.assertEqual(set(e.outputs), {"XO", "O"})
        h = k.histogram(vector=e.y_out, num_bins=5)
        self.assertEqual(h.num_bins, 5)
        sp = k.spectrum(vector=x, sample_rate=10)
        self.assertEqual(sp.sample_rate, 10.0)
        self.assertIsInstance(sp.spectrum, pykst.Vector)

    def test_plots(self):
        k = self.k
        x = k.generated_vector()
        c = k.curve(x=x, y=x)
        p = k.plot(title="T")
        p.add(object=c)
        self.assertEqual(p.relations, [c])
        p.y_log = True
        p.y_range = (0.001, 10)
        self.assertEqual(p.y_zoom_mode, "fixed")
        self.assertEqual(p.y_range, (0.001, 10.0))
        p.auto_zoom()
        p.remove(object=c)
        self.assertEqual(p.relations, [])
        placed = k.plot(pos=(0.25, 0.75), size=(0.5, 0.5))
        self.assertAlmostEqual(placed.size[0], 0.5, places=3)
        self.assertAlmostEqual(placed.pos[1], 0.75, places=2)
        self.assertEqual({o.handle for o in k.objects("plot")}, {p.handle, placed.handle})

    def test_lookup_and_list(self):
        k = self.k
        v = k.generated_vector(name="ramp")
        self.assertEqual(k.objects(name="ramp"), [v])
        self.assertIn(v, k.objects("vector"))
        with self.assertRaises(errors.NoSuchObject):
            k["V999"]

    # ---- errors

    def test_errors(self):
        k = self.k
        ds = k.data_source(file=self.data)
        with self.assertRaises(errors.DataSourceError) as cm:
            k.data_vector(data_source=ds, field="nope")
        self.assertEqual(cm.exception.param, "field")
        with self.assertRaises(errors.InvalidParams):
            k.data_vector(data_source=ds, field="Column 1", start="zero")
        with self.assertRaises(errors.DataSourceError):
            k.data_source(file=os.path.join(self.dir, "missing.dat"))
        with self.assertRaises(errors.NoSuchType):
            k.create("vector")
        with self.assertRaises(errors.OperationFailed):
            k.equation(equation="sin((", x=k.generated_vector())
        x = k.generated_vector()
        c = k.curve(x=x, y=x)
        with self.assertRaises(errors.InUse) as cm:
            x.delete()
        self.assertEqual(cm.exception.used_by, [c.handle])
        self.assertEqual(set(x.delete(cascade=True)), {x.handle, c.handle})
        with self.assertRaises(errors.UnknownMethod):
            k.request("no.such.method")
        self.assertIsInstance(cm.exception, errors.KstError)

    def test_timeout_and_cancel(self):
        # A request that cannot finish in time is cancelled.
        with self.assertRaises(errors.Timeout):
            self.k.request("session.wait_for_data", timeout=0.0)
        # The connection is still fine afterwards.
        self.assertEqual(self.k.tabs()[0].index, 0)

    # ---- batches

    def test_batch(self):
        k = self.k
        with k.batch():
            x = k.generated_vector(from_=0, to=1, num_samples=11)
            e = k.equation(equation="x^2", x=x)
            p = k.plot()
            p.add(object=k.curve(x=x, y=x))
        self.assertTrue(x.handle.startswith("V"))
        self.assertTrue(e.handle.startswith("E"))
        self.assertEqual(len(p.relations), 1)

    def test_batch_errors(self):
        k = self.k
        with self.assertRaises(errors.NoSuchType) as cm:
            with k.batch():
                bad = k.create("no_such_type")
                k.curve(x=bad, y=bad)
        self.assertEqual([type(e) for e in cm.exception.errors], [errors.NoSuchType, errors.DependencyFailed])
        with self.assertRaises(errors.PykstError):
            with k.batch():
                v = k.generated_vector()
                v.length   # reading inside a batch

    # ---- session

    def test_session(self):
        k = self.k
        index = k.add_tab("R&D")
        self.assertEqual(k.current_tab, index)
        self.assertEqual(k.tabs()[index].name, "R&D")
        k.rename_tab(index, "two")
        k.cleanup_layout(columns=2)
        k.remove_tab(index)
        self.assertEqual(len(k.tabs()), index)
        k.session_name = "pykst test"
        self.assertEqual(k.session_name, "pykst test")
        k.paused = True
        self.assertTrue(k.paused)
        k.paused = False
        k.scalar(value=42, name="answer")
        file = os.path.join(self.dir, "s.kst")
        self.assertEqual(k.save(file), file)
        k.clear()
        self.assertEqual(k.objects(name="answer"), [])
        k.open(file)
        self.assertEqual(k.objects(name="answer")[0].value, 42.0)
        with self.assertRaises(errors.OperationFailed):
            k.open(os.path.join(self.dir, "missing.kst"))

    def test_describe(self):
        d = self.k.describe()
        self.assertEqual(d["protocol_version"], "0.1")
        for name in pykst.Client._classes:
            self.assertIn(name, d["types"])

    def test_several_clients(self):
        other = pykst.connect(path=self.k.socket)
        try:
            v = other.generated_vector(name="from other")
            self.assertEqual(self.k.objects(name="from other"), [self.k[v.handle]])
            results = []

            def work(client, n):
                for i in range(n):
                    results.append(client.scalar(value=i).handle)

            threads = [threading.Thread(target=work, args=(c, 20)) for c in (self.k, other, other)]
            for t in threads:
                t.start()
            for t in threads:
                t.join()
            self.assertEqual(len(set(results)), 60)
        finally:
            other.close()


@unittest.skipUnless(KST, "no kst binary (set KST_BINARY)")
class TestLifecycle(unittest.TestCase):

    def test_owned_session_exits_with_its_client(self):
        k = pykst.start(kst=KST, headless=True, keep=False)
        process = k._process.process
        k.close()
        self.assertIsNotNone(process.poll())
        self.assertEqual(process.returncode, 0)

    def test_quit_closes_the_connection(self):
        k = pykst.start(kst=KST, headless=True, keep=False)
        events = []
        k.add_event_handler(lambda method, params: events.append(method))
        k.quit()
        with self.assertRaises(errors.ConnectionClosed) as cm:
            k.tabs()
        self.assertEqual(cm.exception.reason, "quit")
        self.assertIn("session.closing", events)
        k.close()

    def test_startup_failure(self):
        with self.assertRaises(errors.StartupFailed):
            pykst.start(kst="/bin/false", headless=True, keep=False)

    def test_not_running(self):
        with self.assertRaises(errors.NotRunning):
            pykst.connect(path="/nonexistent/kst.sock")

    def test_discovery(self):
        # A listed session in a runtime directory of our own.
        runtime = tempfile.mkdtemp(prefix="pykst-runtime-")
        old = os.environ.get("XDG_RUNTIME_DIR"), os.environ.pop("KST_SESSION", None)
        os.environ["XDG_RUNTIME_DIR"] = runtime
        import subprocess
        process = subprocess.Popen([KST, "--headless", "--session-name", "listed"],
                                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        try:
            import time
            deadline = time.monotonic() + 30
            while not pykst.sessions() and time.monotonic() < deadline:
                time.sleep(0.1)
            found = pykst.sessions()
            self.assertEqual([s.name for s in found], ["listed"])
            self.assertEqual(found[0].pid, process.pid)
            with pykst.connect() as k:
                self.assertEqual(k.session_info()["pid"], process.pid)
            with pykst.connect("listed") as k:
                k.quit()
            process.wait(10)
            with self.assertRaises(errors.NotRunning):
                pykst.connect()
        finally:
            if process.poll() is None:
                process.kill()
            if old[0] is None:
                os.environ.pop("XDG_RUNTIME_DIR", None)
            else:
                os.environ["XDG_RUNTIME_DIR"] = old[0]
            if old[1] is not None:
                os.environ["KST_SESSION"] = old[1]
            shutil.rmtree(runtime, ignore_errors=True)

    def test_kept_session_outlives_its_client(self):
        runtime = tempfile.mkdtemp(prefix="pykst-runtime-")
        old = os.environ.get("XDG_RUNTIME_DIR"), os.environ.pop("KST_SESSION", None)
        os.environ["XDG_RUNTIME_DIR"] = runtime
        process = None
        try:
            k = pykst.start(kst=KST, headless=True, keep=True, name="kept")
            process = k._process.process
            self.assertFalse(k.session_info()["private"])
            k.scalar(value=7, name="seven")
            with self.assertRaises(errors.StartupFailed) as cm:
                pykst.start(kst=KST, headless=True, keep=True, name="kept")
            self.assertIn("already running", str(cm.exception))
            self.assertEqual(len(pykst.sessions()), 1)
            k.close()
            self.assertIsNone(process.poll())
            self.assertEqual([s.name for s in pykst.sessions()], ["kept"])
            with pykst.connect("kept") as k2:
                self.assertEqual(len(k2.objects(name="seven")), 1)
                k2.quit()
            process.wait(10)
            self.assertEqual(process.returncode, 0)
        finally:
            if process is not None and process.poll() is None:
                process.kill()
                process.wait()
            if old[0] is None:
                os.environ.pop("XDG_RUNTIME_DIR", None)
            else:
                os.environ["XDG_RUNTIME_DIR"] = old[0]
            if old[1] is not None:
                os.environ["KST_SESSION"] = old[1]
            shutil.rmtree(runtime, ignore_errors=True)


if __name__ == "__main__":
    unittest.main()
