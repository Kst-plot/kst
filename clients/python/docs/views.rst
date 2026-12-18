Labels, legends and other view items
====================================

Besides plots, a tab holds *view items*: labels, legends, boxes, circles,
ellipses, lines, arrows, pictures and SVG drawings, and shared-axis boxes
that group plots. Each has a class (:class:`~pykst.Label`,
:class:`~pykst.Legend`, :class:`~pykst.Box`, ...) and a create method on the
client, like every other type.

.. code-block:: python

   t = k.label(text="Run 42: T_{max} = [V3:Max]", pos=(0.5, 0.05), font_size=14)
   b = k.box(pos=(0.8, 0.8), size=(0.2, 0.1), fill_color="lightyellow", fill_style="solid")
   a = k.arrow(start=(0.2, 0.2), end=(0.4, 0.5), stroke_color="red")
   pic = k.picture(image="logo.png", pos=(0.9, 0.1), size=(0.1, 0.1))

Labels use kst's label syntax: ``x^2``, ``T_{max}``, Greek letters as
``\alpha``, and the current value of a scalar or vector statistic as
``[V3:Max]``.

Place and size
--------------

``pos`` is an item's centre and ``size`` its width and height, as fractions
of the tab: ``pos=(0.5, 0.5)`` is the middle of the tab, whatever its size
in pixels. ``rotation`` turns an item (degrees). Lines and arrows are placed
by ``start`` and ``end`` instead. A label's and a legend's size follow their
text and are read-only; a circle has a ``diameter``.

Every item has an outline and fill (``stroke_color``, ``stroke_width``,
``stroke_style``, ``fill_color``, ``fill_style``), and text items a font
(``font_family``, ``font_size``, ``font_color``, ``bold``, ``italic``).

Items inside other items
------------------------

An item goes directly on the tab unless it is given a ``parent``: a plot or
another view item on the same tab. A child moves, and is deleted, with its
parent. ``parent`` can be changed later; ``parent=None`` puts an item back
on the tab, where it stays. Unlike dragging with the mouse in kst, scripts
never put an item into another because it happens to lie over it.

Inside a plot, an item can be pinned to the data, so it stays on the same
point when the plot zooms:

.. code-block:: python

   peak = k.label(text="peak", parent=p, data_pos=(1.57, 0.9))
   peak.data_pos            # -> (1.57, 0.9), in the plot's x and y
   peak.lock_to_data        # True: setting data_pos turns it on

``data_pos`` is a label's bottom-left corner (its bottom-right with
``fix_left=False``) and every other item's centre. It also works on log and
reversed axes. Wait for the plot's data (:meth:`~pykst.Client.wait_for_data`)
first, so its range is known. A plot's children are hidden where they lie
over the plot's margin, where its title and axis labels are.

Legends
-------

A plot has at most one legend. ``k.legend(plot=p)`` shows it, or returns
the one it has, with the properties given applied; ``p.legend`` is it, or
``None``. It lists the plot's curves by their names unless ``auto_contents``
is off and ``relations`` lists them (curves and images, in order).
Deleting it hides it.

Plots that share axes
---------------------

.. code-block:: python

   top = k.plot()
   bottom = k.plot()
   box = k.shared_axis_box(plots=[top, bottom], share_x=True, share_y=False)

A shared-axis box (*Share Plots in Box* in kst) holds plots whose axes are
the same: a zoom in one zooms the others. The plots move into the box, which
lays them out; give the plots, not a place. Without ``share_x`` and
``share_y`` kst decides from the plots' ranges, as its menu does.
``box.delete()`` puts the plots back on the tab, where they stay.

Axes
----

Besides ``x_label``, ``y_label``, ``title``, the log and range properties,
a plot has, for each axis (``x_`` and ``y_``):

* ``_reversed``: high values to the left or bottom;
* ``_time``, ``_time_interpretation``, ``_time_display``, ``_time_format``
  and ``_timezone``: show the values as dates and times (the *Interpret as
  time* options of the plot dialog);
* ``_base_offset``, ``_label_rotation``;
* ``_major_ticks`` (``coarse`` ... ``very_fine``), ``_minor_ticks``;
* ``_major_grid``, ``_minor_grid`` and their colours.

A new plot takes the look of the plots already on its tab (fonts, grid,
ticks), but starts with automatic ranges, linear axes and no time display,
whatever the others use.

``right_label`` and ``hide_top``, ``hide_bottom``, ``hide_left``,
``hide_right`` complete the labels. ``p.normalize_x_to_y()`` and
``p.normalize_y_to_x()`` make one unit the same length on both axes.
