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
import time
import unittest

import numpy as np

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
        self.assertEqual(self.k.protocol_version, "1.0")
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
        self.assertEqual(d["protocol_version"], "1.0")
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

    # ---- arrays (phase 2)

    def test_editable_vector(self):
        v = self.k.editable_vector(values=np.arange(5, dtype=np.uint16))
        self.assertIsInstance(v, pykst.EditableVector)
        values = v.values
        self.assertIsInstance(values, np.ndarray)
        self.assertEqual(values.dtype, np.float64)
        np.testing.assert_array_equal(values, [0, 1, 2, 3, 4])
        # Bulk: not in a plain get.
        self.assertNotIn("values", v.get())
        v.values = [1.5, math.nan, 3.0]            # lists work, the length changes
        values = v.values
        self.assertEqual(len(values), 3)
        self.assertTrue(math.isnan(values[1]))
        self.assertEqual(v.length, 3)
        big = np.linspace(0, 1, 1_000_000)
        v.values = big
        np.testing.assert_array_equal(v.values, big)
        for dtype in (np.float32, np.int8, np.int64, np.uint32, ">f8", bool):
            a = np.array([1, 0, 1], dtype=dtype)
            v.values = a
            np.testing.assert_array_equal(v.values, a.astype(np.float64))
        values = v.values
        values[0] = 7.0                            # arrays handed out are the caller's
        with self.assertRaises(errors.InvalidParams):
            v.values = np.zeros((2, 2))
        with self.assertRaises(errors.InvalidParams):
            v.values = []
        with self.assertRaises(errors.PykstError):
            self.k.editable_vector(values=np.array(["a"]))

    def test_vector_values(self):
        ds = self.k.data_source(file=self.data)
        y = self.k.data_vector(data_source=ds, field="Column 2")
        self.k.wait_for_data()
        np.testing.assert_array_equal(y.values, np.arange(1, 101) ** 2)
        g = self.k.generated_vector(from_=0, to=1, num_samples=11)
        np.testing.assert_allclose(g.values, np.linspace(0, 1, 11))

    def test_editable_matrix_and_image(self):
        img = np.arange(12, dtype=np.int32).reshape(3, 4)     # 3 rows (y) by 4 columns (x)
        m = self.k.editable_matrix(values=img, x_min=-1, y_step=0.5)
        self.assertEqual((m.width, m.height), (4, 3))
        np.testing.assert_array_equal(m.values, img)
        self.assertEqual((m.x_min, m.y_min, m.x_step, m.y_step), (-1, 0, 1, 0.5))
        im = self.k.image(matrix=m, palette="hot_cold", z_range=(0, 5))
        self.assertFalse(im.z_auto)
        self.assertEqual(im.z_range, (0, 5))
        self.assertEqual(im.palette, "hot_cold")
        self.assertEqual(im.matrix, m)
        p = self.k.plot()
        p.add(object=im)
        p.x_range = (0, 1)
        m.values = np.random.default_rng(1).random((30, 40))  # bigger: the image and zoom stay
        self.k.wait_for_data()
        self.assertEqual((m.width, m.height), (40, 30))
        self.assertEqual(p.x_range, (0, 1))
        self.assertIn(im, p.relations)
        im.has_contours = True
        im.num_contours = 3
        self.assertTrue(im.has_color_map and im.has_contours)
        with self.assertRaises(errors.InvalidParams):
            im.set(has_color_map=False, has_contours=False)
        im.z_range_spike_insensitive(fraction=0.01)
        self.assertFalse(im.z_auto)
        with self.assertRaises(errors.InvalidParams):
            m.values = np.zeros(3)

    def test_arrays_in_a_batch(self):
        with self.k.batch():
            a = self.k.editable_vector(values=np.arange(3.0))
            b = self.k.editable_vector(values=np.arange(4, dtype=np.int16))
            c = self.k.curve(x=a, y=a)
        self.assertEqual((a.length, b.length), (3, 4))
        self.assertEqual(c.y, a)

    # ---- plugins (phase 1b)

    def gaussian(self):
        x = np.linspace(-5, 5, 201)
        y = 3 * np.exp(-0.5 * ((x - 0.7) / 1.2) ** 2) + 0.5
        return self.k.editable_vector(values=x), self.k.editable_vector(values=y)

    def test_fit(self):
        k = self.k
        x, y = self.gaussian()
        fit = k.gaussian_fit(x=x, y=y, name="peak")
        self.assertIsInstance(fit, pykst.GaussianFit)
        self.assertIsInstance(fit, pykst.Fit)
        self.assertIsInstance(fit, pykst.Plugin)
        k.wait_for_data()
        self.assertEqual(fit.plugin, "Gaussian Fit")
        self.assertEqual(fit.error, "")
        self.assertEqual((fit.x, fit.y), (x, y))
        self.assertEqual(fit.parameter_names, ["A", "\\sigma", "x_o", "C"])
        np.testing.assert_allclose(fit.parameters.values, [3, 1.2, 0.7, 0.5], atol=1e-4)
        self.assertEqual(fit.fit.length, 201)
        np.testing.assert_allclose(fit.residuals.values, 0, atol=1e-4)
        self.assertEqual(fit.covariance.length, 16)
        self.assertIsInstance(fit.reduced_chi2, pykst.Scalar)
        self.assertAlmostEqual(fit.outputs["x_o"].value, 0.7, places=4)
        self.assertEqual(fit.inputs["X Vector"], x)
        # a fit's outputs go into plots like any vector
        c = k.curve(x=x, y=fit.fit)
        k.plot().add(object=c)
        # settings and scalar inputs
        fit.force_offset = True
        fit.offset = 0.5
        self.assertTrue(fit.force_offset)
        self.assertEqual(fit.offset.value, 0.5)
        k.wait_for_data()
        np.testing.assert_allclose(fit.parameters.values[:3], [3, 1.2, 0.7], atol=1e-4)

    def test_fit_order_and_scalar_inputs(self):
        k = self.k
        x, y = self.gaussian()
        fit = k.polynomial_fit(x=x, y=y, order=3)
        k.wait_for_data()
        self.assertEqual(len(fit.parameter_names), 4)
        order = fit.order
        fit.order = 5
        k.wait_for_data()
        self.assertEqual(fit.order, order)   # the same hidden scalar, changed
        self.assertEqual(order.value, 5)
        self.assertEqual(len(fit.parameters.values), 6)
        mine = k.scalar(value=2)
        fit.order = mine
        self.assertEqual(fit.order, mine)

    def test_filters_and_other_plugins(self):
        k = self.k
        x, y = self.gaussian()
        lp = k.low_pass_filter(vector=y, cutoff=0.05)
        self.assertIsInstance(lp, pykst.Filter)
        ff = k.flag_filter(vector=y, flag=x, mask=0x0f, valid_is_zero=False)
        gf = k.generic_filter(vector=y, numerator="1", denominator="1;0.1")
        st = k.statistics(vector=y)
        cs = k.cross_spectrum(vector_one=y, vector_two=y, fft_length_exponent=6)
        k.wait_for_data()
        self.assertEqual(lp.output.length, 201)
        self.assertEqual(lp.cutoff.value, 0.05)
        self.assertEqual((ff.mask, ff.valid_is_zero), (0x0f, False))
        self.assertEqual(gf.numerator.value, "1")
        self.assertEqual(gf.error, "")
        self.assertAlmostEqual(st.maximum.value, y.max, places=6)
        self.assertGreater(cs.frequency.length, 1)
        self.assertEqual({p.type for p in k.objects("filter")}, {"low_pass_filter", "flag_filter"})
        lp.delete()
        self.assertNotIn(lp, k.objects("plugin"))

    def test_spectrogram(self):
        k = self.k
        v = k.editable_vector(values=np.sin(0.3 * np.arange(4096)))
        g = k.spectrogram(vector=v, window_size=512, fft_length_exponent=8)
        k.wait_for_data()
        self.assertGreater(g.matrix.width, 1)
        k.image(matrix=g.matrix)

    # ---- export (phase 2)

    def test_export(self):
        x = self.k.editable_vector(values=np.linspace(0, 1, 50))
        p = self.k.plot(title="export")
        p.add(object=self.k.curve(x=x, y=x))
        self.k.add_tab("Second")
        self.k.wait_for_data()
        self.assertIn("pdf", self.k.session_info()["export_formats"])

        png = self.k.export(tabs=0, size=(200, 100))
        self.assertIsInstance(png, bytes)
        self.assertTrue(png.startswith(b"\x89PNG"))
        self.assertEqual(png[16:24], (200).to_bytes(4, "big") + (100).to_bytes(4, "big"))
        pages = self.k.export(format="svg", tabs="all", size=(200, 100))
        self.assertEqual(len(pages), 2)
        self.assertIn(b"<svg", pages[1])
        pdf = self.k.export(format="pdf", tabs=["Second", 0], size=(200, 100))
        self.assertTrue(pdf.startswith(b"%PDF"))
        plot_png = self.k.export(item=p, size=(300, 0))
        self.assertEqual(int.from_bytes(plot_png[16:20], "big"), 300)

        files = self.k.export(os.path.join(self.dir, "out.png"), tabs="all", size=(64, 48))
        self.assertEqual(len(files), 2)
        self.assertEqual(os.path.basename(files[1]), "out_Second.png")
        for f in files:
            self.assertTrue(os.path.getsize(f) > 0)
        rel = os.path.join(os.path.relpath(self.dir), "rel.pdf")
        self.assertEqual(self.k.export(rel, tabs="all"), [os.path.abspath(rel)])

        with self.assertRaises(errors.InvalidParams):
            self.k.export(format="doc")
        with self.assertRaises(errors.InvalidParams):
            self.k.export(tabs=9)
        with self.assertRaises(errors.PykstError):
            self.k.export(tabs="No such tab")
        with self.assertRaises(errors.OperationFailed):
            self.k.export("/nonexistent/dir/x.png")


