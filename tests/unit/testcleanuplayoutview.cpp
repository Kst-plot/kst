// SPDX-License-Identifier: GPL-2.0-or-later

#include <QDir>
#include <QFile>
#include <QSettings>
#include <QTemporaryDir>
#include <QUndoStack>
#include <QtTest>

#include <cmath>

#include "application.h"
#include "applicationsettings.h"
#include "boxitem.h"
#include "labelitem.h"
#include "mainwindow.h"
#include "plotitem.h"
#include "sharedaxisboxitem.h"
#include "tabwidget.h"
#include "view.h"

using namespace Kst;

namespace {

QRectF sceneRectOf(const ViewItem *item) {
  return item->mapToScene(item->rect()).boundingRect();
}

void placeItem(View *view, ViewItem *item, const QRectF &r) {
  view->scene()->addItem(item);
  item->resetTransform();
  item->setPos(r.topLeft());
  item->setViewRect(QRectF(QPointF(0.0, 0.0), r.size()));
  item->updateRelativeSize();
}

void verifyRectNear(const QRectF &actual, const QRectF &expected, qreal tol, const char *label) {
  QVERIFY2(std::abs(actual.left() - expected.left()) <= tol &&
               std::abs(actual.top() - expected.top()) <= tol &&
               std::abs(actual.right() - expected.right()) <= tol &&
               std::abs(actual.bottom() - expected.bottom()) <= tol,
           qPrintable(QStringLiteral("%1: actual=(%2,%3 %4x%5) expected=(%6,%7 %8x%9)")
                          .arg(QLatin1String(label))
                          .arg(actual.left(), 0, 'f', 2)
                          .arg(actual.top(), 0, 'f', 2)
                          .arg(actual.width(), 0, 'f', 2)
                          .arg(actual.height(), 0, 'f', 2)
                          .arg(expected.left(), 0, 'f', 2)
                          .arg(expected.top(), 0, 'f', 2)
                          .arg(expected.width(), 0, 'f', 2)
                          .arg(expected.height(), 0, 'f', 2)));
}

} // namespace

