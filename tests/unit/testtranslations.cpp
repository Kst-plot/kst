/***************************************************************************
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

// Translations compiled in by kst_add_translations() (here from tests/data/i18n) are found by
// Kst::installTranslations(), as kst's main() uses them.

#include <QtTest>

#include "translations.h"

class TestTranslations : public QObject {
  Q_OBJECT

private Q_SLOTS:
  void noKstTranslationForEnglish() {
    QVERIFY(!Kst::installTranslations(*QCoreApplication::instance(), QLocale(QLocale::English, QLocale::UnitedStates)));
    QCOMPARE(QCoreApplication::translate("Kst::MainWindow", "&File"), QStringLiteral("&File"));
  }

  void loadsCompiledTranslation() {
    // fr_CA falls back to the fr catalog
    QVERIFY(Kst::installTranslations(*QCoreApplication::instance(), QLocale(QLocale::French, QLocale::Canada)));
    QCOMPARE(QCoreApplication::translate("Kst::MainWindow", "&File"), QStringLiteral("&Fichier"));
  }
};

QTEST_GUILESS_MAIN(TestTranslations)
#include "testtranslations.moc"
