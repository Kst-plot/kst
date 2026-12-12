// SPDX-License-Identifier: GPL-2.0-or-later

#include <QtTest>
#include <algorithm>
#include <cmath>
#include <numeric>
#include <random>

#include "cleanuplayoutsolver.h"

using Kst::CleanupLayoutResult;
using Kst::solveCleanupLayout;

namespace {

constexpr qreal kEps = 1e-5;

bool rectNear(const QRectF &a, const QRectF &b, qreal eps = kEps) {
  return std::abs(a.left() - b.left()) <= eps &&
         std::abs(a.top() - b.top()) <= eps &&
         std::abs(a.right() - b.right()) <= eps &&
         std::abs(a.bottom() - b.bottom()) <= eps;
}

} // namespace

class TestCleanupLayout : public QObject {
  Q_OBJECT

private Q_SLOTS:
  void messyThreeColumnMosaic() {
    // View: 1000 x 800, margins: 10 x 10 (usable 980 x 780), gutter: 8 x 6
    const QRectF viewBounds(0.0, 0.0, 1000.0, 800.0);
    const QSizeF margins(10.0, 10.0);
    const QSizeF spacing(8.0, 6.0);
    const qreal usableLeft = 10.0;
    const qreal usableTop = 10.0;
    const qreal usableW = 980.0;
    const qreal usableH = 780.0;

    // Uneven column widths: ~31%, ~49%, ~17% (all distinct beyond 10% size_tol).
    // Top edge sunken ~3.5% from top margin (within 5% margin_tol).
    // Slight vertical overlap in col 1 (~1.5%, within 4% edge_tol).
    // Col 1: 2 rows (0, 1)
    // Col 2: 2 rows (2, 3)
    // Col 3: 1 full-height plot (4)
    auto normRect = [&](qreal x0, qreal y0, qreal x1, qreal y1) {
      return QRectF(QPointF(usableLeft + x0 * usableW, usableTop + y0 * usableH),
                    QPointF(usableLeft + x1 * usableW, usableTop + y1 * usableH));
    };

    QVector<QRectF> input = {
      normRect(0.015, 0.035, 0.325, 0.510), // col 1 top (overlaps bottom by 0.015)
      normRect(0.010, 0.495, 0.320, 0.985), // col 1 bottom
      normRect(0.335, 0.030, 0.825, 0.495), // col 2 top
      normRect(0.330, 0.505, 0.820, 0.990), // col 2 bottom
      normRect(0.835, 0.035, 0.995, 0.980)  // col 3 full height
    };

    const CleanupLayoutResult res = solveCleanupLayout(input, viewBounds, margins, spacing, 0.04);
    QCOMPARE(res.rects.size(), input.size());
    for (int i = 0; i < input.size(); ++i) {
      QVERIFY(res.modified[i]);
    }

    // Outer margin snapping: top edges snap to usableTop, bottom edges to usableTop + usableH,
    // left edges of col 1 to usableLeft, right edge of col 3 to usableLeft + usableW.
    QVERIFY(std::abs(res.rects[0].top() - usableTop) < 1e-3);
    QVERIFY(std::abs(res.rects[2].top() - usableTop) < 1e-3);
    QVERIFY(std::abs(res.rects[4].top() - usableTop) < 1e-3);

    QVERIFY(std::abs(res.rects[1].bottom() - (usableTop + usableH)) < 1e-3);
    QVERIFY(std::abs(res.rects[3].bottom() - (usableTop + usableH)) < 1e-3);
    QVERIFY(std::abs(res.rects[4].bottom() - (usableTop + usableH)) < 1e-3);

    QVERIFY(std::abs(res.rects[0].left() - usableLeft) < 1e-3);
    QVERIFY(std::abs(res.rects[1].left() - usableLeft) < 1e-3);
    QVERIFY(std::abs(res.rects[4].right() - (usableLeft + usableW)) < 1e-3);

    // Overlap resolution: col 1 top and bottom are separated by exactly vertical gutter (6.0).
    QVERIFY(std::abs((res.rects[1].top() - res.rects[0].bottom()) - spacing.height()) < 1e-3);
    // Col 1 & col 2 share the same horizontal split rail.
    QVERIFY(std::abs(res.rects[0].bottom() - res.rects[2].bottom()) < 1e-3);
    QVERIFY(std::abs(res.rects[1].top() - res.rects[3].top()) < 1e-3);
    // Equalized row heights in cols 1 & 2.
    QVERIFY(std::abs(res.rects[0].height() - res.rects[1].height()) < 1e-3);

    // Inter-column gutters are exactly spacing.width() (8.0).
    QVERIFY(std::abs((res.rects[2].left() - res.rects[0].right()) - spacing.width()) < 1e-3);
    QVERIFY(std::abs((res.rects[4].left() - res.rects[2].right()) - spacing.width()) < 1e-3);

    // Distinct column widths are preserved (~31% / ~49% / ~17%, not forced to equal thirds).
    const qreal w1 = res.rects[0].width() / usableW;
    const qreal w2 = res.rects[2].width() / usableW;
    const qreal w3 = res.rects[4].width() / usableW;
    QVERIFY(w2 > w1 + 0.10);
    QVERIFY(w1 > w3 + 0.08);
  }

