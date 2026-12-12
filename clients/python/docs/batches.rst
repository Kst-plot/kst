Batches, errors and timeouts
============================

Batches
-------

Each property access or create is one request to kst, answered before the
next is sent. ``with k.batch():`` sends the changes made in its block as
one batch instead: one round trip, run together in kst without a redraw in
between.

.. code-block:: python

   with k.batch():
       x = k.generated_vector(from_=0, to=1, num_samples=11)
       e = k.equation(equation="x^2", x=x)
       c = k.curve(x=e.x_out, y=e.y_out)    # uses objects created above
       p = k.plot()
       p.add(object=c)
   print(c.handle)                          # known once the block ends

Objects created in a batch can be used later in the same batch. Reading a
property inside a batch is an error, since nothing has run yet. If a request
fails, the requests after it that use its objects fail too
(:class:`pykst.DependencyFailed`), the others still run, and the first error
is raised when the block ends.

Errors
------

Errors from kst raise subclasses of :class:`pykst.KstError`; the most
common are

* :class:`pykst.InvalidParams`: a missing, unknown or bad argument or
  property value; ``e.data["param"]`` names it;
* :class:`pykst.NoSuchObject`: a handle that does not exist (any more);
* :class:`pykst.DataSourceError`: a file that cannot be read, or a field it
  does not have;
* :class:`pykst.OperationFailed`: kst could not do it (an equation that
  does not parse, a file that cannot be saved, ...);
* :class:`pykst.InUse`: deleting an object others use (see
  :doc:`objects`).

Problems with the connection raise other subclasses of
:class:`pykst.PykstError`: :class:`pykst.NotRunning` (no kst to connect
to), :class:`pykst.ConnectionClosed` (kst quit or crashed; ``reason`` says
which), :class:`pykst.StartupFailed`, :class:`pykst.Timeout` and
:class:`pykst.KstUnresponsive`.

Timeouts
--------

Requests wait as long as kst takes. :meth:`k.request(method, params,
timeout=...) <pykst.Client.request>` gives up after ``timeout`` seconds
with :class:`pykst.Timeout`; a request that had not started yet is
cancelled. If kst stops answering altogether, pykst notices (it pings kst
while waiting) and raises :class:`pykst.KstUnresponsive`.

Scripts and the kst window
--------------------------

A script and the person using the kst window share the session.

* While a *modal* dialog is open in kst (one that greys out the main
  window, such as the data wizard, or an edit dialog opened from another
  dialog's *Edit* button), changes from scripts wait until it closes;
  reads still run.
* Other edit dialogs (opened from the data manager or a plot's menu) do not
  block scripts. If a script changes an object while its dialog is open,
  pressing *Apply* in the dialog writes the dialog's values over the
  script's.
