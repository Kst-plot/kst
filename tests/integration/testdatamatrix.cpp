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

#include "testdatamatrix.h"

#include <QtTest>


#include "datamatrix.h"
#include "datasource.h"
#include "math_kst.h"
#include "datacollection.h"
#include "objectstore.h"
#include "datasourcepluginmanager.h"
#include "testimage.h"
#include "testnextcolor.h"
#include "testsettings.h"

#include <QTemporaryDir>

#include <QXmlStreamAttributes>

static Kst::ObjectStore _store;
static TestNextColor _colors; // data sources take their color from the application

void TestDataMatrix::initTestCase() {
  QVERIFY(_settingsDir.isValid());
  isolateTestSettings(_settingsDir.path());
}

void TestDataMatrix::cleanupTestCase() {
  _store.clear();
}


void TestDataMatrix::testDataMatrix() {
  bool ok = true;

  QStringList _plugins = Kst::DataSourcePluginManager::pluginList();

  //basic default constructor values
  Kst::DataMatrixPtr m1 = Kst::kst_cast<Kst::DataMatrix>(_store.createObject<Kst::DataMatrix>());
  QCOMPARE(m1->sampleCount(), 0);
  QCOMPARE(m1->minValue(), 0.0);
  QCOMPARE(m1->maxValue(), 0.0);
  QCOMPARE(m1->value(0, 0, &ok), 0.0);
  QVERIFY(!ok);
  QCOMPARE(m1->value(10, 10, &ok), 0.0); //should be outside the boundaries.
  QVERIFY(!ok);
  QCOMPARE(m1->meanValue(), 0.0);

  const qint64 largeFrame = qint64(1) << 40;
  m1->setFrame(largeFrame);
  QCOMPARE(m1->frame(), largeFrame);
  m1->setFrame(0);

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

  m1->change(dsp, "GRAY", 0, 0, -1, -1, false, false, 1, 0, false, 0.0, 0.0, 1.0, 1.0);

  m1->writeLock();
  m1->internalUpdate();
  m1->unlock();

  QCOMPARE(m1->xNumSteps(), 32);
  QCOMPARE(m1->yNumSteps(), 32);
  QCOMPARE(m1->xStepSize(), 1.0);
  QCOMPARE(m1->yStepSize(), 1.0);
  QCOMPARE(m1->minX(), 0.0);
  QCOMPARE(m1->minY(), 0.0);

  QCOMPARE(m1->minValue(), 0.0);
  QCOMPARE(m1->maxValue(), 255.0);

  QCOMPARE(m1->minValuePositive(), 1.0);

  QCOMPARE(m1->sampleCount(), 1024);

  // y points up: matrix (x, y) is image pixel (x, 31 - y)
  for (int x = 0; x < 32; ++x) {
    for (int y = 0; y < 32; ++y) {
      QCOMPARE(m1->value(x, y, &ok), TestImage::matrixValue(x, y));
      QVERIFY(ok);
    }
  }
}

QTEST_MAIN(TestDataMatrix)

// vim: ts=2 sw=2 et