def fake_kst(directory: str, name: str, version: str, exits: bool) -> str:
    """A program that answers --version like kst ``version`` and otherwise runs on (or exits)."""
    path = os.path.join(directory, name)
    with open(path, "w") as f:
        f.write("#!/bin/sh\n"
                f'if [ "$1" = "--version" ]; then echo "Kst {version}"; exit 0; fi\n'
                + ("exit 1\n" if exits else "exec sleep 60\n"))
    os.chmod(path, 0o755)
    return path


@unittest.skipUnless(KST, "no kst binary (set KST_BINARY)")
def tiny_png(width: int, height: int) -> bytes:
    """A solid red PNG, made without an imaging library."""
    import struct
    import zlib

    def chunk(kind: bytes, data: bytes) -> bytes:
        return (struct.pack(">I", len(data)) + kind + data
                + struct.pack(">I", zlib.crc32(kind + data) & 0xffffffff))
    raw = b"".join(b"\x00" + b"\xff\x00\x00" * width for _ in range(height))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


@unittest.skipUnless(KST, "no kst binary (set KST_BINARY)")
class TestViewItems(unittest.TestCase):
    """Section 13.1-13.3: view items, shared-axis boxes, plot axis options."""

    @classmethod
    def setUpClass(cls):
        cls.dir = tempfile.mkdtemp(prefix="pykst-view-")
        cls.k = pykst.start(kst=KST, headless=True, keep=False)

    @classmethod
    def tearDownClass(cls):
        cls.k.close()
        shutil.rmtree(cls.dir, ignore_errors=True)

    def setUp(self):
        self.k.clear()

    def sine_plot(self, **props):
        k = self.k
        x = k.editable_vector(values=np.linspace(0, 10, 101))
        y = k.editable_vector(values=np.sin(np.linspace(0, 10, 101)))
        p = k.plot(**props)
        p.add(object=k.curve(x=x, y=y))
        k.wait_for_data()
        return p

    def assertNear(self, a, b, places=3):
        for u, v in zip(a, b):
            self.assertAlmostEqual(u, v, places=places)

    def test_label(self):
        lab = self.k.label(text="Hello x^2", pos=(0.2, 0.1), font_size=14, bold=True)
        self.assertIsInstance(lab, pykst.Label)
        self.assertEqual(lab.text, "Hello x^2")
        self.assertNear(lab.pos, (0.2, 0.1))
        self.assertIsNone(lab.parent)
        self.assertEqual(lab.font_size, 14)
        self.assertTrue(lab.bold)
        w, h = lab.size
        self.assertTrue(0 < w < 1 and 0 < h < 1)
        # A label's size follows its text.
        with self.assertRaises(errors.InvalidParams):
            lab._set("size", (0.5, 0.5))

    def test_shapes(self):
        k = self.k
        b = k.box(pos=(0.8, 0.8), size=(0.1, 0.1), fill_color="red", stroke_width=2)
        self.assertNear(b.size, (0.1, 0.1))
        self.assertEqual(b.fill_color, "#ff0000")
        self.assertEqual(b.stroke_width, 2)
        e = k.ellipse()
        self.assertNear(e.pos, (0.5, 0.5))
        self.assertNear(e.size, (0.2, 0.2))
        c = k.circle(diameter=0.05, pos=(0.5, 0.2))
        self.assertAlmostEqual(c.diameter, 0.05, places=3)
        a = k.arrow(start=(0.1, 0.9), end=(0.3, 0.7))
        self.assertNear(a.start, (0.1, 0.9))
        self.assertNear(a.end, (0.3, 0.7))
        self.assertTrue(a.end_head)
        self.assertFalse(a.start_head)
        self.assertIsInstance(a, pykst.Arrow)
        ln = k.line(start=(0.1, 0.1), end=(0.2, 0.2))
        self.assertIsInstance(ln, pykst.Line)
        self.assertNotIsInstance(ln, pykst.Arrow)
        with self.assertRaises(errors.InvalidParams):
            k.line(start=(0.1, 0.1), end=(0.2, 0.2), pos=(0.5, 0.5))

    def test_pictures(self):
        k = self.k
        pic = k.picture(image=tiny_png(40, 20))
        w, h = pic.size
        self.assertAlmostEqual(w, 0.2, places=3)
        self.assertTrue(pic.image.startswith(b"\x89PNG"))
        svg = os.path.join(self.dir, "a.svg")
        with open(svg, "w") as f:
            f.write('<svg xmlns="http://www.w3.org/2000/svg" width="100" height="50">'
                    '<rect width="100" height="50" fill="green"/></svg>')
        s = k.svg(image=svg)
        self.assertIn(b"<svg", s.image)
        # image is bulk: a plain read leaves it out.
        self.assertNotIn("image", k._read("object.get", {"handle": s.handle})["props"])
        with self.assertRaises(errors.InvalidParams):
            k.picture(image=b"not an image")

    def test_legend(self):
        p = self.sine_plot()
        lg = self.k.legend(plot=p, title="Legend")
        self.assertEqual(p.legend.handle, lg.handle)
        self.assertEqual(lg.parent.handle, p.handle)
        # One per plot: creating it again returns it.
        again = self.k.legend(plot=p, vertical=False)
        self.assertEqual(again.handle, lg.handle)
        self.assertFalse(lg.vertical)
        lg.delete()
        self.assertIsNone(p.legend)

    def test_parent_and_data_pos(self):
        k = self.k
        p = self.sine_plot(pos=(0.5, 0.5), size=(0.8, 0.8))
        lb = k.label(text="peak", parent=p, data_pos=(1.57, 0.5))
        self.assertEqual(lb.parent.handle, p.handle)
        self.assertTrue(lb.lock_to_data)
        self.assertNear(lb.data_pos, (1.57, 0.5))
        before = lb.pos
        p.x_range = (0, 5)
        k.wait_for_data()
        self.assertNear(lb.data_pos, (1.57, 0.5))
        self.assertNotAlmostEqual(lb.pos[0], before[0], places=3)
        # Log axes map data to the plot too.
        p.x_log = True
        p.x_range = (0.5, 10)
        k.wait_for_data()
        self.assertNear(lb.data_pos, (1.57, 0.5))
        # Moved onto the tab, it keeps its place and is no longer locked.
        pos = lb.pos
        lb.parent = None
        self.assertIsNone(lb.parent)
        self.assertFalse(lb.lock_to_data)
        self.assertNear(lb.pos, pos)
        with self.assertRaises(errors.InvalidParams):
            lb.lock_to_data = True
        with self.assertRaises(errors.InvalidParams):
            k.label(text="x", parent=p, pos=(0.5, 0.5), data_pos=(1, 1))
        # A box with a child: deleting it deletes the child.
        b = k.box(pos=(0.2, 0.2), size=(0.2, 0.2))
        inner = k.label(text="in", parent=b)
        self.assertEqual(sorted(b.delete()), sorted([b.handle, inner.handle]))

    def test_shared_axis_box(self):
        k = self.k
        p1 = k.plot(pos=(0.25, 0.25), size=(0.4, 0.3))
        p2 = k.plot(pos=(0.25, 0.75), size=(0.4, 0.3))
        sb = k.shared_axis_box(plots=[p1, p2], share_y=False)
        self.assertEqual([p.handle for p in sb.plots], [p1.handle, p2.handle])
        self.assertEqual(p1.shared_axis_box.handle, sb.handle)
        self.assertEqual(p1.parent.handle, sb.handle)
        self.assertTrue(sb.share_x)
        self.assertFalse(sb.share_y)
        with self.assertRaises(errors.InvalidParams):
            sb.share_x = False   # both off
        with self.assertRaises(errors.InvalidParams):
            k.shared_axis_box(plots=[p1])   # already shared
        self.assertEqual(sb.delete(), [sb.handle])
        self.assertIsNone(p1.parent)
        self.assertIsNone(p1.shared_axis_box)

    def test_open_skips_unknown_sections(self):
        # Section 13.7: a section a newer kst wrote is skipped, whatever it holds.
        k = self.k
        p = self.sine_plot()
        lab = k.label(text="kept", parent=p)
        file = os.path.join(self.dir, "future.kst")
        k.save(file)
        with open(file) as f:
            text = f.read()
        text = text.replace("</kst>", "<future version=\"9\"><data><source/></data><graphics/></future>\n</kst>")
        with open(file, "w") as f:
            f.write(text)
        k.open(file)
        labels = k._read("object.list", {"type": "label"})["objects"]
        self.assertEqual([o["handle"] for o in labels], [lab.handle])
        # Not a kst file at all is still an error.
        bad = os.path.join(self.dir, "bad.kst")
        with open(bad, "w") as f:
            f.write("<other><kst/></other>")
        with self.assertRaises(errors.KstError):
            k.open(bad)

    def test_plot_axes(self):
        p = self.sine_plot()
        p.x_reversed = True
        self.assertTrue(p.x_reversed)
        p.x_time = True
        p.x_time_interpretation = "ctime"
        self.assertTrue(p.x_time)
        p.x_major_ticks = "fine"
        p.y_minor_ticks = 4
        self.assertEqual(p.x_major_ticks, "fine")
        self.assertEqual(p.y_minor_ticks, 4)
        p.right_label = "R"
        p.hide_top = True
        self.assertEqual(p.right_label, "R")
        self.assertTrue(p.hide_top)
        with self.assertRaises(errors.InvalidParams):
            p.x_timezone = "Not/AZone"
        p.x_range = (0, 10)
        p.y_range = (-1, 1)
        p.normalize_x_to_y()
        p.normalize_y_to_x()


