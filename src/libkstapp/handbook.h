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

#ifndef HANDBOOK_H
#define HANDBOOK_H

#include <QStringList>
#include <QUrl>

namespace Kst {

// Where Help > Kst User's Guide goes: the handbook installed with kst
// (share/kst/handbook/html/index.html, built by docbook/CMakeLists.txt) if there is one, and
// otherwise the copy on kst-plot.kde.org.
QUrl handbookUrl();

// The local index.html files handbookUrl() tries, in order: next to the program
// (<bin>/../share/kst/handbook, which is also the build tree), then the XDG data directories.
QStringList handbookCandidates();

}

#endif
