/***************************************************************************
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

// Short names must stay unique, and references to objects must keep finding
// the object they meant, even when an old session file is loaded after a data
// source has changed the number of automatic primitives it creates.

#include <QtTest>

#include "namedobject.h"
#include "objectstore.h"
#include "scalar.h"

using namespace Kst;

class TestShortNames : public QObject {
  Q_OBJECT

private:
  // create a scalar with a manual descriptive name, forcing its short name
  // index (to reproduce what loading an old session file can do)
  ScalarPtr makeScalar(ObjectStore &store, const QString &name, int index = -1) {
    if (index > 0) {
      _scalarnum = index;
    }
    ScalarPtr s = store.createObject<Scalar>();
    s->setDescriptiveName(name);
    return s;
  }

private Q_SLOTS:
  void init() { NamedObject::resetNameIndex(); }

  // both parts of "name (X1)" match: that object, even if the short name is duplicated
  void testRetrieveDuplicateShortName() {
    ObjectStore store;
    ScalarPtr a = makeScalar(store, "a", 1);
    ScalarPtr b = makeScalar(store, "b", 1);
    QCOMPARE(a->shortName(), QString("X1"));
    QCOMPARE(b->shortName(), QString("X1"));

    QCOMPARE(store.retrieveObject("a (X1)").data(), a.data());
    QCOMPARE(store.retrieveObject("b (X1)").data(), b.data());
    // no descriptive name: the first object with the short name, as before
    QCOMPARE(store.retrieveObject("X1").data(), a.data());
    // an unknown descriptive name: fall back to the short name
    QCOMPARE(store.retrieveObject("c (X1)").data(), a.data());
  }

  // the short name points to another object, or to none: use the descriptive name if it is unique
  void testRetrieveShiftedShortName() {
    ObjectStore store;
    ScalarPtr a = makeScalar(store, "a");
    ScalarPtr c = makeScalar(store, "c");
    QCOMPARE(a->shortName(), QString("X1"));
    QCOMPARE(c->shortName(), QString("X2"));

    QCOMPARE(store.retrieveObject("c (X1)").data(), c.data());
    QCOMPARE(store.retrieveObject("c (X9)").data(), c.data());
    QCOMPARE(store.retrieveObject("a (X2)").data(), a.data());
    QVERIFY(!store.retrieveObject("z (X9)"));
  }

  // a descriptive name that is not unique does not override the short name
  void testRetrieveAmbiguousDescriptiveName() {
    ObjectStore store;
    ScalarPtr a = makeScalar(store, "a");
    ScalarPtr d1 = makeScalar(store, "d");
    ScalarPtr d2 = makeScalar(store, "d");

    QCOMPARE(store.retrieveObject("d (X1)").data(), a.data());
    QCOMPARE(store.retrieveObject("d (X3)").data(), d2.data());
    QVERIFY(!store.retrieveObject("d (X9)"));
    QVERIFY(!store.retrieveObject("d"));
    QCOMPARE(store.retrieveObject("a").data(), a.data());
  }
};

QTEST_GUILESS_MAIN(TestShortNames)

#include "testshortnames.moc"
