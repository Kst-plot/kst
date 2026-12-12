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

#include "handbook.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

namespace Kst {

static const char *const HandbookIndex = "kst/handbook/html/index.html";
static const char *const WebHandbook = "https://kst-plot.kde.org/docbook/html/index.html";

QStringList handbookCandidates() {
  QStringList candidates;
  candidates << QDir::cleanPath(QCoreApplication::applicationDirPath() + QStringLiteral("/../share/")
                                + QLatin1String(HandbookIndex));
  for (const QString &dir : QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation)) {
    const QString path = QDir::cleanPath(dir + QLatin1Char('/') + QLatin1String(HandbookIndex));
    if (!candidates.contains(path)) {
      candidates << path;
    }
  }
  return candidates;
}

QUrl handbookUrl() {
  for (const QString &path : handbookCandidates()) {
    if (QFileInfo::exists(path)) {
      return QUrl::fromLocalFile(path);
    }
  }
  return QUrl(QLatin1String(WebHandbook));
}

}
