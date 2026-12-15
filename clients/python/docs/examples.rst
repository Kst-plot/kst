Examples
========

These scripts are in ``clients/python/examples``. kst's tests run each of
them, so they stay working.

A first plot
------------

An equation of a generated vector; no data files needed.

.. literalinclude:: ../examples/first_plot.py
   :language: python

A data file, histogram and spectrum
-----------------------------------

.. literalinclude:: ../examples/data_file.py
   :language: python

Live data
---------

Writes a file while kst plots it.

.. literalinclude:: ../examples/live_sine.py
   :language: python

Streaming from a simulation
---------------------------

Sends groups of frames to an IPC data source while kst plots them (see
:doc:`streams`).

.. literalinclude:: ../examples/simulation.py
   :language: python

Alerts
------

Watches live data and raises warnings and errors in kst's status bar.

.. literalinclude:: ../examples/alert.py
   :language: python

Batch: save a session without a window
--------------------------------------

.. literalinclude:: ../examples/batch_save.py
   :language: python

An image viewer
---------------

Shows images computed with NumPy and keeps replacing them, while the user
zooms.

.. literalinclude:: ../examples/image_viewer.py
   :language: python

Fitting a gaussian
------------------

Fits noisy data, and plots the fit over the data and the residuals below.

.. literalinclude:: ../examples/fit_gaussian.py
   :language: python

Smoothing with a boxcar filter
------------------------------

Filters a noisy signal, plots it, and changes the filter's width.

.. literalinclude:: ../examples/boxcar_filter.py
   :language: python

Batch export without a window
-----------------------------

Plots arrays and writes a multi-page PDF and PNGs; for cron jobs and CI.

.. literalinclude:: ../examples/batch_export.py
   :language: python
