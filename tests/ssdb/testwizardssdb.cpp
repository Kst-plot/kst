/***************************************************************************
 *                                                                         *
 *   copyright : (C) 2026 C. Barth Netterfield                             *
 *                   netterfield@astro.utoronto.ca                         *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

// The data wizard and the legacy dialogs with SSDB addresses (revived from
// the old tests/regressions/testwizardssdb.cpp, since removed, for the rewritten plugin): refused and silent endpoints,
// an empty database, editing away and cancelling while the wizard's probe (5 s budget, spec §9
// item 6) is in flight. Where the old test faked the old protocol's replies, this one runs the
// real database on an empty store behind a forwarding proxy that counts connections and can
// hold them back.

#include <QComboBox>
#include <QLabel>
#include <QPointer>
#include <QProcess>
#include <QPushButton>
#include <QSettings>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QtTest>

#include "application.h"
#include "datasourcepreparation.h"
#include "datasourceselector.h"
#include "datawizard.h"
#include "document.h"
#include "mainwindow.h"
#include "matrixdialog.h"
#include "objectstore.h"
#include "scalardialog.h"
#include "stringdialog.h"
#include "vectordialog.h"

#ifndef SSDB_BIN_DIR
#define SSDB_BIN_DIR ""
#endif

namespace {

// Forwards each accepted connection to `upstream`; with `hold`, it accepts but forwards only
// on release(), so a reply can be made to arrive late.
class Proxy : public QTcpServer {
public:
  quint16 upstream = 0;
  bool hold = false;
  int connections = 0;
  QList<QPointer<QTcpSocket>> clients;

  Proxy() {
    connect(this, &QTcpServer::newConnection, this, [this] {
      while (hasPendingConnections()) {
        QTcpSocket *c = nextPendingConnection();
        ++connections;
        clients << c;
        if (hold) {
          held << c;
        } else {
          pipe(c);
        }
      }
    });
  }

  void release() {
    for (auto &c : held) {
      if (c) pipe(c);
    }
    held.clear();
  }

private:
  QList<QPointer<QTcpSocket>> held;

  void pipe(QTcpSocket *c) {
    auto *u = new QTcpSocket(c);
    connect(u, &QTcpSocket::connected, c, [c, u] {
      if (c->bytesAvailable()) u->write(c->readAll());
    });
    connect(c, &QTcpSocket::readyRead, u, [c, u] {
      if (u->state() == QAbstractSocket::ConnectedState) u->write(c->readAll());
    });
    connect(u, &QTcpSocket::readyRead, c, [c, u] { c->write(u->readAll()); });
    connect(u, &QTcpSocket::disconnected, c, [c] { c->disconnectFromHost(); });
    connect(c, &QTcpSocket::disconnected, u, [u] { u->disconnectFromHost(); });
    u->connectToHost(QHostAddress::LocalHost, upstream);
  }
};

quint16 freePort() {
  QTcpServer s;
  s.listen(QHostAddress::LocalHost, 0);
  return s.serverPort();
}

// The real database on an empty store.
struct Database {
  QTemporaryDir root;
  QProcess p;
  quint16 port = 0;
  bool start() {
    port = freePort();
    p.setProgram(QString(SSDB_BIN_DIR) + "/database");
    p.setArguments({"-R", root.path() + "/db", "--read-from-disk", "--port", QString::number(port)});
    p.start();
    if (!p.waitForStarted(5000)) return false;
    for (int i = 0; i < 100; ++i) {
      QTcpSocket s;
      s.connectToHost(QHostAddress::LocalHost, port);
      if (s.waitForConnected(100)) return true;
      QTest::qWait(50);
    }
    return false;
  }
  ~Database() {
    p.kill();
    p.waitForFinished(3000);
  }
};

} // namespace

class TestWizardSsdb : public QObject {
  Q_OBJECT
  Kst::ObjectStore *store() { return kstApp->mainWindow()->document()->objectStore(); }
  Kst::DataWizardPageDataSource *page(QWizard &wizard, const QString &endpoint) {
    auto *value = new Kst::DataWizardPageDataSource(store(), &wizard, endpoint);
    wizard.addPage(value);
    wizard.addPage(new QWizardPage);
    wizard.show();
    return value;
  }
  void verifyIncomplete(QWizard &wizard, Kst::DataWizardPageDataSource *value) {
    QVERIFY(!value->isComplete());
    QVERIFY(!value->dataSource());
    QVERIFY(!wizard.button(QWizard::NextButton)->isEnabled());
    QVERIFY(!value->findChild<QPushButton *>("_configureSource")->isEnabled());
    QVERIFY(!value->findChild<QComboBox *>("_updateBox")->isEnabled());
    QVERIFY(value->findChild<QLabel *>("_fileType")->text().isEmpty());
  }
private Q_SLOTS:
  void initTestCase() {
    if (!QFile::exists(QString(SSDB_BIN_DIR) + "/database")) {
      QSKIP("database binary not built (cargo build --release -p database)");
    }
  }

  void cleanup() { store()->clear(); }

  void refusedEndpointBehavesLikeMissingFile() {
    QTcpServer reserve;
    QVERIFY(reserve.listen(QHostAddress::LocalHost));
    const auto endpoint = QString("ssdb://127.0.0.1:%1").arg(reserve.serverPort());
    reserve.close();
    QWizard wizard;
    auto *value = page(wizard, endpoint);
    QSignalSpy changed(value, &Kst::DataWizardPageDataSource::completeChanged);
    QTRY_VERIFY(changed.count() > 0);
    verifyIncomplete(wizard, value);
    QVERIFY(store()->dataSourceList().isEmpty());
    auto *selector = value->findChild<Kst::DataSourceSelector *>("_url");
    QVERIFY(selector);
    changed.clear();
    selector->setFile("/kst-regression/nonexistent-file");
    verifyIncomplete(wizard, value);
    // Edit invalidates immediately; local validation never enables the page.
    QTRY_VERIFY(changed.count() > 0);
    verifyIncomplete(wizard, value);
  }

  // A server that accepts but never answers: the wizard gives up after its 5 s budget and stays
  // responsive meanwhile.
  void silentServerTimesOutWithoutFreezingWizard() {
    QTcpServer silent;
    QVERIFY(silent.listen(QHostAddress::LocalHost));
    QWizard wizard;
    auto *value = page(wizard, QString("ssdb://127.0.0.1:%1").arg(silent.serverPort()));
    QSignalSpy changed(value, &Kst::DataWizardPageDataSource::completeChanged);
    int ticks = 0;
    QTimer heartbeat;
    heartbeat.setInterval(10);
    connect(&heartbeat, &QTimer::timeout, this, [&] { ++ticks; });
    heartbeat.start();
    QElapsedTimer elapsed;
    elapsed.start();
    QTRY_VERIFY_WITH_TIMEOUT(silent.hasPendingConnections(), 2000);
    QTRY_VERIFY_WITH_TIMEOUT(changed.count() > 0, 6500);
    QVERIFY2(elapsed.elapsed() >= 4900, qPrintable(QString::number(elapsed.elapsed())));
    QVERIFY2(elapsed.elapsed() < 6500, qPrintable(QString::number(elapsed.elapsed())));
    QVERIFY(ticks > 50);
    verifyIncomplete(wizard, value);
    QVERIFY(store()->dataSourceList().isEmpty());
  }

  // The real database with no fields: the page completes and offers INDEX and TIME. The wizard's
  // probe and the adopted source each connect once (the prepared state carries the field list,
  // not the connection).
  void emptyDatabaseEnablesNext() {
    Database db;
    QVERIFY(db.start());
    Proxy proxy;
    proxy.upstream = db.port;
    QVERIFY(proxy.listen(QHostAddress::LocalHost));
    QWizard wizard;
    auto *value = page(wizard, QString("ssdb://127.0.0.1:%1").arg(proxy.serverPort()));
    QTRY_VERIFY_WITH_TIMEOUT(value->isComplete(), 5000);
    QVERIFY(wizard.button(QWizard::NextButton)->isEnabled());
    QVERIFY(value->dataSource()->isValid());
    QCOMPARE(value->dataSourceFieldList(), QStringList({"INDEX", "TIME"}));
    QCOMPARE(store()->dataSourceList().count(), 1);
    QTest::qWait(500);
    QVERIFY2(proxy.connections >= 1 && proxy.connections <= 2, qPrintable(QString::number(proxy.connections)));
    wizard.reject();
  }

  void editAwayAndCancelCannotPublishStaleSources() {
    QTcpServer silent;
    QVERIFY(silent.listen(QHostAddress::LocalHost));
    QWizard wizard;
    auto *value = page(wizard, QString("ssdb://127.0.0.1:%1").arg(silent.serverPort()));
    QTRY_VERIFY_WITH_TIMEOUT(silent.hasPendingConnections(), 2000);
    auto *oldSocket = silent.nextPendingConnection();
    QVERIFY(oldSocket);
    QTemporaryFile local;
    QVERIFY(local.open());
    local.write("0 1\n1 2\n2 3\n");
    local.flush();
    value->findChild<Kst::DataSourceSelector *>("_url")->setFile(local.fileName());
    // Local validation must not wait for the five-second SSDB worker.
    QTRY_VERIFY_WITH_TIMEOUT(value->isComplete(), 2000);
    QCOMPARE(value->dataSource()->fileName(), local.fileName());
    oldSocket->abort();
    QCOMPARE(store()->dataSourceList().count(), 1);
    wizard.reject();
  }

  // A healthy database whose replies arrive only after Cancel: no source or slave objects are
  // published, and the hidden page stays incomplete.
  void closingWizardDiscardsLateSuccessfulReplies() {
    Database db;
    QVERIFY(db.start());
    Proxy proxy;
    proxy.upstream = db.port;
    proxy.hold = true;
    QVERIFY(proxy.listen(QHostAddress::LocalHost));
    QWizard wizard;
    auto *value = page(wizard, QString("ssdb://127.0.0.1:%1").arg(proxy.serverPort()));
    QTRY_VERIFY_WITH_TIMEOUT(proxy.connections > 0, 2000);
    wizard.reject();
    auto *preparation = value->findChild<Kst::DataSourcePreparationController *>();
    QVERIFY(preparation);
    QVERIFY(preparation->busy());
    proxy.release();
    // the probe finishes with the real replies, and its outcome is discarded
    QTRY_VERIFY_WITH_TIMEOUT(!preparation->busy(), 10000);
    QVERIFY(store()->dataSourceList().isEmpty());
    verifyIncomplete(wizard, value);
  }

  void legacyDialogsSafelyRejectFailedLoads() {
    // The legacy data dialogs load sources by the wizard's rule (DialogSourceLoader): a new SSDB
    // address must prepare, so a refused one is rejected rather than kept as a disconnected
    // source (the user's decision, 2026-11-28).
    QTcpServer reserve;
    QVERIFY(reserve.listen(QHostAddress::LocalHost));
    const auto endpoint = QString("ssdb://127.0.0.1:%1").arg(reserve.serverPort());
    reserve.close();
    const auto validate = [&](auto *tab) {
      QVERIFY(tab);
      QSignalSpy changed(tab, SIGNAL(sourceChanged()));
      QVERIFY(QMetaObject::invokeMethod(tab, "fileNameChanged", Qt::DirectConnection, Q_ARG(QString, endpoint)));
      QTRY_VERIFY_WITH_TIMEOUT(changed.count() >= 2, 2000);
      QVERIFY(!tab->dataSource());
    };
    Kst::VectorDialog vector(nullptr, kstApp->mainWindow());
    validate(vector.findChild<Kst::VectorTab *>());
    Kst::MatrixDialog matrix(nullptr, kstApp->mainWindow());
    validate(matrix.findChild<Kst::MatrixTab *>());
    Kst::ScalarDialog scalar(nullptr, kstApp->mainWindow());
    validate(scalar.findChild<Kst::ScalarTab *>());
    Kst::StringDialog string(nullptr, kstApp->mainWindow());
    validate(string.findChild<Kst::StringTab *>());
    QVERIFY(store()->dataSourceList().isEmpty());
  }

  // The same dialogs accept a reachable database: first by preparing it, then by reusing the
  // source already in the store (as when editing an object whose source is loaded).
  void legacyDialogsAcceptReachableDatabase() {
    Database db;
    QVERIFY(db.start());
    const auto endpoint = QString("ssdb://127.0.0.1:%1").arg(db.port);
    const auto load = [&](auto *tab) {
      QVERIFY(tab);
      QVERIFY(QMetaObject::invokeMethod(tab, "fileNameChanged", Qt::DirectConnection, Q_ARG(QString, endpoint)));
      QTRY_VERIFY_WITH_TIMEOUT(tab->dataSource(), 5000);
      QVERIFY(tab->dataSource()->isValid());
      QCOMPARE(store()->dataSourceList().count(), 1);
    };
    Kst::VectorDialog vector(nullptr, kstApp->mainWindow());
    auto *vectorTab = vector.findChild<Kst::VectorTab *>();
    load(vectorTab);
    Kst::DataSourcePtr first = vectorTab->dataSource();
    Kst::MatrixDialog matrix(nullptr, kstApp->mainWindow());
    load(matrix.findChild<Kst::MatrixTab *>());
    QCOMPARE(matrix.findChild<Kst::MatrixTab *>()->dataSource(), first);
  }
};

int main(int argc, char **argv) {
  QTemporaryDir settings;
  // Kst's settings (native format: $XDG_CONFIG_HOME/kst/*.conf on Linux) and the plugin's (INI)
  // both go to the temporary directory, never the user's own.
  qputenv("XDG_CONFIG_HOME", settings.path().toLocal8Bit());
  QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, settings.path());
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
  Kst::Application application(argc, argv);
  Q_INIT_RESOURCE(icons);
  application.initMainWindow();
  TestWizardSsdb test;
  return QTest::qExec(&test, argc, argv);
}

#include "testwizardssdb.moc"
