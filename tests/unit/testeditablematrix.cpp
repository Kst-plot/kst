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

#include "testeditablematrix.h"

#include <QtTest>

#include <math_kst.h>
#include <datacollection.h>
#include <objectstore.h>
#include <builtinprimitives.h>
#include <editablematrix.h>
#include <namedobject.h>
#include <primitivefactory.h>

#include <QXmlStreamReader>
#include <QXmlStreamWriter>

static Kst::ObjectStore _store;

void TestEditableMatrix::cleanupTestCase() {
	_store.clear();
}


void TestEditableMatrix::testEditableMatrix() {

  bool ok = true;

  Kst::EditableMatrixPtr um1 = Kst::kst_cast<Kst::EditableMatrix>(_store.createObject<Kst::EditableMatrix>());
  Q_ASSERT(um1);
  um1->resize(3, 3, true);
  um1->setEditable(true);
  QVERIFY(um1->setValue(0, 0, 1));
  QVERIFY(um1->setValue(1, 1, 1));
  QVERIFY(um1->setValue(2, 2, 1));

  QCOMPARE(um1->value(0, 0, &ok), 1.0);
  QVERIFY(ok);
  QCOMPARE(um1->value(0, 1, &ok), 0.0);
  QVERIFY(ok);
  QCOMPARE(um1->value(0, 2, &ok), 0.0);
  QVERIFY(ok);
  QCOMPARE(um1->value(1, 0, &ok), 0.0);
  QVERIFY(ok);
  QCOMPARE(um1->value(1, 1, &ok), 1.0);
  QVERIFY(ok);
  QCOMPARE(um1->value(1, 2, &ok), 0.0);
  QVERIFY(ok);
  QCOMPARE(um1->value(2, 0, &ok), 0.0);
  QVERIFY(ok);
  QCOMPARE(um1->value(2, 1, &ok), 0.0);
  QVERIFY(ok);
  QCOMPARE(um1->value(2, 2, &ok), 1.0);
  QVERIFY(ok);

  QVERIFY(um1->resize(3, 3, false));
  um1->zero();
  QCOMPARE(um1->value(0, 0, &ok), 0.0);
  QVERIFY(ok);
  QCOMPARE(um1->value(0, 1, &ok), 0.0);
  QVERIFY(ok);
  QCOMPARE(um1->value(0, 2, &ok), 0.0);
  QVERIFY(ok);
  QCOMPARE(um1->value(1, 0, &ok), 0.0);
  QVERIFY(ok);
  QCOMPARE(um1->value(1, 1, &ok), 0.0);
  QVERIFY(ok);
  QCOMPARE(um1->value(1, 2, &ok), 0.0);
  QVERIFY(ok);
  QCOMPARE(um1->value(2, 0, &ok), 0.0);
  QVERIFY(ok);
  QCOMPARE(um1->value(2, 1, &ok), 0.0);
  QVERIFY(ok);
  QCOMPARE(um1->value(2, 2, &ok), 0.0);
  QVERIFY(ok);

  QVERIFY(um1->setValue(0, 0, 1));
  QVERIFY(um1->setValue(1, 1, 1));
  QVERIFY(um1->setValue(2, 2, 1));

  QVERIFY(um1->resize(2, 2, false));
  QCOMPARE(um1->sampleCount(), 4);

  QCOMPARE(um1->value(0, 0, &ok), 1.0);
  QVERIFY(ok);
  QCOMPARE(um1->value(0, 1, &ok), 0.0);
  QVERIFY(ok);
  QCOMPARE(um1->value(0, 2, &ok), 0.0);
  QVERIFY(!ok);
  QCOMPARE(um1->value(1, 0, &ok), 0.0);
  QVERIFY(ok);
  QCOMPARE(um1->value(1, 1, &ok), 1.0);
  QVERIFY(ok);
  QCOMPARE(um1->value(1, 2, &ok), 0.0);
  QVERIFY(!ok);

  QVERIFY(um1->resize(4, 4, true));
  QCOMPARE(um1->value(0, 0, &ok), 1.0);
  QVERIFY(ok);
  QCOMPARE(um1->value(0, 1, &ok), 0.0);
  QVERIFY(ok);
  QCOMPARE(um1->value(0, 2, &ok), 0.0);
  QVERIFY(ok);
  QCOMPARE(um1->value(0, 3, &ok), 0.0);
  QVERIFY(ok);
  QCOMPARE(um1->value(1, 0, &ok), 0.0);
  QVERIFY(ok);
  QCOMPARE(um1->value(1, 1, &ok), 1.0);
  QVERIFY(ok);
  QCOMPARE(um1->value(1, 2, &ok), 0.0);
  QVERIFY(ok);
  QCOMPARE(um1->value(1, 3, &ok), 0.0);
  QVERIFY(ok);
  QCOMPARE(um1->value(2, 0, &ok), 0.0);
  QVERIFY(ok);
  QCOMPARE(um1->value(2, 1, &ok), 0.0);
  QVERIFY(ok);
  QCOMPARE(um1->value(2, 2, &ok), 0.0);
  QVERIFY(ok);
  QCOMPARE(um1->value(2, 3, &ok), 0.0);
  QVERIFY(ok);
  QCOMPARE(um1->value(3, 0, &ok), 0.0);
  QVERIFY(ok);
  QCOMPARE(um1->value(3, 1, &ok), 0.0);
  QVERIFY(ok);
  QCOMPARE(um1->value(3, 2, &ok), 0.0);
  QVERIFY(ok);
  QCOMPARE(um1->value(3, 3, &ok), 0.0);
  QVERIFY(ok);



  QVERIFY(um1->resize(3, 3, false));
  QVERIFY(um1->setValue(0, 0, 1.716299));
  QVERIFY(um1->setValue(0, 1, -0.485527));
  QVERIFY(um1->setValue(0, 2, -0.288690));
  QVERIFY(um1->setValue(1, 0, 1.716299));
  QVERIFY(um1->setValue(1, 1, NAN));
  QVERIFY(um1->setValue(1, 2, -0.274957));
  QVERIFY(um1->setValue(2, 0, 1.711721));
  QVERIFY(um1->setValue(2, 1, -0.485527));
  QVERIFY(um1->setValue(2, 2, -0.293267));

  QCOMPARE(um1->value(0, 0), 1.716299);
  QCOMPARE(um1->value(0, 1),  -0.485527);
  QCOMPARE(um1->value(0, 2), -0.288690);
  QCOMPARE(um1->value(1, 0), 1.716299);
  QCOMPARE(um1->value(1, 1), 0.0);
  QCOMPARE(um1->value(1, 2), -0.274957);
  QCOMPARE(um1->value(2, 0), 1.711721);
  QCOMPARE(um1->value(2, 1), -0.485527);
  QCOMPARE(um1->value(2, 2), -0.293267);

  QCOMPARE(um1->minValue(), 0.0);
  QCOMPARE(um1->maxValue(), 0.0);
}

