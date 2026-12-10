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
#ifndef KST_IPCEXPORT_H
#define KST_IPCEXPORT_H

#include <QByteArray>
#include <QList>
#include <QSizeF>
#include <QString>
#include <QStringList>

#include "kstapp_export.h"

namespace Kst {

class View;
class ViewItem;

namespace Ipc {

// Rendering for session.export (devel-docs/ipc_protocol.md, section 5.12).
// Everything is rendered in memory; nothing is ever sent to a printer.

// The formats session.export can write: the Qt image writers, svg and pdf.
KSTAPP_EXPORT QStringList exportFormats();

// The size a view (or, with item, that item) is drawn at on screen.
KSTAPP_EXPORT QSizeF onScreenSize(View *view, ViewItem *item);

// Renders views (or just item, on views' only view) in format at size
// (pixels, or points for pdf and svg).  Returns one file's bytes per view,
// or a single multi-page file for pdf.  On failure returns an empty list and
// sets error.
KSTAPP_EXPORT QList<QByteArray> renderExport(const QString &format, const QList<View *> &views, ViewItem *item,
                                             const QSize &size, QString *error);

}
}

#endif

// vim: ts=2 sw=2 et
