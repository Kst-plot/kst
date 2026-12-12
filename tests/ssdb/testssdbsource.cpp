/***************************************************************************
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

// End-to-end tests of the SSDB datasource plugin: a real database server and the ssdb-synth
// contributor (from ss/cmd-tlm target/release), Kst vectors and matrices on top.
//
// ssdb-synth values are deterministic: a 5 Hz field "slow_K" has value i at time i/5 s, so at
// the boundary of frame f (5 Hz frames) its value is exactly f; "med_K" (500 Hz, gain 0.01) at
// sample grid point j of a 100-samples-per-frame vector is (j mod 65536) × 0.01.

#include <QtTest>
#include <QProcess>
#include <QSettings>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>

#include "datamatrix.h"
#include "datasource.h"
#include "datasourcepluginmanager.h"
#include "datavector.h"
#include "testnextcolor.h"
#include "objectstore.h"
#include "updatemanager.h"

#ifndef SSDB_BIN_DIR
#define SSDB_BIN_DIR ""
#endif

namespace {

quint16 freePort() {
  QTcpServer s;
  s.listen(QHostAddress::LocalHost, 0);
  return s.serverPort();
}

QString bin(const QString &name) { return QString(SSDB_BIN_DIR) + "/" + name; }

struct Proc {
  QProcess p;
  ~Proc() {
    p.kill();
    p.waitForFinished(3000);
  }
};

void startDatabase(Proc &db, const QString &root, quint16 port) {
  db.p.setProgram(bin("database"));
  db.p.setArguments({"-R", root, "--read-from-disk", "--port", QString::number(port)});
  db.p.start();
  QVERIFY(db.p.waitForStarted(5000));
  // wait until it listens
  for (int i = 0; i < 100; ++i) {
    QTcpSocket s;
    s.connectToHost(QHostAddress::LocalHost, port);
    if (s.waitForConnected(100)) return;
    QTest::qWait(50);
  }
  QFAIL("the database did not start listening");
}

double scalar(Kst::DataSourcePtr src, const QString &name) {
  double v = NAN;
  Kst::DataScalar::ReadInfo ri(&v);
  src->scalar().read(name, ri);
  return v;
}

QString string(Kst::DataSourcePtr src, const QString &name) {
  QString v;
  Kst::DataString::ReadInfo ri(&v);
  src->string().read(name, ri);
  return v;
}

// Points the update manager at a test's store, and away from it when the test returns, also on
// a failed check: a store left behind is destroyed with the test, and the update timer would then
// read it from the next test.
struct UpdateStore {
  explicit UpdateStore(Kst::ObjectStore *store) { Kst::UpdateManager::self()->setStore(store); }
  ~UpdateStore() { Kst::UpdateManager::self()->setStore(nullptr); }
};

// Pump updates until `cond` or timeout.
bool pump(const std::function<bool()> &cond, int ms) {
  QElapsedTimer t;
  t.start();
  while (t.elapsed() < ms) {
    Kst::UpdateManager::self()->doUpdates(true);
    Kst::UpdateManager::self()->viewItemUpdateFinished();
    if (cond()) return true;
    QTest::qWait(50);
  }
  return false;
}

} // namespace

class TestSsdbSource : public QObject {
  Q_OBJECT
  TestNextColor colors;

private Q_SLOTS:
  void initTestCase() {
    if (!QFile::exists(bin("database")) || !QFile::exists(bin("ssdb-synth"))) {
      QSKIP("database / ssdb-synth binaries not built (cargo build --release -p database -p ssdb-synth)");
    }
    Kst::DataSourcePluginManager::init();
    Kst::UpdateManager::self()->setMinimumUpdatePeriod(50);
  }

  void liveHistoryDecimationMatricesAndStatus() {
    QTemporaryDir dir;
    const quint16 port = freePort();
    Proc db, synth;
    startDatabase(db, dir.path(), port);
    synth.p.start(bin("ssdb-synth"), {"-t", QString("127.0.0.1:%1").arg(port), "--slow", "2",
                                      "--medium", "1", "--fast", "0", "--matrices", "1",
                                      "--backfill", "120", "--ready-file", dir.filePath("ready")});
    QVERIFY(synth.p.waitForStarted(5000));
    // fields are discovered at open (spec §5.6): open once the synth has written its back-fill
    QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(dir.filePath("ready")), 20000);

    Kst::ObjectStore store;
    UpdateStore updateStore(&store);
    Kst::DataSourcePtr src = Kst::DataSourcePluginManager::findOrLoadSource(
        &store, QString("ssdb://localhost:%1").arg(port));
    QVERIFY(src);
    QVERIFY(src->isValid());
    QCOMPARE(src->fileType(), QString("SST Telemetry Database Reader (SSDB)"));
    QVERIFY2(pump([&] { return src->vector().isValid("slow_0000") && src->vector().isValid("med_0000"); }, 10000),
             qPrintable(string(src, "STATUS")));
    QCOMPARE(scalar(src, "CONNECTED"), 1.0);
    QVERIFY(string(src, "STATUS").startsWith("connected"));
    QCOMPARE(src->vector().dataInfo("med_0000").samplesPerFrame, 100);

    // raw count-from-end vectors: 60 s of a 5 Hz field (history + live), and 10 s at 500 Hz
    auto slow = store.createObject<Kst::DataVector>();
    slow->writeLock();
    slow->change(src, "slow_0000", 0, true, 300, false, 1, false, false);
    slow->unlock();
    auto med = store.createObject<Kst::DataVector>();
    med->writeLock();
    med->change(src, "med_0000", 0, true, 50, false, 1, false, false);
    med->unlock();
    // boxcar every 10 frames over 100 s
    auto box = store.createObject<Kst::DataVector>();
    box->writeLock();
    box->change(src, "slow_0001", 0, true, 500, false, 10, true, true);
    box->unlock();
    // a live matrix
    auto img = store.createObject<Kst::DataMatrix>();
    img->writeLock();
    img->change(src, "img_0000", 0, 0, -1, -1, false, false, 1, -1, false, 0.0, 0.0, 1.0, 1.0);
    img->unlock();

    QString why;
    const bool ok = pump([&] {
      why.clear();
      const double f0 = slow->startFrame();
      if (slow->length() != 300) { why = "slow length"; return false; }
      for (int k = 0; k < slow->length(); ++k) {
        if (slow->value(k) != f0 + k) { why = QString("slow[%1]=%2 want %3").arg(k).arg(slow->value(k)).arg(f0 + k); return false; }
      }
      const double m0 = med->startFrame() * 100;
      for (int k = 0; k < med->length(); ++k) {
        const double want = std::fmod(m0 + k, 65536.0) * 0.01;
        if (std::abs(med->value(k) - want) > 1e-9) { why = QString("med[%1]=%2 want %3").arg(k).arg(med->value(k)).arg(want); return false; }
      }
      const double b0 = box->startFrame();
      if (std::fmod(b0, 10.0) != 0) { why = "box not aligned"; return false; }
      for (int k = 0; k < box->length(); ++k) {
        const double want = b0 + 10.0 * k + 4.5;
        if (box->value(k) != want) { why = QString("box[%1]=%2 want %3 (of %4, b0 %5)").arg(k).arg(box->value(k), 0, 'f', 3).arg(want, 0, 'f', 3).arg(box->length()).arg(b0, 0, 'f', 0); return false; }
      }
      // the live matrix shows the matrix of the last frame (sample index = frame, mod 1000)
      if (img->xNumSteps() != 8 || img->yNumSteps() != 8) { why = "matrix size"; return false; }
      const double fc = src->vector().dataInfo("slow_0000").frameCount;
      const double z = img->value(0, 0);
      if (std::abs(z - std::fmod(fc - 1, 1000.0)) > 1.0 + 1e-9) { why = QString("matrix %1 fc %2").arg(z).arg(fc); return false; }
      return true;
    }, 20000);
    QVERIFY2(ok, qPrintable(why + " / " + string(src, "STATUS")));

    // live: the vectors keep following the end of data
    const double end0 = slow->startFrame() + slow->length();
    QVERIFY(pump([&] { return slow->startFrame() + slow->length() >= end0 + 5; }, 5000));
    QCOMPARE(slow->value(slow->length() - 1), slow->startFrame() + slow->length() - 1);
    QVERIFY(scalar(src, "RTT") >= 0);
    QVERIFY(scalar(src, "FRAMES") > 1e9);

    // file mode: notifications trigger updates by themselves (no forced updates here)
    QCOMPARE(int(src->updateType()), int(Kst::DataSource::File));
    int updates = 0;
    auto conn = connect(Kst::UpdateManager::self(), &Kst::UpdateManager::objectsUpdated, this, [&] {
      ++updates;
      Kst::UpdateManager::self()->viewItemUpdateFinished();
    });
    QTRY_VERIFY2_WITH_TIMEOUT(updates >= 5, qPrintable(QString::number(updates)), 10000);
    disconnect(conn);
  }

  // Changing the frame rate restarts the client: the vectors registered before must come back at
  // the new samples per frame and keep following the end (they used to stop updating until
  // their range changed, since their consumer ids belonged to the old client).
  void frameRateChangeKeepsVectorsLive() {
    QTemporaryDir dir;
    const quint16 port = freePort();
    Proc db, synth;
    startDatabase(db, dir.path(), port);
    synth.p.start(bin("ssdb-synth"), {"-t", QString("127.0.0.1:%1").arg(port), "--slow", "2",
                                      "--medium", "1", "--fast", "0", "--matrices", "0",
                                      "--backfill", "120", "--ready-file", dir.filePath("ready")});
    QVERIFY(synth.p.waitForStarted(5000));
    // fields are discovered at open (spec §5.6): open once the synth has written its back-fill
    QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(dir.filePath("ready")), 20000);

    Kst::ObjectStore store;
    UpdateStore updateStore(&store);
    Kst::DataSourcePtr src = Kst::DataSourcePluginManager::findOrLoadSource(
        &store, QString("ssdb://localhost:%1").arg(port));
    QVERIFY(src);
    QVERIFY2(pump([&] { return src->vector().isValid("slow_0000") && src->vector().isValid("med_0000"); }, 10000),
             qPrintable(string(src, "STATUS")));

    auto slow = store.createObject<Kst::DataVector>();
    slow->writeLock();
    slow->change(src, "slow_0000", 0, true, 100, false, 1, false, false);
    slow->unlock();
    auto med = store.createObject<Kst::DataVector>();
    med->writeLock();
    med->change(src, "med_0000", 0, true, 20, false, 1, false, false);
    med->unlock();
    auto box = store.createObject<Kst::DataVector>();
    box->writeLock();
    box->change(src, "slow_0001", 0, true, 200, false, 10, true, false);
    box->unlock();

    // exact values at `spf` samples per frame of a 5 Hz field (5/spf Hz frames), and med (500 Hz)
    QString why;
    const auto exact = [&](int slowSpf, int medSpf, int slowFrames) {
      why.clear();
      // Kst keeps only the first sample of the last frame
      if (slow->length() != (slowFrames - 1) * slowSpf + 1) { why =QString("slow length %1").arg(slow->length()); return false; }
      const double s0 = slow->startFrame() * slowSpf;
      for (int k = 0; k < slow->length(); ++k) {
        if (slow->value(k) != s0 + k) { why = QString("slow[%1]=%2 want %3").arg(k).arg(slow->value(k)).arg(s0 + k); return false; }
      }
      const double m0 = med->startFrame() * medSpf;
      for (int k = 0; k < med->length(); ++k) {
        const double want = std::fmod(m0 + k, 65536.0) * 0.01;
        if (std::abs(med->value(k) - want) > 1e-9) { why = QString("med[%1]=%2 want %3").arg(k).arg(med->value(k)).arg(want); return false; }
      }
      return true;
    };
    QVERIFY2(pump([&] { return exact(1, 100, 100); }, 20000), qPrintable(why));

    // 5 Hz → 2.5 Hz frames, as the configuration dialog does
    src->writeLock();
    QXmlStreamAttributes a;
    a.append("frameRateMilliHz", "2500");
    src->parseProperties(a);
    src->unlock();
    QCOMPARE(src->vector().dataInfo("slow_0000").samplesPerFrame, 2);
    QCOMPARE(src->vector().dataInfo("med_0000").samplesPerFrame, 200);
    QVERIFY2(pump([&] { return exact(2, 200, 100); }, 20000), qPrintable(why + " / " + string(src, "STATUS")));
    QVERIFY2(pump([&] { return box->length() == 20; }, 20000), qPrintable(QString::number(box->length())));

    // and live after the change: the vectors follow the end of data
    const double end0 = slow->startFrame() + slow->length() / 2;
    const double boxEnd0 = box->startFrame();
    QVERIFY(pump([&] { return slow->startFrame() + slow->length() / 2 >= end0 + 3 && exact(2, 200, 100); }, 8000));
    QVERIFY2(pump([&] { return box->startFrame() > boxEnd0; }, 10000), qPrintable(QString::number(box->startFrame())));
  }

  void sessionWithServerDownLoadsAndConnectsLater() {
    QTemporaryDir dir;
    const quint16 port = freePort();
    Kst::ObjectStore store;
    UpdateStore updateStore(&store);
    Kst::DataSourcePtr src = Kst::DataSourcePluginManager::findOrLoadSource(
        &store, QString("ssdb://127.0.0.1:%1").arg(port));
    QVERIFY(src);
    QVERIFY2(src->isValid(), "a source whose server is down is created disconnected");
    QVERIFY(pump([&] { return string(src, "STATUS").contains("refused"); }, 3000));
    QCOMPARE(scalar(src, "CONNECTED"), 0.0);
    Proc db;
    startDatabase(db, dir.path(), port);
    QVERIFY2(pump([&] { return scalar(src, "CONNECTED") == 1.0; }, 10000), qPrintable(string(src, "STATUS")));
  }

  void sessionAttributes() {
    Kst::ObjectStore store;
    Kst::DataSourcePtr src = Kst::DataSourcePluginManager::findOrLoadSource(&store, "ssdb://127.0.0.1:1");
    QVERIFY(src);
    QByteArray xml;
    {
      QXmlStreamWriter w(&xml);
      w.writeStartElement("source");
      src->save(w);
      w.writeEndElement();
    }
    QVERIFY(xml.contains("frameRateMilliHz=\"5000\""));
    QVERIFY(!xml.contains("endDelayMs"));
    // a legacy floating-point rate is rounded to millihertz; legacy attributes are ignored
    QXmlStreamAttributes a;
    a.append("frameRateHz", "3.0004");
    a.append("endDelayMs", "100");
    a.append("repairWindowMs", "2000");
    src->parseProperties(a);
    xml.clear();
    {
      QXmlStreamWriter w(&xml);
      w.writeStartElement("source");
      src->save(w);
      w.writeEndElement();
    }
    QVERIFY2(xml.contains("frameRateMilliHz=\"3000\""), xml.constData());
  }
};

// Kst's and the plugin's settings (native format: $XDG_CONFIG_HOME/kst/*.conf on Linux) go to a
// temporary directory, never the user's own.
int main(int argc, char **argv) {
  QTemporaryDir settings;
  qputenv("XDG_CONFIG_HOME", settings.path().toLocal8Bit());
  QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, settings.path());
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
#if defined(QT_WIDGETS_LIB)
  QApplication app(argc, argv);
#elif defined(QT_GUI_LIB)
  QGuiApplication app(argc, argv);
#else
  QCoreApplication app(argc, argv);
#endif
  TestSsdbSource test;
  return QTest::qExec(&test, argc, argv);
}
#include "testssdbsource.moc"
