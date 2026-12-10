Reference
=========

The object classes and the client's create methods are generated from kst's
own description of its types, so their documentation is kst's.

.. currentmodule:: pykst

Connecting
----------

.. autofunction:: connect
.. autofunction:: start
.. autofunction:: sessions
.. autoclass:: SessionInfo
   :no-members:

The client
----------

Use :func:`connect` or :func:`start` to get one.

.. autoclass:: Client()
   :inherited-members:
   :exclude-members: hello
   :no-show-inheritance:

.. autoclass:: Tab
   :no-members:

Objects
-------

Every object has the members of :class:`KstObject`: ``handle``, ``get``,
``set``, ``call`` and ``delete``.

.. autoclass:: KstObject
   :no-show-inheritance:

.. autoclass:: Object

Data sources
~~~~~~~~~~~~

.. autoclass:: DataSource

Vectors
~~~~~~~

.. autoclass:: Vector
.. autoclass:: DataVector
.. autoclass:: GeneratedVector
.. autoclass:: EditableVector

Scalars and strings
~~~~~~~~~~~~~~~~~~~

.. autoclass:: Scalar
.. autoclass:: DataScalar
.. autoclass:: VectorScalar
.. autoclass:: String
.. autoclass:: DataString

Matrices
~~~~~~~~

.. autoclass:: Matrix
.. autoclass:: DataMatrix
.. autoclass:: EditableMatrix

Data objects
~~~~~~~~~~~~

.. autoclass:: DataObject
.. autoclass:: Equation
.. autoclass:: Histogram
.. autoclass:: Spectrum

Curves and plots
~~~~~~~~~~~~~~~~

.. autoclass:: Relation
.. autoclass:: Curve
.. autoclass:: Image
.. autoclass:: ViewItem
.. autoclass:: Plot

Errors
------

.. autoexception:: PykstError
.. autoexception:: KstError
.. autoexception:: InvalidParams
.. autoexception:: NoSuchObject
.. autoexception:: NoSuchType
.. autoexception:: DataSourceError
.. autoexception:: OperationFailed
.. autoexception:: InUse
.. autoexception:: Blocked
.. autoexception:: Cancelled
.. autoexception:: DependencyFailed
.. autoexception:: VersionMismatch
.. autoexception:: NotRunning
.. autoexception:: ConnectionClosed
.. autoexception:: StartupFailed
.. autoexception:: KstTooOld
.. autoexception:: Timeout
.. autoexception:: KstUnresponsive
