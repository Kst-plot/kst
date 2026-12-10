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
#include "ipcexport.h"

#include "view.h"
#include "viewitem.h"

#include <QBuffer>
#include <QImage>
#include <QImageWriter>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QSvgGenerator>

#include <cmath>

namespace Kst {
namespace Ipc {

QStringList exportFormats() {
  QStringList formats;
  const QList<QByteArray> writers = QImageWriter::supportedImageFormats();
  for (const QByteArray &f : writers) {
    const QString s = QString::fromLatin1(f).toLower();
    if (!formats.contains(s)) {
      formats << s;
    }
  }
  formats << QStringLiteral("svg") << QStringLiteral("pdf");
  formats.removeDuplicates();
  formats.sort();
  return formats;
}

QSizeF onScreenSize(View *view, ViewItem *item) {
  if (item) {
    return item->sceneBoundingRect().size();
  }
  return QSizeF(view->size());
}

// Draws view (or one of its items) into painter, filling target.  The view
// is resized for the duration so that kst lays it out (fonts, borders) for
// the output size, as File -> Export does.
static void renderPage(View *view, ViewItem *item, QPainter *painter, const QSize &size) {
  const QSize current = view->size();
  QSize viewSize = size;
  if (item) {
    // Scale the whole view so that the item comes out at size.
    const QRectF r = item->sceneBoundingRect();
    const QSizeF scene = view->sceneRect().size();
    viewSize = QSize(qMax(1, int(std::lround(size.width() * scene.width() / qMax(1.0, r.width())))),
                     qMax(1, int(std::lround(size.height() * scene.height() / qMax(1.0, r.height())))));
  }
  view->resize(viewSize);
  view->processResize(viewSize);
  view->setPrinting(true);
  if (item) {
    view->scene()->render(painter, QRectF(QPointF(0, 0), QSizeF(size)), item->sceneBoundingRect());
  } else {
    view->render(painter);
  }
  view->setPrinting(false);
  view->resize(current);
  view->processResize(current);
}

QList<QByteArray> renderExport(const QString &format, const QList<View *> &views, ViewItem *item,
                               const QSize &size, QString *error) {
  QList<QByteArray> out;
  if (format == QLatin1String("pdf")) {
    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    {
      QPdfWriter writer(&buffer);
      writer.setResolution(72);   // 1 device pixel = 1 point
      writer.setPageSize(QPageSize(QSizeF(size), QPageSize::Point));
      writer.setPageMargins(QMarginsF(0, 0, 0, 0));
      writer.setCreator(QStringLiteral("kst"));
      QPainter painter;
      if (!painter.begin(&writer)) {
        *error = QStringLiteral("cannot start a PDF");
        return out;
      }
      for (int i = 0; i < views.size(); ++i) {
        if (i > 0) {
          writer.newPage();
        }
        renderPage(views.at(i), item, &painter, size);
      }
      painter.end();
    }
    out << buffer.data();
    return out;
  }
  for (View *view : views) {
    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    if (format == QLatin1String("svg")) {
      QSvgGenerator generator;
      generator.setOutputDevice(&buffer);
      generator.setResolution(72);
      generator.setSize(size);
      generator.setViewBox(QRect(QPoint(0, 0), size));
      QPainter painter;
      if (!painter.begin(&generator)) {
        *error = QStringLiteral("cannot start an SVG");
        return QList<QByteArray>();
      }
      renderPage(view, item, &painter, size);
      painter.end();
    } else {
      QImage image(size, QImage::Format_ARGB32);
      if (image.isNull()) {
        *error = QStringLiteral("cannot make a %1x%2 image").arg(size.width()).arg(size.height());
        return QList<QByteArray>();
      }
      image.fill(Qt::white);
      QPainter painter(&image);
      renderPage(view, item, &painter, size);
      painter.end();
      QImageWriter writer(&buffer, format.toLatin1());
      if (!writer.write(image)) {
        *error = writer.errorString();
        return QList<QByteArray>();
      }
    }
    out << buffer.data();
  }
  return out;
}

}
}

// vim: ts=2 sw=2 et
