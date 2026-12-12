Coming from pykst 2
===================

pykst 3 is a new library, not an update of the pykst of kst 2.x. Scripts
written for the old one need to be rewritten.

What changed
------------

* Python 3 only; NumPy is its one dependency (the old pykst also needed
  SciPy).
* It talks to kst over kst's scripting protocol, a documented protocol
  that other languages can use too (there is a Rust client, kstrs).
* Classes and arguments follow kst's object types and properties as kst
  describes them, and are generated from that description, so every type
  and property is covered and documented the same way.
* Connecting and starting kst: :func:`pykst.connect` and
  :func:`pykst.start` replace ``pykst.Client("name")`` (see
  :doc:`sessions`).
* Several changes can be sent at once (:doc:`batches`), and errors are
  exceptions that say what went wrong.
* NumPy arrays: ``EditableVector`` and ``EditableMatrix`` take ``values=``
  (the old ``setValue``/``load`` methods) and every vector and matrix has
  ``.values`` (the old ``get_numpy_array``). Matrices are ``(height,
  width)`` arrays with row 0 at the bottom (see :doc:`arrays`).
* Fits, filters and the other plugins have a class each
  (``k.gaussian_fit(x=x, y=y)``; see :doc:`plugins`) instead of
  ``new_plugin`` and ``new_linear_fit``-style methods.
* Export: :meth:`Client.export <pykst.Client.export>` writes PNG, SVG,
  PDF, ... or returns the bytes (see :doc:`export`).

Not there yet
-------------

These parts of the old pykst have no replacement in this version; they are
planned for later ones:

* labels, legends, boxes, lines, arrows, pictures and the other view items
  besides plots;
* options for data source plugins (see :doc:`objects`).

Gone
----

* ``pykstplot``, the small matplotlib.pyplot-like interface, is not part of
  pykst 3.
* Buttons and line edits that scripts could put in kst's window.
