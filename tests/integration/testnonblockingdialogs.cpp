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
#include <QTabBar>
#include <QToolButton>
#include <QMessageBox>
#include <QAbstractButton>
#include <QPrintDialog>
#include <QPrinterInfo>
#include <QPointer>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

#include <functional>

#include "application.h"
#include "debug.h"
#include "dialogdefaults.h"
#include "document.h"
#include "interactive.h"
#include "mainwindow.h"
#include "filerequester.h"
#include "tabwidget.h"
#include "view.h"
#include "pictureitem.h"
#include "datamanager.h"
#include "viewprimitivedialog.h"
#include "vectordialog.h"
#include "editablevector.h"
#include "objectstore.h"
#include "shortcutdialog.h"
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QGroupBox>
#include <QLineEdit>
#include <QTextEdit>

using namespace Kst;

#define STR_(x) #x
#define STR(x) STR_(x)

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

  // ---- Help > Keyboard Shortcuts shows bindings.html (its resource once fell out of the build).

  void shortcutDialogShowsBindings() {
    ShortcutDialog dialog(window());
    QTextEdit *text = dialog.findChild<QTextEdit *>("text");
    QVERIFY(text);
    QVERIFY2(text->toPlainText().contains("Zoom"), qPrintable(text->toPlainText().left(200)));
  }

  // ---- The edit dialog of an editable vector (made by scripts) edits only its name.

  void editableVectorDialog() {
    ObjectStore *store = window()->document()->objectStore();
    EditableVectorPtr v = store->createObject<EditableVector>();
    const double values[3] = {1, 2, 3};
    v->writeLock();
    v->setValues(values, 3);
    v->setDescriptiveName("before");
    v->registerChange();
    v->unlock();

    QPointer<VectorDialog> dialog = new VectorDialog(ObjectPtr(v), window());
    dialog->show();
    QVERIFY(QTest::qWaitForWindowExposed(dialog));
    for (const char *group : {"_generatedVectorGroup", "_dataVectorGroup", "_dataRange"}) {
      QWidget *w = dialog->findChild<QWidget *>(group);
      QVERIFY2(w, group);
      QVERIFY2(!w->isVisibleTo(dialog), group);
    }
    dialog->findChild<QCheckBox *>("_tagStringAuto")->setChecked(false);
    QLineEdit *name = nullptr;
    for (QLineEdit *e : dialog->findChildren<QLineEdit *>()) {
      if (e->text() == QLatin1String("before")) {
        name = e;
      }
    }
    QVERIFY(name);
    name->setText("after");
    QPushButton *ok = dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
    QVERIFY(ok->isEnabled());
    ok->click();
    QTRY_VERIFY(!dialog || !dialog->isVisible());
    QCOMPARE(v->descriptiveName(), QStringLiteral("after"));
    QCOMPARE(v->length(), 3);  // the values are untouched
    QCOMPARE(v->value(2), 3.0);
    store->removeObject(v);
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

  // ---- Table C: questions and the print dialog

  void clearDefaultsAsks() {
    setInteractive(true);
    dialogDefaults().setValue("test/marker", 42);

    QVERIFY(returnsWithoutNestedLoop([]() { window()->clearDefaults(); }));
    QMessageBox *box = openDialog<QMessageBox>();
    QVERIFY(box);
    QCOMPARE(box->windowModality(), Qt::WindowModal);
    QCOMPARE(box->defaultButton(), box->button(QMessageBox::Ok));
    box->button(QMessageBox::Cancel)->click();
    QTRY_VERIFY(!QApplication::activeModalWidget());
    QCOMPARE(dialogDefaults().value("test/marker").toInt(), 42); // cancelled: kept

    QVERIFY(returnsWithoutNestedLoop([]() { window()->clearDefaults(); }));
    box = openDialog<QMessageBox>();
    QVERIFY(box);
    box->button(QMessageBox::Ok)->click();
    QTRY_VERIFY(!QApplication::activeModalWidget());
    QVERIFY(!dialogDefaults().contains("test/marker")); // cleared
  }

  void clearDefaultsNonInteractive() {
    setInteractive(false);
    dialogDefaults().setValue("test/marker", 42);
    window()->clearDefaults();
    QVERIFY(!QApplication::activeModalWidget());
    QCOMPARE(dialogDefaults().value("test/marker").toInt(), 42); // nobody asked: kept
    dialogDefaults().remove("test/marker");
  }

  void printDialog() {
    setInteractive(true);
    QTemporaryDir dir;
    const QString pdf = dir.filePath("print.pdf");
    dialogDefaults().setValue("print/path", pdf);

    QVERIFY(returnsWithoutNestedLoop([]() { window()->print(); }));
    QPrintDialog *pd = openDialog<QPrintDialog>();
    QVERIFY(pd);
    pd->reject();
    QTRY_VERIFY(!QApplication::activeModalWidget());
    QVERIFY(!QFile::exists(pdf));

    // Accepting prints for real: only when no real printer can be reached (main() points CUPS
    // at nothing), so that the only destination is the pdf file.
    if (!QPrinterInfo::availablePrinters().isEmpty()) {
      QSKIP("a real printer is reachable; not accepting the print dialog");
    }
    QVERIFY(returnsWithoutNestedLoop([]() { window()->print(); }));
    pd = openDialog<QPrintDialog>();
    QVERIFY(pd);
    pd->accept();
    QTRY_VERIFY(!QApplication::activeModalWidget());
    QVERIFY(QFile::exists(pdf));
    QCOMPARE(dialogDefaults().value("print/path").toString(), pdf);
  }

  // ---- Table D: file and input dialogs

  void saveAsThenOpen() {
    setInteractive(true);
    QTemporaryDir dir;
    const QString kst = dir.filePath("saved.kst");
    window()->newDoc(true);

    QVERIFY(returnsWithoutNestedLoop([]() { window()->saveAs(); }));
    QFileDialog *fd = openDialog<QFileDialog>();
    QVERIFY(fd);
    QCOMPARE(fd->acceptMode(), QFileDialog::AcceptSave);
    QCOMPARE(fd->windowModality(), Qt::WindowModal);
    QVERIFY(fd->nameFilters().join(";").contains("*.kst"));
    fd->selectFile(kst);
    static_cast<QDialog *>(fd)->accept(); // QFileDialog::accept() is protected
    QTRY_VERIFY(!QApplication::activeModalWidget());
    QVERIFY(QFile::exists(kst));
    QVERIFY(window()->document()->isOpen());

    // Open starts where the last session was opened or saved, with that file selected.
    QVERIFY(returnsWithoutNestedLoop([]() { window()->open(); }));
    fd = openDialog<QFileDialog>();
    QVERIFY(fd);
    QCOMPARE(fd->acceptMode(), QFileDialog::AcceptOpen);
    QCOMPARE(fd->fileMode(), QFileDialog::ExistingFile);
    QCOMPARE(fd->directory().absolutePath(), QDir(dir.path()).absolutePath());
    QCOMPARE(fd->selectedFiles().value(0), kst);
    static_cast<QDialog *>(fd)->accept(); // QFileDialog::accept() is protected
    QTRY_VERIFY(!QApplication::activeModalWidget());
    QCOMPARE(window()->document()->fileName(), kst);

    // Cancelling changes nothing.
    QVERIFY(returnsWithoutNestedLoop([]() { window()->saveAs(); }));
    fd = openDialog<QFileDialog>();
    QVERIFY(fd);
    fd->reject();
    QTRY_VERIFY(!QApplication::activeModalWidget());
    QCOMPARE(window()->document()->fileName(), kst);
  }

  // "Save changes?" (still blocking) on a document that was never saved: Save asks for a name
  // without a nested loop, and New goes ahead once the document is saved.
  void savePromptThenSaveAs() {
    setInteractive(true);
    QTemporaryDir dir;
    const QString kst = dir.filePath("untitled.kst");
    window()->newDoc(true);
    window()->document()->setChanged(true);
    QVERIFY(!window()->document()->isOpen());

    QTimer::singleShot(100, []() {
      QMessageBox *box = openDialog<QMessageBox>();
      if (box) {
        box->button(QMessageBox::Save)->click();
      }
    });
    window()->newDoc(); // runs the save prompt's nested loop until the timer answers it
    QFileDialog *fd = openDialog<QFileDialog>();
    QVERIFY(fd); // the file dialog is up and newDoc() has returned
    QVERIFY(window()->document()->isChanged()); // nothing cleared yet
    fd->selectFile(kst);
    static_cast<QDialog *>(fd)->accept(); // QFileDialog::accept() is protected
    QTRY_VERIFY(!QApplication::activeModalWidget());
    QVERIFY(QFile::exists(kst));
    QVERIFY(!window()->document()->isOpen()); // New went ahead after the save
    QVERIFY(!window()->document()->isChanged());
  }

  void fileDialogNonInteractive() {
    setInteractive(false);
    window()->saveAs();
    window()->open();
    QTest::qWait(50);
    QVERIFY(!QApplication::activeModalWidget());
  }

  void renameTab() {
    setInteractive(true);
    QVERIFY(returnsWithoutNestedLoop([]() { window()->tabWidget()->renameCurrentView(); }));
    QInputDialog *input = openDialog<QInputDialog>();
    QVERIFY(input);
    QCOMPARE(input->inputMode(), QInputDialog::TextInput);
    input->setTextValue("Renamed");
    input->accept();
    QTRY_VERIFY(!QApplication::activeModalWidget());
    QTabBar *tb = window()->tabWidget()->tabBar();
    QCOMPARE(tb->tabText(tb->currentIndex()), QString("Renamed"));
  }

  void columnLayout() {
    setInteractive(true);
    QVERIFY(returnsWithoutNestedLoop([]() { window()->tabWidget()->currentView()->createCustomLayout(); }));
    QInputDialog *input = openDialog<QInputDialog>();
    QVERIFY(input);
    QCOMPARE(input->inputMode(), QInputDialog::IntInput);
    QCOMPARE(input->intMinimum(), 1);
    QCOMPARE(input->intMaximum(), 15);
    input->setIntValue(2);
    input->accept();
    QTRY_VERIFY(!QApplication::activeModalWidget());
  }

  void pictureItemFileDialog() {
    setInteractive(true);
    View *view = window()->tabWidget()->currentView();
    view->setMouseMode(View::Default);
    const QString image = QString(STR(KST_SRC_DIR)) + "/tests/data/sessions/testimage.png";
    dialogDefaults().setValue("picture/startdir", QFileInfo(image).path());

    CreatePictureCommand *cmd = new CreatePictureCommand(view);
    QVERIFY(returnsWithoutNestedLoop([cmd]() { cmd->createItem(); }));
    QFileDialog *fd = openDialog<QFileDialog>();
    QVERIFY(fd);
    QCOMPARE(QDir(fd->directory()).absolutePath(), QFileInfo(image).absolutePath());
    QCOMPARE(view->mouseMode(), View::Default); // nothing happens until a file is chosen
    fd->selectFile(image);
    static_cast<QDialog *>(fd)->accept(); // QFileDialog::accept() is protected
    QTRY_VERIFY(!QApplication::activeModalWidget());
    QCOMPARE(view->mouseMode(), View::Create); // the picture is now drawn with the mouse
    view->setMouseMode(View::Default);         // abandons (and deletes) the creation
  }

  void fileRequester_data() {
    QTest::addColumn<int>("mode");
    QTest::newRow("open") << int(QFileDialog::ExistingFile);
    QTest::newRow("directory") << int(QFileDialog::Directory);
    QTest::newRow("save") << int(QFileDialog::AnyFile);
  }

  void fileRequester() {
    QFETCH(int, mode);
    setInteractive(true);
    QTemporaryDir dir;
    const QString file = dir.filePath("data.txt");
    QFile f(file);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.close();
    const QString chosen = mode == QFileDialog::Directory ? dir.path() : file;
    // Saving over the existing file would make Qt's own (non-native) file dialog ask
    // "replace?" in a nested loop of its own: pick a new name instead.
    const QString saveAs = dir.filePath("new.txt");

    QWidget host(window(), Qt::Window);
    FileRequester *requester = new FileRequester(&host);
    requester->setMode(QFileDialog::FileMode(mode));
    requester->setFile(chosen);
    host.show();

    QToolButton *button = requester->findChild<QToolButton *>();
    QVERIFY(button);
    QVERIFY(returnsWithoutNestedLoop([button]() { button->click(); }));
    QFileDialog *fd = openDialog<QFileDialog>();
    QVERIFY(fd);
    QCOMPARE(fd->fileMode(), QFileDialog::FileMode(mode));
    QCOMPARE(fd->acceptMode(), mode == QFileDialog::AnyFile ? QFileDialog::AcceptSave : QFileDialog::AcceptOpen);
    if (mode == QFileDialog::Directory) {
      QCOMPARE(QDir(fd->directory()).absolutePath(), QDir(dir.path()).absolutePath());
    } else {
      QCOMPARE(fd->selectedFiles().value(0), file); // starts on the current file
    }
    const QString expected = mode == QFileDialog::AnyFile ? saveAs : chosen;
    if (mode == QFileDialog::AnyFile) {
      fd->selectFile(saveAs);
    }
    static_cast<QDialog *>(fd)->accept(); // QFileDialog::accept() is protected
    QTRY_VERIFY(!QApplication::activeModalWidget());
    QCOMPARE(QFileInfo(requester->file()).absoluteFilePath(), QFileInfo(expected).absoluteFilePath());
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
  // No real printer: the print test must never send a job to one.
  qputenv("CUPS_SERVER", QFile::encodeName(settings.filePath("no-cups-here.sock")));
  qputenv("PRINTER", "");
  qputenv("LPDEST", "");
  Kst::Application application(argc, argv);
  Q_INIT_RESOURCE(icons);
  application.initMainWindow();
  TestNonBlockingDialogs test;
  return QTest::qExec(&test, argc, argv);
}

#include "testnonblockingdialogs.moc"
