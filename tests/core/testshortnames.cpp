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

#include <QXmlStreamReader>

#include "builtinprimitives.h"
#include "namedobject.h"
#include "objectstore.h"
#include "primitivefactory.h"
#include "scalar.h"
#include "vector.h"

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

  // Load a session file's <variables> in which a generated vector creates more
  // automatic scalars than the file expected (it claims X1..X4, but creates
  // X1..X13), so its X5 and X6 collide with saved scalars that claim them.
  // This is what happens when a data source gains meta scalars.
  void testRepairOverflowingSlaves() {
    Builtins::initPrimitives();
    ObjectStore store;

    const QString variables =
        "<variables>"
        "<generatedvector first=\"0\" last=\"1\" count=\"10\" initialVNum=\"1\" initialXNum=\"1\"/>"
        "<scalar value=\"5\" descriptiveNameIsManual=\"true\" descriptiveName=\"mine\" initialXNum=\"5\"/>"
        "<scalar value=\"6\" descriptiveNameIsManual=\"true\" descriptiveName=\"other\" initialXNum=\"6\"/>"
        "</variables>";

    NamedObject::beginSessionLoad();
    QXmlStreamReader xml(variables);
    while (!xml.atEnd()) {
      if (xml.isStartElement() && xml.name() != QLatin1String("variables")) {
        QVERIFY(PrimitiveFactory::parse(&store, xml));
      }
      xml.readNext();
    }
    QVERIFY(!xml.hasError());

    VectorPtr v = kst_cast<Vector>(store.retrieveObject("V1"));
    QVERIFY(v);
    ScalarPtr mean = v->scalars()["mean"];
    ScalarPtr sigma = v->scalars()["sigma"];
    ScalarPtr mine = kst_cast<Scalar>(store.retrieveObject("mine (X5)"));
    ScalarPtr other = kst_cast<Scalar>(store.retrieveObject("other (X6)"));
    QVERIFY(mine && other && mean && sigma);
    QCOMPARE(mean->shortName(), QString("X5"));
    QCOMPARE(sigma->shortName(), QString("X6"));
    QCOMPARE(max_scalarnum, 13);

    const QList<ObjectStore::ShortNameRepair> repairs = store.repairDuplicateShortNames();
    NamedObject::endSessionLoad();

    // the saved scalars keep the names the file gave them; the vector's extra scalars move
    QCOMPARE(repairs.size(), 2);
    QCOMPARE(repairs.at(0).object.data(), mean.data());
    QCOMPARE(repairs.at(1).object.data(), sigma.data());
    QVERIFY(repairs.at(0).oldName.endsWith("(X5)"));
    QCOMPARE(mine->shortName(), QString("X5"));
    QCOMPARE(other->shortName(), QString("X6"));
    QCOMPARE(mean->shortName(), QString("X14"));
    QCOMPARE(sigma->shortName(), QString("X15"));
    QCOMPARE(store.retrieveObject("X5").data(), mine.data());
    QCOMPARE(store.retrieveObject("X14").data(), mean.data());

    // new objects continue past the renamed ones
    ScalarPtr next = store.createObject<Scalar>();
    QCOMPARE(next->shortName(), QString("X16"));

    // nothing left to repair
    NamedObject::beginSessionLoad();
    QVERIFY(store.repairDuplicateShortNames().isEmpty());
    NamedObject::endSessionLoad();
  }

  // without a record of the file's claims, the first object keeps its short name
  void testRepairWithoutSessionInfo() {
    ObjectStore store;
    ScalarPtr a = makeScalar(store, "a", 3);
    ScalarPtr b = makeScalar(store, "b", 3);
    const QList<ObjectStore::ShortNameRepair> repairs = store.repairDuplicateShortNames();
    QCOMPARE(repairs.size(), 1);
    QCOMPARE(repairs.at(0).object.data(), b.data());
    QCOMPARE(repairs.at(0).oldName, QString("b (X3)"));
    QCOMPARE(a->shortName(), QString("X3"));
    QCOMPARE(b->shortName(), QString("X4"));
  }
};

QTEST_GUILESS_MAIN(TestShortNames)

#include "testshortnames.moc"