@unittest.skipUnless(KST, "no kst binary (set KST_BINARY)")
class TestDataRange(unittest.TestCase):
    """Section 13.6."""

    def setUp(self):
        self.dir = tempfile.mkdtemp(prefix="pykst-range-")
        old = os.environ.get("XDG_CONFIG_HOME")   # the Range menu saves dialog defaults
        os.environ["XDG_CONFIG_HOME"] = os.path.join(self.dir, "config")
        try:
            self.k = pykst.start(kst=KST, headless=True, keep=False)
        finally:
            if old is None:
                del os.environ["XDG_CONFIG_HOME"]
            else:
                os.environ["XDG_CONFIG_HOME"] = old

    def tearDown(self):
        self.k.close()
        shutil.rmtree(self.dir, ignore_errors=True)

    def test_range(self):
        k = self.k
        src = k.data_source(file=write_data(self.dir))
        v = k.data_vector(data_source=src, field="Column 1", start=0, num_frames=10)
        k.wait_for_data()
        self.assertEqual(v.values[0], 1)
        k.data_range("forward")
        k.wait_for_data()
        self.assertEqual(v.values[0], 11)
        k.data_range("back", scale=0.5)
        k.wait_for_data()
        self.assertEqual(v.values[0], 6)
        k.data_range("read_from_end")
        k.wait_for_data()
        self.assertTrue(v.count_from_end)
        self.assertEqual(v.values[-1], 100)
        k.data_range("read_to_end")
        k.wait_for_data()
        self.assertEqual(v.values[-1], 100)
        k.data_range("reload")
        with self.assertRaises(errors.InvalidParams):
            k.data_range("sideways")
        with self.assertRaises(errors.InvalidParams):
            k.data_range("reload", scale=2)


