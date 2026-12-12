/***************************************************************************
 *                                                                         *
 *   copyright : (C) 2026 C. Barth Netterfield                             *
 *                   netterfield@astro.utoronto.ca                         *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#ifndef TESTSETTINGS_H
#define TESTSETTINGS_H

#include <QSettings>
#include <QString>

// Points Kst's settings at dir, so a test neither reads the user's own settings (data source
// defaults such as ASCII delimiters and header lines come from there) nor writes to them.
// Call it before anything opens a settings object; dir must outlive the test.
//
// Kst opens its settings in the native format ($XDG_CONFIG_HOME/kst/*.conf on Linux); plugins
// may use INI. Both go to dir.
inline void isolateTestSettings(const QString &dir) {
  qputenv("XDG_CONFIG_HOME", dir.toLocal8Bit());
  QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, dir);
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir);
}

#endif
