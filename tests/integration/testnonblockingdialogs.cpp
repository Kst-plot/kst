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
#include <QPointer>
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
    QTRY_VERIFY(openDialog<QMessageBox>());
    QMessageBox *box = openDialog<QMessageBox>();
    QVERIFY(box->text().contains("/nonexistent/missing.kst"));
    QCOMPARE(box->windowModality(), Qt::WindowModal);
  }

  void openFileErrorNonInteractive() {
    setInteractive(false);
    const int logBefore = Debug::self()->logLength();
    QVERIFY(returnsWithoutNestedLoop([]() { window()->openFile("/nonexistent/missing.kst"); }));
    QTest::qWait(50);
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

  // ---- Table B: message boxes inside dialogs (all through showMessageBox)

  // On a dialog that stays open (e.g. Apply), the box is window-modal on that dialog.
  void messageBoxOnOpenDialog() {
    setInteractive(true);
    QDialog *dialog = new QDialog(window());
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->show();
    QVERIFY(returnsWithoutNestedLoop([dialog]() {
      showMessageBox(dialog, QMessageBox::Warning, "Kst", "invalid field");
    }));
    QTRY_VERIFY(openDialog<QMessageBox>());
    QMessageBox *box = openDialog<QMessageBox>();
    QCOMPARE(box->parentWidget(), dialog);
    QCOMPARE(box->windowModality(), Qt::WindowModal);
    QCOMPARE(box->text(), QString("invalid field"));
    box->close();
    dialog->close();
  }

  // OK often reports an error and then closes (and deletes) the dialog: the box must outlive it.
  void messageBoxOutlivesClosingDialog() {
    setInteractive(true);
    QPointer<QDialog> dialog = new QDialog(window());
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->show();
    showMessageBox(dialog, QMessageBox::Critical, "Kst", "plugin failed");
    dialog->close();
    QTRY_VERIFY(openDialog<QMessageBox>());
    QTRY_VERIFY(!dialog);
    QMessageBox *box = openDialog<QMessageBox>();
    QCOMPARE(box->parentWidget(), static_cast<QWidget *>(window()));
    QCOMPARE(box->text(), QString("plugin failed"));
  }

  void messageBoxNonInteractive() {
    setInteractive(false);
    const int logBefore = Debug::self()->logLength();
    showMessageBox(window(), QMessageBox::Critical, "Kst", "plugin failed");
    QTest::qWait(50);
    QVERIFY(!QApplication::activeModalWidget());
    QVERIFY(loggedSince(logBefore, Debug::Error, "plugin failed"));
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
