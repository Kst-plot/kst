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

Live updates
------------

.. autoclass:: Watcher
   :members: next, poll, close
.. autoclass:: Event
.. autoclass:: FrameReader
   :members: read

.. autofunction:: pykst.conditions.sustained
.. autoclass:: pykst.conditions.Sustained
   :members: update
.. autoclass:: pykst.conditions.Episode

Menus, clicks and zooms
-----------------------

.. autoclass:: Action()
   :members: triggered, remove, text, tooltip, enabled, checked, icon
.. autoclass:: ActionEvent
.. autoclass:: ClickEvent
.. autoclass:: ImageHit
.. autoclass:: RangeEvent

Streams
-------

.. autoclass:: Stream()
   :members:
.. autofunction:: field
.. autofunction:: matrix_field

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
.. autoclass:: IpcSource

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
.. autoclass:: Spectrogram
.. autoclass:: EventMonitor

Plugins
~~~~~~~

.. autoclass:: Plugin
.. autoclass:: Fit
.. autoclass:: Filter

Fits
^^^^

.. autoclass:: ExponentialFit
.. autoclass:: ExponentialWeightedFit
.. autoclass:: GaussianFit
.. autoclass:: GaussianWeightedFit
.. autoclass:: GradientFit
.. autoclass:: GradientWeightedFit
.. autoclass:: KneeFrequencyFit
.. autoclass:: LinearFit
.. autoclass:: LinearWeightedFit
.. autoclass:: LorentzianFit
.. autoclass:: LorentzianWeightedFit
.. autoclass:: PolynomialFit
.. autoclass:: PolynomialWeightedFit
.. autoclass:: SinusoidFit
.. autoclass:: SinusoidWeightedFit

Filters
^^^^^^^

.. autoclass:: BandPassFilter
.. autoclass:: BandStopFilter
.. autoclass:: BoxcarHighPassFilter
.. autoclass:: BoxcarLowPassFilter
.. autoclass:: CumulativeAverage
.. autoclass:: CumulativeSum
.. autoclass:: DespikeFilter
.. autoclass:: Differentiation
.. autoclass:: ExponentialFilter
.. autoclass:: FlagFilter
.. autoclass:: HighPassFilter
.. autoclass:: LowPassFilter
.. autoclass:: MovingAverage
.. autoclass:: MovingMedian
.. autoclass:: Shift
.. autoclass:: UnwindFilter
.. autoclass:: WindowFilter

Other plugins
^^^^^^^^^^^^^

.. autoclass:: ActivityLevel
.. autoclass:: AutoCorrelation
.. autoclass:: Bin
.. autoclass:: Chop
.. autoclass:: Convolve
.. autoclass:: CrossCorrelation
.. autoclass:: CrossSpectrum
.. autoclass:: Deconvolve
.. autoclass:: EffectiveBandwidth
.. autoclass:: GenericFilter
.. autoclass:: InterpolationAkima
.. autoclass:: InterpolationAkimaPeriodic
.. autoclass:: InterpolationCubicSpline
.. autoclass:: InterpolationCubicSplinePeriodic
.. autoclass:: InterpolationLinear
.. autoclass:: InterpolationPolynomial
.. autoclass:: LineFit
.. autoclass:: LockIn
.. autoclass:: NoiseAddition
.. autoclass:: Periodogram
.. autoclass:: Phase
.. autoclass:: Statistics
.. autoclass:: SyncBin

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