class TestCleanupLayoutView : public QObject {
  Q_OBJECT

private:
  View *makeFreshView(const QSize &size = QSize(1000, 800)) {
    ApplicationSettings::self()->setLayoutMargins(QSizeF(0.0, 0.0));
    ApplicationSettings::self()->setLayoutSpacing(QSizeF(0.0, 0.0));
    ApplicationSettings::self()->setLayoutSnapTolerance(0.04);

    View *view = kstApp->mainWindow()->tabWidget()->createView();
    view->resize(size);
    view->setSceneRect(QRectF(0.0, 0.0, size.width(), size.height()));
    view->undoStack()->clear();
    return view;
  }

private Q_SLOTS:
  void sharedAxisBoxChildTriggersFullViewLayoutAndIgnoresLooseLabel() {
    View *view = makeFreshView(QSize(1000, 800));

    // Left column: SharedAxisBoxItem containing two child PlotItems.
    auto *sharedBox = new SharedAxisBoxItem(view);
    const QRectF origShared(12.0, 10.0, 470.0, 775.0);
    placeItem(view, sharedBox, origShared);

    auto *childPlot1 = new PlotItem(view);
    childPlot1->setParentViewItem(sharedBox);
    childPlot1->setPos(0.0, 0.0);
    childPlot1->setViewRect(QRectF(0.0, 0.0, 470.0, 385.0));

    auto *childPlot2 = new PlotItem(view);
    childPlot2->setParentViewItem(sharedBox);
    childPlot2->setPos(0.0, 390.0);
    childPlot2->setViewRect(QRectF(0.0, 0.0, 470.0, 385.0));

    // Right column: top PlotItem + bottom BoxItem.
    auto *rightPlot = new PlotItem(view);
    const QRectF origRightPlot(505.0, 14.0, 480.0, 375.0);
    placeItem(view, rightPlot, origRightPlot);

    auto *rightBox = new BoxItem(view);
    const QRectF origRightBox(510.0, 405.0, 475.0, 382.0);
    placeItem(view, rightBox, origRightBox);

    // Loose LabelItem that must NOT be touched by cleanup layout.
    auto *label = new LabelItem(view, QStringLiteral("Loose annotation"));
    const QRectF origLabel(180.0, 120.0, 140.0, 40.0);
    placeItem(view, label, origLabel);

    QCOMPARE(view->undoStack()->count(), 0);

    // Triggering auto-layout from a child inside SharedAxisBoxItem must lay out the full View.
    childPlot1->createAutoLayout();

    QCOMPARE(view->undoStack()->count(), 1);
    const QRectF cleanedShared = sceneRectOf(sharedBox);
    const QRectF cleanedRightPlot = sceneRectOf(rightPlot);
    const QRectF cleanedRightBox = sceneRectOf(rightBox);

    verifyRectNear(cleanedShared, QRectF(0.0, 0.0, 500.0, 800.0), 2.0, "cleanedShared");
    verifyRectNear(cleanedRightPlot, QRectF(500.0, 0.0, 500.0, 400.0), 2.0, "cleanedRightPlot");
    verifyRectNear(cleanedRightBox, QRectF(500.0, 400.0, 500.0, 400.0), 2.0, "cleanedRightBox");
    verifyRectNear(sceneRectOf(label), origLabel, 0.01, "looseLabelUnchanged");

    // Second pass must be a no-op and must not push another command onto the undo stack.
    view->createLayout();
    QCOMPARE(view->undoStack()->count(), 1);

    // Undo must restore exact original geometries.
    view->undoStack()->undo();
    verifyRectNear(sceneRectOf(sharedBox), origShared, 0.5, "undoShared");
    verifyRectNear(sceneRectOf(rightPlot), origRightPlot, 0.5, "undoRightPlot");
    verifyRectNear(sceneRectOf(rightBox), origRightBox, 0.5, "undoRightBox");
    verifyRectNear(sceneRectOf(label), origLabel, 0.01, "undoLabel");

    // Redo must reapply the cleaned geometries cleanly.
    view->undoStack()->redo();
    verifyRectNear(sceneRectOf(sharedBox), cleanedShared, 0.5, "redoShared");
    verifyRectNear(sceneRectOf(rightPlot), cleanedRightPlot, 0.5, "redoRightPlot");
    verifyRectNear(sceneRectOf(rightBox), cleanedRightBox, 0.5, "redoRightBox");
  }

  void columnLayoutUndoRedoRestoresGeometry() {
    View *view = makeFreshView(QSize(1000, 800));

    auto *p1 = new PlotItem(view);
    auto *p2 = new PlotItem(view);
    auto *p3 = new PlotItem(view);
    const QRectF r1(30.0, 40.0, 220.0, 180.0);
    const QRectF r2(300.0, 100.0, 250.0, 200.0);
    const QRectF r3(600.0, 300.0, 300.0, 250.0);
    placeItem(view, p1, r1);
    placeItem(view, p2, r2);
    placeItem(view, p3, r3);

    auto *label = new LabelItem(view, QStringLiteral("Title"));
    const QRectF origLabel(400.0, 20.0, 120.0, 30.0);
    placeItem(view, label, origLabel);

    view->createLayout(2);
    QCOMPARE(view->undoStack()->count(), 1);

    verifyRectNear(sceneRectOf(p1), QRectF(0.0, 0.0, 500.0, 400.0), 1.0, "col2_p1");
    verifyRectNear(sceneRectOf(p2), QRectF(500.0, 0.0, 500.0, 400.0), 1.0, "col2_p2");
    verifyRectNear(sceneRectOf(p3), QRectF(0.0, 400.0, 500.0, 400.0), 1.0, "col2_p3");
    verifyRectNear(sceneRectOf(label), origLabel, 0.01, "col2_label");

    // Repeating the same 2-column layout is a no-op and does not push onto undoStack.
    view->createLayout(2);
    QCOMPARE(view->undoStack()->count(), 1);

    // Undo must not crash and must restore original geometries.
    view->undoStack()->undo();
    verifyRectNear(sceneRectOf(p1), r1, 0.5, "col2_undo_p1");
    verifyRectNear(sceneRectOf(p2), r2, 0.5, "col2_undo_p2");
    verifyRectNear(sceneRectOf(p3), r3, 0.5, "col2_undo_p3");

    // Redo must reapply the 2-column grid.
    view->undoStack()->redo();
    verifyRectNear(sceneRectOf(p1), QRectF(0.0, 0.0, 500.0, 400.0), 1.0, "col2_redo_p1");
    verifyRectNear(sceneRectOf(p2), QRectF(500.0, 0.0, 500.0, 400.0), 1.0, "col2_redo_p2");
    verifyRectNear(sceneRectOf(p3), QRectF(0.0, 400.0, 500.0, 400.0), 1.0, "col2_redo_p3");
  }

