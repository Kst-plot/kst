Arrays and images
=================

Numbers go to kst and come back as NumPy arrays. They travel as binary
attachments, not as text, so a million-point vector or a camera frame takes
about as long as copying it.

Vectors from Python
-------------------

An editable vector holds values a script gives it:

.. code-block:: python

   import numpy as np

   t = k.editable_vector(values=np.linspace(0, 10, 10001), name="t")
   y = k.editable_vector(values=np.sin(t.values))
   p = k.plot()
   p.add(object=k.curve(x=t, y=y))

   y.values = np.cos(t.values)       # replace them; the length may change

``values`` takes anything NumPy can turn into a 1-D array of numbers: an
array of any numeric dtype (``float32``, ``int16``, ``uint8``, ``bool``,
big-endian, ...), a list, a range. kst holds every vector as 64-bit floats;
NaN marks missing values.

Reading values
--------------

Every vector has ``values``, a ``float64`` array of what kst holds now:

.. code-block:: python

   y = k.data_vector(data_source=ds, field="Column 2")
   k.wait_for_data()
   a = y.values                      # numpy.ndarray, a copy; change it freely

``values`` is not among the properties :meth:`~pykst.Object.get` returns
when no names are given (it could be large); ask for it by name:
``y.get("values", "length")``.

Matrices
--------

An editable matrix holds a 2-D array. The array's shape is
``(height, width)``, NumPy's (rows, columns), and **row 0 is at the bottom**,
at the matrix's ``y_min``, as in a plot (an image file's top row is the last
row here: flip it with ``np.flipud`` if needed).

.. code-block:: python

   img = np.random.default_rng().random((480, 640))     # 480 rows of 640
   m = k.editable_matrix(values=img, x_min=0, y_min=0, x_step=0.1, y_step=0.1)
   print(m.width, m.height)          # 640 480
   m.values = next_frame             # replace it; the size may change

Every matrix's ``values`` reads back the same way, as a ``(height, width)``
``float64`` array. ``x_min``, ``y_min``, ``x_step`` and ``y_step`` place the
matrix in the plot: column ``i`` starts at ``x_min + i*x_step``, row ``j``
at ``y_min + j*y_step``.

Images
------

An image shows a matrix in a plot, as colours, contours, or both:

.. code-block:: python

   im = k.image(matrix=m, palette="grayscale")
   p = k.plot()
   p.add(object=im)
   p.x_range = (10, 40)              # the initial view: the user zooms from here

   for frame in analysis():
       m.values = frame              # the view stays where the user left it

``palette`` is one of ``grayscale``, ``red_temperature``, ``spectrum``,
``eos_a``, ``eos_b``, ``kst_colors``, ``spectrum_cyclical`` and
``hot_cold``. The colour scale follows the data (``z_auto``) until
``z_range`` is set; :meth:`~pykst.Image.z_range_spike_insensitive` sets it
once from the data, ignoring outliers. ``has_contours``, ``num_contours``,
``contour_color`` and ``contour_width`` draw contour lines; an image must
have colours or contours or both.

In batches
----------

Arrays work in :doc:`batches` too; each is sent once, with the batch.