@unittest.skipUnless(KST, "no kst binary (set KST_BINARY)")
class TestSourceOptions(unittest.TestCase):
    """Section 13.5, in a kst whose settings are in a scratch directory."""

    def setUp(self):
        self.dir = tempfile.mkdtemp(prefix="pykst-options-")
        old = os.environ.get("XDG_CONFIG_HOME")
        os.environ["XDG_CONFIG_HOME"] = os.path.join(self.dir, "config")
        try:
            self.k = pykst.start(kst=KST, headless=True, keep=False)
        finally:
            if old is None:
                del os.environ["XDG_CONFIG_HOME"]
            else:
                os.environ["XDG_CONFIG_HOME"] = old
        self.file = os.path.join(self.dir, "a.csv")
        with open(self.file, "w") as f:
            f.write("# a comment\nx,y\n")
            for i in range(10):
                f.write(f"{i},{i * i}\n")

    def tearDown(self):
        self.k.close()
        shutil.rmtree(self.dir, ignore_errors=True)

    def test_ascii_options(self):
        k = self.k
        src = k.ascii_source(file=self.file, column_type="custom", column_delimiter=",",
                             read_field_names=True, field_names_line=2, data_line=3)
        self.assertIsInstance(src, pykst.AsciiSource)
        self.assertIn("y", src.fields)
        self.assertEqual(src.data_line, 3)
        self.assertEqual(src.column_type, "custom")
        y = k.data_vector(data_source=src, field="y")
        k.wait_for_data()
        self.assertEqual(list(y.values[:3]), [0, 1, 4])
        # Setting an option reads the file again.
        src.data_line = 5
        k.wait_for_data()
        self.assertEqual(list(y.values[:3]), [4, 9, 16])
        with self.assertRaises(errors.InvalidParams):
            src.data_line = 2   # the field names' line
        self.assertEqual(src.data_line, 5)
        # The same source, whichever type opens it.
        self.assertEqual(k.data_source(file=self.file).handle, src.handle)
        # Sticky: written to kst's settings for the file.
        settings = os.path.join(self.dir, "config", "kst", "data.conf")
        with open(settings) as f:
            text = f.read()
        self.assertIn("Data%20Start=4", text)

    def test_wrong_plugin(self):
        self.k.data_source(file=self.file)
        with self.assertRaises(errors.InvalidParams) as e:
            self.k.ssdb_source(file=self.file)   # open as an ASCII file
        self.assertEqual(e.exception.data["source_type"], "ASCII file")


class TestLive(unittest.TestCase):
    """Live updates (protocol section 10)."""

    def setUp(self):
        self.dir = tempfile.mkdtemp(prefix="pykst-live-")
        self.data = write_data(self.dir, rows=20)
        self.k = pykst.start(kst=KST, headless=True, keep=False)

    def tearDown(self):
        self.k.close()
        shutil.rmtree(self.dir, ignore_errors=True)

    def append(self, first: int, last: int) -> None:
        with open(self.data, "a") as f:
            for i in range(first, last + 1):
                f.write(f"{i} {i * i}\n")

    def test_watch_and_read_new_frames(self):
        k = self.k
        ds = k.data_source(file=self.data)
        v = k.data_vector(data_source=ds, field="Column 2")
        k.wait_for_data()
        reader = v.reader()
        self.assertEqual(list(reader.read()), [float(i * i) for i in range(1, 21)])
        self.assertEqual(len(reader.read()), 0)
        with k.watch(data=True) as w:
            w.poll()   # whatever came before
            self.append(21, 25)
            k.wait_for_data()
            ev = w.next(timeout=10)
            self.assertIsNotNone(ev)
            self.assertEqual(ev.kind, "data")
            self.assertFalse(ev.reset)
            self.assertEqual(list(reader.read()), [float(i * i) for i in range(21, 26)])
            self.assertEqual(reader.frames, (20, 25))
            # Nothing changes: nothing comes.
            w.poll()
            self.assertIsNone(w.next(timeout=0.5))
            # Many changes while the script is busy: one event.
            for _ in range(10):
                k.scalar(value=1)
            time.sleep(0.5)
            self.assertEqual([e.kind for e in w.poll()], ["data"])

    def test_sliding_window_reports_missed_frames(self):
        k = self.k
        ds = k.data_source(file=self.data)
        v = k.data_vector(data_source=ds, field="Column 1", count_from_end=True, num_frames=5)
        k.wait_for_data()
        reader = v.reader(from_frame=0)
        self.assertEqual(list(reader.read()), [16.0, 17.0, 18.0, 19.0, 20.0])
        self.assertEqual(reader.missed, 15)

    def test_reset_on_new_session(self):
        k = self.k
        with k.watch(data=True) as w:
            k.scalar(value=1)
            self.assertFalse(w.next(timeout=10).reset)
            k.clear()
            ev = w.next(timeout=10)
            self.assertTrue(ev.reset)

    def test_ui_events_and_ranges(self):
        k = self.k
        p = k.plot()
        with k.watch(data=False, ui=True) as w:
            w.poll()
            p.x_range = (2, 3)
            ev = w.next(timeout=10)
            self.assertEqual(ev.kind, "ui")
            self.assertEqual(p.x_range, (2.0, 3.0))

    def test_callbacks(self):
        k = self.k
        got = threading.Event()

        @k.on("data")
        def check(ev):
            got.set()
            k.stop()

        k.scalar(value=3)
        runner = threading.Thread(target=k.run_forever)
        runner.start()
        runner.join(10)
        self.assertFalse(runner.is_alive())
        self.assertTrue(got.is_set())

    def test_temporary_and_replace(self):
        k = self.k
        other = pykst.Client(pykst.Connection(k.socket))
        t = other.generated_vector(temporary=True, name="helper")
        self.assertTrue(t.temporary)
        kept = other.generated_vector(temporary=True)
        mine = k[kept.handle]
        k.curve(x=mine, y=mine)   # used by something permanent: kept
        other.close()
        deadline = time.monotonic() + 10
        while k.objects(name="helper") and time.monotonic() < deadline:
            time.sleep(0.1)
        self.assertEqual(k.objects(name="helper"), [])
        self.assertFalse(k[kept.handle].temporary)

        fit = k.editable_vector(values=[1, 2, 3], name="fit", replace=True)
        again = k.editable_vector(values=[4, 5], name="fit", replace=True)
        self.assertEqual(fit, again)
        self.assertEqual(list(again.values), [4.0, 5.0])

    def test_notify(self):
        self.k.notify("hello", level="warning", timeout_ms=100)
        with self.assertRaises(errors.InvalidParams):
            self.k.notify("hello", level="alarm")

    def test_event_monitor_and_sustained(self):
        k = self.k
        ds = k.data_source(file=self.data)
        x = k.data_vector(data_source=ds, field="Column 1")
        monitor = k.event_monitor(expression=f"[{x.handle}] > 18", log=False)
        k.wait_for_data()
        self.assertEqual(monitor.matches, 2)
        self.assertEqual(monitor.last_match, 19)

        over = pykst.conditions.sustained(lambda v: v > 22, x, samples=3)
        self.assertEqual(over.update(), [])
        self.append(21, 24)                      # 23, 24: two in a row
        k.wait_for_data()
        self.assertEqual(over.update(), [])
        self.assertTrue(over.active)
        self.append(25, 26)                      # 23..26: the third, and more
        k.wait_for_data()
        episodes = over.update()
        self.assertEqual(len(episodes), 1)
        self.assertEqual(episodes[0].duration, 2.0)
        self.assertEqual(over.update(), [])
        self.assertEqual(monitor.matches, 8)


