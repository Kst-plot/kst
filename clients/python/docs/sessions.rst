Sessions: connecting and starting kst
=====================================

Each running kst is a *session*. A script either connects to one that is
running or starts one of its own.

Connecting
----------

.. code-block:: python

   k = kst.connect()                 # the only kst running
   k = kst.connect("flight")         # the kst named "flight"
   k = kst.connect(start=True)       # the running kst, or start one
   k = kst.connect(file="run42.kst")  # the kst that has run42.kst open

:func:`pykst.connect` picks the session:

1. ``name``, if given: the session with that name (``kst --session-name
   flight``, or the name given to :func:`pykst.start`), or a socket path;
   Or ``file``: the session that has that .kst file open;
2. else ``$KST_SESSION``, which kst sets for programs it runs;
3. else the only session running. With several, it raises
   :class:`pykst.NotRunning` listing them, unless ``most_recent=True``,
   which picks the kst window used last.

With nothing to connect to it raises :class:`pykst.NotRunning`, or, with
``start=True``, starts a kst (keyword arguments for :func:`pykst.start` can
be given to ``connect``). This is the usual first line of a script: the
first run opens a kst window, and later runs add to the same window instead
of opening another.

:func:`pykst.sessions` lists the running sessions (name, pid, file, start
time, last time it had the focus, kst version).

Starting
--------

:func:`pykst.start` always starts a new kst. Two keywords say what kind:

``headless`` (default ``False``)
   Run kst without a window.

``keep`` (default ``True``)
   kst outlives the script, as an ordinary session that ``connect`` finds
   later, until it is quit (by closing its window, or :meth:`Client.quit
   <pykst.Client.quit>`). With ``keep=False`` the session is private (other
   scripts cannot find it) and kst exits when the script ends or the
   client is closed.

.. list-table::
   :header-rows: 1

   * - Call
     - Use
   * - ``start()``
     - A kst window that stays open after the script.
   * - ``start(keep=False)``
     - A window to watch while the script runs; it closes at the end.
   * - ``start(headless=True, keep=False)``
     - Batch jobs: build plots, save a session file, exit.
   * - ``start(headless=True)``
     - A kst without a window that stays in the background, for later
       scripts to connect to.

``name`` names the session (``connect`` finds it by that name). Starting a
kept session under a name that is already running raises
:class:`pykst.StartupFailed`; use ``connect(name, start=True)`` to reuse it.
``args`` passes more arguments to kst, for example a ``.kst`` file to open.

Closing
-------

``k.close()``, or the end of a ``with`` block or of the script, closes the
connection; kst keeps running unless it was started with ``keep=False``.
``k.quit()`` quits kst without asking to save.

.. code-block:: python

   with kst.start(headless=True, keep=False) as k:
       ...
       k.save("result.kst")

The session as a whole
----------------------

:meth:`~pykst.Client.save`, :meth:`~pykst.Client.open` and
:meth:`~pykst.Client.clear` act on the whole session, like kst's File menu,
without asking. Tabs: :meth:`~pykst.Client.tabs`,
:meth:`~pykst.Client.add_tab`, :meth:`~pykst.Client.rename_tab`,
:meth:`~pykst.Client.remove_tab`, and ``k.current_tab``.
:meth:`~pykst.Client.cleanup_layout` arranges a tab's plots in a grid.
If kst quits or crashes, :meth:`~pykst.Client.reconnect` connects again
(see :doc:`notebooks`).
``k.session_name``, ``k.paused`` and ``k.window_state`` can be read and set.
