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

#include <QString>
#include <QUrl>

namespace Kst {

// Where Help > Kst User's Guide goes: the handbook installed with kst (built by
// docbook/CMakeLists.txt) if there is one, and otherwise the copy on kst-plot.kde.org.
// In a Flatpak it is always the web copy: kst would hand the browser its index.html through the
// document portal, which shares that one file but not the stylesheet, images and other pages.
QUrl handbookUrl();

// The local handbook's index.html, whether or not it exists: <bin>/../KST_HANDBOOK_DIR/html/,
// which is also where the build tree has it.
QString handbookIndexPath();

}

#endif
