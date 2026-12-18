// SPDX-License-Identifier: GPL-2.0-or-later
//
// The parts of the IPC protocol that need no server (devel-docs/ipc_protocol.md): framing,
// value encoding, version negotiation and error responses.

#include <QtTest>

#include <QJsonArray>
#include <QJsonDocument>

#include "ipcprotocol.h"

using namespace Kst::Ipc;

namespace {

QByteArray u32(quint32 v) {
  QByteArray b(4, '\0');
  qToLittleEndian(v, b.data());
  return b;
}

QByteArray u64(quint64 v) {
  QByteArray b(8, '\0');
  qToLittleEndian(v, b.data());
  return b;
}

QByteArray frame(const QByteArray &json, const QByteArray &blobs = QByteArray()) {
  return u32(quint32(4 + json.size() + blobs.size())) + u32(quint32(json.size())) + json + blobs;
}

}

class TestIpcProtocol : public QObject {
  Q_OBJECT

private Q_SLOTS:
  void encodeFrameLayout() {
    const QByteArray json = R"({"a":1})";
    QCOMPARE(encodeFrame(json), frame(json));
  }

  void readsWholeFrames() {
    FrameReader r;
    QByteArray json;
    QString error;
    r.append(frame(R"({"a":1})") + frame("[]"));
    QCOMPARE(r.next(&json, nullptr, &error), FrameReader::Frame);
    QCOMPARE(json, QByteArray(R"({"a":1})"));
    QCOMPARE(r.next(&json, nullptr, &error), FrameReader::Frame);
    QCOMPARE(json, QByteArray("[]"));
    QCOMPARE(r.next(&json, nullptr, &error), FrameReader::NeedMore);
    QCOMPARE(r.buffered(), 0);
  }

  void readsFramesByteByByte() {
    const QByteArray bytes = frame(R"({"method":"ping"})");
    FrameReader r;
    QByteArray json;
    QString error;
    for (int i = 0; i < bytes.size() - 1; ++i) {
      r.append(bytes.mid(i, 1));
      QCOMPARE(r.next(&json, nullptr, &error), FrameReader::NeedMore);
    }
    r.append(bytes.right(1));
    QCOMPARE(r.next(&json, nullptr, &error), FrameReader::Frame);
    QCOMPARE(json, QByteArray(R"({"method":"ping"})"));
  }

  void rejectsBadFrames_data() {
    QTest::addColumn<QByteArray>("bytes");
    QTest::newRow("length below 4") << (u32(3) + u32(0));
    QTest::newRow("json_length beyond the frame") << (u32(6) + u32(5) + QByteArray("{}"));
    QTest::newRow("blob area too short") << frame("{}", "xx");
    QTest::newRow("blob runs past the end") << frame("{}", u64(9) + QByteArray(8, 'a'));
    QTest::newRow("blob without its padding") << frame("{}", u64(3) + "abc");
    QTest::newRow("non-zero padding") << frame("{}", u64(3) + "abcdefgh");
    QTest::newRow("trailing bytes") << frame("{}", u64(0) + "x");
    QTest::newRow("invalid UTF-8") << frame("{\"a\":\"\xff\"}");
    QTest::newRow("frame too long") << (u32(1025) + u32(4));
    QTest::newRow("json too long") << (u32(1000) + u32(996));
  }
  void rejectsBadFrames() {
    QFETCH(QByteArray, bytes);
    FrameReader r(512, 1024);
    r.append(bytes);
    QByteArray json;
    QString error;
    QCOMPARE(r.next(&json, nullptr, &error), FrameReader::Bad);
    QVERIFY(!error.isEmpty());
  }

  void blobsRoundTrip() {
    const QList<QByteArray> blobs{QByteArray("abc"), QByteArray(), QByteArray(16, 'z')};
    const QByteArray bytes = encodeFrame("{}", blobs);
    QCOMPARE(bytes, frame("{}", u64(3) + QByteArray("abc\0\0\0\0\0", 8) + u64(0) + u64(16) + QByteArray(16, 'z')));
    QCOMPARE(blobAreaSize(blobs), qint64(8 + 8 + 8 + 8 + 16));
    FrameReader r;
    QByteArray json;
    QList<QByteArray> got;
    QString error;
    r.append(bytes);
    QCOMPARE(r.next(&json, &got, &error), FrameReader::Frame);
    QCOMPARE(json, QByteArray("{}"));
    QCOMPARE(got, blobs);
  }

  void dtypes() {
    QCOMPARE(dtypeSize("f8"), 8);
    QCOMPARE(dtypeSize("u1"), 1);
    QCOMPARE(dtypeSize("f2"), 0);
    QCOMPARE(dtypeSize(">f8"), 0);
    const double d[] = {1.5, -2.0, std::numeric_limits<double>::quiet_NaN()};
    const QVector<double> back = decodeArray(encodeDoubles(d, 3), "f8");
    QCOMPARE(back.size(), 3);
    QCOMPARE(back[0], 1.5);
    QCOMPARE(back[1], -2.0);
    QVERIFY(std::isnan(back[2]));
    QByteArray u2(4, '\0');
    qToLittleEndian<quint16>(65535, u2.data());
    qToLittleEndian<quint16>(7, u2.data() + 2);
    QCOMPARE(decodeArray(u2, "u2"), (QVector<double>{65535, 7}));
    QByteArray i2(2, '\0');
    qToLittleEndian<qint16>(-3, i2.data());
    QCOMPARE(decodeArray(i2, "i2"), (QVector<double>{-3}));
    QByteArray i1(1, char(0xff));
    QCOMPARE(decodeArray(i1, "i1"), (QVector<double>{-1}));
    QCOMPARE(decodeArray(i1, "u1"), (QVector<double>{255}));
    QByteArray f4(4, '\0');
    float f = 0.25f;
    quint32 bits;
    memcpy(&bits, &f, 4);
    qToLittleEndian<quint32>(bits, f4.data());
    QCOMPARE(decodeArray(f4, "f4"), (QVector<double>{0.25}));
  }

