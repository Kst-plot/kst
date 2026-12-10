Live data
=========

kst re-reads data files as they grow, and recomputes everything that
depends on them. A script sets up the plots once; it does not need to do
anything to keep them up to date.

.. code-block:: python

   ds = k.data_source(file="/data/run42.dat")
   t = k.data_vector(data_source=ds, field="Column 1", count_from_end=True, num_frames=1000)
   y = k.data_vector(data_source=ds, field="Column 2", count_from_end=True, num_frames=1000)
   p = k.plot()
   p.add(object=k.curve(x=t, y=y))

``count_from_end=True`` with ``num_frames`` shows the last frames, so the
plot scrolls; without them the vectors read the whole file, and grow.

Waiting for data
----------------

kst reads files and computes in its *update cycle*, which runs on its own
schedule (at most once every ``k.update_period_ms``). What a script reads is
what the last cycle produced. In particular, a vector created a moment ago holds
a placeholder until the next cycle.

:meth:`k.wait_for_data() <pykst.Client.wait_for_data>` runs an update cycle
now and returns when it is done: files re-read, vectors read, equations and
spectra recomputed. Call it before reading values that depend on new
objects or new data:

.. code-block:: python

   y = k.data_vector(data_source=ds, field="Column 2")
   k.wait_for_data()
   print(y.length, y.mean)

It returns promptly even while a file is still growing: it reads what is
there now.

Pausing
-------

``k.paused = True`` stops kst from re-reading data sources (like the pause
button); ``wait_for_data`` still reads them when called.

Example
-------

:doc:`examples` has ``live_sine.py``, which writes a growing file and plots
it as it grows.
