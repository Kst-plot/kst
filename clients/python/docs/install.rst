Installing
==========

pykst needs Python 3.9 or later, NumPy 1.21 or later, and kst 3.3.0 or
later.

From PyPI, in a virtual environment or for one user:

.. code-block:: bash

   pip install pykst

On Ubuntu, with kst from the kst PPA, the system Python gets it as a
package instead (it refuses ``pip install`` outside a virtual environment):

.. code-block:: bash

   sudo apt install python3-pykst

From kst's source tree, where pykst is in ``clients/python``:

.. code-block:: bash

   pip install clients/python

or, while developing kst, in editable mode, so changes to the tree are used
at once:

.. code-block:: bash

   pip install -e clients/python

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

pykst's version is its own, not kst's. pykst and kst agree on a protocol
version when they connect; this pykst speaks protocol |version_protocol|.
Every kst from 3.3.0 on speaks protocol 1.x, and a kst speaking ``1.n``
also speaks every older ``1.m``, so any pykst 3 works with any kst from
3.3.0 on. What a newer kst adds shows up in ``describe``; this pykst's
typed classes cover what its kst had, and the generic calls
(``k.create(type, ...)``, ``obj.get``, ``obj.set``, ``obj.call``) reach the
rest.
A kst that speaks none of the versions pykst does (a later major version)
refuses the connection with :class:`pykst.VersionMismatch`.
``k.kst_version`` and ``k.protocol_version`` say what was agreed.

.. |version_protocol| replace:: 1.0
