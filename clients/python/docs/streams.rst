Streaming data from a program
=============================

A program that produces data, such as a simulation, an instrument reader or a
data acquisition loop, can send it to kst directly, without writing a file.
kst shows it as a data source named ``IPC:<name>`` that behaves like a file
growing on disk: vectors, matrices, scalars and strings are made on it as on
any other data source, and plots follow the new data.

.. code-block:: python

   import numpy as np
   import pykst as kst

   k = kst.connect(start=True)
   s = k.stream("sim1",
                fields=[kst.field("t", quantity="Time", units="s"),
                        kst.field("x", spf=10, dtype="f4", quantity="Position", units="m"),
                        kst.matrix_field("camera", dtype="u2", x_step=0.1, y_step=0.1)],
                scalars={"gain": 2.5}, strings={"config": "fast"},
                buffer_frames=1_000_000)

   t = k.data_vector(data_source=s.data_source, field="t", count_from_end=True, num_frames=10000)
   x = k.data_vector(data_source=s.data_source, field="x", count_from_end=True, num_frames=10000)
   k.plot().add(object=k.curve(x=t, y=x))

   while running:
       tt, xx, img = step()             # 33 frames: shapes (33,), (330,), (33, 480, 640)
       s.append(t=tt, x=xx, camera=img)
   s.close()

Frames and fields
-----------------

The data is a sequence of *frames*, numbered from 0. The layout, fixed when
the stream is opened, says what each frame holds:

* vector fields (:func:`pykst.field`): ``spf`` samples per frame (default 1),
  kept as ``dtype``: ``"f8"`` (the default), ``"f4"``, ``"i8"``, ``"i4"``,
  ``"i2"``, ``"i1"``, ``"u8"``, ``"u4"``, ``"u2"`` or ``"u1"``. A plain
  name is a field of one ``f8`` sample per frame;
* matrix fields (:func:`pykst.matrix_field`): one matrix per frame, whose
  size may change from frame to frame, with a fixed geometry (``x_min``,
  ``y_min``, ``x_step``, ``y_step``);
* static ``scalars`` and ``strings``, fixed for the run, like a data file's
  constants.

``quantity`` and ``units`` give labels such as ``Position [m]`` on axes and
legends, as dirfiles do. kst adds an ``INDEX`` field, the frame number.

:meth:`Stream.append <pykst.Stream.append>` sends N complete frames: every
field, every time. A vector field takes ``N * spf`` values, a matrix field
an array of shape ``(N, height, width)``, or a list of N 2-d arrays when the
sizes differ. Values are converted to the field's dtype. Field names that are
not Python identifiers go in a dictionary: ``s.append({"x-1": a, "y": b})``.

The buffer
----------

kst keeps the newest frames in memory: the newest ``buffer_frames`` frames,
or the newest that fit in ``buffer_bytes`` bytes of samples (default 1 GiB,
or a quarter of the machine's memory if that is smaller). When it is full the
oldest frames are dropped; frame numbers keep counting, and vectors read
dropped frames as NaN. Use a "last N frames" vector (``count_from_end=True``)
for a scrolling plot.

Speed and back-pressure
-----------------------

:meth:`~pykst.Stream.append` does not wait for kst's answer: up to 8 appends
are in flight at once, and an error in one (for example a field with the
wrong number of values) is raised by a later call or by
:meth:`~pykst.Stream.flush`, which waits for all answers. If kst cannot keep
up, ``append`` blocks until it can; no data is dropped. A big append is sent
as several messages of whole frames.

kst stores the data as it arrives, whatever its window is doing: a busy plot,
an open dialog or a paused kst do not slow the producer. Plots follow at kst's
update rate. The stream uses a connection of its own, so the client ``k``
stays free, and its calls are not held up behind the data.

On one machine, kst takes several hundred MB/s; the example in
:doc:`examples` (three signals at 1 kHz, 20 times a second) uses a small
fraction of that.

Lifetime
--------

The data belongs to the producer, like a file it writes:

* Opening a stream again with the same name starts a new *run*: kst drops
  the old frames and numbering starts again at 0, as if the file had been
  truncated. The layout may change.
* Only one producer feeds a source at a time; another opening it gets
  :class:`pykst.InUse`. Different names are different sources.
* When the producer closes the stream or exits, the data stays in kst.
* Deleting the ``IPC:`` data source in kst, or opening another session,
  leaves the data alone while the producer is connected; a new
  ``IPC:<name>`` data source sees everything still buffered.
* The data is freed once it has neither a producer nor a data source in the
  session using it, or at once by :meth:`k.delete_stream()
  <pykst.Client.delete_stream>`.

A ``.kst`` file can refer to ``IPC:<name>``. Opened before any producer has
opened that source, the session still loads; its vectors fill in when a
producer opens the stream. So a script can open a saved layout, then start
sending, or the other way round. :meth:`k.ipc_source(file="IPC:sim1")
<pykst.Client.ipc_source>` makes the data source before the producer
exists; :class:`pykst.IpcSource` reports its state (``producer``, ``run``,
``frame_count``, ``first_frame``, ...), and :meth:`k.streams()
<pykst.Client.streams>` lists the sources.
