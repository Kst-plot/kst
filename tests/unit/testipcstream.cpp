// SPDX-License-Identifier: GPL-2.0-or-later
//
// The ring buffer of IPC data sources (devel-docs/ipc_protocol.md, section 11): chunked storage,
// dropping the oldest frames by frames and by bytes, typed samples, matrices, and decoding appends.

#include <QtTest>

#include <QJsonArray>
#include <QJsonObject>

#include <cmath>
#include <limits>

#include "ipcprotocol.h"
#include "ipcstream.h"

using namespace Kst::Ipc;

namespace {

StreamLayout layoutOf(const QJsonObject &params) {
  return parseLayout(params, QStringLiteral("stream.open"));
}

StreamAppend appendOf(const StreamLayout &layout, const QJsonObject &params, const QList<QByteArray> &blobs = {}) {
  return decodeAppend(params, blobs, layout, QStringLiteral("stream.append"));
}

QJsonArray range(int from, int n) {
  QJsonArray a;
  for (int i = 0; i < n; ++i) {
    a.append(from + i);
  }
  return a;
}

}

class TestIpcStream : public QObject {
  Q_OBJECT

private Q_SLOTS:
  void layoutDefaults() {
    const StreamLayout l = layoutOf(QJsonObject{{"name", "s"}, {"fields", QJsonArray{"a"}}});
    QCOMPARE(l.fields.size(), 1);
    QCOMPARE(l.fields.first().spf, 1);
    QVERIFY(l.fields.first().dtype == Dtype::F8);
    QCOMPARE(l.bufferBytes, defaultBufferBytes());
    QVERIFY(l.bufferFrames < 0);
    QVERIFY(defaultBufferBytes() <= 1024ll * 1024 * 1024);
  }

  // Many appends across chunk boundaries; reads across them; drops by frames.
  void chunksAndFrameLimit() {
    // spf 1000 f8: one frame is 8000 bytes, so a chunk (about 256 KiB) holds 32 frames.
    const StreamLayout l = layoutOf(QJsonObject{{"name", "s"},
      {"fields", QJsonArray{QJsonObject{{"name", "a"}, {"spf", 1000}}, QJsonObject{{"name", "n"}, {"dtype", "i4"}}}},
      {"buffer", QJsonObject{{"frames", 100}}}});
    Stream s("s");
    s.initialize(l, 7);
    QCOMPARE(s.producer(), quint64(7));
    for (int frame = 0; frame < 250; frame += 10) {
      QJsonArray a;
      for (int f = frame; f < frame + 10; ++f) {
        for (int k = 0; k < 1000; ++k) {
          a.append(f * 1000 + k);
        }
      }
      const StreamAppend app = appendOf(l, QJsonObject{{"name", "s"}, {"frames", 10},
                                                      {"data", QJsonObject{{"a", a}, {"n", range(frame, 10)}}}});
      QCOMPARE(s.append(app), qint64(frame + 10));
    }
    const Stream::Info i = s.info();
    QCOMPARE(i.frameCount, qint64(250));
    QCOMPARE(i.firstFrame, qint64(150));
    QCOMPARE(i.used, qint64(100 * (8000 + 4)));
    std::vector<double> out(size_t(250 * 1000));
    // frames 140..160: 10 dropped (NaN), then 10 held, across a chunk boundary
    QCOMPARE(s.readVector(1, 0, out.data(), 140, 20, 250), 20000);
    QVERIFY(std::isnan(out[0]) && std::isnan(out[9999]));
    QCOMPARE(out[10000], 150000.0);
    QCOMPARE(out[19999], 159999.0);
    QCOMPARE(s.readVector(1, 1, out.data(), 190, 70, 250), 60);   // stops at the frame count
    QCOMPARE(out[0], 190.0);
    QCOMPARE(out[59], 249.0);
    // the first sample of a frame; a limit (the reader's frame count) below the end
    QCOMPARE(s.readVector(1, 0, out.data(), 200, -1, 250), 1);
    QCOMPARE(out[0], 200000.0);
    QCOMPARE(s.readVector(1, 1, out.data(), 200, 10, 205), 5);
    // a stale run reads nothing
    QCOMPARE(s.readVector(2, 1, out.data(), 200, 10, 250), 0);
  }

  void byteLimitWithMatrices() {
    const StreamLayout l = layoutOf(QJsonObject{{"name", "s"},
      {"fields", QJsonArray{"t", QJsonObject{{"name", "m"}, {"matrix", true}, {"dtype", "u1"}}}},
      {"buffer", QJsonObject{{"bytes", 100}}}});
    Stream s("s");
    s.initialize(l, 1);
    // frame sizes 8 (t) + 4, 9, 16, 25 ... bytes
    for (int f = 0; f < 6; ++f) {
      const int n = f + 2;
      QJsonArray rows;
      for (int y = 0; y < n; ++y) {
        rows.append(range(y * n, n));
      }
      QCOMPARE(s.append(appendOf(l, QJsonObject{{"name", "s"}, {"frames", 1},
                                                {"data", QJsonObject{{"t", QJsonArray{f}}, {"m", QJsonArray{rows}}}}})),
               qint64(f + 1));
    }
    const Stream::Info i = s.info();
    QVERIFY(i.used <= 100);
    // frames 4 (6x6=36) and 5 (7x7=49) plus 2 x 8 = 101 > 100: only frame 5 fits with ... check what is held
    QCOMPARE(i.firstFrame, qint64(5));
    int w, h;
    s.matrixSize(1, 1, 5, 6, &w, &h);
    QCOMPARE(w, 7);
    QCOMPARE(h, 7);
    s.matrixSize(1, 1, 4, 6, &w, &h);   // dropped
    QCOMPARE(w, 0);
    double z[4];
    // pixel (x=1, y=2) of a 7x7 frame is 2*7+1; z is x-major
    QCOMPARE(s.readMatrix(1, 1, 5, 6, 1, 2, 2, 2, z), 4);
    QCOMPARE(z[0], 15.0);   // x=1, y=2
    QCOMPARE(z[1], 22.0);   // x=1, y=3
    QCOMPARE(z[2], 16.0);   // x=2, y=2
    QCOMPARE(s.readMatrix(1, 1, 4, 6, 0, 0, 2, 2, z), 0);
    // at least one frame is always kept
    QCOMPARE(i.frameCount - i.firstFrame, qint64(1));
  }

