# pykst

Script the [kst](https://kst-plot.kde.org/) plotting program from Python 3.

pykst talks to a running kst over a local socket, using kst's
[scripting protocol](https://invent.kde.org/graphics/kst-plot/-/blob/master/devel-docs/ipc_protocol.md). It needs kst 3.3.0 or later (protocol 1.x),
Python 3.9 or later and NumPy. (This is not the old Python 2 pykst of
kst 2.x.)

    pip install pykst

On Ubuntu with kst from the kst PPA, `sudo apt install python3-pykst`
instead (system Python does not take `pip install` outside a virtual
environment). The manual is at <https://pykst.readthedocs.io/>.

```python
import pykst as kst

k = kst.connect(start=True)            # the running kst, or a new kst window if there is none

ds = k.data_source(file="data.dat")
x = k.data_vector(data_source=ds, field="Column 1")
y = k.data_vector(data_source=ds, field="Column 2", num_frames=1000, count_from_end=True)
c = k.curve(x=x, y=y, color="red", line_width=2)
p = k.plot(title="y against x")
p.add(object=c)
p.y_log = True

k.wait_for_data()
print(y.length, y.mean)
```

* `connect()` finds the session: by name (`connect("flight")`), by
  `$KST_SESSION`, or the only one running. `pykst.sessions()` lists them.
  With `start=True` it starts a kst if none is running, so running the
  script again updates the same window instead of opening another.
* `start()` always starts a new kst. Two keywords say what kind:
  - `headless` (default `False`): run without a window.
  - `keep` (default `True`): kst outlives the script, as an ordinary session
    that `connect()` finds later and that stays until it is quit. With
    `keep=False` the session is private, and kst exits when the client
    closes or the script ends.

  So `start()` opens a kst window that stays; a batch job that saves a file
  uses `start(headless=True, keep=False)`; and `start(headless=True)` is a
  kst without a window that stays in the background for later scripts.
* Every kst type has a class (`DataVector`, `Curve`, `Plot`, ...) and a
  method on the client to create one (`k.data_vector(...)`). Properties are
  read from and written to kst on access. `k["V3"]` looks an object up by
  handle; `k.objects(type="vector", name="gyro x")` lists objects.
* Fits, filters and the other plugins of kst's Plugins menu have a class
  each too: `fit = k.gaussian_fit(x=x, y=y)`, then `fit.parameters.values`,
  `fit.fit`, `fit.residuals`. Scalar inputs take a number or a scalar.
* NumPy arrays go in as editable vectors and matrices
  (`k.editable_vector(values=a)`) and come back as `.values`;
  `k.export("plots.pdf")` writes plots to files or returns the bytes.
* `with k.batch(): ...` sends the writes in the block as one request.
* Errors from kst raise `pykst.KstError` subclasses (`NoSuchObject`,
  `InvalidParams`, `InUse`, ...); connection problems raise `NotRunning`,
  `ConnectionClosed`, `Timeout`, `KstUnresponsive`, `StartupFailed`.

## Documentation

The manual, at <https://pykst.readthedocs.io/>, is built from `docs/` (Sphinx): a guide to sessions, objects, arrays,
plugins, export, live data, batches and errors, the examples, notes for users of the old pykst, and the
reference. Build it with

    pip install sphinx
    tools/build_docs.py            # -> docs/_build/html/index.html

Runnable examples are in `examples/` of the source distribution; kst's tests run them.

## Development

The typed classes in `src/pykst/_generated.py` are generated from kst's
`describe`, checked in as `clients/describe.json`:

    tools/generate.py --dump --kst ../../build/bin/kst   # after changing kst's types
    tools/generate.py --check --kst ../../build/bin/kst  # what ctest runs

Tests run against a headless kst: `KST_BINARY=... python3 -m unittest discover -s tests`
(or `ctest -L clients` in kst's build directory).
