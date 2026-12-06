/***************************************************************************
 *                                                                         *
 *   copyright : (C) 2026 The University of Toronto                        *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#include "testcurve.h"

#include <QtTest>

#include <datacollection.h>
#include <generatedvector.h>
#include <objectstore.h>

#include <curve.h>

static Kst::ObjectStore _store;

// Removing a Relation from the store asks Data::self() to take it off the plots, so a
// headless test needs a Data instance (the app installs its own).
class HeadlessData : public Kst::Data {};

void TestCurve::initTestCase() {
  Kst::Data::replaceSelf(new HeadlessData);
}

void TestCurve::cleanupTestCase() {
  _store.clear();
}

// The vector accessors used to dereference QHash::find() without checking for end(), so
// reading a vector the curve does not have (e.g. an unset error bar) crashed.
void TestCurve::testUnsetVectorsAreNull() {
  Kst::CurvePtr c = Kst::kst_cast<Kst::Curve>(_store.createObject<Kst::Curve>());
  QVERIFY(c);

  // A fresh curve has no vectors at all.
  QVERIFY(!c->xVector());
  QVERIFY(!c->yVector());
  QVERIFY(!c->xErrorVector());
  QVERIFY(!c->yErrorVector());
  QVERIFY(!c->xMinusErrorVector());
  QVERIFY(!c->yMinusErrorVector());

  Kst::GeneratedVectorPtr x = Kst::kst_cast<Kst::GeneratedVector>(_store.createObject<Kst::GeneratedVector>());
  Kst::GeneratedVectorPtr y = Kst::kst_cast<Kst::GeneratedVector>(_store.createObject<Kst::GeneratedVector>());
  QVERIFY(x);
  QVERIFY(y);
  x->changeRange(0, 10, 11);
  y->changeRange(-5, 5, 11);

  c->writeLock();
  c->setXVector(Kst::VectorPtr(x));
  c->setYVector(Kst::VectorPtr(y));
  c->unlock();

  QCOMPARE(c->xVector().data(), static_cast<Kst::Vector*>(x.data()));
  QCOMPARE(c->yVector().data(), static_cast<Kst::Vector*>(y.data()));
  QVERIFY(!c->xErrorVector());
  QVERIFY(!c->yErrorVector());
  QVERIFY(!c->xMinusErrorVector());
  QVERIFY(!c->yMinusErrorVector());

  // Clearing a vector removes it; reading it back is null again.
  c->writeLock();
  c->setXVector(Kst::VectorPtr());
  c->unlock();
  QVERIFY(!c->xVector());
}

QTEST_MAIN(TestCurve)

// vim: ts=2 sw=2 et
