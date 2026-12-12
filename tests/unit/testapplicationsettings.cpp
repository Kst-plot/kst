// SPDX-License-Identifier: GPL-2.0-or-later
// Kst's application settings survive a restart. They used to be saved in a group called
// "general", which Qt's INI format writes as [%General] and reads back as "General", so none of
// them (the minimum update period among them) was ever read again. They now live in
// "application"; files saved the old way are still read.

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include "applicationsettings.h"

namespace {
QString settingsFile;
}

class TestApplicationSettings : public QObject {
  Q_OBJECT
private Q_SLOTS:
  // A file as old Kst saved it: [%General], plus the font group the readers used to look in.
  void readsSettingsSavedTheOldWay() {
    auto *s = Kst::ApplicationSettings::self();
    QCOMPARE(s->minimumUpdatePeriod(), 33);
    QCOMPARE(s->minimumFontSize(), 7.0);
    QCOMPARE(s->referenceViewWidthCM(), 30.0);
    QCOMPARE(s->antialiasPlots(), false);
  }

  void savedSettingsAreReadBack() {
    auto *s = Kst::ApplicationSettings::self();
    s->setMinimumUpdatePeriod(47);
    s->setReferenceViewWidthCM(12.5);
    QCOMPARE(s->layoutSnapTolerance(), 0.04);
    s->setLayoutSnapTolerance(0.08);
    QCOMPARE(s->layoutSnapTolerance(), 0.08);
    s->setLayoutSnapTolerance(0.001);
    QCOMPARE(s->layoutSnapTolerance(), 0.01);
    s->setLayoutSnapTolerance(0.50);
    QCOMPARE(s->layoutSnapTolerance(), 0.15);
    s->setLayoutSnapTolerance(0.06);
    QSettings check(settingsFile, QSettings::IniFormat);
    check.sync();
    QCOMPARE(check.value("application/minimumupdateperiod").toInt(), 47);
    QCOMPARE(check.value("application/referenceviewwidth").toDouble(), 12.5);
    QCOMPARE(check.value("layout/snaptolerance").toDouble(), 0.06);
  }
};

int main(int argc, char **argv) {
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QTemporaryDir dir;
  // Kst opens its settings in the native format (on Linux, $XDG_CONFIG_HOME/kst/application.conf);
  // point both at the temporary directory so the user's own settings are never touched.
  qputenv("XDG_CONFIG_HOME", dir.path().toLocal8Bit());
  QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, dir.path());
  QDir(dir.path()).mkpath("kst");
  settingsFile = dir.path() + "/kst/application.conf";
  {
    QFile f(settingsFile);
    if (!f.open(QIODevice::WriteOnly)) return 1;
    f.write("[%General]\nminimumupdateperiod=33\nminimumfontsize=7\nantialiasplots=false\n"
            "[fonts]\nreferenceviewwidth=30\n");
  }
  QApplication app(argc, argv);
  if (QSettings("kst", "application").fileName() != settingsFile) {
    qWarning("settings would not go to the temporary directory: %s",
             qPrintable(QSettings("kst", "application").fileName()));
    return 1;
  }
  TestApplicationSettings test;
  return QTest::qExec(&test, argc, argv);
}

#include "testapplicationsettings.moc"
