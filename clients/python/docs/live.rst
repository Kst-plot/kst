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

Reacting to new data
--------------------

A script that watches data (an alarm, a running summary) reads values with
the ordinary properties, whenever it likes: kst does not push values. What
kst offers is word that looking again is worthwhile, so the script need not
poll blindly. There are two kinds of news:

``data``
    an update cycle changed something: new data, objects edited, created or
    deleted;
``ui``
    the view changed: zoom, autoscale following new data, layout, tabs, the
    window's size.

The news is only for efficiency. A script that checks on its own timer gets
the same answers.

:meth:`k.watch() <pykst.Client.watch>` returns a :class:`~pykst.Watcher`. Iterate
over it to wait for news, ask for the next with a timeout, or take what has
come without waiting:

.. code-block:: python

   lim = k.data_vector(data_source=ds, field="TEMP_BATT", count_from_end=True,
                       num_frames=50, temporary=True)
   with k.watch(data=True) as w:
       for ev in w:                       # waits for the next news
           if lim.max > 45:
               k.notify("Battery over temperature", level="error")

   ev = w.next(timeout=0.5)               # None if nothing came in 0.5 s
   for ev in w.poll():                    # what has come, at once (maybe nothing)
       ...

News that arrives while the script is busy is merged: when it looks again,
there is at most one ``data`` and one ``ui`` event waiting. Their number
means nothing; do not count them.

``ev.reset`` is true when kst started over since the watcher's previous event
(New Session, a .kst file opened, :meth:`~pykst.Client.clear`): the objects
the script made or looked up are gone, and it should make them again.

Callbacks
~~~~~~~~~

Instead of a loop, functions can be called for each event, in a pykst thread:

.. code-block:: python

   @k.on("data")
   def check(ev):
       if lim.max > 45:
           k.notify("Battery over temperature", level="error")

   @k.on("reset")
   def again(ev):
       ...                                # make the objects again

   k.run_forever()                        # until kst goes, k.stop() or Ctrl-C

The main thread is free for other work if it does not call ``run_forever``.
Callbacks run one at a time; anything they share with the main thread
needs the usual care.

Every sample: reading by frame
------------------------------

A scalar or a vector's ``max`` says what is true *now*; something that
happened between two looks can be missed. A data vector's samples carry
their history. :meth:`DataVector.reader` returns a :class:`~pykst.FrameReader`
whose :meth:`~pykst.FrameReader.read` gives every sample since the previous
read, however long ago that was:

.. code-block:: python

   new = v.reader(new_only=True)
   for ev in k.watch():
       samples = new.read()               # NumPy array; empty if nothing new
       if new.missed:
           print(f"{new.missed} frames went by unread")

A vector that keeps only its last frames (``count_from_end``) may move past
frames before they are read; :attr:`~pykst.FrameReader.missed` counts them.

Conditions over time
~~~~~~~~~~~~~~~~~~~~

:func:`pykst.conditions.sustained` builds on this for "above 15 A for more
than 2 s":

.. code-block:: python

   over = kst.conditions.sustained(lambda i: i > 15, i_rw, seconds=2.0, time=t)
   for ev in k.watch():
       for episode in over.update():
           k.notify(f"i_rw above 15 A for {episode.duration:.1f} s", level="error")

kst can also watch a condition by itself, sample by sample, with an
:class:`~pykst.EventMonitor` (``k.event_monitor(expression="[V3] > 15")``):
its ``matches`` count grows with each matching sample, and it can log them.

Temporary objects
-----------------

Objects a watching script needs only for itself can be ``temporary=True``:
kst deletes them when the script disconnects (also when it crashes) and
never saves them. If something permanent comes to use one (a curve the user
makes from it in kst, say), it becomes permanent. Making or changing only
temporary objects does not mark the session as modified, so kst does not
ask to save a session a script only watched.

``replace=True`` with a ``name`` reuses the object of that name if there is
one, setting the given properties on it, so a script run again does not
add another copy.

Messages
--------

:meth:`k.notify() <pykst.Client.notify>` shows a message in kst's status bar:
``"info"`` plain, ``"warning"`` orange, ``"error"`` red (warnings and errors
also go to kst's log).

The view
--------

``p.x_range`` and ``p.y_range`` are the ranges a plot shows, also while it
scales itself to the data. With ``k.watch(ui=True)``, a script hears when they
(or anything else on screen) may have changed.

Examples
--------

:doc:`examples` has ``live_sine.py``, which writes a growing file and plots
it as it grows, and ``alert.py``, which watches one and raises alarms.