@unittest.skipUnless(KST, "no kst binary (set KST_BINARY)")
class TestInteraction(unittest.TestCase):
    """Actions, view events, curve.data and session scripts (protocol section 12)."""

    def setUp(self):
        self.dir = tempfile.mkdtemp(prefix="pykst-interaction-")
        self.data = write_data(self.dir)
        self.k = pykst.start(kst=KST, headless=True, keep=False)

    def tearDown(self):
        self.k.close()
        shutil.rmtree(self.dir, ignore_errors=True)

    def plot_with_curve(self):
        k = self.k
        ds = k.data_source(file=self.data)
        c = k.curve(x=k.data_vector(data_source=ds, field="Column 1"),
                    y=k.data_vector(data_source=ds, field="Column 2"))
        p = k.plot()
        p.add(object=c)
        p.x_range = (0, 100)
        p.y_range = (0, 10000)
        k.wait_for_data()
        return p, c

    def test_client_name_defaults_to_the_script(self):
        # Run by unittest: sys.argv[0] is the test runner (or python -m unittest: "unittest").
        name = pykst._program_name()
        self.assertTrue(name)
        self.assertNotEqual(name, "")
        ping = self.k.request("ping")
        self.assertIn("gui", ping)

    def test_actions(self):
        k = self.k
        fit = k.action("Fit Lorentzian", where="curve", tooltip="Fits a Lorentzian")
        self.assertEqual(fit.id, "fit_lorentzian")
        run = k.action("Start run", where="toolbar", checkable=True, icon="media-playback-start")
        again = k.action("Start run", where="menu")
        self.assertEqual(again.id, "start_run_2")
        png = (b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR\x00\x00\x00\x01\x00\x00\x00\x01\x08\x06\x00\x00"
               b"\x00\x1f\x15\xc4\x89\x00\x00\x00\rIDATx\x9cc\xf8\xcf\xc0\xf0\x1f\x00\x05\x00\x01\xff"
               b"\x89\x99=\x1d\x00\x00\x00\x00IEND\xaeB`\x82")
        again.icon = png
        listed = {a["id"]: a for a in k.request("action.list")["actions"]}
        self.assertEqual(set(listed), {"fit_lorentzian", "start_run", "start_run_2"})
        self.assertEqual(listed["fit_lorentzian"]["where"], "curve")
        self.assertEqual(listed["start_run"]["icon"], "media-playback-start")
        self.assertIs(listed["start_run_2"]["icon"], True)
        run.enabled = False
        run.checked = True
        run.text = "Stop run"
        listed = {a["id"]: a for a in k.request("action.list")["actions"]}
        self.assertEqual((listed["start_run"]["enabled"], listed["start_run"]["checked"],
                          listed["start_run"]["text"]), (False, True, "Stop run"))
        with self.assertRaises(errors.PykstError):
            k.action("x", where="nowhere")
        with self.assertRaises(errors.PykstError):
            k.action("x", icon=b"\0" * (2 << 20))
        again.remove()
        self.assertEqual(len(k.request("action.list")["actions"]), 2)
        self.assertEqual([a.id for a in k.actions()], ["fit_lorentzian", "start_run"])
        with self.assertRaises(errors.PykstError):
            again.enabled = True
        # Another client sees none of them.
        other = pykst.connect(path=k.socket)
        try:
            self.assertEqual(other.request("action.list")["actions"], [])
        finally:
            other.close()

    def test_action_events_reach_the_decorated_function(self):
        # kst sends action.triggered when the user chooses an entry; a headless test cannot
        # click, so the message is handed to pykst as its reader thread would.
        k = self.k
        p, c = self.plot_with_curve()
        got = []
        done = threading.Event()

        @k.action("Fit", where="curve")
        def fit(ev):
            got.append(ev)
            done.set()

        self.assertIsInstance(fit, type(lambda: 0))   # the decorator returns the function
        gen = k.session_info()["generation"]
        k._live_state()._on_event("action.triggered", {
            "id": "fit", "generation": gen, "tab": 0, "plot": p.handle, "curve": c.handle, "image": None,
            "x_range": [0, 100], "y_range": [0, 10000], "point": [50, 2500], "checked": None})
        self.assertTrue(done.wait(10))
        ev = got[0]
        self.assertIsInstance(ev, pykst.ActionEvent)
        self.assertEqual(ev.plot, p)
        self.assertEqual(ev.curve, c)
        self.assertIsInstance(ev.curve, pykst.Curve)
        self.assertEqual(ev.x_range, (0.0, 100.0))
        self.assertFalse(ev.stale)
        self.assertIs(ev.action, k.actions()[0])
        # From a replaced session: stale, no objects.
        done.clear()
        k._live_state()._on_event("action.triggered", {
            "id": "fit", "generation": gen - 1, "tab": 0, "plot": p.handle, "curve": c.handle,
            "x_range": [0, 100], "y_range": [0, 10000]})
        self.assertTrue(done.wait(10))
        self.assertTrue(got[1].stale)
        self.assertIsNone(got[1].plot)

    def test_checked_follows_the_user_without_a_handler(self):
        k = self.k
        alarms = k.action("Alarms", where="toolbar", checkable=True, checked=True)
        gen = k.session_info()["generation"]
        k._live_state()._on_event("action.triggered", {"id": "alarms", "generation": gen, "checked": False})
        self.assertFalse(alarms.checked)

    def test_click_events(self):
        k = self.k
        p, c = self.plot_with_curve()
        gen = k.session_info()["generation"]
        with k.watch(data=False, clicks=True, actions=True) as w:
            for i in range(3):
                k._live_state()._on_event("view.clicked", {
                    "generation": gen, "tab": 0, "plot": p.handle, "point": [i, 2], "pixel": [10, 20],
                    "modifiers": ["shift"], "curve": c.handle if i == 0 else None,
                    "image": {"handle": None, "matrix": None, "index": [2, 1], "value": 12} if i == 2 else None})
            evs = [w.next(timeout=5) for _ in range(3)]   # queued, not merged
            self.assertEqual([e.point for e in evs], [(0.0, 2.0), (1.0, 2.0), (2.0, 2.0)])
            self.assertEqual(evs[0].curve, c)
            self.assertIsNone(evs[1].curve)
            self.assertEqual(evs[0].modifiers, ["shift"])
            self.assertEqual(evs[0].pixel, (10, 20))
            self.assertEqual(evs[2].image.index, (2, 1))
            self.assertEqual(evs[2].image.value, 12.0)
            self.assertEqual(evs[0].kind, "click")

    def test_range_events_from_zooms(self):
        k = self.k
        p, c = self.plot_with_curve()
        got = []
        seen = threading.Event()

        @k.on("range")
        def zoomed(ev):
            got.append(ev)
            if ev.x_range == (10.0, 30.0):
                seen.set()

        time.sleep(0.3)
        p.x_range = (10, 20)
        p.x_range = (10, 30)
        self.assertTrue(seen.wait(10))
        self.assertIsInstance(got[-1], pykst.RangeEvent)
        self.assertEqual(got[-1].plot, p)
        self.assertEqual(got[-1].y_range, (0.0, 10000.0))
        self.assertEqual(got[-1].x_zoom_mode, "fixed")
        # Ranges merge per plot in a watcher.
        with k.watch(data=False, ranges=True) as w:
            time.sleep(0.3)
            w.poll()
            p.x_range = (1, 2)
            time.sleep(0.4)
            p.x_range = (1, 3)
            time.sleep(0.4)
            evs = w.poll()
            self.assertEqual([e.x_range for e in evs], [(1.0, 3.0)])

    def test_curve_data(self):
        p, c = self.plot_with_curve()
        d = c.data(x_range=(10, 20))
        np.testing.assert_array_equal(d["x"], np.arange(10, 21, dtype=float))
        np.testing.assert_array_equal(d["y"], np.arange(10, 21, dtype=float) ** 2)
        np.testing.assert_array_equal(d["index"], np.arange(9, 20))
        self.assertEqual(d["index"].dtype, np.int64)
        d = c.data(x_range=(0, 100), y_range=(0, 50))
        np.testing.assert_array_equal(d["x"], np.arange(1, 8, dtype=float))
        self.assertEqual(len(c.data()["x"]), 100)
        self.assertEqual(len(c.data(x_range=(1000, 2000))["x"]), 0)

    def test_session_scripts_property(self):
        k = self.k
        self.assertEqual(k.scripts, [])
        k.scripts = ["python3 alert.py --limit 45", {"command": "./producer", "restart": "on_crash"}]
        self.assertEqual(k.scripts, [{"command": "python3 alert.py --limit 45", "restart": "never"},
                                     {"command": "./producer", "restart": "on_crash"}])
        self.assertEqual([s["state"] for s in k.session_scripts()], ["not_started", "not_started"])
        with self.assertRaises(errors.InvalidParams):
            k.scripts = [{"command": ""}]
        f = os.path.join(self.dir, "s.kst")
        k.save(f)
        k.clear()
        self.assertEqual(k.scripts, [])
        k.open(f)
        self.assertEqual(len(k.scripts), 2)
        # A headless kst without the opt-in runs none.
        deadline = time.monotonic() + 10
        while k.session_scripts()[0]["state"] != "disabled" and time.monotonic() < deadline:
            time.sleep(0.05)
        self.assertEqual(k.session_scripts()[0]["state"], "disabled")


