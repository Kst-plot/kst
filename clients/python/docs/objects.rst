Objects
=======

Everything in a kst session is an object of a kst type: data sources,
vectors, scalars, strings, matrices, equations, histograms, spectra, fits
and other plugins (see :doc:`plugins`), curves, images, plots, and labels
and the other view items (see :doc:`views`). pykst has a class for each type (:class:`~pykst.DataVector`,
:class:`~pykst.Curve`, :class:`~pykst.Plot`, ...) and a method on the client
to create one, named after the type:

.. code-block:: python

   ds = k.data_source(file="data.dat")
   x = k.data_vector(data_source=ds, field="Column 1")
   v = k.generated_vector(from_=0, to=10, num_samples=101)
   e = k.equation(equation="x^2", x=v)
   c = k.curve(x=e.x_out, y=e.y_out, color="red", line_width=2)
   p = k.plot(title="x squared")
   p.add(object=c)

The arguments of these methods are the type's properties; the
:doc:`reference` lists them, with their defaults. Arguments that are Python
keywords get a trailing underscore (``from_``).

Properties
----------

Properties are read from and written to kst whenever they are used; pykst
keeps no copies.

.. code-block:: python

   print(x.length, x.mean)
   c.color = "blue"
   p.y_log = True
   p.x_range = (0, 2)             # setting a range fixes the axis
   x.set(start=100, num_frames=500)          # several at once
   x.get("length", "min", "max")             # -> dict

Values:

* colours are names (``"red"``, ``"darkblue"``) or ``"#rrggbb"``; kst
  returns ``"#rrggbb"``;
* choices (``line_style``, ``x_zoom_mode``, ...) are strings, e.g.
  ``"dash_dot"``; the reference lists the values;
* ranges, positions and sizes are pairs ``(a, b)``;
* NaN and infinities are Python floats;
* relative file names are made absolute (against the script's current
  directory) before they are sent, since kst may run elsewhere;
* arrays (a vector's or matrix's ``values``) are NumPy arrays (see
  :doc:`arrays`);
* a property that refers to another object (a curve's ``x``, a data
  vector's ``data_source``) takes and returns pykst objects.

Data objects (equations, histograms, spectra) have their outputs as
properties: ``e.x_out``, ``e.y_out``, ``hist.bins``, ``hist.counts``,
``spectrum.frequency``, ``spectrum.spectrum``.

kst computes in its update cycle, so a newly created vector, or the output
of a new equation, holds a placeholder until kst has read or computed it.
Call :meth:`k.wait_for_data() <pykst.Client.wait_for_data>` before reading
values that depend on new objects (see :doc:`live`).

Data files
----------

``k.data_source(file=...)`` opens a file with whichever of kst's data
source plugins reads it, using that plugin's settings: its defaults, or the
settings saved for that file in kst's GUI (for example from the ASCII
configuration dialog). ``ds.fields`` lists the vector fields. With the
ASCII reader's defaults, the columns of a text file are ``"Column 1"``,
``"Column 2"``, ...; names from a header line are used if that has been set
up for the file in kst.

``k.ascii_source(file=...)`` opens a text file with the ASCII reader and
takes its options, as kst's ASCII configuration dialog does:

.. code-block:: python

   ds = k.ascii_source(file="run.txt", data_line=3, read_field_names=True,
                       field_names_line=2, column_delimiter=",")
   ds.data_line = 4          # read again with the new option

Lines count from 1. Options set from a script are kept the way the dialog
keeps them: in the session file, and in kst's settings for that file, so
kst opens the file with them next time. Opening a session file uses the
options saved in it and never changes kst's settings.
``k.ssdb_source(file="ssdb://host:port", frame_rate=10)`` does the same for
the telemetry database reader (``frame_rate``, ``cache_budget_mb``).

:meth:`k.data_range() <pykst.Client.data_range>` is kst's Range menu for
every data vector at once: ``"back"``, ``"forward"`` (``scale=`` the
fraction of the range shown), ``"read_from_end"``, ``"read_to_end"``,
``"reload"``.

``data_vector`` reads a field: by default all of it. ``start`` and
``num_frames`` select frames; ``count_from_end=True`` with ``num_frames``
keeps the last frames (a scrolling window); ``skip`` reads one frame in
every ``skip``.

Handles and names
-----------------

Each object has a *handle*, kst's short name, as shown in kst's data
manager: ``V3`` for a vector, ``P2`` for a plot, ``DS1`` for a data source.
``k["V3"]`` gets the object with that handle. Objects also have a
descriptive ``name``, chosen automatically unless set:

.. code-block:: python

   y = k.data_vector(data_source=ds, field="Column 2", name="signal")
   k.objects(type="vector", name="signal")     # -> [y]
   k.objects(type="plot")                      # every plot
   k.objects(tab=0)                            # what is on the first tab

Handles stay valid while the object exists. They start over after
:meth:`~pykst.Client.open` or :meth:`~pykst.Client.clear`, so they are only
meaningful in the session they came from.

Deleting
--------

``obj.delete()`` deletes an object. If others use it (a curve uses its
vectors), it raises :class:`pykst.InUse`, whose ``used_by`` lists them;
``obj.delete(cascade=True)`` deletes those too, and returns the handles
deleted.

Plots and layout
----------------

``k.plot()`` adds a plot to the current tab's automatic layout; with
``pos`` and ``size`` (fractions of the tab: ``pos=(0.5, 0.5)`` is the
centre) it is placed there instead. ``tab=`` puts it on another tab.
``p.add(object=curve)`` shows a curve, ``p.remove(object=curve)`` stops
showing it, and ``p.auto_zoom()`` zooms to all the data.
:meth:`k.cleanup_layout(columns=2) <pykst.Client.cleanup_layout>`
rearranges a tab's plots in a grid.

Types pykst does not know
-------------------------

A kst newer than pykst may have types pykst has no class for. Their objects
come back as the nearest class pykst knows, and ``k.create("type_name",
...)``, ``obj.get(...)``, ``obj.set(...)`` and ``obj.call(...)`` work with
any type, property or method by name. :meth:`k.describe()
<pykst.Client.describe>` returns kst's full list of types.
