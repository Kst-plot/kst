Coming from pykst 2
===================

pykst 3 is a new library, not an update of the pykst of kst 2.x. Scripts
written for the old one need to be rewritten.

What changed
------------

* Python 3 only, with no dependencies (the old pykst needed NumPy and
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

Not there yet
-------------

These parts of the old pykst have no replacement in this version; they are
planned for later ones:

* vectors and matrices from NumPy arrays (editable vectors), and reading a
  vector's values into Python;
* exporting plots to image files from a script. Meanwhile, save a session
  and render it with ``kst --headless FILE.kst --png FILE.png``;
* images (matrices shown as images), cross spectra, filters and fits;
* labels, legends, boxes, lines, arrows, pictures and the other view items
  besides plots;
* options for data source plugins (see :doc:`objects`).

Gone
----

* ``pykstplot``, the small matplotlib.pyplot-like interface, is not part of
  pykst 3.
* Buttons and line edits that scripts could put in kst's window.
