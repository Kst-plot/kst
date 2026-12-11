Fits, filters and other plugins
===============================

Everything in kst's *Plugins* menu (fits, filters, spectra, interpolations,
statistics, ...) is a type of its own, with a create method on the client
and a class, like the built-in data objects:

.. code-block:: python

   fit = k.gaussian_fit(x=x, y=y)
   smooth = k.low_pass_filter(vector=y, cutoff=0.05, order=4)
   stats = k.statistics(vector=y)
   k.wait_for_data()

   print(fit.parameter_names, fit.parameters.values)
   c = k.curve(x=x, y=fit.fit)          # outputs are ordinary vectors
   print(stats.mean.value, stats.sigma.value)

The :doc:`reference` lists every plugin with its inputs, outputs and
defaults; ``k.describe()`` has the same, as kst says it. The ``plugin``
property is the plugin's name as kst's dialogs show it.

Inputs
------

Vector inputs take vectors. Scalar inputs (a filter's ``cutoff``, a
polynomial fit's ``order``) take a :class:`~pykst.Scalar` or a number: given
a number, kst makes a hidden scalar holding it, as typing a number into the
plugin's dialog does. Setting a number again changes that scalar, and kst
removes it once nothing uses it. Reading the property gives the scalar:

.. code-block:: python

   p = k.polynomial_fit(x=x, y=y, order=3)
   p.order = 5            # a number
   p.order.value          # -> 5.0
   p.order = k.scalar(value=2, name="order")   # a scalar of your own

String inputs (only the generic filter has them) work the same way with
Python strings. Inputs that may be left out have defaults; those that may
not are required by the create method.

A few plugins have settings that are not inputs: ``force_offset`` (gaussian
fits), ``stages`` and ``sample_rate`` (boxcar filters), ``weighted`` (moving
average), ``mask`` and ``valid_is_zero`` (flag filter). They are ordinary
properties.

Outputs
-------

Outputs are properties too, and are vectors and scalars like any other, so
they can be plotted, fed to other plugins, or read with ``.values`` and
``.value``. They belong to the plugin: they cannot be deleted on their own,
and :meth:`~pykst.KstObject.delete` of the plugin deletes them too (with
``cascade=True`` if a curve uses one).

``inputs`` and ``outputs`` give all of them as dictionaries, keyed by
kst's own names (``"X Vector"``, ``"Residuals"``); for a fit, ``outputs``
also holds one scalar per fitted parameter, keyed by its name.

Fits
----

Every fit is a :class:`~pykst.Fit`, with ``x``, ``y`` and these outputs:

* ``parameters``: the fitted parameters, a vector, in the order of
  ``parameter_names`` (a list of kst's names, e.g. ``["A", "\\sigma",
  "x_o", "C"]``);
* ``fit``: the fitted curve at each ``x``; ``residuals``: ``y - fit``;
* ``covariance``: the parameters' covariance matrix, flattened row by row
  (linear and gradient fits store it differently: see their
  documentation);
* ``lo`` and ``hi``: the fit minus and plus its error, where the fit
  computes it;
* ``reduced_chi2``: χ²/ν, a scalar.

Weighted fits (``gaussian_weighted_fit``, ...) are types of their own, with
a ``weights`` input. ``parameter_names`` is empty until kst has computed the
fit.

Filters (:class:`~pykst.Filter`) have ``vector`` and ``output``.

Errors
------

A plugin is created even if its inputs do not suit it (a vector too short
to fit, for instance), as in kst's dialogs; kst then computes nothing. The
``error`` property says why, and is empty when the last computation
worked:

.. code-block:: python

   k.wait_for_data()
   if fit.error:
       print("the fit failed:", fit.error)

Spectrograms
------------

A spectrogram (:class:`~pykst.Spectrogram`, kst's *Spectrogram*) is not a
plugin, but is new in this version: its ``matrix`` output goes into an
image.

.. code-block:: python

   g = k.spectrogram(vector=v, sample_rate=1000, window_size=2000)
   k.plot().add(object=k.image(matrix=g.matrix))
