# pykst in Jupyter: a tour

`tour.ipynb` tries pykst's notebook features one cell at a time: plots shown in the
notebook, a label pinned to the data, `pykst.pyplot`, asyncio, and reconnecting after
kst quits. Each cell says what you should see.

## Setting up (once)

Jupyter goes into a virtual environment of its own, so nothing is installed system-wide:

    python3 -m venv ~/jvenv
    ~/jvenv/bin/pip install jupyterlab numpy

## Running the tour

From the top of kst's source tree, with kst built in `build/`:

    PYTHONPATH=$PWD/clients/python/src KST_BINARY=$PWD/build/bin/kst \
        ~/jvenv/bin/jupyter lab clients/python/examples/notebook/tour.ipynb

`PYTHONPATH` makes the notebook use this tree's pykst, and `KST_BINARY` this tree's kst.
Jupyter opens in the browser. Run the cells in order with Shift+Enter; the first one
opens a kst window that belongs to the notebook and closes with it.

Things to try besides the cells:

- re-run a cell that ends with `p` after changing the plot in kst's window: the picture
  follows (it is taken when the cell runs);
- *Kernel → Restart Kernel*: kst's window closes, since the notebook started it;
- start kst yourself, and replace the first cell's `pykst.start(keep=False)` with
  `pykst.connect()`: the notebook then draws in your kst and leaves it open.

## Running it as a test

With `nbclient` (`~/jvenv/bin/pip install nbclient ipykernel`), the pykst tests run the
whole notebook, without a window:

    cd clients/python
    KST_BINARY=../../build/bin/kst ~/jvenv/bin/python -m unittest tests.test_pykst.TestTourNotebook

Without `nbclient` that test is skipped.
