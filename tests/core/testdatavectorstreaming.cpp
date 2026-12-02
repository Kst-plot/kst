/***************************************************************************
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

// DataVector behaviour with growing and streaming sources:
// - the count-from-end skip alignment fix (§9 item 9 of the SSDB rewrite spec), with an
//   in-process source and with a real, growing dirfile;
// - the optional consumer API: registration, dirty frame ranges, decimated reads.

#include <QtTest>
#include <QTemporaryDir>

#include "datasource.h"
#include "datasourcepluginmanager.h"
#include "datavector.h"
#include "nextcolor.h"
#include "objectstore.h"

namespace {

class TestNextColor : public Kst::NextColor {
public:
  QColor next() override { return Qt::black; }
  QColor current() override { return Qt::black; }
};

// A growing source: field "n" has value f·spf + k at sample k of frame f (so the value of a
// frame's first sample is its frame number when spf = 1), unless overridden.
class CounterInterface : public Kst::DataSource::DataInterface<Kst::DataVector> {
public:
  qint64 frames = 0;
  int spf = 1;
  QMap<qint64, double> overrides; // sample index → value
  int reads = 0;
  bool known = true; // false: the field list hasn't arrived yet

  double value(qint64 i) const { return overrides.value(i, double(i)); }

  int read(const QString &, Kst::DataVector::ReadInfo &p) override {
    ++reads;
    const qint64 f0 = qint64(p.startingFrame);
    if (p.numberOfFrames < 0) {
      p.data[0] = value(f0 * spf);
      return 1;
    }
    const qint64 n = qint64(p.numberOfFrames) * spf;
    for (qint64 i = 0; i < n; ++i) {
      p.data[i] = value(f0 * spf + i);
    }
    return int(n);
  }
  QStringList list() const override { return {"n"}; }
  bool isListComplete() const override { return true; }
  bool isValid(const QString &f) const override { return known && f == "n"; }
  const Kst::DataVector::DataInfo dataInfo(const QString &, double = 0) const override {
    return Kst::DataVector::DataInfo(double(frames), spf);
  }
  void setDataInfo(const QString &, const Kst::DataVector::DataInfo &) override {}
  QMap<QString, double> metaScalars(const QString &) override { return {}; }
  QMap<QString, QString> metaStrings(const QString &) override { return {}; }
};

class CounterSource : public Kst::DataSource {
public:
  explicit CounterSource(Kst::ObjectStore *store, bool streaming)
      : DataSource(store, nullptr, "counter", "counter"), iface(new CounterInterface), streaming(streaming) {
    setInterface(iface);
    setUpdateType(None);
    _valid = true;
  }
  UpdateType internalDataSourceUpdate() override { return Updated; }

  // --- optional consumer API (only when `streaming`)
  qint64 registerVectorConsumer(const VectorConsumer &c) override {
    ++registerCalls;
    if (!streaming || !iface->known) {
      return 0;
    }
    consumers.insert(++nextId, c);
    return nextId;
  }
  void unregisterConsumer(qint64 id) override { consumers.remove(id); }
  quint64 dirtySerial(qint64) const override { return serial; }
  QList<QPair<qint64, qint64>> dirtyFrameRanges(qint64, quint64 since, quint64 *out) override {
    QList<QPair<qint64, qint64>> r;
    for (const auto &d : dirty) {
      if (d.first > since) {
        r << d.second;
      }
    }
    *out = serial;
    return r;
  }
  int readDecimated(qint64, const QString &, double *out, qint64 first, int n, int skip, bool mean) override {
    if (!streaming) {
      return -1;
    }
    ++decimatedCalls;
    for (int k = 0; k < n; ++k) {
      const qint64 f = first + qint64(k) * skip;
      if (mean) {
        double s = 0;
        for (qint64 i = f * iface->spf; i < (f + skip) * iface->spf; ++i) {
          s += iface->value(i);
        }
        out[k] = s / (skip * iface->spf);
      } else {
        out[k] = iface->value(f * iface->spf);
      }
    }
    return n;
  }

  void markDirty(qint64 a, qint64 b) { dirty << qMakePair(++serial, qMakePair(a, b)); }

  CounterInterface *iface;
  bool streaming;
  QMap<qint64, VectorConsumer> consumers;
  qint64 nextId = 0;
  quint64 serial = 0;
  QList<QPair<quint64, QPair<qint64, qint64>>> dirty;
  int decimatedCalls = 0;
  int registerCalls = 0;
};

void update(Kst::DataSourcePtr src, Kst::DataVectorPtr v) {
  src->writeLock();
  src->internalDataSourceUpdate();
  src->unlock();
  v->writeLock();
  v->internalUpdate();
  v->unlock();
}

QVector<double> values(Kst::DataVectorPtr v) {
  QVector<double> out;
  for (int i = 0; i < v->length(); ++i) {
    out << v->value(i);
  }
  return out;
}

// Check a sliding count-from-end skip vector over a growing frame count: samples stay on
// multiples of N, are never relabelled, the last block is complete, and nothing is read
// beyond the frame count.
void checkSlidingSkip(const std::function<void(qint64)> &grow, Kst::DataSourcePtr src,
                      QList<QPair<Kst::DataVectorPtr, bool>> vectors, int N, int outputs) {
  for (qint64 fc = 37; fc < 140; fc += 1 + (fc % 3)) {
    grow(fc);
    for (const auto &vm : vectors) {
    Kst::DataVectorPtr v = vm.first;
    const bool mean = vm.second;
    update(src, v);
    const QVector<double> x = values(v);
    QCOMPARE(int(x.size()), outputs);
    const qint64 end = (fc / N) * N; // last complete block boundary
    for (int k = 0; k < outputs; ++k) {
      const double start = double(end - qint64(N) * (outputs - k));
      const double want = mean ? start + (N - 1) / 2.0 : start;
      QCOMPARE(x[k], want);
    }
    // the last block's frames all exist
    QVERIFY(end <= fc);
    QCOMPARE(v->startFrame(), double(end - qint64(N) * outputs));
    }
  }
}

} // namespace

class TestDataVectorStreaming : public QObject {
  Q_OBJECT
  TestNextColor colors;

private Q_SLOTS:
  // A vector created before a streaming source knows its field (its field list arrives later)
  // registers once the field is known; a source that knows the field and won't stream is asked
  // only once. (Seen 2026-11-28: a session opened with no cached field list never streamed.)
  void consumerRegistersOnceTheFieldIsKnown() {
    Kst::ObjectStore store;
    auto *source = new CounterSource(&store, true);
    source->iface->known = false;
    source->iface->frames = 50;
    Kst::DataSourcePtr src(source);
    auto v = store.createObject<Kst::DataVector>();
    v->writeLock();
    v->change(src, "n", 0, true, 20, false, 0, false, false);
    v->unlock();
    update(src, v);
    update(src, v);
    QCOMPARE(int(source->consumers.size()), 0);
    source->iface->known = true;
    update(src, v);
    QCOMPARE(int(source->consumers.size()), 1);

    auto *plain = new CounterSource(&store, false);
    plain->iface->frames = 50;
    Kst::DataSourcePtr psrc(plain);
    auto w = store.createObject<Kst::DataVector>();
    w->writeLock();
    w->change(psrc, "n", 0, true, 20, false, 0, false, false);
    w->unlock();
    const int before = plain->registerCalls;
    update(psrc, w);
    update(psrc, w);
    update(psrc, w);
    QVERIFY(plain->registerCalls - before <= 1);
  }

  void countFromEndSkipAlignment_data() {
    QTest::addColumn<bool>("mean");
    QTest::addColumn<bool>("streaming");
    QTest::newRow("point, legacy reads") << false << false;
    QTest::newRow("mean, legacy reads") << true << false;
    QTest::newRow("point, decimated reads") << false << true;
    QTest::newRow("mean, decimated reads") << true << true;
  }

  void countFromEndSkipAlignment() {
    QFETCH(bool, mean);
    QFETCH(bool, streaming);
    Kst::ObjectStore store;
    auto *source = new CounterSource(&store, streaming);
    Kst::DataSourcePtr src(source);
    auto v = store.createObject<Kst::DataVector>();
    v->writeLock();
    v->change(src, "n", 0, true, 20, false, 5, true, mean);
    v->unlock();
    checkSlidingSkip([&](qint64 fc) { source->iface->frames = fc; }, src, {{v, mean}}, 5, 4);
    if (streaming) {
      QVERIFY(source->decimatedCalls > 0);
    }
  }

  void consumerLifecycle() {
    Kst::ObjectStore store;
    auto *source = new CounterSource(&store, true);
    Kst::DataSourcePtr src(source);
    source->iface->frames = 100;
    {
      auto v = store.createObject<Kst::DataVector>();
      v->writeLock();
      v->change(src, "n", 0, true, 30, false, 1, false, false);
      v->unlock();
      update(src, v);
      QCOMPARE(source->consumers.size(), 1);
      QCOMPARE(source->consumers.first().range, Kst::DataSource::VectorConsumer::CountFromEnd);
      QCOMPARE(source->consumers.first().frames, qint64(30));
      // a changed definition re-registers
      v->writeLock();
      v->changeFrames(10, false, 20, false, 4, true, true);
      v->unlock();
      update(src, v);
      QCOMPARE(source->consumers.size(), 1);
      const auto c = source->consumers.first();
      QCOMPARE(c.range, Kst::DataSource::VectorConsumer::Fixed);
      QCOMPARE(c.first, qint64(10));
      QCOMPARE(c.skip, 4);
      QVERIFY(c.mean);
      // destroying the vector unregisters
      store.removeObject(v);
    }
    QCOMPARE(source->consumers.size(), 0);
  }

  void dirtyRangesAreReread() {
    Kst::ObjectStore store;
    auto *source = new CounterSource(&store, true);
    Kst::DataSourcePtr src(source);
    source->iface->frames = 100;
    source->iface->spf = 3;
    // two raw vectors and one decimated vector on the same field
    auto a = store.createObject<Kst::DataVector>();
    auto b = store.createObject<Kst::DataVector>();
    auto d = store.createObject<Kst::DataVector>();
    a->writeLock();
    a->change(src, "n", 0, true, 50, false, 1, false, false);
    a->unlock();
    b->writeLock();
    b->change(src, "n", 0, true, 50, false, 1, false, false);
    b->unlock();
    d->writeLock();
    d->change(src, "n", 0, true, 50, false, 10, true, true);
    d->unlock();
    update(src, a);
    update(src, b);
    update(src, d);
    QCOMPARE(a->value(0), 150.0); // frame 50, sample 0
    // back-fill: frames 60..61 change
    for (qint64 i = 60 * 3; i < 62 * 3; ++i) {
      source->iface->overrides[i] = -1.0;
    }
    source->markDirty(60, 61);
    const int reads_before = source->iface->reads;
    update(src, a);
    update(src, b);
    update(src, d);
    for (auto v : {a, b}) {
      QCOMPARE(v->value((60 - 50) * 3), -1.0);
      QCOMPARE(v->value((62 - 50) * 3 - 1), -1.0);
      QCOMPARE(v->value((62 - 50) * 3), 186.0);
    }
    // block 60..69 of the boxcar vector changed too
    QVERIFY(d->value(1) < 600.0);
    // the re-reads touched only the dirty frames, not the whole vectors
    QVERIFY(source->iface->reads - reads_before < 10);
  }

  void growingDirfile() {
    Kst::DataSourcePluginManager::init();
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QFile fmt(dir.filePath("format"));
    QVERIFY(fmt.open(QIODevice::WriteOnly));
    fmt.write("n RAW d 1\n");
    fmt.close();
    QFile data(dir.filePath("n"));
    QVERIFY(data.open(QIODevice::WriteOnly));
    qint64 written = 0;
    auto grow = [&](qint64 fc) {
      while (written < fc) {
        const double x = double(written++);
        data.write(reinterpret_cast<const char *>(&x), sizeof x);
      }
      data.flush();
    };
    grow(30);
    Kst::ObjectStore store;
    Kst::DataSourcePtr src = Kst::DataSourcePluginManager::findOrLoadSource(&store, dir.path());
    if (!src || !src->isValid() || !src->vector().isValid("n")) {
      QSKIP("dirfile datasource plugin not available");
    }
    QList<QPair<Kst::DataVectorPtr, bool>> vs;
    for (bool mean : {false, true}) {
      auto v = store.createObject<Kst::DataVector>();
      v->writeLock();
      v->change(src, "n", 0, true, 21, false, 7, true, mean);
      v->unlock();
      vs << qMakePair(v, mean);
    }
    checkSlidingSkip(grow, src, vs, 7, 3);
  }
};

QTEST_MAIN(TestDataVectorStreaming)
#include "testdatavectorstreaming.moc"
