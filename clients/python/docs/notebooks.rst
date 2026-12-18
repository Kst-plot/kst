Notebooks, asyncio and reconnecting
===================================

Jupyter
-------

In a Jupyter notebook, a cell that ends with a plot or any other view item
shows a picture of it, drawn by kst:

.. code-block:: python

   import pykst
   k = pykst.start(headless=True)   # or pykst.connect() to a kst window
   p = k.plot()
   p.add(object=k.curve(x=x, y=y))
   p                                # shown as a PNG

The pictures are ``pykst.display_size`` pixels (640 × 480 unless changed).
``k.snapshot()`` is a picture of the current tab (``tab=`` another one,
``size=`` its size), and ``.save(file)`` writes it out. A picture is taken
when the cell runs: run it again to see the plot as it is now; a kst window
stays the live view.

kst keeps the data, so a notebook with a large or live data set stays small
and quick: the kernel never holds the data unless asked for it.

asyncio
-------

The client's methods block; in a program built on asyncio, the ones that
can take long have ``async`` forms: :meth:`~pykst.Client.call_async`,
:meth:`~pykst.Client.wait_for_data_async`, :meth:`~pykst.Client.export_async`
and :meth:`~pykst.Client.wait_closed`. A :class:`~pykst.Watcher` is an async
iterator, and callbacks may be ``async def`` functions, which run on the
event loop that was running when they were registered:

.. code-block:: python

   async def main():
       k = pykst.connect()
       @k.on("click")
       async def clicked(event):
           await log(event)
       async for event in k.watch(data=True):
           await handle(event)

   asyncio.run(main())

An exception in an async callback is logged (``logging``), not lost.

When kst goes away
------------------

If kst quits or crashes, the client's calls raise
:class:`pykst.ConnectionClosed`, ``k.connected`` is ``False``, and
``@k.on("disconnect")`` callbacks run. ``k.reconnect()`` waits for kst to
be back (``timeout``, 30 s by default) and connects again, finding it as
``connect`` or ``start`` did; with ``restart=True``, a kst that this client
started is started again. The client's name, what it watches, its actions
and its callbacks are restored, and ``@k.on("reconnect")`` callbacks run.
Objects from before belong to the old session. Streams are not reopened:
call :meth:`~pykst.Stream.reopen` for each, which starts a new run.

``connect(..., auto_reconnect=True)`` (or ``start``) reconnects by itself
before a call when the connection is known to be gone. A call that was
under way when kst went away is never sent again: it raises
:class:`~pykst.ConnectionClosed`, since kst may or may not have done it.
