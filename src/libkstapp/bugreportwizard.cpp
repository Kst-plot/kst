/***************************************************************************
 *                                                                         *
 *   copyright : (C) 2008 The University of Toronto                        *
 *                   netterfield@astro.utoronto.ca                         *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/
#include <config.h>

#include "bugreportwizard.h"

#include <QUrl>
#include <QUrlQuery>
#include <QDesktopServices>
#include <QDebug>

namespace Kst {

BugReportWizard::BugReportWizard(QWidget *parent)
  : QDialog(parent) {

  setupUi(this);

  QString mac_osx = QT_TR_NOOP("Mac OS X");
  QString win32 = QT_TR_NOOP("Windows 32-Bit");
  QString win64 = QT_TR_NOOP("Windows 64-Bit");
  QString lin = QT_TR_NOOP("Linux");

  QString version = QString(KSTVERSION);

  _kstVersion->setText(version);

#if defined(Q_OS_MACOS)
  os_en = mac_osx;
#elif defined(Q_OS_WIN64)
  os_en = win64;
#elif defined(Q_OS_WIN)
  os_en = win32;
#else
  os_en = lin;
#endif

  _OS->setText(tr(os_en.toLatin1()));

  connect(_reportBugButton, SIGNAL(clicked()), this, SLOT(reportBug()));
}


BugReportWizard::~BugReportWizard() {
}


void BugReportWizard::reportBug() {
  QUrl url("https://bugs.kde.org/enter_bug.cgi");
  QUrlQuery query;

  query.addQueryItem("product", "kst");
  query.addQueryItem("op_sys", _OS->text());

  // query.addQueryItem("os", _OS->text());
  // query.addQueryItem("appVersion", _kstVersion->text());
  // query.addQueryItem("package", "kst");
  // query.addQueryItem("kbugreport", "1");
  // query.addQueryItem("kdeVersion", "unspecified");
  url.setQuery(query);
  QDesktopServices::openUrl(url);
}

}

// vim: ts=2 sw=2 et
