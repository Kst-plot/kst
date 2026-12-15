// SPDX-License-Identifier: GPL-2.0-or-later
//
// The Equation and Event Monitor dialogs refuse an expression that cannot work, and say under the
// field what is wrong, instead of accepting it and logging an error nobody sees
// (devel-docs/messages_plan.md, §2).

#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include "application.h"
#include "debug.h"
#include "document.h"
#include "equation.h"
#include "equationdialog.h"
#include "eventmonitordialog.h"
#include "expressioncheck.h"
#include "generatedvector.h"
#include "mainwindow.h"
#include "objectstore.h"
#include "vectorselector.h"

using namespace Kst;

namespace {

MainWindow *window() { return kstApp->mainWindow(); }
ObjectStore *store() { return window()->document()->objectStore(); }

struct Fields {
  QLineEdit *edit = nullptr;
  QLabel *message = nullptr;
  QPushButton *ok = nullptr;
};

Fields fields(QDialog *dialog) {
  Fields f;
  f.edit = dialog->findChild<QLineEdit *>("_equation");
  f.message = dialog->findChild<QLabel *>("_equationMessage");
  QDialogButtonBox *box = dialog->findChild<QDialogButtonBox *>();
  f.ok = box ? box->button(QDialogButtonBox::Ok) : nullptr;
  return f;
}

// Types text as a user would: one textChanged per character.
void type(QLineEdit *edit, const QString &text) {
  edit->clear();
  edit->setFocus();
  QTest::keyClicks(edit, text);
}

}

class TestExpressionDialogs : public QObject {
  Q_OBJECT

  GeneratedVectorPtr _v;

private Q_SLOTS:
  void initTestCase() {
    window()->show();
    QVERIFY(QTest::qWaitForWindowExposed(window()));
    _v = store()->createObject<GeneratedVector>();
    _v->changeRange(0, 1.0, 10);
    _v->setDescriptiveName("ramp");
  }

  void equationDialog() {
    EquationDialog *dialog = new EquationDialog(ObjectPtr(), window());
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->show();
    QVERIFY(QTest::qWaitForWindowExposed(dialog));
    dialog->findChild<VectorSelector *>("_xVectors")->setSelectedVector(_v);
    Fields f = fields(dialog);
    QVERIFY(f.edit && f.message && f.ok);
    // The message line is above the field (the completion list drops down over what is below it)
    // and keeps its height when empty, so the dialog does not jump.
    QVERIFY(f.message->isVisible());
    QVERIFY(f.message->mapTo(dialog, QPoint(0, 0)).y() < f.edit->mapTo(dialog, QPoint(0, 0)).y());
    const int emptyHeight = f.message->height();
    QVERIFY(emptyHeight > 0);

    const int logBefore = Debug::self()->logLength();

    // Empty: refused, but nothing said
    type(f.edit, "");
    QVERIFY(!f.ok->isEnabled());
    QVERIFY(f.message->text().isEmpty());

    // A missing object: refused at once; the message comes after a pause
    type(f.edit, "[NoSuch]+1");
    QVERIFY(!f.ok->isEnabled());
    QVERIFY(f.message->text().isEmpty());
    QTRY_VERIFY(!f.message->text().isEmpty());
    QCOMPARE(f.message->text(), QString("Unknown object [NoSuch]."));
    QCOMPARE(f.message->height(), emptyHeight);

    // Fixed: accepted, and the message goes at once
    type(f.edit, QString("[%1]*2").arg(_v->Name()));
    QVERIFY(f.ok->isEnabled());
    QVERIFY(f.message->text().isEmpty());

    // Unknown function, syntax error
    type(f.edit, "foo(x)");
    QVERIFY(!f.ok->isEnabled());
    QTRY_COMPARE(f.message->text(), QString("Unknown function foo()."));
    type(f.edit, "1+*");
    QVERIFY(!f.ok->isEnabled());
    QTRY_COMPARE(f.message->text(), QString("Two operands are required."));

    type(f.edit, "sin(x)");
    QVERIFY(f.ok->isEnabled());

    // Checking logs nothing
    QCOMPARE(Debug::self()->logLength(), logBefore);
    dialog->close();
    // WA_DeleteOnClose posts the deletion: run it, so the dialog is not leaked at exit.
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  }

  // An equation that is already broken (e.g. from a session file) says so when it is edited, and
  // cannot be applied until it is fixed.
  void equationEditDialogShowsExistingProblem() {
    Kst::EquationPtr eq = store()->createObject<Kst::Equation>();
    eq->writeLock();
    eq->setEquation("[Gone]*2");
    eq->setExistingXVector(_v, false);
    eq->registerChange();
    eq->unlock();

    EquationDialog *dialog = new EquationDialog(ObjectPtr(eq.data()), window());
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->show();
    QVERIFY(QTest::qWaitForWindowExposed(dialog));
    Fields f = fields(dialog);
    QTRY_VERIFY(!f.message->text().isEmpty());
    QVERIFY(f.message->text().contains("[Gone]"));
    QVERIFY(!f.ok->isEnabled());

    type(f.edit, QString("[%1]*2").arg(_v->Name()));
    QVERIFY(f.ok->isEnabled());
    dialog->close();
    // WA_DeleteOnClose posts the deletion: run it, so the dialog is not leaked at exit.
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  }

  void eventMonitorDialog() {
    EventMonitorDialog *dialog = new EventMonitorDialog(ObjectPtr(), window());
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->show();
    QVERIFY(QTest::qWaitForWindowExposed(dialog));
    Fields f = fields(dialog);
    QVERIFY(f.edit && f.message && f.ok);

    QVERIFY(!f.ok->isEnabled());

    type(f.edit, "[NoSuch]>1");
    QVERIFY(!f.ok->isEnabled());
    QTRY_VERIFY(!f.message->text().isEmpty());
    QCOMPARE(f.message->text(), QString("Unknown object [NoSuch]."));

    type(f.edit, QString("[%1]>1").arg(_v->Name()));
    QVERIFY(f.ok->isEnabled());
    QVERIFY(f.message->text().isEmpty());
    dialog->close();
    // WA_DeleteOnClose posts the deletion: run it, so the dialog is not leaked at exit.
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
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
  TestExpressionDialogs test;
  return QTest::qExec(&test, argc, argv);
}

#include "testexpressiondialogs.moc"
