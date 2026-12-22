pyplot: matplotlib-style plotting
=================================

:mod:`pykst.pyplot` draws with kst the way ``matplotlib.pyplot`` does with
matplotlib:

.. code-block:: python

   import numpy as np
   import pykst.pyplot as plt

   x = np.linspace(0, 10, 1000)
   plt.subplot(2, 1, 1)
   plt.plot(x, np.sin(x), "r-", label="sin")
   plt.plot(x, np.cos(x), "b--", label="cos")
   plt.legend(); plt.grid(True); plt.title("waves")
   plt.subplot(2, 1, 2)
   plt.semilogy(x, np.exp(x), "k.")
   plt.xlabel("time (s)"); plt.ylim(1, 1e4)
   plt.savefig("waves.png")
   plt.show()

It connects to the kst running (the most recently used, if there are
several), or starts one, the first time it is needed;
``plt.use(k)`` makes it use a client of your own. The current figure is
kst's current tab and the current axes are a :class:`~pykst.Plot`; the
functions return pykst objects, so anything pyplot does not cover is a
property away:

.. code-block:: python

   c = plt.plot(t, v)
   c.line_width = 3
   plt.gca().x_time = True

What there is
-------------

* :func:`~pykst.pyplot.figure`, :func:`~pykst.pyplot.subplot` (also
  ``subplot(211)``), :func:`~pykst.pyplot.gca`, :func:`~pykst.pyplot.gcf`,
  :func:`~pykst.pyplot.clf`;
* :func:`~pykst.pyplot.plot` with format strings (colour ``bgrcmykw``,
  marker ``.,o+x*sDd^v``, line ``-``, ``--``, ``:``, ``-.``) and the
  keywords ``color``, ``linewidth``, ``marker``, ``markersize``,
  ``linestyle``, ``label``; :func:`~pykst.pyplot.semilogx`,
  :func:`~pykst.pyplot.semilogy`, :func:`~pykst.pyplot.loglog`,
  :func:`~pykst.pyplot.errorbar`;
* :func:`~pykst.pyplot.hist`; :func:`~pykst.pyplot.imshow` (row 0 at the
  top, as in matplotlib, unless ``origin="lower"``);
* :func:`~pykst.pyplot.text` at data coordinates, pinned to them;
* :func:`~pykst.pyplot.xlabel`, :func:`~pykst.pyplot.ylabel`,
  :func:`~pykst.pyplot.title`, :func:`~pykst.pyplot.xlim`,
  :func:`~pykst.pyplot.ylim`, :func:`~pykst.pyplot.xscale`,
  :func:`~pykst.pyplot.yscale`, :func:`~pykst.pyplot.grid`,
  :func:`~pykst.pyplot.legend`;
* :func:`~pykst.pyplot.savefig` (any format kst exports) and
  :func:`~pykst.pyplot.show`, which in a Jupyter notebook shows the figure
  in the notebook (see :doc:`notebooks`) and elsewhere does nothing: kst's
  window already shows it.

NumPy data become editable vectors and matrices in kst; pykst vectors and
matrices are used as they are, so ``plt.plot(x, y)`` with data vectors from
a file plots live data.

.. automodule:: pykst.pyplot
   :members:
