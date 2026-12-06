// SPDX-License-Identifier: GPL-2.0-or-later

#include <QImage>
#include <QPdfWriter>
#include <QPicture>
#include <QTemporaryDir>
#include <QXmlStreamReader>
#include <QtTest>

#include "builtinrelations.h"
#include "curve.h"
#include "objectstore.h"
#include "relationfactory.h"
#include "vector.h"

using namespace Kst;

class TestSessionFormat : public QObject {
  Q_OBJECT

private:
  static CurvePtr parseCurveXml(const QString &versionString, const QString &linewidthAttr) {
    ObjectStore store;
    store.sessionVersionString = versionString;
    store.sessionVersion = ObjectStore::encodedSessionVersion(versionString);

    VectorPtr xv = store.createObject<Vector>();
    xv->resize(2);
    xv->raw_V_ptr()[0] = 0.0;
    xv->raw_V_ptr()[1] = 1.0;

    VectorPtr yv = store.createObject<Vector>();
    yv->resize(2);
    yv->raw_V_ptr()[0] = 0.0;
    yv->raw_V_ptr()[1] = 1.0;

    const QString xmlStr = QString(
        "<curve xvector=\"%1\" yvector=\"%2\" haslines=\"true\" linewidth=\"%3\" linestyle=\"0\" color=\"#000000\"/>")
        .arg(xv->Name(), yv->Name(), linewidthAttr);
    QXmlStreamReader xml(xmlStr);
    xml.readNextStartElement();
    RelationPtr rel = RelationFactory::parse(&store, xml);
    return kst_cast<Curve>(rel);
  }

private Q_SLOTS:
  void initTestCase() {
    Builtins::initRelations();
  }

  void currentVersion() {
    QCOMPARE(QString::fromLatin1(ObjectStore::CurrentSessionVersionString), QString("2.1.0"));
    QCOMPARE(ObjectStore::CurrentSessionVersion, 20100u);
    QCOMPARE(ObjectStore::encodedSessionVersion("2.0.9"), 20009u);
    QCOMPARE(ObjectStore::encodedSessionVersion("2.1.0"), 20100u);
    QCOMPARE(ObjectStore::encodedSessionVersion("2.1.3"), 20103u);
    QCOMPARE(ObjectStore::encodedSessionVersion("2.10.0"), 21000u);
    QCOMPARE(ObjectStore::encodedSessionVersion("3.0.0"), 30000u);
    QVERIFY(ObjectStore::encodedSessionVersion("2.10.0") < ObjectStore::encodedSessionVersion("3.0.0"));
  }

  void legacyLineWidths() {
    QCOMPARE(ObjectStore::migratedLineWidth(0.0, 20009), 0.75);
    QCOMPARE(ObjectStore::migratedLineWidth(0.25, 20009), 0.75);
    QCOMPARE(ObjectStore::migratedLineWidth(0.75, 20009), 0.75);
    QCOMPARE(ObjectStore::migratedLineWidth(1.0, 20009), 0.75);
    QCOMPARE(ObjectStore::migratedLineWidth(2.0, 20009), 1.5);
    QCOMPARE(ObjectStore::migratedLineWidth(12.0, 20009), 9.0);
  }

  void currentLineWidthsAreUnchanged() {
    QCOMPARE(ObjectStore::migratedLineWidth(0.0, 20100), 0.0);
    QCOMPARE(ObjectStore::migratedLineWidth(0.25, 20100), 0.25);
    QCOMPARE(ObjectStore::migratedLineWidth(2.0, 20200), 2.0);
  }

