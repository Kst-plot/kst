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

#include <QFile>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <QXmlStreamReader>
#include <QXmlStreamWriter>

#include "builtinprimitives.h"
#include "datasourcepluginmanager.h"
#include "nextcolor.h"
#include "vscalar.h"
#include "namedobject.h"
#include "objectstore.h"
#include "primitive.h"
#include "primitivefactory.h"
#include "scalar.h"
#include "vector.h"

using namespace Kst;

namespace {
// data sources take a color; the application normally provides these
class TestNextColor : public NextColor {
public:
  QColor next() override { return Qt::black; }
  QColor current() override { return Qt::black; }
};
}

class TestShortNames : public QObject {
  Q_OBJECT

private:
  // create a scalar with a manual descriptive name, forcing its short name
  // index (to reproduce what loading an old session file can do: only then
  // may duplicates be created, so this pretends a session load is under way)
  ScalarPtr makeScalar(ObjectStore &store, const QString &name, int index = -1) {
    const bool loading = NamedObject::isSessionLoadActive();
    if (!loading) {
      NamedObject::beginSessionLoad();
    }
    if (index > 0) {
      _scalarnum = index;
    }
    ScalarPtr s = store.createObject<Scalar>();
    s->setDescriptiveName(name);
    if (!loading) {
      NamedObject::endSessionLoad();
    }
    return s;
  }

  // parse the primitives of a <variables> fragment while a session load is active
  void loadVariables(ObjectStore &store, const QString &variables) {
    QXmlStreamReader xml(variables);
    while (!xml.atEnd()) {
      if (xml.isStartElement() && xml.name() != QLatin1String("variables")) {
        QVERIFY(PrimitiveFactory::parse(&store, xml));
      }
      xml.readNext();
    }
    QVERIFY(!xml.hasError());
  }

private Q_SLOTS:
  void initTestCase() { QStandardPaths::setTestModeEnabled(true); }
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

  // label escapes in descriptive names (automatic names escape '_') do not matter
  void testRetrieveEscapedDescriptiveName() {
    ObjectStore store;
    ScalarPtr a = makeScalar(store, "dsc:x\\_blob:Last", 1);
    ScalarPtr b = makeScalar(store, "other", 1);
    QCOMPARE(store.retrieveObject("dsc:x_blob:Last (X1)").data(), a.data());
    QCOMPARE(store.retrieveObject("dsc:x\\_blob:Last (X1)").data(), a.data());
    QCOMPARE(store.retrieveObject("dsc:x_blob:Last (X7)").data(), a.data());
    QCOMPARE(store.retrieveObject("other (X1)").data(), b.data());
  }

