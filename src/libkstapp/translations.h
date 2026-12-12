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

#ifndef TRANSLATIONS_H
#define TRANSLATIONS_H

#include <QLocale>

class QCoreApplication;

namespace Kst {

// Installs Qt's own translations and kst's, for `locale`. Kst's are compiled into the program as
// :/i18n/kst_common_<lang>.qm (kst_add_translations() in cmake/modules/KstMacros.cmake). Returns
// whether a kst translation was found; there is none for English.
bool installTranslations(QCoreApplication &app, const QLocale &locale = QLocale());

}

#endif