  void fixedSizeAndAspectRatioItemsAreRespected() {
    View *view = makeFreshView(QSize(900, 600));

    auto *fixedBox = new BoxItem(view);
    const QRectF origFixed(20.0, 20.0, 120.0, 80.0);
    placeItem(view, fixedBox, origFixed);
    fixedBox->setFixedSize(true);

    auto *aspectBox = new BoxItem(view);
    const QRectF origAspect(200.0, 20.0, 200.0, 100.0); // 2:1 aspect ratio
    placeItem(view, aspectBox, origAspect);
    aspectBox->setLockAspectRatio(true);

    auto *plot = new PlotItem(view);
    placeItem(view, plot, QRectF(500.0, 20.0, 200.0, 200.0));

    view->createLayout(3);
    QCOMPARE(view->undoStack()->count(), 1);

    // Fixed-size box keeps exact 120x80 size inside its 300x600 cell.
    const QRectF fixedAfter = sceneRectOf(fixedBox);
    QVERIFY2(std::abs(fixedAfter.width() - 120.0) <= 0.5 &&
                 std::abs(fixedAfter.height() - 80.0) <= 0.5,
             qPrintable(QStringLiteral("fixedBox size=%1x%2").arg(fixedAfter.width()).arg(fixedAfter.height())));

    // Aspect-locked 2:1 box fitted inside a 300x600 cell becomes 300x150.
    const QRectF aspectAfter = sceneRectOf(aspectBox);
    QVERIFY2(std::abs(aspectAfter.width() - 300.0) <= 1.0 &&
                 std::abs(aspectAfter.height() - 150.0) <= 1.0,
             qPrintable(QStringLiteral("aspectBox size=%1x%2").arg(aspectAfter.width()).arg(aspectAfter.height())));

    view->undoStack()->undo();
    verifyRectNear(sceneRectOf(fixedBox), origFixed, 0.5, "undoFixed");
    verifyRectNear(sceneRectOf(aspectBox), origAspect, 0.5, "undoAspect");

    view->undoStack()->redo();
    verifyRectNear(sceneRectOf(fixedBox), fixedAfter, 0.5, "redoFixed");
    verifyRectNear(sceneRectOf(aspectBox), aspectAfter, 0.5, "redoAspect");
  }
};

int main(int argc, char **argv) {
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QTemporaryDir settings;
  qputenv("XDG_CONFIG_HOME", settings.path().toLocal8Bit());
  qputenv("XDG_RUNTIME_DIR", settings.path().toLocal8Bit());
  QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, settings.path());
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
  qputenv("CUPS_SERVER", QFile::encodeName(settings.filePath("no-cups-here.sock")));
  qputenv("PRINTER", "");
  qputenv("LPDEST", "");

  Kst::Application application(argc, argv);
  Q_INIT_RESOURCE(icons);
  application.initMainWindow();

  TestCleanupLayoutView test;
  return QTest::qExec(&test, argc, argv);
}

#include "testcleanuplayoutview.moc"