  // stale short names in label text are updated when the descriptive name is unambiguous
  void testUpdateReferences() {
    ObjectStore store;
    ScalarPtr a = makeScalar(store, "dsc:x\\_blob:Last");
    ScalarPtr c = makeScalar(store, "c");
    ScalarPtr d1 = makeScalar(store, "d");
    ScalarPtr d2 = makeScalar(store, "d");
    QCOMPARE(c->shortName(), QString("X2"));

    QCOMPARE(store.updateReferences("A [dsc:x_blob:Last (X7)]{%.1f} B [c (X1)] C [=[c (X1)]*2]"),
             QString("A [dsc:x_blob:Last (X1)]{%.1f} B [c (X2)] C [=[c (X2)]*2]"));
    // a vector of the same name does not make the scalar's name ambiguous
    VectorPtr v = store.createObject<Vector>();
    v->setDescriptiveName("c");
    QCOMPARE(store.retrieveObject("c (X1)").data(), c.data());
    QCOMPARE(store.retrieveObject("c (V9)").data(), v.data());
    QCOMPARE(store.updateReferences("[c (X1)]"), QString("[c (X2)]"));

    // already right, unknown, or ambiguous: unchanged
    const QString same = "[c (X2)] [zz (X1)] [d (X1)] [d (X9)] [c] plain";
    QCOMPARE(store.updateReferences(same), same);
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

  // Slave short names saved with their provider are restored by slave name, even
  // when the provider now creates its slaves in a different order or has new ones.
  void testSavedSlaveShortNames() {
    QString saved;
    {
      ObjectStore store;
      PrimitiveList slaves;
      foreach (const QString &key, QStringList() << "a" << "b c" << "x,y:z%") {
        ScalarPtr s = store.createObject<Scalar>();
        s->setSlaveName(key);
        slaves.append(PrimitivePtr(s.data()));
      }
      QByteArray xml;
      QXmlStreamWriter w(&xml);
      w.writeStartElement("source");
      saveSlaveShortNames(w, slaves);
      w.writeEndElement();
      QXmlStreamReader r(xml);
      r.readNextStartElement();
      saved = r.attributes().value(slaveShortNamesAttribute).toString();
    }
    QCOMPARE(saved, QString("X1:a,X2:b%20c,X3:x%2Cy%3Az%25"));

    NamedObject::resetNameIndex();
    ObjectStore store;
    NamedObject::beginSessionLoad();
    QHash<QString, ScalarPtr> byKey;
    PrimitiveList slaves;
    // a new key comes first, so every implicit short name shifts
    foreach (const QString &key, QStringList() << "new" << "a" << "x,y:z%" << "b c") {
      ScalarPtr s = store.createObject<Scalar>();
      s->setSlaveName(key);
      byKey[key] = s;
      slaves.append(PrimitivePtr(s.data()));
    }
    claimSlaveShortNames(saved, slaves);
    QCOMPARE(byKey["a"]->shortName(), QString("X1"));
    QCOMPARE(byKey["b c"]->shortName(), QString("X2"));
    QCOMPARE(byKey["x,y:z%"]->shortName(), QString("X3"));
    QCOMPARE(byKey["new"]->shortName(), QString("X1")); // its implicit name: a duplicate

    const QList<ObjectStore::ShortNameRepair> repairs = store.repairDuplicateShortNames();
    NamedObject::endSessionLoad();
    QCOMPARE(repairs.size(), 1);
    QCOMPARE(repairs.at(0).object.data(), byKey["new"].data());
    QCOMPARE(byKey["a"]->shortName(), QString("X1"));
    QCOMPARE(byKey["new"]->shortName(), QString("X5"));

    // a saved name of the wrong type is ignored
    ScalarPtr s = store.createObject<Scalar>();
    s->setSlaveName("t");
    PrimitiveList one;
    one.append(PrimitivePtr(s.data()));
    claimSlaveShortNames("T9:t", one);
    QCOMPARE(s->shortName(), QString("X6"));
  }

  // The file's numbers need not rise in load order (eg a data source added
  // late in a session has high numbers but loads first).  Here the first
  // element claims X20.., and the second claims X10..X19 but overflows into
  // X20..X22.  The overflowing (later) slaves move, not the earlier ones.
  void testRepairOverflowAgainstLoadOrder() {
    Builtins::initPrimitives();
    ObjectStore store;

    NamedObject::beginSessionLoad();
    loadVariables(store,
        "<variables>"
        "<generatedvector first=\"0\" last=\"1\" count=\"10\" initialVNum=\"2\" initialXNum=\"20\"/>"
        "<generatedvector first=\"0\" last=\"1\" count=\"10\" initialVNum=\"1\" initialXNum=\"10\"/>"
        "</variables>");

    VectorPtr high = kst_cast<Vector>(store.retrieveObject("V2"));
    VectorPtr low = kst_cast<Vector>(store.retrieveObject("V1"));
    QVERIFY(high && low);
    QList<ScalarPtr> highScalars = high->scalars().values();
    const int perVector = highScalars.size();
    QVERIFY(perVector > 10); // so low overflows its 10 numbers
    const int overflow = perVector - 10;

    const QList<ObjectStore::ShortNameRepair> repairs = store.repairDuplicateShortNames();
    NamedObject::endSessionLoad();

    QCOMPARE(repairs.size(), overflow);
    for (const ObjectStore::ShortNameRepair &repair : repairs) {
      ScalarPtr s = kst_cast<Scalar>(repair.object);
      QVERIFY(s);
      QCOMPARE(s->provider(), low.data());
    }
    // the earlier-loaded vector keeps all its numbers, from X20
    QStringList highNames;
    for (const ScalarPtr &s : highScalars) {
      highNames << s->shortName();
    }
    for (int i = 0; i < perVector; ++i) {
      QVERIFY2(highNames.contains(QString("X%1").arg(20 + i)), qPrintable(highNames.join(',')));
    }
  }

  // A primitive whose data source is missing from <data> loads it on demand.
  // The source's meta scalars must not use up the primitive's saved number.
  void testOnDemandSourceKeepsPrimitiveNumber() {
    Builtins::initPrimitives();
    DataSourcePluginManager::init();
    TestNextColor colors;
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QFile fmt(dir.filePath("format"));
    QVERIFY(fmt.open(QIODevice::WriteOnly));
    fmt.write("n RAW d 1\nc CONST FLOAT64 3.5\n");
    fmt.close();
    QFile data(dir.filePath("n"));
    QVERIFY(data.open(QIODevice::WriteOnly));
    for (int i = 0; i < 10; ++i) {
      const double x = i;
      data.write(reinterpret_cast<const char *>(&x), sizeof x);
    }
    data.close();
    {
      ObjectStore probe;
      DataSourcePtr src = DataSourcePluginManager::findOrLoadSource(&probe, dir.path());
      if (!src || !src->isValid() || !src->vector().isValid("n")) {
        QSKIP("dirfile datasource plugin not available");
      }
    }
    NamedObject::resetNameIndex();

    ObjectStore store;
    NamedObject::beginSessionLoad();
    loadVariables(store, QString(
        "<variables>"
        "<vscalar file=\"%1\" field=\"n\" f0=\"2\" descriptiveNameIsManual=\"true\" "
        "descriptiveName=\"mine\" initialXNum=\"1\"/>"
        "</variables>").arg(dir.path().toHtmlEscaped()));

    QCOMPARE(store.dataSourceList().size(), 1);
    QVERIFY(!store.dataSourceList().first()->slavePrimitives.isEmpty());
    VScalarPtr mine;
    foreach (const VScalarPtr &v, store.getObjects<VScalar>()) {
      mine = v;
    }
    QVERIFY(mine);
    QCOMPARE(mine->shortName(), QString("X1"));

    const QList<ObjectStore::ShortNameRepair> repairs = store.repairDuplicateShortNames();
    NamedObject::endSessionLoad();
    for (const ObjectStore::ShortNameRepair &repair : repairs) {
      QVERIFY(repair.object.data() != mine.data());
    }
    QCOMPARE(mine->shortName(), QString("X1"));
    QCOMPARE(store.retrieveObject("X1").data(), mine.data());
  }

  // Outside a session load, an object added with a short name that is already
  // used gets a new one (nothing refers to it yet).
  void testRuntimeDuplicateRenamed() {
    ObjectStore store;
    ScalarPtr a = store.createObject<Scalar>();
    ScalarPtr b = store.createObject<Scalar>();
    QCOMPARE(a->shortName(), QString("X1"));
    QCOMPARE(b->shortName(), QString("X2"));
    _scalarnum = 1; // as if a counter were set back
    ScalarPtr c = store.createObject<Scalar>();
    QCOMPARE(a->shortName(), QString("X1"));
    QCOMPARE(c->shortName(), QString("X3"));
    QCOMPARE(store.retrieveObject("X1").data(), a.data());
    QCOMPARE(store.retrieveObject("X3").data(), c.data());
    ScalarPtr d = store.createObject<Scalar>();
    QCOMPARE(d->shortName(), QString("X4"));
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
