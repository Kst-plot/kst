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

#ifndef DEVICEPIXELRATIO_H
#define DEVICEPIXELRATIO_H

#include <QEvent>
#include <QtGlobal>

namespace Kst {

// Whether a widget's device pixel ratio may have changed, so pixmaps drawn for the old one need
// redrawing. Qt 6.6 sends QEvent::DevicePixelRatioChange. Older Qt (Ubuntu 24.04 has 6.4) only
// sends ScreenChangeInternal, when the window moves to another screen, which is when the ratio
// usually changes.
inline bool isDevicePixelRatioChange(const QEvent *event) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
  return event->type() == QEvent::DevicePixelRatioChange;
#else
  return event->type() == QEvent::ScreenChangeInternal;
#endif
}

}

#endif
