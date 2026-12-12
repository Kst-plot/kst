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

namespace Kst {

static const char *const WebHandbook = "https://kst-plot.kde.org/docbook/html/index.html";

QString handbookIndexPath() {
  return QDir::cleanPath(QCoreApplication::applicationDirPath() + QStringLiteral("/../")
                         + QStringLiteral(KST_HANDBOOK_DIR) + QStringLiteral("/html/index.html"));
}

static bool inFlatpak() {
  return qEnvironmentVariableIsSet("FLATPAK_ID") || QFileInfo::exists(QStringLiteral("/.flatpak-info"));
}

QUrl handbookUrl() {
  const QString path = handbookIndexPath();
  if (!inFlatpak() && QFileInfo::exists(path)) {
    return QUrl::fromLocalFile(path);
  }
  return QUrl(QLatin1String(WebHandbook));
}

}