// An editable matrix keeps its data in the session file: save it, load it back through the
// factory, and get the same geometry, values (NaN included) and name.
void TestEditableMatrix::testSaveAndLoad() {
  Kst::EditableMatrixPtr m = Kst::kst_cast<Kst::EditableMatrix>(_store.createObject<Kst::EditableMatrix>());
  QVERIFY(m);
  m->change(3, 2, 1234567.125, -2.25, 0.5, 0.001953125);
  m->setDescriptiveName("calibration");
  const double values[3][2] = {{1.0/3.0, -0.485527}, {NAN, 1e-300}, {1.711721e12, -0.0}};
  for (int x = 0; x < 3; ++x) {
    for (int y = 0; y < 2; ++y) {
      QVERIFY(m->setValueRaw(x, y, values[x][y]));
    }
  }

  Kst::Builtins::initPrimitives(); // the factories, as the application registers them

  QString session;
  {
    QXmlStreamWriter writer(&session);
    writer.writeStartElement("variables");
    m->save(writer);
    writer.writeEndElement();
  }

  Kst::ObjectStore store;
  Kst::EditableMatrixPtr loaded;
  QXmlStreamReader reader(session);
  while (!reader.atEnd()) {
    if (reader.isStartElement() && reader.name() != QLatin1String("variables")) {
      loaded = Kst::kst_cast<Kst::EditableMatrix>(Kst::PrimitiveFactory::parse(&store, reader));
    }
    reader.readNext();
  }
  QVERIFY(!reader.hasError());
  QVERIFY(loaded);

  QCOMPARE(loaded->descriptiveName(), QString("calibration"));
  QCOMPARE(loaded->xNumSteps(), 3);
  QCOMPARE(loaded->yNumSteps(), 2);
  QCOMPARE(loaded->minX(), 1234567.125);
  QCOMPARE(loaded->minY(), -2.25);
  QCOMPARE(loaded->xStepSize(), 0.5);
  QCOMPARE(loaded->yStepSize(), 0.001953125);
  for (int x = 0; x < 3; ++x) {
    for (int y = 0; y < 2; ++y) {
      bool ok;
      const double v = loaded->valueRaw(x, y, &ok);
      if (std::isnan(values[x][y])) {
        QVERIFY(!ok);
      } else {
        QVERIFY(ok);
        QCOMPARE(v, values[x][y]);
      }
    }
  }
}

// setValues (used by scripting) replaces all values, x-major, changing the size but keeping
// the geometry; sizes below 1 are ignored.
void TestEditableMatrix::testSetValues() {
  Kst::EditableMatrixPtr m = Kst::kst_cast<Kst::EditableMatrix>(_store.createObject<Kst::EditableMatrix>());
  QVERIFY(m);
  m->change(1, 1, -1.0, 2.0, 0.5, 0.25);
  const double z[6] = {0, 1, 2, 10, 11, 12};   // x = 0: y 0..2; x = 1: y 0..2
  m->writeLock();
  m->setValues(z, 2, 3);
  m->unlock();
  QCOMPARE(m->xNumSteps(), 2);
  QCOMPARE(m->yNumSteps(), 3);
  QCOMPARE(m->minX(), -1.0);
  QCOMPARE(m->minY(), 2.0);
  QCOMPARE(m->xStepSize(), 0.5);
  QCOMPARE(m->yStepSize(), 0.25);
  QCOMPARE(m->valueRaw(0, 2), 2.0);
  QCOMPARE(m->valueRaw(1, 0), 10.0);
  QCOMPARE(m->valueRaw(1, 2), 12.0);
  m->writeLock();
  m->setValues(z, 0, 3);
  m->unlock();
  QCOMPARE(m->xNumSteps(), 2);
}

QTEST_MAIN(TestEditableMatrix)
