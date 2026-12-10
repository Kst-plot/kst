Exporting plots
===============

:meth:`k.export() <pykst.Client.export>` renders tabs, or a single plot, to
PNG, JPEG, SVG, PDF or any other format kst's ``session_info()["export_formats"]``
lists. It works the same with a window or without one, and never prints.

.. code-block:: python

   with kst.start(headless=True, keep=False) as k:
       k.open("daily_report.kst")
       k.wait_for_data()
       k.export("report.pdf", tabs="all", size=(800, 600))   # one page per tab
       png = k.export(format="png", tabs="Power")            # bytes, no file

With a file name, kst writes the file (on its own machine; relative names
are relative to the script) and ``export`` returns the list of files
written. Without one, ``export`` returns the file's contents as ``bytes``
(a list of them for several tabs).

``format``
   Default: the file name's suffix, else ``png``.

``tabs``
   A tab's index or name, a list of them, or ``"all"``. Default: the current
   tab. A PDF of several tabs has one page each; other formats make one file
   per tab, named ``<base>_<tab name>.<suffix>``.

``item``
   A plot (or other view item) to export on its own, instead of tabs.

``size``
   ``(width, height)`` in pixels, or in points for PDF and SVG. Either may be
   0 to keep the aspect ratio. Default: the size on screen. A kst without a
   window has no meaningful size on screen, so give one.

Errors are exceptions: an unknown format or tab raises
:class:`~pykst.InvalidParams`, a file that cannot be written
:class:`~pykst.OperationFailed`.
