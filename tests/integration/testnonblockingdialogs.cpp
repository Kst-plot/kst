// SPDX-License-Identifier: GPL-2.0-or-later
//
// Dialogs never run a nested event loop (devel-docs/demodal_plan.md).
//
// Interactive mode: a converted dialog is shown with open(), so the call that shows it returns at
// once with the dialog still up; answering the dialog then does what the old blocking call did.
// Non-interactive mode (--png, --print, QT_QPA_PLATFORM=offscreen, headless): no dialog is shown at
// all; errors are logged and questions take their default answer.
//
// A watchdog closes any modal dialog that is still up while a call under test has not returned:
// that can only happen in a nested event loop, and it fails the test instead of hanging it.

#include <QFileDialog>
#include <QHeaderView>
#include <QTreeView>
#include <QInputDialog>
#include <QLabel>
#include <QMessageBox>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

#include <functional>

#include "application.h"
#include "debug.h"
#include "document.h"
#include "interactive.h"
#include "mainwindow.h"
#include "datamanager.h"
#include "viewprimitivedialog.h"

using namespace Kst;

namespace {

MainWindow *window() { return kstApp->mainWindow(); }

// Runs call(); fails if a modal dialog had to be closed for it to return.
bool returnsWithoutNestedLoop(const std::function<void()> &call) {
  bool nested = false;
  QTimer watchdog;
  QObject::connect(&watchdog, &QTimer::timeout, [&nested]() {
    if (QWidget *w = QApplication::activeModalWidget()) {
      nested = true;
      w->close();
    }
  });
  watchdog.start(300);
  call();
  watchdog.stop();
  return !nested;
}

template <class T> T *openDialog() {
  QWidget *w = QApplication::activeModalWidget();
  return w ? qobject_cast<T *>(w) : nullptr;
}

bool loggedSince(int logBefore, Debug::LogLevel level, const QString &text) {
  const QList<Debug::LogMessage> messages = Debug::self()->messages();
  for (int i = logBefore; i < messages.size(); ++i) {
    if (messages[i].level == level && messages[i].msg.contains(text)) {
      return true;
    }
  }
  return false;
}

void closeAllDialogs() {
  while (QWidget *w = QApplication::activeModalWidget()) {
    w->close();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  }
}

}

class TestNonBlockingDialogs : public QObject {
  Q_OBJECT

private Q_SLOTS:
  void initTestCase() {
    window()->show();
    QVERIFY(QTest::qWaitForWindowExposed(window()));
  }

  void cleanup() {
    closeAllDialogs();
    setInteractive(true);
  }

  // ---- Table A: unprompted dialogs

  void openFileErrorInteractive() {
    setInteractive(true);
    QVERIFY(returnsWithoutNestedLoop([]() { window()->openFile("/nonexistent/missing.kst"); }));
    QMessageBox *box = openDialog<QMessageBox>();
    QVERIFY(box);
    QVERIFY(box->text().contains("/nonexistent/missing.kst"));
    QCOMPARE(box->windowModality(), Qt::WindowModal);
  }

  void openFileErrorNonInteractive() {
    setInteractive(false);
    const int logBefore = Debug::self()->logLength();
    QVERIFY(returnsWithoutNestedLoop([]() { window()->openFile("/nonexistent/missing.kst"); }));
    QVERIFY(!QApplication::activeModalWidget());
    QVERIFY(loggedSince(logBefore, Debug::Error, "/nonexistent/missing.kst"));
  }

  void noSavePromptNonInteractive() {
    setInteractive(false);
    window()->document()->setChanged(true);
    QVERIFY(returnsWithoutNestedLoop([]() { window()->newDoc(); }));
    QVERIFY(!QApplication::activeModalWidget());
    QVERIFY(!window()->document()->isChanged()); // discarded: a new document
  }

  // ---- Table E: processEvents() removed

  // The tree's header is sized to its contents when shown, then left for the user to resize.
  void headerResizeModeRestored_data() {
    QTest::addColumn<QString>("which");
    QTest::newRow("data manager") << "data manager";
    QTest::newRow("scalar editor") << "scalar editor";
  }

  void headerResizeModeRestored() {
    QFETCH(QString, which);
    QDialog *dialog = nullptr;
    if (which == "data manager") {
      window()->showDataManager();
      dialog = window()->findChild<DataManager *>();
    } else {
      window()->showScalarEditor();
      const QList<ViewScalarDialog *> dialogs = window()->findChildren<ViewScalarDialog *>();
      dialog = dialogs.isEmpty() ? nullptr : dialogs.last();
    }
    QVERIFY(dialog);
    QTreeView *tree = dialog->findChild<QTreeView *>();
    QVERIFY(tree);
    QTRY_COMPARE(tree->header()->sectionResizeMode(0), QHeaderView::Interactive);
    dialog->close();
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
  TestNonBlockingDialogs test;
  return QTest::qExec(&test, argc, argv);
}

#include "testnonblockingdialogs.moc"
