Installing
==========

pykst needs Python 3.9 or later, NumPy 1.21 or later, and kst 3.3 or later
(development builds from 3.2.90 on).

pykst is in kst's source tree, in ``clients/python``. Install it from there:

.. code-block:: bash

   pip install --user clients/python

or, while developing kst, in editable mode, so changes to the tree are used
at once:

.. code-block:: bash

   pip install --user -e clients/python

Without installing, put ``clients/python/src`` on ``PYTHONPATH``.

Which kst
---------

:func:`pykst.connect` uses whatever kst is already running. When pykst
starts kst itself (:func:`pykst.start`, or ``connect(start=True)``), it runs

1. the program given as ``kst=...``, else
2. ``$KST_BINARY``, else
3. ``kst`` on the ``PATH``.

kst older than 3.3 has no scripting interface. When :func:`pykst.start`
finds no socket after a couple of seconds, or kst exits or times out, it
asks the program for its version (``kst --version``); if it is too old,
it raises :class:`pykst.KstTooOld` (a kind of :class:`pykst.StartupFailed`),
saying which kst it ran, e.g. "kst 3.2.1 at /usr/bin/kst has no scripting
interface; pykst needs kst 3.3.0 or newer". Point pykst at a newer kst with
``kst=`` or ``$KST_BINARY``.

Windows of an older kst cannot be scripted either: :func:`pykst.connect`
does not find them, and its :class:`pykst.NotRunning` error says so.

Versions
--------

pykst and kst agree on a protocol version when they connect; this pykst
speaks protocol |version_protocol|. A kst that speaks none of the versions
pykst does refuses the connection with :class:`pykst.VersionMismatch`.
``k.kst_version`` and ``k.protocol_version`` say what was agreed.

During 0.x, each protocol version works only with itself: use the pykst
that came with your kst.

.. |version_protocol| replace:: 0.3
