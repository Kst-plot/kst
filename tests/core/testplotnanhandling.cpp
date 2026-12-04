#include "plotrenderitem.h"
#include "curvepointsymbol.h"
#include "view.h"
#include "viewitem.h"

#include <QTest>
#include <QWidget>
#include <QImage>

#include <cmath>
#include <limits>

namespace {

bool arcToWarning = false;

void captureWarnings(QtMsgType, const QMessageLogContext &, const QString &message) {
  if (message.contains("QPainterPath::arcTo") && message.contains("NaN")) {
    arcToWarning = true;
  }
}

class FiniteRectProbe : public Kst::ViewItem {
public:
  explicit FiniteRectProbe(Kst::View *view) : Kst::ViewItem(view) {}
  const QString defaultsGroupName() const override { return QString(); }
  using Kst::ViewItem::finiteRect;
};

} // namespace

class TestPlotNanHandling : public QObject {
  Q_OBJECT

private Q_SLOTS:
  void finiteRectangleCheck() {
    QVERIFY(FiniteRectProbe::finiteRect(QRectF(0, 0, 10, 10)));
    QVERIFY(!FiniteRectProbe::finiteRect(QRectF()));

    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    QVERIFY(!FiniteRectProbe::finiteRect(QRectF(QPointF(nan, 0), QPointF(10, 10))));
    QVERIFY(!FiniteRectProbe::finiteRect(QRectF(QPointF(0, 0), QPointF(inf, 10))));
  }

  void sanitizeNonFiniteRanges() {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();

    double minimum = nan;
    double maximum = inf;
    Kst::PlotRenderItem::sanitizeMaxMin(&minimum, &maximum);
    QVERIFY(std::isfinite(minimum));
    QVERIFY(std::isfinite(maximum));
    QVERIFY(minimum < maximum);

    minimum = 4.0;
    maximum = 4.0;
    Kst::PlotRenderItem::sanitizeMaxMin(&minimum, &maximum);
    QVERIFY(minimum < maximum);
  }

  void tiedZoomPathRejectsNonFiniteGrip() {
    QWidget parent;
    Kst::View view(&parent);
    FiniteRectProbe item(&view);
    item.setTiedZoom(true, false, false);

    const double nan = std::numeric_limits<double>::quiet_NaN();
    item.setRect(QRectF(QPointF(nan, 0), QPointF(100, 100)));

    arcToWarning = false;
    const QtMessageHandler previous = qInstallMessageHandler(captureWarnings);
    const QPainterPath path = item.tiedZoomCheck();
    qInstallMessageHandler(previous);

    QVERIFY(path.isEmpty());
    QVERIFY(!arcToWarning);
  }

  void curvePointSymbolsRejectNonFiniteCoordinates() {
    QImage image(32, 32, QImage::Format_ARGB32_Premultiplied);
    QPainter painter(&image);
    const double nan = std::numeric_limits<double>::quiet_NaN();

    arcToWarning = false;
    const QtMessageHandler previous = qInstallMessageHandler(captureWarnings);
    Kst::CurvePointSymbol::draw(2, &painter, nan, 4.0, 3.0);
    Kst::CurvePointSymbol::draw(3, &painter, 4.0, nan, 3.0);
    Kst::CurvePointSymbol::draw(3, &painter, 4.0, 4.0, nan);
    qInstallMessageHandler(previous);

    QVERIFY(!arcToWarning);
  }
};

QTEST_MAIN(TestPlotNanHandling)
#include "testplotnanhandling.moc"