  void nestedMosaicWithSubColumns() {
    // 4 columns across 1000 x 800 view with 0 margins and 10px gutters.
    // Col 1 (0): spans full height
    // Col 2: top plot (1) + 2 half-width bottom sub-column plots (2, 3)
    // Col 3 (4): spans full height
    // Col 4: 2 rows (5, 6)
    const QRectF viewBounds(0.0, 0.0, 1000.0, 800.0);
    const QSizeF margins(0.0, 0.0);
    const QSizeF spacing(10.0, 10.0);

    QVector<QRectF> input = {
      QRectF(QPointF(5.0, 12.0),   QPointF(245.0, 790.0)), // 0: col 1 full height
      QRectF(QPointF(255.0, 8.0),  QPointF(495.0, 395.0)), // 1: col 2 top
      QRectF(QPointF(258.0, 408.0),QPointF(370.0, 792.0)), // 2: col 2 bottom-left (~112px)
      QRectF(QPointF(382.0, 406.0),QPointF(492.0, 788.0)), // 3: col 2 bottom-right (~110px)
      QRectF(QPointF(505.0, 10.0), QPointF(748.0, 794.0)), // 4: col 3 full height
      QRectF(QPointF(756.0, 14.0), QPointF(994.0, 402.0)), // 5: col 4 top
      QRectF(QPointF(758.0, 412.0),QPointF(996.0, 795.0))  // 6: col 4 bottom
    };

    const CleanupLayoutResult res = solveCleanupLayout(input, viewBounds, margins, spacing, 0.04);

    // Cols 1 & 3 span full height (top=0, bottom=800).
    QVERIFY(std::abs(res.rects[0].top() - 0.0) < 1e-3);
    QVERIFY(std::abs(res.rects[0].bottom() - 800.0) < 1e-3);
    QVERIFY(std::abs(res.rects[4].top() - 0.0) < 1e-3);
    QVERIFY(std::abs(res.rects[4].bottom() - 800.0) < 1e-3);

    // Cross-column horizontal alignment between col 2 and col 4 splits.
    QVERIFY(std::abs(res.rects[1].bottom() - res.rects[5].bottom()) < 1e-3);
    QVERIFY(std::abs(res.rects[2].top() - res.rects[6].top()) < 1e-3);
    QVERIFY(std::abs(res.rects[3].top() - res.rects[6].top()) < 1e-3);

    // Sub-columns in col 2 align with col 2 top's left/right edges and have equal widths.
    QVERIFY(std::abs(res.rects[2].left() - res.rects[1].left()) < 1e-3);
    QVERIFY(std::abs(res.rects[3].right() - res.rects[1].right()) < 1e-3);
    QVERIFY(std::abs((res.rects[3].left() - res.rects[2].right()) - spacing.width()) < 1e-3);
    QVERIFY(std::abs(res.rects[2].width() - res.rects[3].width()) < 1e-3);

    // All 4 main columns equalized to equal width.
    QVERIFY(std::abs(res.rects[0].width() - res.rects[1].width()) < 1e-3);
    QVERIFY(std::abs(res.rects[1].width() - res.rects[4].width()) < 1e-3);
    QVERIFY(std::abs(res.rects[4].width() - res.rects[5].width()) < 1e-3);
  }

  void idempotencyAndPermutationInvariance() {
    const QRectF viewBounds(0.0, 0.0, 1200.0, 900.0);
    const QSizeF margins(12.0, 15.0);
    const QSizeF spacing(6.0, 8.0);

    QVector<QRectF> input = {
      QRectF(QPointF(20.0, 25.0),  QPointF(380.0, 455.0)),
      QRectF(QPointF(18.0, 445.0), QPointF(375.0, 875.0)),
      QRectF(QPointF(392.0, 22.0), QPointF(960.0, 448.0)),
      QRectF(QPointF(388.0, 456.0),QPointF(958.0, 882.0)),
      QRectF(QPointF(972.0, 28.0), QPointF(1185.0, 880.0))
    };

    // Pass 1 vs Pass 2 (Idempotency).
    const CleanupLayoutResult pass1 = solveCleanupLayout(input, viewBounds, margins, spacing, 0.04);
    const CleanupLayoutResult pass2 = solveCleanupLayout(pass1.rects, viewBounds, margins, spacing, 0.04);
    for (int i = 0; i < input.size(); ++i) {
      QVERIFY2(rectNear(pass1.rects[i], pass2.rects[i], 1e-5),
               qPrintable(QString("Idempotency failed at %1").arg(i)));
    }

    // Reversed input order.
    QVector<QRectF> reversed = input;
    std::reverse(reversed.begin(), reversed.end());
    const CleanupLayoutResult revRes = solveCleanupLayout(reversed, viewBounds, margins, spacing, 0.04);
    for (int i = 0; i < input.size(); ++i) {
      const int revIdx = input.size() - 1 - i;
      QVERIFY2(rectNear(pass1.rects[i], revRes.rects[revIdx], 1e-5),
               qPrintable(QString("Reverse permutation failed at %1").arg(i)));
    }

    // Multiple random shuffles.
    std::mt19937 rng(42);
    std::vector<int> perm(input.size());
    std::iota(perm.begin(), perm.end(), 0);
    for (int trial = 0; trial < 10; ++trial) {
      std::shuffle(perm.begin(), perm.end(), rng);
      QVector<QRectF> shuffled(input.size());
      for (int i = 0; i < input.size(); ++i) {
        shuffled[i] = input[perm[i]];
      }
      const CleanupLayoutResult shufRes = solveCleanupLayout(shuffled, viewBounds, margins, spacing, 0.04);
      for (int i = 0; i < input.size(); ++i) {
        QVERIFY2(rectNear(pass1.rects[perm[i]], shufRes.rects[i], 1e-5),
                 qPrintable(QString("Shuffle trial %1 failed at %2").arg(trial).arg(i)));
      }
    }
  }