@unittest.skipUnless(KST, "no kst binary (set KST_BINARY)")
class TestSessionScripts(unittest.TestCase):
    """A session that starts a pykst script (use case iii)."""

    def test_script_started_by_the_session_connects_back(self):
        directory = tempfile.mkdtemp(prefix="pykst-scripts-")
        try:
            src = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src")
            with open(os.path.join(directory, "hello.py"), "w") as f:
                f.write("import sys, os\n"
                        f"sys.path.insert(0, {os.path.abspath(src)!r})\n"
                        "import pykst\n"
                        "k = pykst.connect()\n"                       # $KST_SESSION
                        "k.scalar(value=42, name='from the script')\n"
                        "print('connected as', os.path.basename(sys.argv[0]))\n")
            # A session file with the script, made by a kst of our own.
            maker = pykst.start(kst=KST, headless=True, keep=False)
            try:
                maker.scripts = [f"{sys.executable} hello.py"]
                session = os.path.join(directory, "session.kst")
                maker.save(session)
            finally:
                maker.close()
            k = pykst.start(kst=KST, headless=True, keep=False, run_session_scripts=True, args=[session])
            try:
                deadline = time.monotonic() + 20
                while not k.objects(name="from the script") and time.monotonic() < deadline:
                    time.sleep(0.1)
                self.assertEqual(len(k.objects(name="from the script")), 1)
                states = k.session_scripts()
                self.assertFalse(states[0]["trusted"])   # --run-session-scripts records no trust
                deadline = time.monotonic() + 10
                while k.session_scripts()[0]["state"] != "exited" and time.monotonic() < deadline:
                    time.sleep(0.1)
                self.assertEqual(k.session_scripts()[0]["exit_code"], 0)
            finally:
                k.close()
        finally:
            shutil.rmtree(directory, ignore_errors=True)


@unittest.skipUnless(KST, "no kst binary (set KST_BINARY)")
class TestStream(unittest.TestCase):
    """IPC data sources (protocol section 11)."""

    def setUp(self):
        self.k = pykst.start(kst=KST, headless=True, keep=False)

    def tearDown(self):
        self.k.close()

    def test_append_and_read(self):
        k = self.k
        with k.stream("py1", fields=[pykst.field("t", quantity="Time", units="s"),
                                      pykst.field("x", spf=3, dtype="i2"),
                                      pykst.matrix_field("cam", dtype="u1", x_step=0.5, units="counts"),
                                      "plain"],
                      scalars={"gain": 2.5}, strings={"cfg": "fast"}, buffer_frames=1000) as s:
            self.assertEqual(s.run, 1)
            self.assertEqual(s.buffer, {"frames": 1000, "bytes": None})
            for g in range(50):   # pipelined
                s.append(t=[g], x=np.arange(3) + 3 * g, cam=np.full((1, 2, 3), g), plain=[g * 2.0])
            # matrices of different sizes; fields can also go in a dict
            s.append({"t": [50, 51], "x": np.zeros(6), "plain": [0, 0]}, cam=[np.ones((1, 1)), np.ones((4, 4))])
            s.flush()
            self.assertEqual(s.frame_count, 52)
            with self.assertRaises(ValueError):
                s.append(t=[1])                          # every field in every frame
            with self.assertRaises(ValueError):
                s.append(t=[1, 2], x=np.zeros(3), cam=np.zeros((1, 1, 1)), plain=[1])   # frames disagree
            ds = k[s.data_source]
            self.assertIsInstance(ds, pykst.IpcSource)
            self.assertTrue(ds.producer)
            self.assertEqual(ds.stream_name, "py1")
            k.wait_for_data()
            t = k.data_vector(data_source=ds, field="t")
            x = k.data_vector(data_source=ds, field="x")
            m = k.data_matrix(data_source=ds, field="cam", frame=51)
            g = k.data_scalar(data_source=ds, field="gain")
            k.wait_for_data()
            np.testing.assert_array_equal(t.values[:50], np.arange(50))
            self.assertEqual(x.values[4], 4)
            self.assertEqual((m.width, m.height), (4, 4))
            self.assertEqual(g.value, 2.5)
        # closed: the data stays
        self.assertFalse(ds.producer)
        self.assertEqual(ds.frame_count, 52)
        self.assertIn("py1", [v["name"] for v in k.streams()])

    def test_in_use_waiting_source_and_delete(self):
        k = self.k
        s = k.stream("py2", fields=["a"])
        with self.assertRaises(pykst.InUse):
            k.stream("py2", fields=["a"])
        ds = k.ipc_source(file="IPC:py3")               # before any producer
        self.assertFalse(ds.initialized)
        self.assertEqual(k.data_source(file="IPC:py3"), ds)
        p = k.stream("py3", fields=["a"])
        p.append(a=[1.0, 2.0, 3.0])
        p.flush()
        k.wait_for_data()
        v = k.data_vector(data_source=ds, field="a")
        k.wait_for_data()
        np.testing.assert_array_equal(v.values, [1, 2, 3])
        k.delete_stream("py3")
        k.wait_for_data()
        self.assertFalse(ds.initialized)
        with self.assertRaises(pykst.InvalidParams):
            p.append(a=[4.0])
            p.flush()
        s.close()
        p.close()

    def test_big_append_is_split(self):
        k = self.k
        with k.stream("py4", fields=["t", pykst.matrix_field("m")]) as s:
            s.append(t=np.arange(3.0), m=np.zeros((3, 1500, 1500)))   # 54 MB: 3 appends
            s.flush()
            self.assertEqual(s.frame_count, 3)


