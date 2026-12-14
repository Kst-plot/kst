// SPDX-License-Identifier: GPL-2.0-or-later
//
// kst's own warnings and errors in the status bar (devel-docs/messages_plan.md): a logged
// warning or error is shown in the notification label, which the mouse-position readout does not
// wipe; bursts become one message with a count; a session load shows one summary; the log icon
// carries a mark while there are unread warnings or errors; a click on either opens the log.

#include <QLayout>
#include <QSettings>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QtTest>

#include "application.h"
#include "debug.h"
#include "debugdialog.h"
#include "debugnotifier.h"
#include "mainwindow.h"
#include "notificationlabel.h"

using namespace Kst;

namespace {

MainWindow *window() { return kstApp->mainWindow(); }
NotificationLabel *label() { return window()->notificationLabel(); }
DebugNotifier *icon() { return window()->logIcon(); }

// Log messages reach the status bar through a posted event.
void deliver() {
  QCoreApplication::sendPostedEvents();
  QCoreApplication::processEvents();
}

void reset() {
  deliver();
  label()->dismiss();
  icon()->markRead();
  if (DebugDialog *d = window()->findChild<DebugDialog *>()) {
    d->hide();
  }
}

}

class TestStatusMessages : public QObject {
  Q_OBJECT

private Q_SLOTS:
  void initTestCase() {
    window()->show();
    QVERIFY(QTest::qWaitForWindowExposed(window()));
    QVERIFY(label());
    QVERIFY(icon());
  }

  void init() { reset(); }

  void errorShownAndKept() {
    QVERIFY(icon()->isVisible());   // always there
    Debug::self()->log("Equation E1 has unknown object [V9].", Debug::Error);
    deliver();
    QVERIFY(!label()->isHidden());
    QCOMPARE(label()->level(), NotificationLabel::Error);
    QCOMPARE(label()->message(), QString("Equation E1 has unknown object [V9]."));
    QCOMPARE(label()->text(), QString("Equation E1 has unknown object [V9]."));
    QVERIFY(label()->toolTip().endsWith("Open log"));
    QCOMPARE(label()->cursor().shape(), Qt::PointingHandCursor);
    // The mouse readout over a plot does not wipe it (it used to, at once).
    window()->setStatusMessage("(1.5, 2.5)");
    QCOMPARE(label()->message(), QString("Equation E1 has unknown object [V9]."));
    QCOMPARE(icon()->unreadErrors(), 1);
  }

  void warningShown() {
    Debug::self()->log("Data file for vector V3 was not opened.", Debug::Warning);
    deliver();
    QCOMPARE(label()->level(), NotificationLabel::Warning);
    QCOMPARE(icon()->unreadWarnings(), 1);
    QCOMPARE(icon()->unreadErrors(), 0);
  }

  void noticesNotShown() {
    Debug::self()->log("Plugin loaded: ascii", Debug::Notice);
    Debug::self()->log("internal detail", Debug::Trace);
    deliver();
    QVERIFY(label()->isHidden());
    QCOMPARE(icon()->unreadWarnings() + icon()->unreadErrors(), 0);
  }

  void burstIsCounted() {
    for (int i = 0; i < 5; ++i) {
      Debug::self()->log(QString("Data file for vector V%1 was not opened.").arg(i), Debug::Warning);
    }
    deliver();
    QCOMPARE(label()->message(), QString("Data file for vector V0 was not opened."));
    QCOMPARE(label()->more(), 4);
    QVERIFY(label()->text().contains("and 4 more"));
    QCOMPARE(icon()->unreadWarnings(), 5);
  }

  void repeatsAreCounted() {
    for (int i = 0; i < 3; ++i) {
      Debug::self()->log("There is an error in the Fit algorithm.", Debug::Error);
    }
    deliver();
    QCOMPARE(label()->repeats(), 3);
    QCOMPARE(label()->more(), 0);
    QVERIFY(label()->text().contains(QString::fromUtf8("(×3)")));
  }

  void warningDoesNotReplaceError() {
    Debug::self()->log("Could not allocate memory for spectrogram S1.", Debug::Error);
    deliver();
    QTest::qWait(NotificationLabel::burstMs + 100);   // well after the burst
    Debug::self()->log("Data file for vector V3 was not opened.", Debug::Warning);
    deliver();
    QCOMPARE(label()->level(), NotificationLabel::Error);
    QCOMPARE(label()->message(), QString("Could not allocate memory for spectrogram S1."));
    QCOMPARE(label()->more(), 1);
  }

  void errorReplacesWarning() {
    Debug::self()->log("a warning", Debug::Warning);
    Debug::self()->log("an error", Debug::Error);
    deliver();
    QCOMPARE(label()->level(), NotificationLabel::Error);
    QCOMPARE(label()->message(), QString("an error"));
    QCOMPARE(label()->more(), 1);
  }