  void insetPlotExcludedUnchanged() {
    const QRectF viewBounds(0.0, 0.0, 1000.0, 800.0);
    const QSizeF margins(10.0, 10.0);
    const QSizeF spacing(4.0, 4.0);

    const QRectF insetRect(QPointF(120.0, 100.0), QPointF(300.0, 260.0)); // 100% inside plot 0
    QVector<QRectF> input = {
      QRectF(QPointF(20.0, 20.0),  QPointF(490.0, 780.0)), // 0: left plot
      QRectF(QPointF(510.0, 18.0), QPointF(985.0, 785.0)), // 1: right plot
      insetRect                                            // 2: inset inside left plot
    };

    const CleanupLayoutResult res = solveCleanupLayout(input, viewBounds, margins, spacing, 0.04);
    QVERIFY(res.modified[0]);
    QVERIFY(res.modified[1]);
    QVERIFY(!res.modified[2]);
    QVERIFY(rectNear(res.rects[2], insetRect, 1e-9));

    // The two outer plots should still snap to margins and equalize to half width.
    QVERIFY(std::abs(res.rects[0].left() - 10.0) < 1e-3);
    QVERIFY(std::abs(res.rects[1].right() - 990.0) < 1e-3);
    QVERIFY(std::abs(res.rects[0].width() - res.rects[1].width()) < 1e-3);
  }

  void antiCollapsePreventsCrushingNarrowItems() {
    const QRectF viewBounds(0.0, 0.0, 1000.0, 800.0);
    const QSizeF margins(0.0, 0.0);
    const QSizeF spacing(0.0, 0.0);

    // Narrow strip of width 30px (3% of view, smaller than 4% edge_tol) next to a wide plot.
    QVector<QRectF> input = {
      QRectF(QPointF(10.0, 10.0), QPointF(40.0, 790.0)),
      QRectF(QPointF(50.0, 10.0), QPointF(990.0, 790.0))
    };

    const CleanupLayoutResult res = solveCleanupLayout(input, viewBounds, margins, spacing, 0.04);
    QVERIFY(res.rects[0].width() >= 0.05 * 1000.0 - 1e-3);
    QVERIFY(res.rects[1].width() >= 0.05 * 1000.0 - 1e-3);
    QVERIFY(res.rects[0].right() <= res.rects[1].left() + 1e-3);
  }

  void unpinnedMosaicDoesNotCollapse() {
    // Items inset >5% from right and bottom edges (unpinned on right/bottom)
    // with two different equalized width groups (0.18 and 0.38, where 2*0.18 != 0.38).
    const QRectF viewBounds(0.0, 0.0, 1000.0, 800.0);
    const QSizeF margins(0.0, 0.0);
    const QSizeF spacing(0.0, 0.0);

    QVector<QRectF> input = {
      QRectF(QPointF(0.0, 0.0),   QPointF(380.0, 260.0)),
      QRectF(QPointF(380.0, 0.0), QPointF(560.0, 260.0)),
      QRectF(QPointF(560.0, 0.0), QPointF(740.0, 260.0)),
      QRectF(QPointF(0.0, 260.0), QPointF(380.0, 520.0)),
      QRectF(QPointF(380.0, 260.0), QPointF(760.0, 520.0))
    };

    const CleanupLayoutResult res = solveCleanupLayout(input, viewBounds, margins, spacing, 0.04);
    // Must stay near original ~750px total width and ~520px total height (not collapse to min_size).
    QVERIFY(res.rects[2].right() > 700.0);
    QVERIFY(res.rects[4].bottom() > 480.0);
    QVERIFY(res.rects[0].width() > 350.0);
    QVERIFY(res.rects[1].width() > 160.0);
  }
};

QTEST_MAIN(TestCleanupLayout)
#include "testcleanuplayout.moc"
