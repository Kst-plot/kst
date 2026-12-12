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

#include "translations.h"

#include <QCoreApplication>
#include <QLibraryInfo>
#include <QTranslator>

namespace Kst {

bool installTranslations(QCoreApplication &app, const QLocale &locale) {
  auto *qt = new QTranslator(&app);
  if (qt->load(locale, QStringLiteral("qt"), QStringLiteral("_"),
               QLibraryInfo::path(QLibraryInfo::TranslationsPath))) {
    app.installTranslator(qt);
  } else {
    delete qt;
  }

  auto *kst = new QTranslator(&app);
  if (kst->load(locale, QStringLiteral("kst_common"), QStringLiteral("_"), QStringLiteral(":/i18n"))) {
    app.installTranslator(kst);
    return true;
  }
  delete kst;
  return false;
}

}