class TestOldKst(unittest.TestCase):
    """Section 7.1: a kst without the scripting interface gives KstTooOld."""

    @classmethod
    def setUpClass(cls):
        cls.dir = tempfile.mkdtemp(prefix="pykst-old-")

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.dir, ignore_errors=True)

    def test_old_kst_that_runs_on(self):
        old = fake_kst(self.dir, "kst-old", "3.2.1", exits=False)
        began = time.monotonic()
        with self.assertRaises(errors.KstTooOld) as cm:
            pykst.start(kst=old, headless=True, keep=False)
        self.assertLess(time.monotonic() - began, 15)   # not the 30 s startup timeout
        self.assertEqual(cm.exception.version, "3.2.1")
        self.assertIn("kst 3.2.1 at", str(cm.exception))
        self.assertIn("needs kst 3.3.0 or newer", str(cm.exception))
        self.assertIsInstance(cm.exception, errors.StartupFailed)

    def test_old_kst_that_exits(self):
        old = fake_kst(self.dir, "kst-older", "2.0.8", exits=True)
        with self.assertRaises(errors.KstTooOld) as cm:
            pykst.start(kst=old, headless=True, keep=True, name="pykst-old-test")
        self.assertEqual(cm.exception.version, "2.0.8")

    def test_new_kst_that_fails_is_not_too_old(self):
        new = fake_kst(self.dir, "kst-new", "3.2.90", exits=True)
        with self.assertRaises(errors.StartupFailed) as cm:
            pykst.start(kst=new, headless=True, keep=False)
        self.assertNotIsInstance(cm.exception, errors.KstTooOld)

    def test_not_running_mentions_old_kst(self):
        with self.assertRaises(errors.NotRunning) as cm:
            pykst.connect("no-such-session-name-here")
        self.assertIn("older than 3.3.0", str(cm.exception))


@unittest.skipUnless(KST, "no kst binary (set KST_BINARY)")
@unittest.skipUnless(KST, "no kst binary (set KST_BINARY)")
class TestReconnect(unittest.TestCase):
    """Section 13.8.3."""

    def test_restart_restores_what_was_set_up(self):
        k = pykst.start(kst=KST, headless=True, keep=False, client_name="reconnect-test")
        try:
            lost, back = threading.Event(), []
            k.on("disconnect")(lambda ev: lost.set())
            k.on("reconnect")(lambda ev: back.append(ev.kind))
            seen = []
            k.on("data")(lambda ev: seen.append(ev.kind))
            run = k.action("Run", where="toolbar", checkable=True, checked=True)
            first_pid = k.session_info()["pid"]
            s = k.stream("re", fields=["x"])
            k.quit()
            self.assertTrue(lost.wait(10))
            self.assertFalse(k.connected)
            with self.assertRaises(errors.ConnectionClosed):
                k.tabs()
            k.reconnect(timeout=30, restart=True)
            self.assertTrue(k.connected)
            self.assertEqual(back, ["reconnect"])
            self.assertNotEqual(k.session_info()["pid"], first_pid)
            actions = k._read("action.list", {})["actions"]
            self.assertEqual([(a["id"], a["checked"]) for a in actions], [(run.id, True)])
            # Watches are back: a change sends a data event to the callback again.
            k.editable_vector(values=[1.0, 2.0])
            k.wait_for_data()
            deadline = time.monotonic() + 5
            while not seen and time.monotonic() < deadline:
                time.sleep(0.05)
            self.assertTrue(seen)
            # Streams are not reopened by reconnect; reopen() starts a new run.
            with self.assertRaises(errors.ConnectionClosed):
                for _ in range(100):
                    s.append(x=[1.0])
                    s.flush()
            s.reopen()
            s.append(x=[1.0, 2.0])
            s.flush()
            self.assertEqual(s.frame_count, 2)
            s.close()
        finally:
            k.close()

    def test_restart_only_what_pykst_started(self):
        k = pykst.start(kst=KST, headless=True, keep=False)
        try:
            other = pykst.connect(path=k.socket)
            try:
                with self.assertRaises(errors.PykstError):
                    other.reconnect(restart=True)
            finally:
                other.close()
        finally:
            k.close()

    def test_auto_reconnect(self):
        k = pykst.start(kst=KST, headless=True, keep=False)
        try:
            other = pykst.connect(path=k.socket, auto_reconnect=True)
            other._conn.close()   # as if the connection were lost; kst runs on
            self.assertFalse(other.connected)
            self.assertTrue(other.tabs())   # reconnects first
            self.assertTrue(other.connected)
            other.close()
        finally:
            k.close()


@unittest.skipUnless(KST, "no kst binary (set KST_BINARY)")
class TestAsyncAndDisplay(unittest.TestCase):
    """Sections 13.8.2 and 13.8.4."""

    def setUp(self):
        self.k = pykst.start(kst=KST, headless=True, keep=False)

    def tearDown(self):
        self.k.close()

    def test_async(self):
        import asyncio
        k = self.k
        w = k.watch(data=True)   # made before the loop runs: binds when first awaited

        async def main():
            got = asyncio.Event()
            calls = []

            @k.on("data")
            async def changed(ev):
                await asyncio.sleep(0)
                calls.append(ev.kind)
                got.set()

            v = await k.call_async("object.create", {"type": "editable_vector", "props": {"values": [1, 2]}})
            await k.wait_for_data_async()
            ev = await w.next_async(timeout=5)
            self.assertIsNotNone(ev)
            self.assertEqual(ev.kind, "data")
            await asyncio.wait_for(got.wait(), 5)
            self.assertIn("data", calls)
            png = await k.export_async(format="png", size=(100, 80))
            self.assertTrue(png.startswith(b"\x89PNG"))
            return v

        self.assertTrue(asyncio.run(main())["handle"].startswith("V"))
        w.close()
        with self.assertRaises(RuntimeError):   # an async handler needs a running loop
            @k.on("data")
            async def nowhere(ev):
                pass

    def test_async_handler_errors_are_logged(self):
        import asyncio
        k = self.k

        async def main():
            done = asyncio.Event()

            @k.on("data")
            async def broken(ev):
                done.set()
                raise ValueError("boom")

            with self.assertLogs("pykst", level="ERROR") as logs:
                k.editable_vector(values=[1.0])
                await k.wait_for_data_async()
                await asyncio.wait_for(done.wait(), 5)
                await asyncio.sleep(0.1)
            self.assertTrue(any("boom" in line or "broken" in line for line in logs.output))

        asyncio.run(main())

    def test_wait_closed(self):
        import asyncio
        k = self.k

        async def main():
            waiter = asyncio.ensure_future(k.wait_closed())
            await asyncio.sleep(0.1)
            self.assertFalse(waiter.done())
            k.quit()
            await asyncio.wait_for(waiter, 10)

        asyncio.run(main())

    def test_display(self):
        k = self.k
        p = k.plot()
        p.add(object=k.curve(x=k.editable_vector(values=[0.0, 1, 2]), y=k.editable_vector(values=[0.0, 1, 4])))
        k.wait_for_data()
        png = p._repr_png_()
        self.assertTrue(png.startswith(b"\x89PNG"))
        old = pykst.display_size
        try:
            pykst.display_size = (200, 100)
            snap = k.snapshot()
            self.assertIsInstance(snap, pykst.Snapshot)
            self.assertEqual(snap._repr_png_(), snap.png)
            import struct
            self.assertEqual(struct.unpack(">II", snap.png[16:24]), (200, 100))
        finally:
            pykst.display_size = old


