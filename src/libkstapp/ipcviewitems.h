/***************************************************************************
 *                                                                         *
 *   copyright : (C) 2026 The University of Toronto                        *
 *                   netterfield@astro.utoronto.ca                         *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#ifndef KST_IPCVIEWITEMS_H
#define KST_IPCVIEWITEMS_H

// View items in the IPC registry (devel-docs/ipc_protocol.md, sections 8
// and 13.1 - 13.3).  Internal to libkstapp.

#include "ipcregistry.h"

#include <QFont>

namespace Kst {

class PlotItem;
class ViewItem;

namespace Ipc {

// The abstract view_item type: tab, parent, pos, size, rotation, ... .
void addViewItemBase(Registry &r);
// label, legend, box, ellipse, circle, line, arrow, picture, svg,
// shared_axis_box (registered after plot).
void addViewItemTypes(Registry &r);

// Fill and stroke properties (13.1.1), for a type whose items have them.
QList<PropInfo> appearanceProps(bool fill, bool stroke);

// font_family, font_size, font_color, bold, italic of a font, its size and
// colour, read and written through the given functions.
struct FontAccess {
  std::function<QFont(const Target &)> font;
  std::function<void(const Target &, const QFont &)> setFont;
  std::function<qreal(const Target &)> size;
  std::function<void(const Target &, qreal)> setSize;
  std::function<QColor(const Target &)> color;
  std::function<void(const Target &, const QColor &)> setColor;
};
QList<PropInfo> fontProps(const FontAccess &access, const QString &what);

// Geometry in fractions of the tab, whatever the item's parent.
QPointF tabCenter(ViewItem *item);
QSizeF tabSize(ViewItem *item);
void setTabCenter(ViewItem *item, double x, double y);
void setTabSize(ViewItem *item, double w, double h);

// What object.delete does to a view item (13.1.2, 13.2.2, 13.3): returns
// the handles of the items it deleted (the item and its children; none for
// a shared-axis box, which is broken instead).
QStringList deleteViewItem(const Target &target);

}
}

#endif

// vim: ts=2 sw=2 et