  void laterMessageReplaces() {
    Debug::self()->log("first warning", Debug::Warning);
    deliver();
    QTest::qWait(NotificationLabel::burstMs + 100);
    Debug::self()->log("second warning", Debug::Warning);
    deliver();
    QCOMPARE(label()->message(), QString("second warning"));
    QCOMPARE(label()->more(), 0);
  }

  // A script's notification is logged but announced only once.
  void scriptNotificationShownOnce() {
    window()->notify("Battery over temperature", 2, 0);
    deliver();
    QCOMPARE(label()->message(), QString("Battery over temperature"));
    QCOMPARE(label()->repeats(), 1);
    QCOMPARE(icon()->unreadErrors(), 1);   // it is in the log
  }

  // While a session loads, messages go to the log only; then one summary.
  void sessionLoadSummary() {
    QTemporaryDir dir;
    const QString file = dir.filePath("broken.kst");
    QFile f(file);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
            "<kst version=\"2.1.0\">\n"
            " <data/><variables/>\n"
            " <objects>\n"
            "  <equation expression=\"[Gone]*2\" xvector=\"Missing (V1)\" interpolate=\"true\"/>\n"
            " </objects>\n"
            " <relations/>\n"
            " <graphics currentTab=\"0\"><view name=\"T\" width=\"400\" height=\"300\"/></graphics>\n"
            "</kst>\n");
    f.close();

    const int logBefore = Debug::self()->logLength();
    QString error;
    const bool ok = window()->openSession(file, &error);
    deliver();
    int warnings = 0;
    const QList<Debug::LogMessage> messages = Debug::self()->messages();
    for (int i = logBefore; i < messages.size(); ++i) {
      if (messages[i].level == Debug::Warning || messages[i].level == Debug::Error) {
        ++warnings;
        QVERIFY(!messages[i].announce);
      }
    }
    QVERIFY(warnings >= 1);
    QVERIFY2(label()->message().startsWith(ok ? "Session loaded with" : "Session not loaded with"),
             qPrintable(label()->message()));
    QCOMPARE(label()->more(), 0);   // the held messages were not announced one by one
    QCOMPARE(icon()->unreadErrors() + icon()->unreadWarnings(), warnings);
    window()->clearSession();
  }

  void clickOpensLog() {
    Debug::self()->log("an error", Debug::Error);
    deliver();
    QTest::mouseClick(label(), Qt::LeftButton);
    QVERIFY(label()->isHidden());
    DebugDialog *d = window()->findChild<DebugDialog *>();
    QVERIFY(d && d->isVisible());
    QCOMPARE(d->findChild<QTabWidget *>("_tabs")->currentWidget()->objectName(), QString("_logTab"));
    QCOMPARE(icon()->unreadErrors(), 0);   // seen
  }

  void iconClickOpensLog() {
    Debug::self()->log("a warning", Debug::Warning);
    deliver();
    QCOMPARE(icon()->unreadWarnings(), 1);
    QVERIFY(!label()->isHidden());
    QTest::mouseClick(icon(), Qt::LeftButton);
    QVERIFY(label()->isHidden());   // the message is cleared too
    DebugDialog *d = window()->findChild<DebugDialog *>();
    QVERIFY(d && d->isVisible());
    QCOMPARE(icon()->unreadWarnings(), 0);
    QVERIFY(icon()->isVisible());   // not deleted, as it used to be
  }

  void logIconBeforeMemory() {
    // The log icon sits next to the message it explains, not after the memory readout.
    QStatusBar *bar = window()->statusBar();
    QWidget *memory = nullptr;
    for (QWidget *w : bar->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly)) {
      if (w->inherits("Kst::MemoryWidget")) {
        memory = w;
      }
    }
    QVERIFY(memory);
    window()->show();
    bar->layout()->activate();
    QVERIFY(icon()->x() < memory->x());
  }

  void infoClickOnlyDismisses() {
    window()->notify("fyi", 0, 0);
    QTest::mouseClick(label(), Qt::LeftButton);
    QVERIFY(label()->isHidden());
    DebugDialog *d = window()->findChild<DebugDialog *>();
    QVERIFY(!d || !d->isVisible());
  }

  void clearingTheLogMarksRead() {
    Debug::self()->log("an error", Debug::Error);
    deliver();
    QCOMPARE(icon()->unreadErrors(), 1);
    Debug::self()->clear();
    deliver();
    QCOMPARE(icon()->unreadErrors(), 0);
  }
};

int main(int argc, char **argv) {
  QTemporaryDir settings;
  // Kst's settings and the plugins' go to a temporary directory, never the user's own.
  qputenv("XDG_CONFIG_HOME", settings.path().toLocal8Bit());
  QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, settings.path());
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
  Kst::Application application(argc, argv);
  Q_INIT_RESOURCE(icons);
  application.initMainWindow();
  TestStatusMessages test;
  return QTest::qExec(&test, argc, argv);
}

#include "teststatusmessages.moc"