  void curveLineDimScalingAndFloor() {
    // Typical screen scale: ~1.5 logical px/pt
    const qreal screenScale = 1.5;
    // At DPR 1.0 (displayLimitPx = 1.0): 0.0, 0.1, 0.25 all have px = 0.375 <= 1.0 -> 0.0 (cosmetic hairline)
    QCOMPARE(Curve::lineDim(screenScale, 0.0, 1.0), 0.0);
    QCOMPARE(Curve::lineDim(screenScale, 0.1, 1.0), 0.0);
    QCOMPARE(Curve::lineDim(screenScale, 0.25, 1.0), 0.0);
    QCOMPARE(Curve::lineDim(screenScale, 0.75, 1.0), 0.75 * screenScale);
    QCOMPARE(Curve::lineDim(screenScale, 1.0, 1.0), 1.0 * screenScale);
    QCOMPARE(Curve::lineDim(screenScale, 2.0, 1.0), 2.0 * screenScale);

    // At DPR 2.0 (displayLimitPx = 0.5): 0.25 * 1.5 = 0.375 <= 0.5 -> 0.0; 0.5 * 1.5 = 0.75 > 0.5 -> 0.75
    QCOMPARE(Curve::lineDim(screenScale, 0.0, 2.0), 0.0);
    QCOMPARE(Curve::lineDim(screenScale, 0.1, 2.0), 0.0);
    QCOMPARE(Curve::lineDim(screenScale, 0.5, 2.0), 0.5 * screenScale);
    QCOMPARE(Curve::lineDim(screenScale, 0.75, 2.0), 0.75 * screenScale);

    // High-DPI / print scale: e.g. 6.0 px/pt -> 0.25 pt floor = 1.5 px > displayLimitPx
    // Verify monotonicity: 0.0, 0.1, and 0.25 all receive the 0.25 pt floor
    const qreal printScale = 6.0;
    QCOMPARE(Curve::lineDim(printScale, 0.0, 1.0), 0.25 * printScale);
    QCOMPARE(Curve::lineDim(printScale, 0.1, 1.0), 0.25 * printScale);
    QCOMPARE(Curve::lineDim(printScale, 0.25, 1.0), 0.25 * printScale);
    QCOMPARE(Curve::lineDim(printScale, 0.75, 1.0), 0.75 * printScale);
    QCOMPARE(Curve::lineDim(printScale, 2.0, 1.0), 2.0 * printScale);
  }

  void vectorDevicesKeepRealWidths() {
    // PDF export at ~96 dpi: ~0.74 px/pt for a small page.  Every width must
    // keep its real size instead of collapsing to a cosmetic (zero-width) pen.
    const qreal smallPdfScale = 0.74;
    QCOMPARE(Curve::lineDim(smallPdfScale, 0.0, 1.0, false), 0.25 * smallPdfScale);
    QCOMPARE(Curve::lineDim(smallPdfScale, 0.5, 1.0, false), 0.5 * smallPdfScale);
    QCOMPARE(Curve::lineDim(smallPdfScale, 0.75, 1.0, false), 0.75 * smallPdfScale);
    QCOMPARE(Curve::lineDim(smallPdfScale, 1.0, 1.0, false), 1.0 * smallPdfScale);
    // The same scale on a raster device still gives a 1-pixel cosmetic pen.
    QCOMPARE(Curve::lineDim(smallPdfScale, 1.0, 1.0, true), 0.0);
  }

  void rasterDeviceDetection() {
    QImage image(10, 10, QImage::Format_ARGB32);
    QVERIFY(Relation::isRasterDevice(&image));

    QPicture picture;
    QVERIFY(!Relation::isRasterDevice(&picture));

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QPdfWriter pdf(dir.filePath("t.pdf"));
    QVERIFY(!Relation::isRasterDevice(&pdf));

    QVERIFY(Relation::isRasterDevice(nullptr));
  }

  void curveXmlMigration() {
    CurvePtr legacyZero = parseCurveXml("2.0.9", "0");
    QVERIFY(legacyZero);
    QCOMPARE(legacyZero->lineWidth(), 0.75);

    CurvePtr legacyTwo = parseCurveXml("2.0.9", "2");
    QVERIFY(legacyTwo);
    QCOMPARE(legacyTwo->lineWidth(), 1.5);

    CurvePtr currentZero = parseCurveXml("2.1.0", "0");
    QVERIFY(currentZero);
    QCOMPARE(currentZero->lineWidth(), 0.0);

    CurvePtr currentFractional = parseCurveXml("2.1.0", "0.75");
    QVERIFY(currentFractional);
    QCOMPARE(currentFractional->lineWidth(), 0.75);
  }
};

QTEST_MAIN(TestSessionFormat)

#include "testsessionformat.moc"
