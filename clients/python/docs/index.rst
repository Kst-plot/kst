pykst: script kst from Python
=============================

pykst controls `kst <https://kst-plot.kde.org/>`_, the plotting program for
large and live data sets, from Python 3. A script can open data files,
create vectors, equations, histograms and spectra, fit and filter data
with kst's plugins, lay out plots, and save
the session, in a kst window the user then works with, or in a kst without
a window. NumPy arrays go in as vectors, matrices and images, and come back
out; plots export to files or to bytes.

.. code-block:: python

   import pykst as kst

   k = kst.connect(start=True)        # the running kst, or a new kst window

   ds = k.data_source(file="data.dat")
   x = k.data_vector(data_source=ds, field="Column 1")
   y = k.data_vector(data_source=ds, field="Column 2")
   p = k.plot(title="y against x")
   p.add(object=k.curve(x=x, y=y, color="red"))

pykst 3 is a new library for kst 3.3 and later. It talks to kst over a local
socket using kst's scripting protocol, needs only NumPy besides Python's
standard library, and replaces the Python 2 pykst of kst 2.x (see
:doc:`changes`).

.. toctree::
   :maxdepth: 2

   install
   sessions
   objects
   views
   arrays
   plugins
   export
   live
   interaction
   streams
   batches
   pyplot
   notebooks
   examples
   changes
   reference
