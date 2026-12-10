Installing
==========

pykst needs Python 3.9 or later and a kst built with scripting support
(kst 3.2 or later). It has no other dependencies.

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

A kst too old to have scripting support does not open the socket pykst waits
for; :func:`pykst.start` then fails with :class:`pykst.StartupFailed` after
its timeout (30 s), or when that kst is closed. If that happens, point pykst
at a newer kst with ``kst=`` or ``$KST_BINARY``.

Versions
--------

pykst and kst agree on a protocol version when they connect; this pykst
speaks protocol |version_protocol|. A kst that speaks none of the versions
pykst does refuses the connection with :class:`pykst.VersionMismatch`.
``k.kst_version`` and ``k.protocol_version`` say what was agreed.

.. |version_protocol| replace:: 0.1
