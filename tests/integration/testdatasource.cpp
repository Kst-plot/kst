/***************************************************************************
 *                                                                         *
 *   copyright : (C) 2007 The University of Toronto                        *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#include "testdatasource.h"

#include <QtTest>

#include <cmath>
#include <limits>

#include <QApplication>
#include <QDir>
#include <QMessageBox>
#include <QFile>
#include <QSettings>
#include <QTemporaryDir>
#include <QTemporaryFile>

#include "math_kst.h"

static const double INF = std::numeric_limits<double>::infinity();

#include "datacollection.h"
#include "objectstore.h"

#include "datavector.h"
#include "datamatrix.h"
#include "datasourcepluginmanager.h"
#include "debug.h"
#include "interactive.h"

#include "colorsequence.h"
#include "testimage.h"
#include "testsettings.h"

#define STRINGIFY(x) #x
#define TOSTRING(x) STRINGIFY(x)



static Kst::ObjectStore _store;

void TestDataSource::initTestCase() {
  QVERIFY(_settingsDir.isValid());
  isolateTestSettings(_settingsDir.path());
  Kst::DataSourcePluginManager::init();
  _plugins = Kst::DataSourcePluginManager::pluginList();

  Kst::ColorSequence::self();
}


void TestDataSource::cleanupTestCase() {
  _store.clear();
}


void TestDataSource::testAscii() {
  if (!_plugins.contains("ASCII File Reader"))
    QSKIP("...couldn't find plugin.", SkipAll);

  {
    QTemporaryFile tf;
    QVERIFY(tf.open());
    QTextStream ts(&tf);
    // comment lines, also indented ones, are skipped (the default comment character is "#")
    ts << "#" << Qt::endl;
    ts << " #" << Qt::endl;
    ts << "#;" << Qt::endl;
    ts << "# comment comment" << Qt::endl;
    ts << "\t#\t!\t!\t!" << Qt::endl;
    ts << "2.0" << Qt::endl;
    ts << "1" << Qt::endl;
    ts << ".2" << Qt::endl;
    ts.flush();

    Kst::DataSourcePtr dsp = Kst::DataSourcePluginManager::findOrLoadSource(&_store, tf.fileName());

    QVERIFY(dsp);
    dsp->internalDataSourceUpdate(); // count the rows, as the update manager would
    QVERIFY(dsp->isValid());
    QVERIFY(dsp->hasConfigWidget());
    QCOMPARE(dsp->fileType(), QLatin1String("ASCII file"));
    QVERIFY(dsp->vector().isValid("INDEX"));
    QVERIFY(dsp->vector().isValid("Column 1"));
    QVERIFY(!dsp->vector().isValid("Column 0"));
    QVERIFY(!dsp->vector().isValid("Column 2"));
    QCOMPARE(dsp->vector().dataInfo("INDEX").samplesPerFrame, 1);
    QCOMPARE(dsp->vector().dataInfo("Column 1").samplesPerFrame, 1);
    QCOMPARE(dsp->vector().dataInfo("Column 1").frameCount, 3);
    QCOMPARE(dsp->vector().dataInfo("INDEX").frameCount, 3);
    QCOMPARE(dsp->fileName(), tf.fileName());
    QCOMPARE(dsp->vector().list().count(), 2);
    QVERIFY(dsp->vector().isListComplete());
    QVERIFY(!dsp->isEmpty());

    Kst::DataVectorPtr rvp = Kst::kst_cast<Kst::DataVector>(_store.createObject<Kst::DataVector>());

    rvp->writeLock();
    rvp->change(dsp, "Column 1", 0, false, -1, true, 0, false, false);
    rvp->internalUpdate();
    rvp->unlock();
    QVERIFY(rvp->isValid());
    QCOMPARE(rvp->length(), 3);
    QCOMPARE(rvp->value()[0], 2.0);
    QCOMPARE(rvp->value()[1], 1.0);
    QCOMPARE(rvp->value()[2], 0.2);

    rvp = Kst::kst_cast<Kst::DataVector>(_store.createObject<Kst::DataVector>());

    rvp->writeLock();
    rvp->change(dsp, "INDEX", 0, false, -1, true, 0, false, false);
    rvp->internalUpdate();
    rvp->unlock();

    QVERIFY(rvp->isValid());
    QCOMPARE(rvp->length(), 3);
    QCOMPARE(rvp->value()[0], 0.0);
    QCOMPARE(rvp->value()[1], 1.0);
    QCOMPARE(rvp->value()[2], 2.0);

    tf.close();
  }

  {
    QTemporaryFile tf;
    QVERIFY(tf.open());
    QTextStream ts(&tf);
    ts << "2e-1 \t .1415" << Qt::endl;
    ts << "nan -.4e-2" << Qt::endl;
    ts << "inf\t1" << Qt::endl;
    ts << "0.000000000000000000000000000000000000000000000000 0" << Qt::endl;

    Kst::DataSourcePtr dsp = Kst::DataSourcePluginManager::findOrLoadSource(&_store, tf.fileName());

    QVERIFY(dsp);
    dsp->internalDataSourceUpdate(); // count the rows, as the update manager would
    QVERIFY(dsp->isValid());
    QVERIFY(dsp->hasConfigWidget());
    QCOMPARE(dsp->fileType(), QLatin1String("ASCII file"));
    QVERIFY(dsp->vector().isValid("INDEX"));
    QVERIFY(dsp->vector().isValid("Column 1"));
    QVERIFY(!dsp->vector().isValid("Column 0"));
    QVERIFY(dsp->vector().isValid("Column 2"));
    QVERIFY(!dsp->vector().isValid("Column 3"));
    QCOMPARE(dsp->vector().dataInfo("INDEX").samplesPerFrame, 1);
    QCOMPARE(dsp->vector().dataInfo("Column 1").samplesPerFrame, 1);
    QCOMPARE(dsp->vector().dataInfo("Column 2").samplesPerFrame, 1);
    QCOMPARE(dsp->vector().dataInfo("Column 1").frameCount, 4);
    QCOMPARE(dsp->vector().dataInfo("Column 2").frameCount, 4);
    QCOMPARE(dsp->vector().dataInfo("INDEX").frameCount, 4);
    QCOMPARE(dsp->vector().list().count(), 3);
    QVERIFY(!dsp->isEmpty());

    Kst::DataVectorPtr rvp = Kst::kst_cast<Kst::DataVector>(_store.createObject<Kst::DataVector>());

    rvp->writeLock();
    rvp->change(dsp, "Column 1", 0, false, -1, true, 0, false, false);
    rvp->internalUpdate();
    rvp->unlock();

    QVERIFY(rvp->isValid());
    QCOMPARE(rvp->length(), 4);
    QCOMPARE(rvp->value()[0], 0.2);
    QVERIFY(rvp->value()[1] != rvp->value()[1]);

    QVERIFY(rvp->value()[2] == INF);

    QCOMPARE(rvp->value()[3], 0.0);

    rvp = Kst::kst_cast<Kst::DataVector>(_store.createObject<Kst::DataVector>());

    rvp->writeLock();
    rvp->change(dsp, "Column 2", 0, false, -1, true, 0, false, false);
    rvp->writeLock();
    rvp->internalUpdate();
    rvp->unlock();

    QVERIFY(rvp->isValid());
    QCOMPARE(rvp->length(), 4);
    QCOMPARE(rvp->value()[0], 0.1415);
    QCOMPARE(rvp->value()[1], -0.004);
    QCOMPARE(rvp->value()[2], 1.0);
    QCOMPARE(rvp->value()[3], 0.0);

    tf.close();
  }

  {
    QTemporaryFile tf;
    QVERIFY(tf.open());
    QTextStream ts(&tf);
    ts << "2 4" << Qt::endl;

    Kst::DataSourcePtr dsp = Kst::DataSourcePluginManager::findOrLoadSource(&_store, tf.fileName());

    QVERIFY(dsp);
    dsp->internalDataSourceUpdate(); // count the rows, as the update manager would
    QVERIFY(dsp->isValid());
    QVERIFY(dsp->hasConfigWidget());
    QCOMPARE(dsp->fileType(), QLatin1String("ASCII file"));
    QVERIFY(dsp->vector().isValid("INDEX"));
    QVERIFY(dsp->vector().isValid("Column 1"));
    QVERIFY(!dsp->vector().isValid("Column 0"));
    QVERIFY(dsp->vector().isValid("Column 2"));
    QVERIFY(!dsp->vector().isValid("Column 3"));
    QCOMPARE(dsp->vector().dataInfo("INDEX").samplesPerFrame, 1);
    QCOMPARE(dsp->vector().dataInfo("Column 1").samplesPerFrame, 1);
    QCOMPARE(dsp->vector().dataInfo("Column 2").samplesPerFrame, 1);
    QCOMPARE(dsp->vector().dataInfo("Column 1").frameCount, 1);
    QCOMPARE(dsp->vector().dataInfo("Column 2").frameCount, 1);
    QCOMPARE(dsp->vector().dataInfo("INDEX").frameCount, 1);
    QCOMPARE(dsp->vector().list().count(), 3);
    QVERIFY(!dsp->isEmpty());


    Kst::DataVectorPtr rvp = Kst::kst_cast<Kst::DataVector>(_store.createObject<Kst::DataVector>());

    rvp->writeLock();
    rvp->change(dsp, "Column 1", 0, false, -1, true, 0, false, false);
    rvp->internalUpdate();
    rvp->unlock();

    QVERIFY(rvp->isValid());
    QCOMPARE(rvp->length(), 1); // Are we allowed to have vectors of 1?
    QCOMPARE(rvp->value()[0], 2.0);

    rvp = Kst::kst_cast<Kst::DataVector>(_store.createObject<Kst::DataVector>());

    rvp->writeLock();
    rvp->change(dsp, "Column 2", 0, false, -1, true, 0, false, false);
    rvp->internalUpdate();
    rvp->unlock();

    QVERIFY(rvp->isValid());
    QCOMPARE(rvp->length(), 1);
    QCOMPARE(rvp->value()[0], 4.0);

    tf.close();
  }

  {
    QTemporaryFile tf;
    QVERIFY(tf.open());
    QTextStream ts(&tf);
    ts << ";" << Qt::endl;

    Kst::DataSourcePtr dsp = Kst::DataSourcePluginManager::findOrLoadSource(&_store, tf.fileName());

    QVERIFY(dsp);
    dsp->internalDataSourceUpdate(); // count the rows, as the update manager would
    QVERIFY(dsp->hasConfigWidget());
    QCOMPARE(dsp->fileType(), QLatin1String("ASCII file"));
    tf.close();
  }

  {
    QTemporaryFile tf;
    QVERIFY(tf.open());
    QTextStream ts(&tf);
    for (int i = 0; i < 39000; ++i) {
      ts << i << " " <<  i + 100 << " " << i + 1000 << Qt::endl;
    }

    Kst::DataSourcePtr dsp = Kst::DataSourcePluginManager::findOrLoadSource(&_store, tf.fileName());
    dsp->internalDataSourceUpdate();

    QVERIFY(dsp);
    QVERIFY(dsp->isValid());
    QVERIFY(dsp->hasConfigWidget());
    QCOMPARE(dsp->fileType(), QLatin1String("ASCII file"));
    QCOMPARE(dsp->vector().dataInfo("Column 1").frameCount, 39000);
    QCOMPARE(dsp->vector().dataInfo("Column 2").frameCount, 39000);
    QCOMPARE(dsp->vector().dataInfo("Column 3").frameCount, 39000);
    QCOMPARE(dsp->vector().dataInfo("INDEX").frameCount, 39000);
    QCOMPARE(dsp->vector().list().count(), 4);
    QVERIFY(!dsp->isEmpty());

    Kst::DataVectorPtr rvp = Kst::kst_cast<Kst::DataVector>(_store.createObject<Kst::DataVector>());

    rvp->writeLock();
    rvp->change(dsp, "Column 1", 0, false, -1, true, 0, false, false);
    rvp->internalUpdate();
    rvp->unlock();
    QVERIFY(rvp->isValid());
    QCOMPARE(rvp->length(), 39000);

    rvp = Kst::kst_cast<Kst::DataVector>(_store.createObject<Kst::DataVector>());

    rvp->writeLock();
    rvp->change(dsp, "Column 2", 0, false, -1, true, 10, true, false);
    rvp->internalUpdate();
    rvp->unlock();

    QVERIFY(rvp->isValid());
    QCOMPARE(rvp->length(), 3900);
    QCOMPARE(rvp->value()[0], 100.0);
    QCOMPARE(rvp->value()[1], 110.0);
    QCOMPARE(rvp->value()[2], 120.0);
    QCOMPARE(rvp->value()[3898], 39080.0);

    rvp = Kst::kst_cast<Kst::DataVector>(_store.createObject<Kst::DataVector>());

    rvp->writeLock();
    rvp->change(dsp, "Column 3", 0, false, -1, true, 10, true, true);
    rvp->internalUpdate();
    rvp->unlock();

    QVERIFY(rvp->isValid());
    QCOMPARE(rvp->length(), 3900);
    QCOMPARE(rvp->value()[0], 1004.5);
    QCOMPARE(rvp->value()[1], 1014.5);
    QCOMPARE(rvp->value()[2], 1024.5);
    QCOMPARE(rvp->value()[3898], 39984.5);

    QFile::remove(dsp->fileName());
    tf.close();

    rvp->writeLock();
    rvp->reload();
    rvp->unlock();
#ifndef Q_OS_WIN
    // Win32 you can't erase a file that's open
    QVERIFY(!rvp->isValid());
#endif
  }
}


namespace {

// Column 2 of an ASCII file, read with the given column type (0 whitespace, 1 fixed width 10) and
// "Interpret empty value as" mode (0 zero, 1 NaN, 2 previous). Every row is "1" then a token.
QVector<double> readAsciiTokens(Kst::ObjectStore *store, const QStringList &tokens, int columnType,
                                int nanMode) {
  QSettings &settings = Kst::DataSourcePluginManager::settingsObject();
  settings.beginGroup("ASCII file");
  settings.setValue("Column Type", columnType);
  settings.setValue("Column Width", 10);
  settings.setValue("NaN value", nanMode);
  settings.endGroup();

  QVector<double> values; // empty on failure, which the callers' size checks catch
  QTemporaryFile tf;
  if (!tf.open()) {
    return values;
  }
  for (const QString &token : tokens) {
    tf.write(QString("%1%2\n").arg("1", -10).arg(token, -10).toLatin1()); // fixed width 10
  }
  tf.flush();

  Kst::DataSourcePtr dsp = Kst::DataSourcePluginManager::findOrLoadSource(store, tf.fileName());
  if (dsp) {
    dsp->internalDataSourceUpdate();
    Kst::DataVectorPtr rvp = Kst::kst_cast<Kst::DataVector>(store->createObject<Kst::DataVector>());
    rvp->writeLock();
    rvp->change(dsp, "Column 2", 0, false, -1, true, 0, false, false);
    rvp->internalUpdate();
    rvp->unlock();
    for (int i = 0; i < rvp->length(); ++i) {
      values << rvp->value(i);
    }
  }

  settings.remove("ASCII file"); // back to the defaults for the other tests
  return values;
}

}

// Explicit "nan" and "inf" (any case, signed or not) keep their meaning in every column mode and
// whatever "Interpret empty value as" says; that setting applies to empty or unparsable fields.
void TestDataSource::testAsciiSpecialValues_data() {
  QTest::addColumn<int>("columnType");
  QTest::addColumn<int>("nanMode");
  QTest::newRow("whitespace, empty is zero") << 0 << 0;
  QTest::newRow("whitespace, empty is NaN") << 0 << 1;
  QTest::newRow("fixed width, empty is zero") << 1 << 0;
  QTest::newRow("fixed width, empty is NaN") << 1 << 1;
}

void TestDataSource::testAsciiSpecialValues() {
  if (!_plugins.contains("ASCII File Reader"))
    QSKIP("...couldn't find plugin.", SkipAll);
  QFETCH(int, columnType);
  QFETCH(int, nanMode);

  const double inf = std::numeric_limits<double>::infinity();
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const double empty = nanMode == 1 ? nan : 0.0;
  const QList<QPair<QString, double>> cases = {
    {"nan", nan}, {"NaN", nan}, {"-nan", nan}, {"+nan", nan},
    {"inf", inf}, {"Inf", inf}, {"INFINITY", inf}, {"+inf", inf}, {"-inf", -inf},
    {"1e400", inf}, {"-1e400", -inf}, {"2.5", 2.5}, {"-0.125", -0.125},
    {"abc", empty}, {"-", empty},
  };
  QStringList tokens;
  for (const auto &c : cases) {
    tokens << c.first;
  }

  const QVector<double> values = readAsciiTokens(&_store, tokens, columnType, nanMode);
  QCOMPARE(values.size(), int(cases.size()));
  for (int i = 0; i < cases.size(); ++i) {
    const double expected = cases[i].second;
    const double actual = values[i];
    const QString what = QString("token \"%1\": got %2").arg(cases[i].first).arg(actual);
    if (std::isnan(expected)) {
      QVERIFY2(std::isnan(actual), qPrintable(what));
    } else {
      QVERIFY2(actual == expected, qPrintable(what)); // exact, and inf == inf
    }
  }
}

// With "Interpret empty value as: previous", an empty field repeats the last number or explicit
// infinity, never an explicit NaN (one NaN would otherwise fill every following empty field).
void TestDataSource::testAsciiPreviousValue() {
  if (!_plugins.contains("ASCII File Reader"))
    QSKIP("...couldn't find plugin.", SkipAll);

  const QVector<double> values =
      readAsciiTokens(&_store, {"5", "nan", "abc", "-inf", "abc"}, 0, 2);
  QCOMPARE(values.size(), 5);
  QCOMPARE(values[0], 5.0);
  QVERIFY(std::isnan(values[1]));
  QCOMPARE(values[2], 5.0);
  QVERIFY(values[3] == -std::numeric_limits<double>::infinity());
  QVERIFY(values[4] == -std::numeric_limits<double>::infinity());
}


// A read error during an update (here: the file vanished after it was indexed) is logged, in
// interactive and non-interactive mode alike, and never shown in a dialog: a dialog would run a
// nested event loop in the middle of an update, and hang kst when nobody can close it.
void TestDataSource::testAsciiUnreadableIsLogged() {
  if (!_plugins.contains("ASCII File Reader"))
    QSKIP("...couldn't find plugin.", SkipAll);

  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString fileName = dir.filePath("vanishing.dat");
  {
    QFile f(fileName);
    QVERIFY(f.open(QIODevice::WriteOnly));
    for (int i = 0; i < 100; ++i) {
      f.write(QString("%1 %2\n").arg(i).arg(i * i).toLatin1());
    }
  }

  Kst::DataSourcePtr dsp = Kst::DataSourcePluginManager::findOrLoadSource(&_store, fileName);
  QVERIFY(dsp);
  dsp->internalDataSourceUpdate();
  QVERIFY(QFile::remove(fileName));

  // Anything that pops up in the read below would block it; close it after a while so that
  // the test fails instead of hanging.
  bool sawDialog = false;
  QTimer watchdog;
  QObject::connect(&watchdog, &QTimer::timeout, [&sawDialog]() {
    if (QWidget *w = QApplication::activeModalWidget()) {
      sawDialog = true;
      w->close();
    }
  });
  watchdog.start(200);

  const int logBefore = Kst::Debug::self()->logLength();
  Kst::DataVectorPtr rvp = Kst::kst_cast<Kst::DataVector>(_store.createObject<Kst::DataVector>());
  rvp->writeLock();
  rvp->change(dsp, "Column 2", 0, false, -1, true, 0, false, false);
  rvp->internalUpdate();
  rvp->unlock();
  watchdog.stop();

  QVERIFY(!sawDialog);
  bool logged = false;
  const QList<Kst::Debug::LogMessage> messages = Kst::Debug::self()->messages();
  for (int i = logBefore; i < messages.size(); ++i) {
    if (messages[i].level == Kst::Debug::Error && messages[i].msg.contains(fileName)) {
      logged = true;
    }
  }
  QVERIFY2(logged, "the read error was not logged as an error naming the file");
}


void TestDataSource::testDirectoriesAreRejectedByFileSources() {
  QTemporaryDir root;
  QVERIFY(root.isValid());

  const QStringList names = {
    QStringLiteral("plain-directory"),
    QStringLiteral("directory.fits"),
    QStringLiteral("directory.h5"),
    QStringLiteral("directory.hdf5"),
    QStringLiteral("directory.mat"),
    QStringLiteral("directory.nc"),
    QStringLiteral("directory.png"),
    QStringLiteral("directory.tif"),
    QStringLiteral("directory.tiff")
  };

  for (const QString &name : names) {
    const QString path = root.filePath(name);
    QVERIFY2(QDir().mkpath(path), qPrintable(path));
    QVERIFY2(!Kst::DataSourcePluginManager::validSource(path),
             qPrintable(QStringLiteral("Directory was recognized as a datasource: %1").arg(path)));
  }
}


void TestDataSource::testDirfile() {
  if (!_plugins.contains("DirFile Reader"))
    QSKIP("...couldn't find plugin.", SkipAll);

  //These tests assume that the dirfile was generated with dirfile_maker

  {
    QString fifteen = QString(TOSTRING(KST_SRC_DIR)) + QDir::separator() + QString("tests/data") +
                      QDir::separator() + QString("dirfile_testcase") +
                      QDir::separator() + QString("15count");
    if (!QFile::exists(fifteen + QDir::separator() + "format")) {
      QFAIL("test dirfile missing");
    }
    printf("Opening dirfile = %s for test.\n", fifteen.toLatin1().data());

    Kst::DataSourcePtr dsp = Kst::DataSourcePluginManager::findOrLoadSource(&_store, fifteen);
    dsp->internalDataSourceUpdate();

    QVERIFY(dsp);
    QVERIFY(dsp->isValid());
    QVERIFY(!dsp->hasConfigWidget());
    QCOMPARE(dsp->fileType(), QLatin1String("Directory of Binary Files"));
    QVERIFY(dsp->vector().isValid("INDEX"));
    QCOMPARE(dsp->vector().dataInfo("INDEX").frameCount, 17);
    QVERIFY(dsp->vector().isValid("cos"));
    QVERIFY(dsp->vector().isValid("fcount"));
    QVERIFY(dsp->vector().isValid("scount"));
    QVERIFY(dsp->vector().isValid("sine"));
    QVERIFY(dsp->vector().isValid("ssine"));
    QVERIFY(!dsp->vector().isValid("foo"));

    //TODO test samples per frame?

    QCOMPARE(dsp->fileName(), fifteen);
    QCOMPARE(dsp->vector().list().count(), 6);
    QVERIFY(dsp->vector().isListComplete());

    QVERIFY(!dsp->isEmpty());

  {
    //Skip FIVE frames...

    Kst::DataVectorPtr rvp = Kst::kst_cast<Kst::DataVector>(_store.createObject<Kst::DataVector>());

    rvp->writeLock();
    rvp->change(dsp, "INDEX", 0, false, -1, true, 5, true, false);
    rvp->internalUpdate();
    rvp->unlock();

    // 17 frames: items {0, 5, 10}; frames 15 and 16 do not fill a skip block
    QCOMPARE(3, rvp->length());
    QCOMPARE(0.0, rvp->value(0));
    QCOMPARE(5.0, rvp->value(1));
    QCOMPARE(10.0, rvp->value(2));

    QCOMPARE(15, rvp->numFrames());
    QCOMPARE(0, rvp->startFrame());

    QCOMPARE(-1, rvp->reqNumFrames());
    QCOMPARE(0, rvp->reqStartFrame());

    QCOMPARE(true, rvp->readToEOF());
    QCOMPARE(false, rvp->countFromEOF());
    QCOMPARE(true, rvp->doSkip());
    QCOMPARE(5, rvp->skip());
    QCOMPARE(false, rvp->doAve());
  }
  {
    //Skip FIVE frames start at 3...
    Kst::DataVectorPtr rvp = Kst::kst_cast<Kst::DataVector>(_store.createObject<Kst::DataVector>());

    rvp->writeLock();
    rvp->change(dsp, "INDEX", 3, false, -1, true, 5, true, false);
    rvp->internalUpdate();
    rvp->unlock();

    // from a given start, samples are not aligned to skip boundaries (since 2013): items {3, 8}
    QCOMPARE(2, rvp->length());
    QCOMPARE(3.0, rvp->value(0));
    QCOMPARE(8.0, rvp->value(1));

    QCOMPARE(10, rvp->numFrames());
    QCOMPARE(3, rvp->startFrame());

    QCOMPARE(-1, rvp->reqNumFrames());
    QCOMPARE(3, rvp->reqStartFrame());

    QCOMPARE(true, rvp->readToEOF());
    QCOMPARE(false, rvp->countFromEOF());
    QCOMPARE(true, rvp->doSkip());
    QCOMPARE(5, rvp->skip());
    QCOMPARE(false, rvp->doAve());
  }
  {
    //Skip FIVE frames 11 from end...
    Kst::DataVectorPtr rvp = Kst::kst_cast<Kst::DataVector>(_store.createObject<Kst::DataVector>());

    rvp->writeLock();
    rvp->change(dsp, "INDEX", 0, false, 11, false, 5, true, false);
    rvp->internalUpdate();
    rvp->unlock();

    //We should have length equal to two...  items {0, 5}
    QCOMPARE(2, rvp->length());
    QCOMPARE(0.0, rvp->value(0));
    QCOMPARE(5.0, rvp->value(1));

    QCOMPARE(10, rvp->numFrames());
    QCOMPARE(0, rvp->startFrame());

    QCOMPARE(11, rvp->reqNumFrames());
    QCOMPARE(0, rvp->reqStartFrame());

    QCOMPARE(false, rvp->readToEOF());
    QCOMPARE(false, rvp->countFromEOF());
    QCOMPARE(true, rvp->doSkip());
    QCOMPARE(5, rvp->skip());
    QCOMPARE(false, rvp->doAve());
  }
  {
    //Skip FIVE frames and countFromEOF()...
    Kst::DataVectorPtr rvp = Kst::kst_cast<Kst::DataVector>(_store.createObject<Kst::DataVector>());

    rvp->writeLock();
    rvp->change(dsp, "INDEX", -1, true, 10, false, 5, true, false);
    rvp->internalUpdate();
    rvp->unlock();

    // counting from the end, the window ends at the last complete skip block (frames 15 and 16
    // do not fill one) and starts on a skip boundary: items {5, 10}
    QCOMPARE(2, rvp->length());
    QCOMPARE(5.0, rvp->value(0));
    QCOMPARE(10.0, rvp->value(1));

    QCOMPARE(10, rvp->numFrames());
    QCOMPARE(5, rvp->startFrame());

    QCOMPARE(10, rvp->reqNumFrames());
    QCOMPARE(-1, rvp->reqStartFrame());

    QCOMPARE(false, rvp->readToEOF());
    QCOMPARE(true, rvp->countFromEOF());
    QCOMPARE(true, rvp->doSkip());
    QCOMPARE(5, rvp->skip());
    QCOMPARE(false, rvp->doAve());
  }
  }
}


void TestDataSource::testQImageSource() {
  bool ok = true;

  if (!_plugins.contains("QImage Source Reader"))
    QSKIP("...couldn't find plugin.", SkipAll);

  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString imageFile = TestImage::write(dir.path());
  QVERIFY(!imageFile.isEmpty());

  Kst::DataSourcePtr dsp = Kst::DataSourcePluginManager::findOrLoadSource(&_store, imageFile);
  QVERIFY(dsp);
  dsp->internalDataSourceUpdate();

  QVERIFY(dsp->isValid());
  QVERIFY(!dsp->hasConfigWidget());
  QCOMPARE(dsp->fileType(), QLatin1String("QImage image"));
  QVERIFY(dsp->vector().isValid("INDEX"));
  QCOMPARE(dsp->vector().dataInfo("INDEX").frameCount, 1024);
  QVERIFY(dsp->vector().isValid("RED"));
  QVERIFY(dsp->vector().isValid("BLUE"));
  QVERIFY(dsp->vector().isValid("GREEN"));
  QVERIFY(dsp->vector().isValid("GRAY"));
  QVERIFY(!dsp->vector().isValid("foo"));

  //TODO test samples per frame?

  QCOMPARE(dsp->fileName(), imageFile);
  QCOMPARE(dsp->vector().list().count(), 5);
  QVERIFY(dsp->vector().isListComplete());

  QVERIFY(!dsp->isEmpty());

  QVERIFY(dsp->matrix().isValid("RED"));
  QVERIFY(dsp->matrix().isValid("BLUE"));
  QVERIFY(dsp->matrix().isValid("GREEN"));
  QVERIFY(dsp->matrix().isValid("GRAY"));
  QVERIFY(!dsp->matrix().isValid("foo"));

  {
    Kst::DataMatrixPtr matrix = Kst::kst_cast<Kst::DataMatrix>(_store.createObject<Kst::DataMatrix>());
    matrix->change(dsp, "GRAY", 0, 0, -1, -1, false, false, 0, 0, false, 0, 0, 1, 1);

    matrix->writeLock();
    matrix->internalUpdate();
    matrix->unlock();


    QCOMPARE(matrix->xNumSteps(), 32);
    QCOMPARE(matrix->yNumSteps(), 32);
    QCOMPARE(matrix->xStepSize(), 1.0);
    QCOMPARE(matrix->yStepSize(), 1.0);
    QCOMPARE(matrix->minX(), 0.0);
    QCOMPARE(matrix->minY(), 0.0);

    QCOMPARE(matrix->minValue(), 0.0);
    QCOMPARE(matrix->maxValue(), 255.0);

    QCOMPARE(matrix->minValuePositive(), 1.0);

    QCOMPARE(matrix->sampleCount(), 1024);

    // y points up: matrix (x, y) is image pixel (x, 31 - y)
    QCOMPARE(matrix->value(0, 0, &ok), TestImage::matrixValue(0, 0));
    QVERIFY(ok);
    QCOMPARE(matrix->value(25, 3, &ok), TestImage::matrixValue(25, 3));
    QVERIFY(ok);
    QCOMPARE(matrix->value(0, 31, &ok), 0.0); // the top left pixel
    QVERIFY(ok);
  }
  {
    Kst::DataVectorPtr rvp = Kst::kst_cast<Kst::DataVector>(_store.createObject<Kst::DataVector>());

    rvp->writeLock();
    rvp->change(dsp, "INDEX", 0, false, -1, true, 1, false, false);
    rvp->internalUpdate();
    rvp->unlock();

    QCOMPARE(1024, rvp->length());
    QCOMPARE(0.0, rvp->value(0));
    QCOMPARE(1.0, rvp->value(1));
    QCOMPARE(2.0, rvp->value(2));
    QCOMPARE(1023.0, rvp->value(1023));

    QCOMPARE(1024, rvp->numFrames());
    QCOMPARE(0, rvp->startFrame());

    QCOMPARE(-1, rvp->reqNumFrames());
    QCOMPARE(0, rvp->reqStartFrame());

    QCOMPARE(true, rvp->readToEOF());
    QCOMPARE(false, rvp->countFromEOF());
    QCOMPARE(false, rvp->doSkip());
    QCOMPARE(0, rvp->skip());
    QCOMPARE(false, rvp->doAve());
  }
  {
    // the gray vector reads the image row by row from the top
    Kst::DataVectorPtr rvp = Kst::kst_cast<Kst::DataVector>(_store.createObject<Kst::DataVector>());

    rvp->writeLock();
    rvp->change(dsp, "GRAY", 0, false, -1, true, 1, false, false);
    rvp->internalUpdate();
    rvp->unlock();

    QCOMPARE(rvp->length(), 1024);
    for (int i : {0, 1, 31, 32, 255, 256, 1000, 1023}) {
      QCOMPARE(rvp->value(i), double(TestImage::gray(i % 32, i / 32)));
    }
  }
}


void TestDataSource::testFITSImage() {
  bool ok = true;

  if (!_plugins.contains("FITS Image Source Reader"))
    QSKIP("...couldn't find plugin.", SkipAll);

  //These tests assume that the fits image test.fits exists in tests/data/fitsimage_testcase
  QString imageFile = QString(TOSTRING(KST_SRC_DIR)) + QDir::separator() + QString("tests/data") +
                      QDir::separator() + QString("fitsimage_testcase") + QDir::separator() + QString("test.fits");

  if (!QFile::exists(imageFile)) {
    QFAIL("test image missing");
  }

  printf("Opening image = %s for test.\n", imageFile.toLatin1().data());

  Kst::DataSourcePtr dsp = Kst::DataSourcePluginManager::findOrLoadSource(&_store, imageFile);
  dsp->internalDataSourceUpdate();

  QVERIFY(dsp);
  QVERIFY(dsp->isValid());
  QVERIFY(!dsp->hasConfigWidget());
  QCOMPARE(dsp->fileType(), QLatin1String("FITS image"));
  QVERIFY(dsp->vector().isValid("INDEX"));
  QCOMPARE(dsp->vector().dataInfo("INDEX").frameCount, 58800);
  QVERIFY(dsp->vector().isValid("1"));
  QVERIFY(!dsp->vector().isValid("foo"));

  //TODO test samples per frame?

  QCOMPARE(dsp->fileName(), imageFile);
  // INDEX, the default image "1", and every image HDU by name (images as vectors, since 2026)
  QCOMPARE(dsp->vector().list(), QStringList({"INDEX", "1", "flux", "hits", "var", "flags", "zero",
                                              "naive", "naivar"}));
  QVERIFY(dsp->vector().isListComplete());

  QVERIFY(!dsp->isEmpty());

  QVERIFY(dsp->matrix().isValid("1"));
  QVERIFY(!dsp->matrix().isValid("foo"));

  {
    // the file's own world coordinates (WCS): 10 arcsec pixels, CRVAL at pixel CRPIX
    Kst::DataMatrixPtr matrix = Kst::kst_cast<Kst::DataMatrix>(_store.createObject<Kst::DataMatrix>());
    matrix->change(dsp, "1", 0, 0, -1, -1, false, false, 0, 0, false, 0, 0, 1, 1);

    matrix->writeLock();
    matrix->internalUpdate();
    matrix->unlock();

    const double step = 0.00277777777777778; // |CDELT1|, |CDELT2|
    const double minX = 41.5791666666667 - 160 * step; // CRVAL1 - CRPIX1 * step
    const double minY = -30.2747222222222 - 105 * step; // CRVAL2 - CRPIX2 * step
    QCOMPARE(matrix->xNumSteps(), 280);
    QCOMPARE(matrix->yNumSteps(), 210);
    QCOMPARE(matrix->xStepSize(), step);
    QCOMPARE(matrix->yStepSize(), step);
    QCOMPARE(matrix->minX(), minX);
    QCOMPARE(matrix->minY(), minY);

    QCOMPARE(matrix->minValue(), -86.297431945800781);
    QCOMPARE(matrix->maxValue(), 487.873565673828125);

    // the same pixel as (12, 61) in pixel coordinates below
    QCOMPARE(matrix->value(minX + 12.5 * step, minY + 61.5 * step, &ok), -17.691156387329102);
    QVERIFY(ok);
  }
  {
    // pixel coordinates, overriding the file's scale
    Kst::DataMatrixPtr matrix = Kst::kst_cast<Kst::DataMatrix>(_store.createObject<Kst::DataMatrix>());
    matrix->change(dsp, "1", 0, 0, -1, -1, false, false, 0, 0, true, 0, 0, 1, 1);

    matrix->writeLock();
    matrix->internalUpdate();
    matrix->unlock();

    QCOMPARE(matrix->xNumSteps(), 280);
    QCOMPARE(matrix->yNumSteps(), 210);

    QCOMPARE(matrix->xStepSize(), 1.0);
    QCOMPARE(matrix->yStepSize(), 1.0);
    QCOMPARE(matrix->minX(), 0.0);
    QCOMPARE(matrix->minY(), 0.0);

    QCOMPARE(matrix->minValue(), -86.297431945800781);
    QCOMPARE(matrix->maxValue(), 487.873565673828125);

    QCOMPARE(matrix->minValuePositive(), 0.000308976683300);

    QCOMPARE(matrix->sampleCount(), 58800);

    QCOMPARE(matrix->value(0, 0, &ok), 0.0);
    QVERIFY(!ok);

    QCOMPARE(matrix->value(12, 61, &ok), -17.691156387329102);
    QVERIFY(ok);
  }
  {
    Kst::DataVectorPtr rvp = Kst::kst_cast<Kst::DataVector>(_store.createObject<Kst::DataVector>());

    rvp->writeLock();
    rvp->change(dsp, "INDEX", 0, false, -1, true, 1, false, false);
    rvp->internalUpdate();
    rvp->unlock();

    QCOMPARE(58800, rvp->length());
    QCOMPARE(0.0, rvp->value(0));
    QCOMPARE(1.0, rvp->value(1));
    QCOMPARE(2.0, rvp->value(2));
    QCOMPARE(1023.0, rvp->value(1023));

    QCOMPARE(58800, rvp->numFrames());
    QCOMPARE(0, rvp->startFrame());

    QCOMPARE(-1, rvp->reqNumFrames());
    QCOMPARE(0, rvp->reqStartFrame());

    QCOMPARE(true, rvp->readToEOF());
    QCOMPARE(false, rvp->countFromEOF());
    QCOMPARE(false, rvp->doSkip());
    QCOMPARE(0, rvp->skip());
    QCOMPARE(false, rvp->doAve());
  }
}

QTEST_MAIN(TestDataSource)

// vim: ts=2 sw=2 et