  void rejectsOversizedFrameFromItsHeader() {
    // Known to be bad as soon as the length arrives, without waiting for the rest.
    FrameReader r(512, 1024);
    r.append(u32(2000));
    QByteArray json;
    QString error;
    QCOMPARE(r.next(&json, nullptr, &error), FrameReader::Bad);
  }

  void floats() {
    QCOMPARE(encodeFloat(1.5), QJsonValue(1.5));
    QCOMPARE(encodeFloat(qQNaN()), QJsonValue("nan"));
    QCOMPARE(encodeFloat(qInf()), QJsonValue("inf"));
    QCOMPARE(encodeFloat(-qInf()), QJsonValue("-inf"));
    double d = 0;
    QVERIFY(decodeFloat(QJsonValue(2), &d));
    QCOMPARE(d, 2.0);
    QVERIFY(decodeFloat(QJsonValue("nan"), &d));
    QVERIFY(qIsNaN(d));
    QVERIFY(decodeFloat(QJsonValue("-inf"), &d));
    QVERIFY(qIsInf(d) && d < 0);
    QVERIFY(!decodeFloat(QJsonValue("1.5"), &d));
    QVERIFY(!decodeFloat(QJsonValue(true), &d));
    QVERIFY(!decodeFloat(QJsonValue(), &d));
  }

  void colors() {
    QCOMPARE(encodeColor(QColor(255, 0, 16)), QStringLiteral("#ff0010"));
    QCOMPARE(encodeColor(QColor(255, 0, 16, 128)), QStringLiteral("#80ff0010"));
    QColor c;
    QVERIFY(decodeColor(QJsonValue("#ff0010"), &c));
    QCOMPARE(c, QColor(255, 0, 16));
    QVERIFY(decodeColor(QJsonValue("#80ff0010"), &c));
    QCOMPARE(c.alpha(), 128);
    QVERIFY(decodeColor(QJsonValue("red"), &c));
    QCOMPARE(c, QColor(Qt::red));
    QVERIFY(!decodeColor(QJsonValue("not a colour"), &c));
    QVERIFY(!decodeColor(QJsonValue(3), &c));
  }

  void versions() {
    QCOMPARE(QString::fromLatin1(ProtocolVersion), QStringLiteral("1.0"));
    QCOMPARE(negotiateVersion({QStringLiteral("1.0")}), QStringLiteral("1.0"));
    QCOMPARE(negotiateVersion({QStringLiteral("2.0"), QStringLiteral("1.0")}), QStringLiteral("1.0"));
    QCOMPARE(negotiateVersion({QStringLiteral("0.7"), QStringLiteral("1.0")}), QStringLiteral("1.0"));
    // A 1.0 server speaks no newer minor and no other major; the 0.x
    // development versions are gone.
    QVERIFY(negotiateVersion({QStringLiteral("1.1")}).isEmpty());
    QVERIFY(negotiateVersion({QStringLiteral("2.0")}).isEmpty());
    QVERIFY(negotiateVersion({QStringLiteral("0.7")}).isEmpty());
    QVERIFY(negotiateVersion({QStringLiteral("0.0")}).isEmpty());
    QVERIFY(negotiateVersion({QStringLiteral("garbage")}).isEmpty());
    QVERIFY(negotiateVersion({}).isEmpty());
  }

  void errorResponses() {
    QJsonObject data;
    data.insert(QStringLiteral("param"), QStringLiteral("x"));
    const QJsonObject r = errorResponse(QJsonValue(7), Error{ErrorCode::InvalidParams, QStringLiteral("bad"), data});
    QCOMPARE(r.value("jsonrpc").toString(), QStringLiteral("2.0"));
    QCOMPARE(r.value("id").toInt(), 7);
    const QJsonObject e = r.value("error").toObject();
    QCOMPARE(e.value("code").toInt(), -32602);
    QCOMPARE(e.value("message").toString(), QStringLiteral("bad"));
    QCOMPARE(e.value("data").toObject().value("name").toString(), QStringLiteral("invalid_params"));
    QCOMPARE(e.value("data").toObject().value("param").toString(), QStringLiteral("x"));

    const QJsonObject ok = resultResponse(QJsonValue("a"), QJsonObject());
    QCOMPARE(ok.value("id").toString(), QStringLiteral("a"));
    QVERIFY(ok.value("result").isObject());

    const QJsonObject ev = eventMessage(QStringLiteral("session.closing"), QJsonObject());
    QVERIFY(!ev.contains("id"));
    QCOMPARE(ev.value("method").toString(), QStringLiteral("session.closing"));
  }

  void errorNames() {
    QCOMPARE(errorName(ErrorCode::ParseError), QStringLiteral("parse_error"));
    QCOMPARE(errorName(ErrorCode::VersionMismatch), QStringLiteral("version_mismatch"));
    QCOMPARE(errorName(ErrorCode::HelloRequired), QStringLiteral("hello_required"));
    QCOMPARE(errorName(ErrorCode::NoSuchObject), QStringLiteral("no_such_object"));
    QCOMPARE(errorName(ErrorCode::InUse), QStringLiteral("in_use"));
    QCOMPARE(errorName(ErrorCode::Blocked), QStringLiteral("blocked"));
    QCOMPARE(errorName(ErrorCode::DependencyFailed), QStringLiteral("dependency_failed"));
  }
};

QTEST_GUILESS_MAIN(TestIpcProtocol)

#include "testipcprotocol.moc"
