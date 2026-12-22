Menus, clicks and zooms
=======================

A script can add entries to kst's menus and toolbar, and hear about the
user's clicks and zooms. This turns a script into a tool the user drives
from the kst window: zoom in on a feature, right-click it, choose the
script's *Fit* entry.

Actions
-------

:meth:`k.action() <pykst.Client.action>` adds an entry; used as a decorator,
the function runs each time the user chooses it:

.. code-block:: python

   k = kst.connect()

   @k.action("Fit Lorentzian", where="curve")
   def fit(ev):
       d = ev.curve.data(x_range=ev.x_range)     # the samples in view
       ...

   k.run_forever()

``where`` says where the entry goes:

``"plot"``
   A plot's context menu (right-click).
``"curve"``
   A plot's context menu, acting on a curve: the one under the cursor, else
   one the user picks from a submenu of the plot's curves.
``"image"``
   Likewise, for images.
``"toolbar"``
   kst's *Scripts* toolbar, shown while some script has entries there.
``"menu"``
   kst's *Scripts* menu, likewise.

The function gets an :class:`pykst.ActionEvent`: the plot (for the toolbar
and the Scripts menu, the plot under the mouse, else the one last clicked or
zoomed), the curve or image, the ranges the plot shows (``x_range``,
``y_range``), where the menu was opened (``point``) and, for a checkable
entry, its new state (``checked``). Its objects are pykst objects, ready to
use.

Without a function, ``k.action()`` returns the :class:`pykst.Action`, to
decorate later or to change:

.. code-block:: python

   run = k.action("Start run", where="toolbar", checkable=True,
                  icon="media-playback-start")

   @run.triggered
   def toggle(ev):
       start() if ev.checked else stop()

   run.enabled = False         # greyed out
   run.text = "Run"
   run.remove()

``icon`` is a name from the desktop's icon theme, or an image: a
``pathlib.Path`` or the bytes of a PNG, SVG, ... file (at most 1 MiB). In the
toolbar an entry with an icon shows the icon, with the text as its tooltip.

The entries belong to the script: they go away when it disconnects (or
ends), and they are never saved with the session. Several scripts can add
entries at once; the tooltip says which script an entry is from, by the
script's file name (``connect(client_name=...)`` changes it).

Clicks and zooms
----------------

.. code-block:: python

   @k.on("click")
   def clicked(ev):            # a pykst.ClickEvent
       print(ev.plot, ev.point, ev.curve, ev.image)

   @k.on("range")
   def zoomed(ev):             # a pykst.RangeEvent: one call per plot
       print(ev.plot, ev.x_range, ev.y_range)

   k.run_forever()

A click is a left click without a drag. Its event has the point in data
coordinates and in pixels, the keys held (``ev.modifiers``), the curve
within a few pixels of it, if any, and for an image the element hit
(``ev.image.index``, ``ev.image.value``).

A range event comes when a plot is zoomed: by the user, by a script or
through a tied zoom. When a plot scales itself to new data it does not:
that is not something the user did (watch ``ui`` notifications, see
:doc:`live`, for that). Zooms close together are merged: a script that was
busy sees the latest ranges of each plot.

Unlike the ``data`` and ``ui`` notifications, action and click events are
never merged: each one is delivered, in order.

The same events come from a :class:`pykst.Watcher`, for a script that
prefers a loop to callbacks:

.. code-block:: python

   with k.watch(data=False, clicks=True, ranges=True, actions=True) as w:
       for ev in w:
           if ev.kind == "click":
               ...

An event from before the session was replaced (New Session, a .kst file
opened) has ``stale = True`` and no objects.

Fetching what is in view
------------------------

:meth:`Curve.data() <pykst.Curve.data>` returns a curve's samples inside an x
and/or y range, as NumPy arrays: ``x``, ``y`` and ``index`` (each sample's
position in the curve), and with ``errors=True`` the error vectors the curve
has. kst selects them, so only those samples are sent:

.. code-block:: python

   d = curve.data(x_range=plot.x_range)
   peak = d["x"][d["y"].argmax()]

Scripts a session starts
------------------------

A session can name scripts that kst starts when it is opened (*File →
Session Scripts...*, or :attr:`k.scripts <pykst.Client.scripts>`), for
example an alert script that belongs with a monitoring session:

.. code-block:: python

   k.scripts = ["python3 alert.py --limit 45",
                {"command": "./producer", "restart": "on_crash"}]
   k.save("monitor.kst")

The command is split into words like a shell would, but no shell runs it:
for pipes or variables, name the shell (``sh -c '...'``). It runs in the
folder of the .kst file; relative paths are relative to it. Name the
interpreter (``python3 alert.py``, ``venv/bin/python alert.py``), or give
the script a ``#!`` line and make it executable. kst sets
``$KST_SESSION``, so :func:`pykst.connect` finds the right kst, and
``$KST_SESSION_FILE``. The script's output goes to kst's log. kst stops it
(SIGTERM, then SIGKILL) when the session is closed; with
``"restart": "on_crash"`` it restarts it when it fails.

Opening a session never runs anything without the user's say: the first
time, kst shows the commands and asks: *Run Once*, *Run and Trust* or
*Don't Run*. *Run and Trust* remembers the command for that folder, so the
session starts it without asking from then on; another folder or a changed
command asks again. *File → Session Scripts...* shows the scripts and their
state, starts and stops them, and lists what is trusted.

A kst without a window cannot ask, so it runs none, unless it is started
with ``--run-session-scripts`` (``pykst.start(run_session_scripts=True)``):
that runs them all, like *Run Once*, and remembers nothing.
:meth:`k.session_scripts() <pykst.Client.session_scripts>` tells their
state.

``examples/battery_session.py`` makes such a session to try: ``battery.kst``,
whose script ``battery_alert.py`` writes live data, raises alarms and adds an
*Alarms* toggle to the Scripts toolbar (see :doc:`examples`).