  void typedSamples() {
    const StreamLayout l = layoutOf(QJsonObject{{"name", "s"},
      {"fields", QJsonArray{QJsonObject{{"name", "a"}, {"dtype", "u2"}}, QJsonObject{{"name", "b"}, {"dtype", "f4"}}}}});
    Stream s("s");
    s.initialize(l, 1);
    const quint16 a[3] = {0, 1, 65535};
    const float b[3] = {0.5f, -1.0f, std::numeric_limits<float>::quiet_NaN()};
    const QList<QByteArray> blobs{QByteArray(reinterpret_cast<const char *>(a), 6),
                                  QByteArray(reinterpret_cast<const char *>(b), 12)};
    s.append(appendOf(l, QJsonObject{{"name", "s"}, {"frames", 3},
                                     {"data", QJsonObject{{"a", QJsonObject{{"$blob", 0}, {"dtype", "u2"}, {"shape", QJsonArray{3}}}},
                                                          {"b", QJsonObject{{"$blob", 1}, {"dtype", "f4"}, {"shape", QJsonArray{3}}}}}}},
                      blobs));
    double out[3];
    QCOMPARE(s.readVector(1, 0, out, 0, 3, 3), 3);
    QCOMPARE(out[2], 65535.0);
    QCOMPARE(s.readVector(1, 1, out, 0, 3, 3), 3);
    QCOMPARE(out[0], 0.5);
    QCOMPARE(out[1], -1.0);
    QVERIFY(std::isnan(out[2]));
    QCOMPARE(s.info().used, qint64(3 * (2 + 4)));
  }

  void decodeErrors() {
    const StreamLayout l = layoutOf(QJsonObject{{"name", "s"},
      {"fields", QJsonArray{"a", QJsonObject{{"name", "m"}, {"matrix", true}}}}});
    auto fails = [&](const QJsonObject &params, const QList<QByteArray> &blobs = {}) {
      try {
        appendOf(l, params, blobs);
      } catch (const Error &e) {
        return e.code == ErrorCode::InvalidParams;
      }
      return false;
    };
    const QJsonValue m1 = QJsonArray{QJsonArray{QJsonArray{1}}};
    QVERIFY(!fails(QJsonObject{{"name", "s"}, {"frames", 1}, {"data", QJsonObject{{"a", QJsonArray{1}}, {"m", m1}}}}));
    QVERIFY(fails(QJsonObject{{"name", "s"}, {"frames", 2}, {"data", QJsonObject{{"a", QJsonArray{1, 2}}, {"m", m1}}}}));
    QVERIFY(fails(QJsonObject{{"name", "s"}, {"frames", 1}, {"data", QJsonObject{{"a", QJsonArray{1}}}}}));
    QVERIFY(fails(QJsonObject{{"name", "s"}, {"frames", 1}, {"data", QJsonObject{{"a", QJsonArray{1}}, {"m", m1}}}, {"extra", 1}}));
    // a 3-d blob of 2 frames, then a blob nobody refers to
    const QJsonObject m3{{"$blob", 0}, {"dtype", "f8"}, {"shape", QJsonArray{2, 1, 2}}};
    QVERIFY(!fails(QJsonObject{{"name", "s"}, {"frames", 2}, {"data", QJsonObject{{"a", QJsonArray{1, 2}}, {"m", m3}}}},
                   {QByteArray(32, 0)}));
    QVERIFY(fails(QJsonObject{{"name", "s"}, {"frames", 2}, {"data", QJsonObject{{"a", QJsonArray{1, 2}}, {"m", m3}}}},
                  {QByteArray(32, 0), QByteArray(8, 0)}));
    QVERIFY(fails(QJsonObject{{"name", "s"}, {"frames", 2}, {"data", QJsonObject{{"a", QJsonArray{1, 2}}, {"m", m3}}}},
                  {QByteArray(24, 0)}));
  }

  void names() {
    QVERIFY(validStreamName("sim-1.run_2"));
    QVERIFY(!validStreamName(""));
    QVERIFY(!validStreamName("a b"));
    QVERIFY(!validStreamName("a/b"));
    QVERIFY(!validStreamName(QString(65, 'x')));
    QCOMPARE(streamNameFromPath("IPC:sim1"), QStringLiteral("sim1"));
    QVERIFY(streamNameFromPath("ipc:sim1").isEmpty());
    QVERIFY(streamNameFromPath("/data/IPC:sim1").isEmpty());
  }
};

QTEST_GUILESS_MAIN(TestIpcStream)

#include "testipcstream.moc"