@unittest.skipUnless(KST, "no kst binary (set KST_BINARY)")
class TestPyplot(unittest.TestCase):
    """Section 13.8.5."""

    @classmethod
    def setUpClass(cls):
        import pykst.pyplot as plt
        cls.plt = plt
        cls.dir = tempfile.mkdtemp(prefix="pykst-pyplot-")
        cls.k = pykst.start(kst=KST, headless=True, keep=False)

    @classmethod
    def tearDownClass(cls):
        cls.k.close()
        shutil.rmtree(cls.dir, ignore_errors=True)

    def setUp(self):
        self.k.clear()
        self.plt.use(self.k)

    def test_plots(self):
        plt, k = self.plt, self.k
        x = np.linspace(0, 10, 101)
        top = plt.subplot(2, 1, 1)
        c = plt.plot(x, np.sin(x), "r--", label="sin")
        self.assertEqual(c.color, "#ff0000")
        self.assertEqual(c.line_style, "dash")
        self.assertTrue(c.has_lines)
        pts = plt.plot(x, np.cos(x), "bo")
        self.assertTrue(pts.has_points)
        self.assertFalse(pts.has_lines)
        plt.title("waves")
        plt.xlabel("t")
        plt.grid(True)
        lg = plt.legend()
        self.assertEqual(top.legend.handle, lg.handle)
        self.assertEqual(top.title, "waves")
        self.assertTrue(top.x_major_grid)
        bottom = plt.subplot(212)
        self.assertNotEqual(bottom.handle, top.handle)
        self.assertEqual(plt.subplot(2, 1, 1).handle, top.handle)   # the same place, the same plot
        plt.subplot(2, 1, 2)
        plt.semilogy(x, np.exp(x), "k.")
        self.assertTrue(plt.gca().y_log)
        plt.ylim(1, 1e4)
        self.assertEqual(plt.ylim(), (1.0, 1e4))
        lbl = plt.text(2, 100, "here")
        self.assertEqual(lbl.parent.handle, bottom.handle)
        self.assertAlmostEqual(lbl.data_pos[1], 100, places=3)
        top_w, top_h = top.size
        self.assertAlmostEqual(top_h, 0.5, places=2)
        self.assertLess(top.pos[1], bottom.pos[1])   # row 1 above row 2
        out = os.path.join(self.dir, "waves.png")
        plt.savefig(out, size=(400, 300))
        with open(out, "rb") as f:
            self.assertTrue(f.read(8).startswith(b"\x89PNG"))
        plt.show()   # not in a notebook: nothing
        plt.clf()
        self.assertEqual(k.objects(type="plot"), [])

    def test_plot_y_only_and_errorbar(self):
        plt = self.plt
        c = plt.plot([1.0, 4.0, 9.0])
        self.assertEqual(list(c.x.values), [0.0, 1.0, 2.0])
        e = plt.errorbar([1, 2, 3], [1, 4, 9], yerr=0.5)
        self.assertEqual(list(e.y_error.values), [0.5, 0.5, 0.5])
        self.assertEqual(e.y_minus_error, e.y_error)   # symmetric: kst draws only + without it
        self.assertIsNone(e.x_error)
        with self.assertRaises(ValueError):
            plt.plot([1, 2], [1, 2], "q")

    def test_hist_and_imshow(self):
        plt, k = self.plt, self.k
        h, c = plt.hist(np.arange(100.0), bins=5, range=(0, 100))
        k.wait_for_data()
        self.assertEqual(list(h.counts.values), [20, 20, 20, 20, 20])
        self.assertTrue(c.has_bars)
        a = np.array([[1.0, 2.0], [3.0, 4.0]])
        im = plt.imshow(a, cmap="gray", vmin=0, vmax=5)
        self.assertEqual(im.palette, "grayscale")
        # Row 0 on top: kst holds the rows flipped (its row 0 is at y_min).
        self.assertEqual(im.matrix.values.tolist(), [[3.0, 4.0], [1.0, 2.0]])
        low = plt.imshow(a, origin="lower")
        self.assertEqual(low.matrix.values.tolist(), a.tolist())


@unittest.skipUnless(KST, "no kst binary (set KST_BINARY)")
class TestTourNotebook(unittest.TestCase):
    """examples/notebook/tour.ipynb runs from top to bottom (needs nbclient and ipykernel)."""

    def test_tour(self):
        try:
            import nbclient
            import nbformat
        except ImportError:
            self.skipTest("nbclient is not installed")
        here = os.path.dirname(os.path.abspath(__file__))
        path = os.path.join(here, "..", "examples", "notebook", "tour.ipynb")
        nb = nbformat.read(path, as_version=4)
        env = {"KST_BINARY": KST, "QT_QPA_PLATFORM": "offscreen",
               "PYTHONPATH": os.path.join(here, "..", "src")}
        old = {k: os.environ.get(k) for k in env}
        os.environ.update(env)
        try:
            nbclient.NotebookClient(nb, timeout=120, kernel_name="python3").execute()
        finally:
            for k, v in old.items():
                if v is None:
                    os.environ.pop(k, None)
                else:
                    os.environ[k] = v
        pngs = [o for c in nb.cells if c.cell_type == "code" for o in c.get("outputs", [])
                if "image/png" in o.get("data", {})]
        self.assertGreaterEqual(len(pngs), 5)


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
        # kst answers session.quit first and exits a moment later: a request sent at
        # once can still be answered.
        self.assertTrue(k._conn.wait_closed(10))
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
                # connect(file=...): the session that has this file open (section 10.7).
                kst_file = os.path.join(runtime, "listed.kst")
                k.save(kst_file)
            old_cwd = os.getcwd()
            os.chdir(runtime)
            try:
                with pykst.connect(file="listed.kst") as k:
                    self.assertEqual(k.session_info()["pid"], process.pid)
            finally:
                os.chdir(old_cwd)
            with self.assertRaises(errors.NotRunning):
                pykst.connect(file=os.path.join(runtime, "other.kst"))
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
