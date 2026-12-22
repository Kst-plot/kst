// SPDX-License-Identifier: GPL-2.0-or-later
//
// The IPC server (devel-docs/ipc_protocol.md), spoken to over its socket with raw frames.
//
// The server runs in this process, on a private socket, so the tests can open a modal dialog or
// a nested event loop and check the execution gate. The client is a plain QLocalSocket driven by
// this thread's event loop; the server's I/O thread answers it while the GUI thread (this one)
// runs the queued requests between event loop iterations.
//
// The last test starts the kst binary itself (--headless --ipc-socket --ipc-owned).

#include <QBuffer>
#include <QDialog>
#include <QDir>
#include <QImage>
#include <QMenu>
#include <QPushButton>
#include <QToolBar>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include <cmath>
#include <limits>
#include <functional>
#include <memory>

#ifdef Q_OS_UNIX
#include <signal.h>
#endif

#include "application.h"
#include "applicationsettingsdialog.h"
#include "config.h"
#include "document.h"
#include "datavector.h"
#include "editablevector.h"
#include "matrix.h"
#include "namedobject.h"
#include "interactive.h"
#include "ipcinteraction.h"
#include "ipcprotocol.h"
#include "ipcregistry.h"
#include "ipcserver.h"
#include "mainwindow.h"
#include "objectstore.h"
#include "notificationlabel.h"
#include "plotitem.h"
#include "plotitemmanager.h"
#include "plotrenderitem.h"
#include "labelitem.h"
#include "sharedaxisboxitem.h"
#include "settings.h"
#include "sessionscripts.h"
#include "tabwidget.h"

using namespace Kst;

namespace {

MainWindow *window() { return kstApp->mainWindow(); }

const int Timeout = 10000;

// A raw protocol client.
class Client {
  public:
    explicit Client(const QString &path) {
      _socket.connectToServer(path);
      _connected = _socket.waitForConnected(Timeout);
    }
    bool connected() const { return _connected; }
    bool isOpen() {
      pump();
      return _socket.state() == QLocalSocket::ConnectedState;
    }

    void sendRaw(const QByteArray &bytes) {
      _socket.write(bytes);
      _socket.flush();
    }
    void send(const QJsonValue &message, const QList<QByteArray> &blobs = {}) {
      const QByteArray json = message.isArray() ? QJsonDocument(message.toArray()).toJson(QJsonDocument::Compact)
                                                : QJsonDocument(message.toObject()).toJson(QJsonDocument::Compact);
      sendRaw(Ipc::encodeFrame(json, blobs));
    }
    // A request whose frame carries blobs.
    QJsonObject callWithBlobs(const QString &method, const QJsonObject &params, const QList<QByteArray> &blobs) {
      const QJsonValue id(++_nextId);
      send(makeRequest(method, params, id), blobs);
      return waitFor(id).toObject();
    }
    // Sends a request whose frame carries blobs; returns its id.
    QJsonValue requestWithBlobs(const QString &method, const QJsonObject &params, const QList<QByteArray> &blobs) {
      const QJsonValue id(++_nextId);
      send(makeRequest(method, params, id), blobs);
      return id;
    }
    // The blobs of the message waitFor() returned last.
    QList<QByteArray> lastBlobs;
    // Sends a request; returns its id.
    QJsonValue request(const QString &method, const QJsonObject &params = QJsonObject(),
                       const QJsonValue &id = QJsonValue()) {
      const QJsonValue theId = id.isUndefined() || id.isNull() ? QJsonValue(++_nextId) : id;
      send(makeRequest(method, params, theId));
      return theId;
    }
    static QJsonObject makeRequest(const QString &method, const QJsonObject &params, const QJsonValue &id) {
      QJsonObject r;
      r.insert("jsonrpc", "2.0");
      r.insert("method", method);
      if (!id.isUndefined()) {
        r.insert("id", id);
      }
      if (!params.isEmpty()) {
        r.insert("params", params);
      }
      return r;
    }

    // Waits for the response with this id (or, for a batch, the array holding it).
    QJsonValue waitFor(const QJsonValue &id, int timeout = Timeout) {
      QJsonValue found(QJsonValue::Undefined);
      auto take = [&]() {
        pump();
        for (int i = 0; i < _inbox.size(); ++i) {
          if (matches(_inbox[i], id)) {
            found = _inbox.takeAt(i);
            lastBlobs = _inboxBlobs.takeAt(i);
            return true;
          }
        }
        return false;
      };
      if (!take()) {
        // A timeout is not an error here: found stays undefined, and callers check that.
        (void)QTest::qWaitFor(take, timeout);
      }
      return found;
    }
    // The response to a request that is expected not to arrive (yet).
    bool arrivesWithin(const QJsonValue &id, int ms) {
      return !waitFor(id, ms).isUndefined();
    }
    QJsonObject call(const QString &method, const QJsonObject &params = QJsonObject()) {
      return waitFor(request(method, params)).toObject();
    }
    QJsonObject hello() {
      QJsonObject p;
      p.insert("protocol_versions", QJsonArray{"1.0"});
      p.insert("client", "testipcserver");
      return call("hello", p);
    }
    // Events (messages without id) received so far.
    QList<QJsonObject> events() {
      pump();
      QList<QJsonObject> out;
      for (const QJsonValue &v : _inbox) {
        if (v.isObject() && !v.toObject().contains("id")) {
          out << v.toObject();
        }
      }
      return out;
    }
    // Waits for an event with this method, and removes it (and every
    // earlier event) from the inbox.
    QJsonObject takeEvent(const QString &method, int timeout = Timeout) {
      QJsonObject found;
      auto take = [&]() {
        pump();
        for (int i = 0; i < _inbox.size(); ++i) {
          const QJsonObject o = _inbox[i].toObject();
          if (_inbox[i].isObject() && !o.contains("id") && o.value("method").toString() == method) {
            found = o;
            _inbox.removeAt(i);
            _inboxBlobs.removeAt(i);
            return true;
          }
        }
        return false;
      };
      if (!take()) {
        (void)QTest::qWaitFor(take, timeout);
      }
      return found;
    }
    // Forgets the events received so far.
    void dropEvents() {
      pump();
      for (int i = _inbox.size() - 1; i >= 0; --i) {
        if (_inbox[i].isObject() && !_inbox[i].toObject().contains("id")) {
          _inbox.removeAt(i);
          _inboxBlobs.removeAt(i);
        }
      }
    }
    // A client that stops reading: at most this much is taken off the socket
    // until resumeReading(); the rest stays with kst.
    void stopReading() { _socket.setReadBufferSize(4096); }
    void resumeReading() {
      _socket.setReadBufferSize(0);
      _socket.waitForReadyRead(0);
    }
    bool waitForDisconnect(int timeout = Timeout) {
      return QTest::qWaitFor([this]() { return !isOpen(); }, timeout);
    }

  private:
    static bool matches(const QJsonValue &message, const QJsonValue &id) {
      if (message.isArray()) {
        for (const QJsonValue &v : message.toArray()) {
          if (v.toObject().value("id") == id) {
            return true;
          }
        }
        return false;
      }
      return message.toObject().contains("id") && message.toObject().value("id") == id;
    }
    void pump() {
      _buffer += _socket.readAll();
      while (_buffer.size() >= 8) {
        const quint32 length = qFromLittleEndian<quint32>(_buffer.constData());
        const quint32 jsonLength = qFromLittleEndian<quint32>(_buffer.constData() + 4);
        if (quint32(_buffer.size()) < 4 + length) {
          return;
        }
        const QByteArray json = _buffer.mid(8, jsonLength);
        QList<QByteArray> blobs;
        QString error;
        Ipc::decodeBlobs(_buffer.mid(8 + jsonLength, length - 4 - jsonLength), &blobs, &error);
        _buffer.remove(0, 4 + length);
        const QJsonDocument doc = QJsonDocument::fromJson(json);
        _inbox << (doc.isArray() ? QJsonValue(doc.array()) : QJsonValue(doc.object()));
        _inboxBlobs << blobs;
      }
    }

    QLocalSocket _socket;
    bool _connected = false;
    QByteArray _buffer;
    QList<QJsonValue> _inbox;
    QList<QList<QByteArray>> _inboxBlobs;
    int _nextId = 0;
};

QJsonObject obj(std::initializer_list<QPair<QString, QJsonValue>> members) {
  QJsonObject o;
  for (const auto &m : members) {
    o.insert(m.first, m.second);
  }
  return o;
}

int errorCode(const QJsonObject &response) {
  return response.value("error").toObject().value("code").toInt();
}
QString errorName(const QJsonObject &response) {
  return response.value("error").toObject().value("data").toObject().value("name").toString();
}
QJsonObject result(const QJsonObject &response) {
  return response.value("result").toObject();
}

// waitForFinished() is false for a process that has already finished, which it may have while
// the test waited for something else.
bool finishes(QProcess &process) {
  return process.state() == QProcess::NotRunning || process.waitForFinished(Timeout);
}

QByteArray u32(quint32 v) {
  QByteArray b(4, '\0');
  qToLittleEndian(v, b.data());
  return b;
}

QByteArray doubles(const QVector<double> &v) {
  return Ipc::encodeDoubles(v.constData(), v.size());
}

QJsonObject blobRef(int index, const QString &dtype, const QJsonArray &shape) {
  return obj({{"$blob", index}, {"dtype", dtype}, {"shape", shape}});
}

// The doubles of an f8 blob reference in a reply.
QVector<double> blobDoubles(const QJsonValue &ref, const QList<QByteArray> &blobs) {
  const QJsonObject r = ref.toObject();
  if (r.value("dtype").toString() != QLatin1String("f8")) {
    return QVector<double>();
  }
  return Ipc::decodeArray(blobs.value(r.value("$blob").toInt()), "f8");
}

}

// Section 13 helpers.
QString createObject(Client &c, const QString &type, const QJsonObject &props = QJsonObject()) {
  const QJsonObject r = c.call("object.create", obj({{"type", type}, {"props", props}}));
  if (!r.contains("result")) {
    qWarning() << "create" << type << "failed:" << r;
  }
  return result(r).value("handle").toString();
}
QJsonValue getProp(Client &c, const QString &handle, const QString &prop) {
  return result(c.call("object.get", obj({{"handle", handle}, {"props", QJsonArray{prop}}})))
      .value("props").toObject().value(prop);
}
QJsonObject setProps(Client &c, const QString &handle, const QJsonObject &props) {
  return c.call("object.set", obj({{"handle", handle}, {"props", props}}));
}
ViewItem *viewItem(const QString &handle) {
  return Ipc::Objects::find(window()->document()->objectStore(), handle).item.data();
}
// The plot an item is in, or null.
PlotItem *plotOf(ViewItem *v) {
  PlotRenderItem *r = dynamic_cast<PlotRenderItem *>(v->parentViewItem());
  return r ? r->plotItem() : nullptr;
}
// How many files have ASCII options in kst's settings.
int asciiFilesInSettings() {
  QSettings &cfg = Kst::createSettings("data");
  cfg.sync();
  int n = 0;
  for (const QString &key : cfg.allKeys()) {
    n += key.endsWith(QLatin1String("/Data Start")) ? 1 : 0;
  }
  return n;
}

class TestIpcServer : public QObject {
  Q_OBJECT

  QTemporaryDir _dir;
  QString _socket;
  QString _data;
  std::unique_ptr<Ipc::Server> _server;

  std::unique_ptr<Client> connectClient(bool hello = true) {
    auto c = std::make_unique<Client>(_socket);
    if (c->connected() && hello) {
      c->hello();
    }
    return c;
  }

private Q_SLOTS:
  void initTestCase() {
    QVERIFY(_dir.isValid());
    _socket = _dir.filePath("kst.sock");
    _data = _dir.filePath("data.dat");
    QFile f(_data);
    QVERIFY(f.open(QIODevice::WriteOnly));
    for (int i = 1; i <= 100; ++i) {
      f.write(QByteArray::number(i) + ' ' + QByteArray::number(i * i) + '\n');
    }
    f.close();

    // Starting the server registers each plugin type by probing one in a scratch store. That must
    // leave the session's short name indexes alone: kst starts the server after the command line
    // has made its curves and plots, and resetting the indexes gave the next curve a used name.
    Kst::_curvecnum = 7;
    Kst::max_curvenum = 6;
    Kst::_plotnum = 5;
    Kst::max_plotnum = 4;
    Kst::_datasourcenum = 3;
    Kst::max_datasourcenum = 2;

    Ipc::Server::Options options;
    options.socketPath = _socket;
    _server = std::make_unique<Ipc::Server>(options);
    QVERIFY(_server->start());
    QVERIFY(Ipc::Registry::self().type(QStringLiteral("boxcar_low_pass_filter")));   // probed
    QCOMPARE(Kst::_curvecnum, 7);
    QCOMPARE(Kst::max_curvenum, 6);
    QCOMPARE(Kst::_plotnum, 5);
    QCOMPARE(Kst::max_plotnum, 4);
    QCOMPARE(Kst::_datasourcenum, 3);
    QCOMPARE(Kst::max_datasourcenum, 2);
    QVERIFY(_server->isListening());
    QCOMPARE(qgetenv("KST_SESSION"), QFile::encodeName(_socket));
    QVERIFY(QFileInfo(_socket).exists());
  }

  void cleanupTestCase() {
    _server->shutdown();
    QVERIFY(!QFileInfo::exists(_socket));
    _server.reset();
  }

  void init() {
    window()->clearSession();
  }

  void cleanup() {
    while (QWidget *w = QApplication::activeModalWidget()) {
      w->close();
      QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }
  }

  // ---- Handshake

  void pingBeforeHello() {
    auto c = connectClient(false);
    QVERIFY(c->connected());
    const QJsonObject r = c->call("ping");
    QVERIFY(r.contains("result"));
    QVERIFY(result(r).value("gui").toObject().contains("heartbeat_age_ms"));
    QCOMPARE(result(r).value("queue").toObject().value("pending").toInt(), 0);
  }

  void helloRequired() {
    auto c = connectClient(false);
    const QJsonObject r = c->call("object.list");
    QCOMPARE(errorCode(r), 2);
    QCOMPARE(errorName(r), QStringLiteral("hello_required"));
  }

  void hello() {
    auto c = connectClient(false);
    const QJsonObject r = c->hello();
    const QJsonObject res = result(r);
    QCOMPARE(res.value("protocol_version").toString(), QStringLiteral("1.0"));
    QVERIFY(res.value("client_id").toInt() > 0);
    QCOMPARE(res.value("kst_version").toString(), QStringLiteral(KSTVERSION));
    QCOMPARE(res.value("session").toObject().value("private").toBool(), true);
    QCOMPARE(res.value("session").toObject().value("socket").toString(), _socket);
    QCOMPARE(res.value("limits").toObject().value("max_json_length").toDouble(), double(Ipc::MaxJsonLength));
    QVERIFY(result(c->call("session.info")).value("clients").toInt() >= 1);
  }

  void versionMismatch() {
    auto c = connectClient(false);
    const QJsonObject r = c->call("hello", obj({{"protocol_versions", QJsonArray{"0.7", "1.1", "2.0"}}}));
    QCOMPARE(errorName(r), QStringLiteral("version_mismatch"));
    QCOMPARE(errorCode(r), 1);
    const QJsonObject data = r.value("error").toObject().value("data").toObject();
    QCOMPARE(data.value("server_version").toString(), QStringLiteral("1.0"));
    // Still not past hello.
    QCOMPARE(errorName(c->call("object.list")), QStringLiteral("hello_required"));
  }

  // ---- Malformed input

  void parseError() {
    auto c = connectClient();
    c->sendRaw(Ipc::encodeFrame("{not json"));
    const QJsonObject r = c->waitFor(QJsonValue(QJsonValue::Null)).toObject();
    QCOMPARE(errorCode(r), -32700);
    QVERIFY(c->isOpen());   // a parse error does not end the connection
    QVERIFY(c->call("ping").contains("result"));
  }

  void invalidRequests_data() {
    QTest::addColumn<QByteArray>("json");
    QTest::newRow("not an object") << QByteArray("5");
    QTest::newRow("no jsonrpc") << QByteArray(R"({"id":1,"method":"ping"})");
    QTest::newRow("jsonrpc 1.0") << QByteArray(R"({"jsonrpc":"1.0","id":1,"method":"ping"})");
    QTest::newRow("method not a string") << QByteArray(R"({"jsonrpc":"2.0","id":1,"method":3})");
    QTest::newRow("positional params") << QByteArray(R"({"jsonrpc":"2.0","id":1,"method":"describe","params":[1]})");
    QTest::newRow("negative id") << QByteArray(R"({"jsonrpc":"2.0","id":-1,"method":"ping"})");
    QTest::newRow("fractional id") << QByteArray(R"({"jsonrpc":"2.0","id":1.5,"method":"ping"})");
    QTest::newRow("empty batch") << QByteArray("[]");
    QTest::newRow("ping in a batch") << QByteArray(R"([{"jsonrpc":"2.0","id":1,"method":"ping"}])");
  }
  void invalidRequests() {
    QFETCH(QByteArray, json);
    auto c = connectClient();
    c->sendRaw(Ipc::encodeFrame(json));
    QJsonValue v = c->waitFor(QJsonValue(1), 1000);
    if (v.isUndefined()) {
      v = c->waitFor(QJsonValue(QJsonValue::Null));
    }
    QCOMPARE(errorCode(v.toObject()), -32600);
    QVERIFY(c->isOpen());
  }

  void badFrameClosesConnection_data() {
    QTest::addColumn<QByteArray>("bytes");
    QTest::newRow("length below 4") << (u32(2) + u32(0));
    QTest::newRow("json_length beyond the frame") << (u32(6) + u32(9) + QByteArray("{}"));
    QTest::newRow("bad blob area") << (u32(8) + u32(2) + QByteArray("{}xx"));
    QTest::newRow("invalid UTF-8") << Ipc::encodeFrame("{\"a\":\"\xc3\x28\"}");
    QTest::newRow("frame over 1 GiB") << (u32(0xffffffffu) + u32(4));
  }
  void badFrameClosesConnection() {
    QFETCH(QByteArray, bytes);
    auto c = connectClient();
    c->sendRaw(bytes);
    QVERIFY(c->waitForDisconnect());
    // The server is still fine.
    auto other = connectClient();
    QVERIFY(other->call("ping").contains("result"));
  }

  void unknownMethod() {
    auto c = connectClient();
    const QJsonObject r = c->call("object.frobnicate");
    QCOMPARE(errorCode(r), -32601);
    QCOMPARE(errorName(r), QStringLiteral("unknown_method"));
  }

  void notificationsGetNoResponse() {
    auto c = connectClient();
    c->send(Client::makeRequest("object.create",
                                obj({{"type", "scalar"}, {"props", obj({{"value", 3}})}}),
                                QJsonValue(QJsonValue::Undefined)));
    // Requests run in order, so the notification has run when this is answered.
    const QJsonObject list = result(c->call("object.list", obj({{"type", "scalar"}})));
    QCOMPARE(list.value("objects").toArray().size(), 1);
    QVERIFY(!c->arrivesWithin(QJsonValue(QJsonValue::Null), 100));
  }

  // ---- Objects

  void createGetSet() {
    auto c = connectClient();
    QJsonObject r = c->call("object.create", obj({{"type", "data_source"}, {"props", obj({{"file", _data}})}}));
    const QString ds = result(r).value("handle").toString();
    QCOMPARE(ds, QStringLiteral("DS1"));
    // kst keeps one data source per file.
    r = c->call("object.create", obj({{"type", "data_source"}, {"props", obj({{"file", _data}})}}));
    QCOMPARE(result(r).value("handle").toString(), ds);
    QCOMPARE(result(r).value("existing").toBool(), true);

    r = c->call("object.create", obj({{"type", "data_vector"},
                                      {"props", obj({{"data_source", ds}, {"field", "Column 2"}})}}));
    const QString v = result(r).value("handle").toString();
    QVERIFY(v.startsWith('V'));
    QVERIFY(c->call("session.wait_for_data").contains("result"));
    r = c->call("object.get", obj({{"handle", v}, {"props", QJsonArray{"length", "max", "field"}}}));
    QCOMPARE(result(r).value("type").toString(), QStringLiteral("data_vector"));
    const QJsonObject props = result(r).value("props").toObject();
    QCOMPARE(props.size(), 3);
    QCOMPARE(props.value("length").toInt(), 100);
    QCOMPARE(props.value("max").toDouble(), 10000.0);

    r = c->call("object.set", obj({{"handle", v}, {"props", obj({{"num_frames", 10}, {"name", "squares"}})}}));
    QVERIFY(r.contains("result"));
    c->call("session.wait_for_data");
    r = c->call("object.get", obj({{"handle", v}, {"props", QJsonArray{"length", "name"}}}));
    QCOMPARE(result(r).value("props").toObject().value("length").toInt(), 10);
    QCOMPARE(result(r).value("props").toObject().value("name").toString(), QStringLiteral("squares"));
    QCOMPARE(result(c->call("object.list", obj({{"name", "squares"}}))).value("objects").toArray().size(), 1);
  }

  // Every property of one object of each creatable type can be read (no getter may crash on an
  // object in its default state, e.g. a curve without error bars).
  void everyPropertyReads() {
    auto c = connectClient();
    auto create = [&](const QString &type, const QJsonObject &props) {
      const QJsonObject r = c->call("object.create", obj({{"type", type}, {"props", props}}));
      return result(r).value("handle").toString();
    };
    const QString ds = create("data_source", obj({{"file", _data}}));
    const QString v = create("generated_vector", QJsonObject());
    const QStringList handles = {
      ds, v,
      create("data_vector", obj({{"data_source", ds}, {"field", "Column 1"}})),
      create("scalar", QJsonObject()),
      create("vector_scalar", obj({{"data_source", ds}, {"field", "Column 1"}})),
      create("string", QJsonObject()),
      create("data_string", obj({{"data_source", ds}, {"field", "File name"}})),
      create("equation", obj({{"equation", "x"}, {"x", v}})),
      create("histogram", obj({{"vector", v}})),
      create("spectrum", obj({{"vector", v}})),
      create("curve", obj({{"x", v}, {"y", v}})),
      create("plot", QJsonObject()),
      create("editable_vector", obj({{"values", QJsonArray{1, 2, 3}}})),
      create("editable_matrix", obj({{"values", QJsonArray{QJsonArray{1, 2}, QJsonArray{3, 4}}}})),
      create("spectrogram", obj({{"vector", v}})),
      create("gaussian_fit", obj({{"x", v}, {"y", v}})),
      create("flag_filter", obj({{"vector", v}, {"flag", v}})),
      create("generic_filter", obj({{"vector", v}, {"numerator", obj({{"value", "1"}})},
                                    {"denominator", obj({{"value", "1;1"}})}})),
    };
    QSet<QString> types;
    for (const QString &h : handles) {
      QVERIFY2(!h.isEmpty(), "create failed");
      const QJsonObject r = c->call("object.get", obj({{"handle", h}}));
      QVERIFY2(r.contains("result"), qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
      types << result(r).value("type").toString();
    }
    QCOMPARE(types.size(), handles.size());
  }

  void validationChangesNothing() {
    auto c = connectClient();
    const QString ds = result(c->call("object.create", obj({{"type", "data_source"},
                                                            {"props", obj({{"file", _data}})}}))).value("handle").toString();
    const int before = result(c->call("object.list")).value("objects").toArray().size();
    struct Case { QJsonObject params; QString error; };
    const QList<Case> cases = {
      {obj({{"type", "no_such_type"}}), "no_such_type"},
      {obj({{"type", "vector"}}), "no_such_type"},   // abstract
      {obj({{"type", "data_vector"}, {"props", obj({{"data_source", ds}})}}), "invalid_params"},   // field missing
      {obj({{"type", "data_vector"}, {"props", obj({{"data_source", ds}, {"field", "Column 1"}, {"bogus", 1}})}}),
       "invalid_params"},
      {obj({{"type", "data_vector"}, {"props", obj({{"data_source", ds}, {"field", "Column 1"}, {"start", "x"}})}}),
       "invalid_params"},
      {obj({{"type", "data_vector"}, {"props", obj({{"data_source", ds}, {"field", "Column 1"}, {"length", 3}})}}),
       "invalid_params"},   // read-only
      {obj({{"type", "data_vector"}, {"props", obj({{"data_source", "DS99"}, {"field", "Column 1"}})}}),
       "no_such_object"},
      {obj({{"type", "data_vector"}, {"props", obj({{"data_source", ds}, {"field", "nope"}})}}), "data_source_error"},
      {obj({{"type", "equation"}, {"props", obj({{"equation", "x^^^"}, {"x", "V99"}})}}), "no_such_object"},
    };
    for (const Case &cs : cases) {
      const QJsonObject r = c->call("object.create", cs.params);
      QVERIFY2(errorName(r) == cs.error,
               qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
    }
    QCOMPARE(result(c->call("object.list")).value("objects").toArray().size(), before);
  }

  void equationThatDoesNotParse() {
    auto c = connectClient();
    const QString x = result(c->call("object.create", obj({{"type", "generated_vector"},
                                                           {"props", obj({{"from", 0}, {"to", 1}})}}))).value("handle").toString();
    const int before = result(c->call("object.list")).value("objects").toArray().size();
    const QJsonObject r = c->call("object.create", obj({{"type", "equation"},
                                                        {"props", obj({{"equation", "sin(("}, {"x", x}})}}));
    QCOMPARE(errorName(r), QStringLiteral("operation_failed"));
    // A failed create leaves nothing behind.
    QCOMPARE(result(c->call("object.list")).value("objects").toArray().size(), before);
  }

  void floatsAndColors() {
    auto c = connectClient();
    const QString x = result(c->call("object.create", obj({{"type", "scalar"},
                                                           {"props", obj({{"value", "nan"}})}}))).value("handle").toString();
    QCOMPARE(result(c->call("object.get", obj({{"handle", x}}))).value("props").toObject().value("value").toString(),
             QStringLiteral("nan"));
    const QString v = result(c->call("object.create", obj({{"type", "generated_vector"}}))).value("handle").toString();
    const QJsonObject r = c->call("object.create", obj({{"type", "curve"},
                                                        {"props", obj({{"x", v}, {"y", v}, {"color", "red"}})}}));
    const QString curve = result(r).value("handle").toString();
    QCOMPARE(result(c->call("object.get", obj({{"handle", curve}, {"props", QJsonArray{"color"}}})))
               .value("props").toObject().value("color").toString(),
             QStringLiteral("#ff0000"));
    QCOMPARE(errorName(c->call("object.set", obj({{"handle", curve}, {"props", obj({{"color", "chartreusey"}})}}))),
             QStringLiteral("invalid_params"));
  }

  void plotsAndMethods() {
    auto c = connectClient();
    const QString v = result(c->call("object.create", obj({{"type", "generated_vector"}}))).value("handle").toString();
    const QString curve = result(c->call("object.create", obj({{"type", "curve"},
                                                               {"props", obj({{"x", v}, {"y", v}})}}))).value("handle").toString();
    const QString plot = result(c->call("object.create", obj({{"type", "plot"},
                                                              {"props", obj({{"title", "T"}})}}))).value("handle").toString();
    QVERIFY(plot.startsWith('P'));
    QJsonObject r = c->call("object.call", obj({{"handle", plot}, {"method", "add"}, {"args", obj({{"object", curve}})}}));
    QVERIFY(r.contains("result"));
    QCOMPARE(result(c->call("object.get", obj({{"handle", plot}, {"props", QJsonArray{"relations", "title"}}})))
               .value("props").toObject().value("relations").toArray(),
             QJsonArray{curve});
    r = c->call("object.call", obj({{"handle", plot}, {"method", "explode"}}));
    QCOMPARE(errorName(r), QStringLiteral("unknown_method"));
    r = c->call("object.call", obj({{"handle", plot}, {"method", "add"}, {"args", obj({{"object", v}})}}));
    QCOMPARE(errorName(r), QStringLiteral("no_such_object"));   // a vector is not a relation
    QCOMPARE(result(c->call("object.list", obj({{"type", "view_item"}, {"tab", 0}}))).value("objects").toArray().size(), 1);

    // Explicit placement: pos is the centre, both as fractions of the tab.
    r = c->call("object.create", obj({{"type", "plot"}, {"props", obj({{"pos", QJsonArray{0.25, 0.25}},
                                                                         {"size", QJsonArray{0.5, 0.5}}})}}));
    const QJsonObject placed = result(c->call("object.get", obj({{"handle", result(r).value("handle")}})))
                                 .value("props").toObject();
    QCOMPARE(placed.value("size").toArray().at(0).toDouble(), 0.5);
    QVERIFY(qAbs(placed.value("pos").toArray().at(0).toDouble() - 0.25) < 0.01);
  }

  void deleteInUse() {
    auto c = connectClient();
    const QString v = result(c->call("object.create", obj({{"type", "generated_vector"}}))).value("handle").toString();
    const QString curve = result(c->call("object.create", obj({{"type", "curve"},
                                                               {"props", obj({{"x", v}, {"y", v}})}}))).value("handle").toString();
    QJsonObject r = c->call("object.delete", obj({{"handle", v}}));
    QCOMPARE(errorName(r), QStringLiteral("in_use"));
    QCOMPARE(r.value("error").toObject().value("data").toObject().value("used_by").toArray(), QJsonArray{curve});
    r = c->call("object.delete", obj({{"handle", v}, {"cascade", true}}));
    QJsonArray deleted = result(r).value("deleted").toArray();
    QVERIFY(deleted.contains(v));
    QVERIFY(deleted.contains(curve));
    QCOMPARE(errorName(c->call("object.get", obj({{"handle", curve}}))), QStringLiteral("no_such_object"));
  }

  // ---- Arrays and blobs (phase 2)

  void editableVector() {
    auto c = connectClient();
    QJsonObject r = c->callWithBlobs("object.create",
      obj({{"type", "editable_vector"}, {"props", obj({{"values", blobRef(0, "f8", {4})}})}}),
      {doubles({1.5, -2, 3, 4})});
    QVERIFY2(r.contains("result"), qPrintable(QJsonDocument(r).toJson()));
    const QString v = result(r).value("handle").toString();
    QCOMPARE(result(r).value("type").toString(), QStringLiteral("editable_vector"));

    // Bulk: not in a plain get, only when named.
    r = c->call("object.get", obj({{"handle", v}}));
    QVERIFY(!result(r).value("props").toObject().contains("values"));
    QCOMPARE(result(r).value("props").toObject().value("length").toInt(), 4);
    r = c->call("object.get", obj({{"handle", v}, {"props", QJsonArray{"values", "max"}}}));
    QJsonObject props = result(r).value("props").toObject();
    QCOMPARE(props.value("max").toDouble(), 4.0);
    QCOMPARE(props.value("values").toObject().value("shape").toArray(), QJsonArray{4});
    QCOMPARE(blobDoubles(props.value("values"), c->lastBlobs), (QVector<double>{1.5, -2, 3, 4}));

    // Replace with another dtype and length.
    QByteArray u2(6, '\0');
    qToLittleEndian<quint16>(10, u2.data());
    qToLittleEndian<quint16>(65535, u2.data() + 2);
    qToLittleEndian<quint16>(7, u2.data() + 4);
    r = c->callWithBlobs("object.set", obj({{"handle", v}, {"props", obj({{"values", blobRef(0, "u2", {3})}})}}),
                         {u2});
    QVERIFY2(r.contains("result"), qPrintable(QJsonDocument(r).toJson()));
    r = c->call("object.get", obj({{"handle", v}, {"props", QJsonArray{"values"}}}));
    QCOMPARE(blobDoubles(result(r).value("props").toObject().value("values"), c->lastBlobs),
             (QVector<double>{10, 65535, 7}));

    // Plain JSON, with a non-finite value.
    r = c->call("object.set", obj({{"handle", v}, {"props", obj({{"values", QJsonArray{1, "nan", 3}}})}}));
    QVERIFY(r.contains("result"));
    r = c->call("object.get", obj({{"handle", v}, {"props", QJsonArray{"values"}}}));
    const QVector<double> back = blobDoubles(result(r).value("props").toObject().value("values"), c->lastBlobs);
    QCOMPARE(back.size(), 3);
    QVERIFY(std::isnan(back[1]));
  }

  // ---- Plugins (section 8.2)

  // Creates editable vectors x and y = a gaussian on an offset; returns their handles.
  QPair<QString, QString> gaussianData(Client &c) {
    QVector<double> x, y;
    for (int i = 0; i <= 200; ++i) {
      const double xi = -5 + 0.05 * i;
      x << xi;
      y << 3 * std::exp(-0.5 * (xi - 0.7) * (xi - 0.7) / (1.2 * 1.2)) + 0.5;
    }
    auto make = [&](const QVector<double> &v) {
      const QJsonObject r = c.callWithBlobs("object.create",
        obj({{"type", "editable_vector"}, {"props", obj({{"values", blobRef(0, "f8", {v.size()})}})}}), {doubles(v)});
      return result(r).value("handle").toString();
    };
    return {make(x), make(y)};
  }

  void pluginTypesInDescribe() {
    auto c = connectClient();
    const QJsonObject types = result(c->call("describe")).value("types").toObject();
    QVERIFY(Ipc::uncuratedPluginNames().isEmpty());
    for (const QString &t : types.keys()) {
      QVERIFY2(!t.startsWith("plugin_"), qPrintable(t + " has no curated name"));
    }
    const QJsonObject g = types.value("gaussian_fit").toObject();
    QCOMPARE(g.value("plugin").toString(), QStringLiteral("Gaussian Fit"));
    QCOMPARE(g.value("inherits").toString(), QStringLiteral("fit"));
    QCOMPARE(g.value("handle_prefix").toString(), QStringLiteral("U"));
    const QJsonObject props = g.value("properties").toObject();
    QCOMPARE(props.value("x").toObject().value("kst_name").toString(), QStringLiteral("X Vector"));
    QCOMPARE(props.value("x").toObject().value("required").toBool(), true);
    const QJsonObject offset = props.value("offset").toObject();
    QCOMPARE(offset.value("type").toObject().value("or_value").toBool(), true);
    QCOMPARE(offset.value("default").toDouble(), 0.0);
    QVERIFY(!offset.contains("required"));
    QCOMPARE(props.value("force_offset").toObject().value("type").toObject().value("kind").toString(),
             QStringLiteral("bool"));
    QCOMPARE(props.value("reduced_chi2").toObject().value("access").toString(), QStringLiteral("ro"));
    QCOMPARE(types.value("fit").toObject().value("abstract").toBool(), true);
    QCOMPARE(types.value("low_pass_filter").toObject().value("inherits").toString(), QStringLiteral("filter"));
    QCOMPARE(types.value("cross_spectrum").toObject().value("inherits").toString(), QStringLiteral("plugin"));
    QCOMPARE(types.value("spectrogram").toObject().value("handle_prefix").toString(), QStringLiteral("G"));
    // Read-only properties have no default.
    QVERIFY(!types.value("object").toObject().value("properties").toObject().value("handle").toObject().contains("default"));
  }

  void gaussianFit() {
    auto c = connectClient();
    const auto [x, y] = gaussianData(*c);
    QJsonObject r = c->call("object.create", obj({{"type", "gaussian_fit"}, {"props", obj({{"x", x}, {"y", y}})}}));
    QVERIFY2(r.contains("result"), qPrintable(QJsonDocument(r).toJson()));
    const QString fit = result(r).value("handle").toString();
    QCOMPARE(fit, QStringLiteral("U1"));   // probing the plugins cost no handles
    QCOMPARE(result(r).value("type").toString(), QStringLiteral("gaussian_fit"));
    QVERIFY(c->call("session.wait_for_data").contains("result"));

    QJsonObject props = result(c->call("object.get", obj({{"handle", fit}}))).value("props").toObject();
    QCOMPARE(props.value("plugin").toString(), QStringLiteral("Gaussian Fit"));
    QCOMPARE(props.value("error").toString(), QString());
    QCOMPARE(props.value("x").toString(), x);
    QCOMPARE(props.value("parameter_names").toArray(), (QJsonArray{"A", "\\sigma", "x_o", "C"}));
    QCOMPARE(props.value("inputs").toObject().value("Y Vector").toString(), y);
    const QJsonObject outputs = props.value("outputs").toObject();
    QCOMPARE(outputs.value("Fit").toString(), props.value("fit").toString());
    QVERIFY(outputs.contains("x_o"));

    r = c->call("object.get", obj({{"handle", props.value("parameters").toString()}, {"props", QJsonArray{"values"}}}));
    const QVector<double> p = blobDoubles(result(r).value("props").toObject().value("values"), c->lastBlobs);
    QCOMPARE(p.size(), 4);
    QVERIFY(std::fabs(p[0] - 3) < 1e-3 && std::fabs(p[1] - 1.2) < 1e-3 && std::fabs(p[2] - 0.7) < 1e-3
            && std::fabs(p[3] - 0.5) < 1e-3);
    r = c->call("object.get", obj({{"handle", outputs.value("x_o").toString()}, {"props", QJsonArray{"value"}}}));
    QVERIFY(std::fabs(result(r).value("props").toObject().value("value").toDouble() - 0.7) < 1e-3);
    r = c->call("object.get", obj({{"handle", props.value("fit").toString()}, {"props", QJsonArray{"length"}}}));
    QCOMPARE(result(r).value("props").toObject().value("length").toInt(), 201);

    // Outputs work like any vector: a curve of the fit.
    r = c->call("object.create", obj({{"type", "curve"}, {"props", obj({{"x", x}, {"y", props.value("fit")}})}}));
    QVERIFY(r.contains("result"));

    // A setting, and its round trip through the plugin's own properties.
    QVERIFY(c->call("object.set", obj({{"handle", fit}, {"props", obj({{"force_offset", true}, {"offset", 0.5}})}}))
              .contains("result"));
    props = result(c->call("object.get", obj({{"handle", fit}, {"props", QJsonArray{"force_offset"}}})))
              .value("props").toObject();
    QCOMPARE(props.value("force_offset").toBool(), true);

    // Fit outputs cannot be deleted on their own; the curve uses one.
    r = c->call("object.delete", obj({{"handle", fit}}));
    QCOMPARE(errorName(r), QStringLiteral("in_use"));
    r = c->call("object.delete", obj({{"handle", fit}, {"cascade", true}}));
    QVERIFY(r.contains("result"));
    QCOMPARE(result(c->call("object.list", obj({{"type", "plugin"}}))).value("objects").toArray().size(), 0);
  }

  void pluginLiteralInputs() {
    auto c = connectClient();
    const auto [x, y] = gaussianData(*c);
    auto scalars = [&]() { return result(c->call("object.list", obj({{"type", "scalar"}}))).value("objects").toArray().size(); };
    const int before = scalars();
    QJsonObject r = c->call("object.create", obj({{"type", "polynomial_fit"},
                                                  {"props", obj({{"x", x}, {"y", y}, {"order", 3}})}}));
    const QString fit = result(r).value("handle").toString();
    c->call("session.wait_for_data");
    auto get = [&](const QString &h, const QString &p) {
      return result(c->call("object.get", obj({{"handle", h}, {"props", QJsonArray{p}}}))).value("props").toObject().value(p);
    };
    const QString order = get(fit, "order").toString();
    QVERIFY(order.startsWith('X'));
    QCOMPARE(get(order, "value").toDouble(), 3.0);
    QCOMPARE(get(fit, "parameter_names").toArray().size(), 4);
    // A new value changes the same scalar.
    c->call("object.set", obj({{"handle", fit}, {"props", obj({{"order", obj({{"value", 5}})}})}}));
    c->call("session.wait_for_data");
    QCOMPARE(get(fit, "order").toString(), order);
    QCOMPARE(get(order, "value").toDouble(), 5.0);
    QCOMPARE(get(fit, "parameter_names").toArray().size(), 6);
    // A scalar by handle replaces it, and the hidden one goes.
    const QString mine = result(c->call("object.create", obj({{"type", "scalar"}, {"props", obj({{"value", 1}})}})))
                           .value("handle").toString();
    r = c->call("object.set", obj({{"handle", fit}, {"props", obj({{"order", mine}})}}));
    QVERIFY2(r.contains("result"), qPrintable(QJsonDocument(r).toJson()));
    QCOMPARE(get(fit, "order").toString(), mine);
    QCOMPARE(errorName(c->call("object.get", obj({{"handle", order}}))), QStringLiteral("no_such_object"));
    // Giving a number now makes a new hidden scalar; the script's own one is untouched.
    c->call("object.set", obj({{"handle", fit}, {"props", obj({{"order", 2}})}}));
    QVERIFY(get(fit, "order").toString() != mine);
    QCOMPARE(get(mine, "value").toDouble(), 1.0);
    // Deleting the fit takes its hidden scalar with it.
    r = c->call("object.delete", obj({{"handle", fit}}));
    QVERIFY(r.contains("result"));
    QCOMPARE(scalars(), before + 1);   // + mine

    // Bad values.
    r = c->call("object.create", obj({{"type", "polynomial_fit"}, {"props", obj({{"x", x}, {"y", y}, {"order", "two"}})}}));
    QCOMPARE(errorName(r), QStringLiteral("no_such_object"));
    r = c->call("object.create", obj({{"type", "polynomial_fit"}, {"props", obj({{"x", x}, {"y", y}, {"order", true}})}}));
    QCOMPARE(errorName(r), QStringLiteral("invalid_params"));
    r = c->call("object.create", obj({{"type", "polynomial_fit"}, {"props", obj({{"x", x}})}}));
    QCOMPARE(errorName(r), QStringLiteral("invalid_params"));

    // Strings.
    r = c->call("object.create", obj({{"type", "generic_filter"},
      {"props", obj({{"vector", y}, {"numerator", obj({{"value", "1"}})}, {"denominator", obj({{"value", "1;0.1"}})}})}}));
    QVERIFY2(r.contains("result"), qPrintable(QJsonDocument(r).toJson()));
    const QString num = get(result(r).value("handle").toString(), "numerator").toString();
    QCOMPARE(get(num, "value").toString(), QStringLiteral("1"));
  }

  void filtersAndErrors() {
    auto c = connectClient();
    const auto [x, y] = gaussianData(*c);
    QJsonObject r = c->call("object.create", obj({{"type", "low_pass_filter"}, {"props", obj({{"vector", y}})}}));
    const QString lp = result(r).value("handle").toString();
    c->call("session.wait_for_data");
    QJsonObject props = result(c->call("object.get", obj({{"handle", lp}}))).value("props").toObject();
    QCOMPARE(props.value("vector").toString(), y);   // the abstract filter's input
    QVERIFY(props.value("output").toString().startsWith('V'));
    r = c->call("object.get", obj({{"handle", props.value("cutoff").toString()}, {"props", QJsonArray{"value"}}}));
    QCOMPARE(result(r).value("props").toObject().value("value").toDouble(), 0.1);   // the dialog's default

    // A flag filter's settings.
    r = c->call("object.create", obj({{"type", "flag_filter"},
                                      {"props", obj({{"vector", y}, {"flag", x}, {"mask", 0xf0}, {"valid_is_zero", false}})}}));
    const QString ff = result(r).value("handle").toString();
    props = result(c->call("object.get", obj({{"handle", ff}, {"props", QJsonArray{"mask", "valid_is_zero"}}})))
              .value("props").toObject();
    QCOMPARE(props.value("mask").toInt(), 0xf0);
    QCOMPARE(props.value("valid_is_zero").toBool(), false);

    // An error from the computation is reported, not thrown at create.
    const QString shortX = result(c->call("object.create", obj({{"type", "editable_vector"},
                                                                {"props", obj({{"values", QJsonArray{1, 2, 3}}})}})))
                             .value("handle").toString();
    r = c->call("object.create", obj({{"type", "knee_frequency_fit"},
      {"props", obj({{"x", shortX}, {"y", y}, {"max_red_noise_frequency", 1}, {"min_white_noise_frequency", 2},
                     {"white_noise_c", 1}})}}));
    QVERIFY(r.contains("result"));
    c->call("session.wait_for_data");
    r = c->call("object.get", obj({{"handle", result(r).value("handle").toString()}, {"props", QJsonArray{"error"}}}));
    QVERIFY(!result(r).value("props").toObject().value("error").toString().isEmpty());
  }

  void spectrogram() {
    auto c = connectClient();
    QVector<double> v;
    for (int i = 0; i < 4096; ++i) {
      v << std::sin(0.3 * i);
    }
    QJsonObject r = c->callWithBlobs("object.create",
      obj({{"type", "editable_vector"}, {"props", obj({{"values", blobRef(0, "f8", {v.size()})}})}}), {doubles(v)});
    const QString vec = result(r).value("handle").toString();
    r = c->call("object.create", obj({{"type", "spectrogram"},
                                      {"props", obj({{"vector", vec}, {"window_size", 512}, {"fft_length_exponent", 8}})}}));
    QVERIFY2(r.contains("result"), qPrintable(QJsonDocument(r).toJson()));
    const QString g = result(r).value("handle").toString();
    QVERIFY(g.startsWith('G'));
    c->call("session.wait_for_data");
    const QJsonObject props = result(c->call("object.get", obj({{"handle", g}}))).value("props").toObject();
    QCOMPARE(props.value("window_size").toInt(), 512);
    r = c->call("object.get", obj({{"handle", props.value("matrix").toString()}, {"props", QJsonArray{"width", "height"}}}));
    QVERIFY(result(r).value("props").toObject().value("width").toInt() >= 7);   // one column per window
    QVERIFY(result(r).value("props").toObject().value("height").toInt() > 1);
    r = c->call("object.create", obj({{"type", "image"}, {"props", obj({{"matrix", props.value("matrix")}})}}));
    QVERIFY(r.contains("result"));
  }

  void pluginsSurviveSaveAndOpen() {
    auto c = connectClient();
    const auto [x, y] = gaussianData(*c);
    QJsonObject r = c->call("object.create", obj({{"type", "gaussian_fit"},
                                                  {"props", obj({{"x", x}, {"y", y}, {"force_offset", true}, {"offset", 0.5}})}}));
    const QString fit = result(r).value("handle").toString();
    r = c->call("object.create", obj({{"type", "moving_average"},
                                      {"props", obj({{"vector", y}, {"samples", 7}, {"weighted", true}})}}));
    const QString ma = result(r).value("handle").toString();
    const QString file = _dir.filePath("plugins.kst");
    QVERIFY(c->call("session.save", obj({{"file", file}})).contains("result"));
    QVERIFY(c->call("session.open", obj({{"file", file}})).contains("result"));
    c->call("session.wait_for_data");
    // Loading made a config widget per plugin; one left behind keeps a pointer to
    // this session's store, and is called on with it after the store is gone.
    for (QWidget *w : QApplication::topLevelWidgets()) {
      QVERIFY2(!w->inherits("Kst::DataObjectConfigWidget"), w->metaObject()->className());
    }
    r = c->call("object.get", obj({{"handle", fit}, {"props", QJsonArray{"type", "force_offset", "offset", "error"}}}));
    QCOMPARE(result(r).value("type").toString(), QStringLiteral("gaussian_fit"));
    QCOMPARE(result(r).value("props").toObject().value("force_offset").toBool(), true);
    const QString offset = result(r).value("props").toObject().value("offset").toString();
    r = c->call("object.get", obj({{"handle", offset}, {"props", QJsonArray{"value"}}}));
    QCOMPARE(result(r).value("props").toObject().value("value").toDouble(), 0.5);
    r = c->call("object.get", obj({{"handle", ma}, {"props", QJsonArray{"type", "weighted"}}}));
    QCOMPARE(result(r).value("type").toString(), QStringLiteral("moving_average"));
    QCOMPARE(result(r).value("props").toObject().value("weighted").toBool(), true);
  }

  void blobErrors_data() {
    QTest::addColumn<QJsonValue>("values");
    QTest::addColumn<int>("blobs");
    QTest::addColumn<QString>("message");
    QTest::newRow("wrong nbytes") << QJsonValue(blobRef(0, "f8", {3})) << 1 << "needs 24 bytes";
    QTest::newRow("unknown dtype") << QJsonValue(blobRef(0, ">f8", {2})) << 1 << "unknown dtype";
    QTest::newRow("wrong ndim") << QJsonValue(blobRef(0, "f8", {1, 2})) << 1 << "must be 1-D, got shape (1, 2)";
    QTest::newRow("missing blob") << QJsonValue(blobRef(1, "f8", {2})) << 1 << "blob 0 is referred to 0 times";
    QTest::newRow("unreferenced blob") << QJsonValue(QJsonArray{1, 2}) << 1 << "referred to 0 times";
    QTest::newRow("no blobs at all") << QJsonValue(blobRef(0, "f8", {2})) << 0 << "the frame has 0 blob(s)";
    QTest::newRow("empty") << QJsonValue(QJsonArray()) << 0 << "at least one element";
    QTest::newRow("ragged json") << QJsonValue(QJsonArray{QJsonArray{1}}) << 0 << "must be 1-D";
  }
  void blobErrors() {
    QFETCH(QJsonValue, values);
    QFETCH(int, blobs);
    QFETCH(QString, message);
    auto c = connectClient();
    QList<QByteArray> b;
    for (int i = 0; i < blobs; ++i) {
      b << doubles({1, 2});
    }
    const QJsonObject r = c->callWithBlobs(
      "object.create", obj({{"type", "editable_vector"}, {"props", obj({{"values", values}})}}), b);
    QCOMPARE(errorName(r), QStringLiteral("invalid_params"));
    const QString m = r.value("error").toObject().value("message").toString();
    QVERIFY2(m.contains(message), qPrintable(m));
    QVERIFY(c->isOpen());
    QCOMPARE(window()->document()->objectStore()->getObjects<EditableVector>().size(), 0);
  }

  void blobOnIoThreadMethod() {
    // ping is answered on the I/O thread; a blob sent with it is never referred to.
    auto c = connectClient();
    const QJsonObject r = c->callWithBlobs("ping", QJsonObject(), {doubles({1})});
    QCOMPARE(errorName(r), QStringLiteral("invalid_params"));
    QVERIFY(c->isOpen());
  }

  void blobReferencedTwiceInBatch() {
    auto c = connectClient();
    QJsonArray batch;
    for (int id : {1, 2}) {
      batch.append(Client::makeRequest("object.create",
        obj({{"type", "editable_vector"}, {"props", obj({{"values", blobRef(0, "f8", {2})}})}}), id));
    }
    c->send(batch, {doubles({1, 2})});
    const QJsonArray responses = c->waitFor(1).toArray();
    QCOMPARE(responses.size(), 2);
    for (const QJsonValue &r : responses) {
      QCOMPARE(errorName(r.toObject()), QStringLiteral("invalid_params"));
    }
    // Two blobs, one each: fine.
    batch[1] = Client::makeRequest("object.create",
      obj({{"type", "editable_vector"}, {"props", obj({{"values", blobRef(1, "i4", {1})}})}}), 2);
    c->send(batch, {doubles({1, 2}), QByteArray("\x05\0\0\0", 4)});
    for (const QJsonValue &r : c->waitFor(1).toArray()) {
      QVERIFY(r.toObject().contains("result"));
    }
  }

  void dataVectorValues() {
    auto c = connectClient();
    QJsonObject r = c->call("object.create", obj({{"type", "data_source"}, {"props", obj({{"file", _data}})}}));
    const QString ds = result(r).value("handle").toString();
    r = c->call("object.create", obj({{"type", "data_vector"},
                                      {"props", obj({{"data_source", ds}, {"field", "Column 2"}})}}));
    const QString v = result(r).value("handle").toString();
    c->call("session.wait_for_data");
    r = c->call("object.get", obj({{"handle", v}, {"props", QJsonArray{"values"}}}));
    const QVector<double> values = blobDoubles(result(r).value("props").toObject().value("values"), c->lastBlobs);
    QCOMPARE(values.size(), 100);
    QCOMPARE(values.first(), 1.0);
    QCOMPARE(values.last(), 10000.0);
  }

  void editableMatrixAndImage() {
    auto c = connectClient();
    // 2 rows (y) by 3 columns (x).
    QJsonObject r = c->call("object.create", obj({{"type", "editable_matrix"}, {"props", obj({
      {"values", QJsonArray{QJsonArray{1, 2, 3}, QJsonArray{4, 5, 6}}}, {"x_min", -1}, {"y_step", 0.5}})}}));
    QVERIFY2(r.contains("result"), qPrintable(QJsonDocument(r).toJson()));
    const QString m = result(r).value("handle").toString();
    r = c->call("object.get", obj({{"handle", m}, {"props", QJsonArray{"values", "width", "height", "x_min",
                                                                         "y_min", "x_step", "y_step"}}}));
    QJsonObject props = result(r).value("props").toObject();
    QCOMPARE(props.value("width").toInt(), 3);
    QCOMPARE(props.value("height").toInt(), 2);
    QCOMPARE(props.value("x_min").toDouble(), -1.0);
    QCOMPARE(props.value("y_step").toDouble(), 0.5);
    QCOMPARE(props.value("values").toObject().value("shape").toArray(), (QJsonArray{2, 3}));
    QCOMPARE(blobDoubles(props.value("values"), c->lastBlobs), (QVector<double>{1, 2, 3, 4, 5, 6}));
    // kst's own view: x index 2, y index 0 is 3.
    MatrixPtr km = kst_cast<Matrix>(window()->document()->objectStore()->retrieveObject(m));
    QVERIFY(km);
    QCOMPARE(km->valueRaw(2, 0), 3.0);
    QCOMPARE(km->valueRaw(0, 1), 4.0);

    r = c->call("object.create", obj({{"type", "image"}, {"props", obj({{"matrix", m}, {"palette", "spectrum"}})}}));
    QVERIFY2(r.contains("result"), qPrintable(QJsonDocument(r).toJson()));
    const QString im = result(r).value("handle").toString();
    QVERIFY(im.startsWith('I'));
    r = c->call("object.create", obj({{"type", "plot"}}));
    const QString p = result(r).value("handle").toString();
    QVERIFY(c->call("object.call", obj({{"handle", p}, {"method", "add"}, {"args", obj({{"object", im}})}}))
              .contains("result"));
    r = c->call("object.get", obj({{"handle", im}}));
    props = result(r).value("props").toObject();
    QCOMPARE(props.value("palette").toString(), QStringLiteral("spectrum"));
    QCOMPARE(props.value("z_auto").toBool(), true);
    QCOMPARE(props.value("has_color_map").toBool(), true);
    QCOMPARE(props.value("has_contours").toBool(), false);

    // z_range turns z_auto off; both in one set keeps the order.
    c->call("object.set", obj({{"handle", im}, {"props", obj({{"z_range", QJsonArray{0, 10}}})}}));
    props = result(c->call("object.get", obj({{"handle", im}}))).value("props").toObject();
    QCOMPARE(props.value("z_auto").toBool(), false);
    QCOMPARE(props.value("z_range").toArray(), (QJsonArray{0, 10}));
    c->call("object.set", obj({{"handle", im}, {"props", obj({{"has_contours", true}, {"num_contours", 4}})}}));
    props = result(c->call("object.get", obj({{"handle", im}}))).value("props").toObject();
    QCOMPARE(props.value("has_contours").toBool(), true);
    QCOMPARE(props.value("num_contours").toInt(), 4);
    QCOMPARE(props.value("has_color_map").toBool(), true);
    r = c->call("object.set", obj({{"handle", im}, {"props", obj({{"has_contours", false}, {"has_color_map", false}})}}));
    QCOMPARE(errorName(r), QStringLiteral("invalid_params"));
    // Contours only, in one request whose first prop alone would mean neither.
    r = c->call("object.set", obj({{"handle", im}, {"props", obj({{"has_color_map", false}, {"has_contours", true}})}}));
    QVERIFY2(r.contains("result"), qPrintable(QJsonDocument(r).toJson()));
    props = result(c->call("object.get", obj({{"handle", im}}))).value("props").toObject();
    QCOMPARE(props.value("has_color_map").toBool(), false);
    QCOMPARE(props.value("has_contours").toBool(), true);
    c->call("object.set", obj({{"handle", im}, {"props", obj({{"has_color_map", true}})}}));
    r = c->call("object.call", obj({{"handle", im}, {"method", "z_range_spike_insensitive"}}));
    QVERIFY2(r.contains("result"), qPrintable(QJsonDocument(r).toJson()));

    // Replacing the matrix (bigger) keeps the image on it, and a fixed plot range stays.
    c->call("object.set", obj({{"handle", p}, {"props", obj({{"x_range", QJsonArray{0, 1}}})}}));
    r = c->call("object.set", obj({{"handle", m}, {"props", obj({{"values", QJsonArray{
      QJsonArray{1, 2, 3, 4}, QJsonArray{5, 6, 7, 8}, QJsonArray{9, 10, 11, 12}}}})}}));
    QVERIFY2(r.contains("result"), qPrintable(QJsonDocument(r).toJson()));
    c->call("session.wait_for_data");
    props = result(c->call("object.get", obj({{"handle", m}}))).value("props").toObject();
    QCOMPARE(props.value("width").toInt(), 4);
    QCOMPARE(props.value("height").toInt(), 3);
    QCOMPARE(props.value("x_min").toDouble(), -1.0);   // geometry kept
    QCOMPARE(result(c->call("object.get", obj({{"handle", im}}))).value("props").toObject().value("matrix").toString(), m);
    QCOMPARE(result(c->call("object.get", obj({{"handle", p}}))).value("props").toObject().value("x_range").toArray(),
             (QJsonArray{0, 1}));
  }

  // ---- Export (phase 2)

  void exportToBytesAndFiles() {
    auto c = connectClient();
    QJsonObject r = c->call("object.create", obj({{"type", "generated_vector"}}));
    const QString v = result(r).value("handle").toString();
    r = c->call("object.create", obj({{"type", "curve"}, {"props", obj({{"x", v}, {"y", v}})}}));
    const QString curve = result(r).value("handle").toString();
    r = c->call("object.create", obj({{"type", "plot"}}));
    const QString p = result(r).value("handle").toString();
    c->call("object.call", obj({{"handle", p}, {"method", "add"}, {"args", obj({{"object", curve}})}}));
    c->call("session.add_tab", obj({{"name", "Second"}}));
    c->call("session.wait_for_data");

    QVERIFY(result(c->call("session.info")).value("export_formats").toArray().contains("pdf"));

    // Bytes, default format png, current tab.
    r = c->call("session.export", obj({{"size", QJsonArray{200, 100}}, {"tabs", QJsonArray{0}}}));
    QVERIFY2(r.contains("result"), qPrintable(QJsonDocument(r).toJson()));
    QCOMPARE(result(r).value("format").toString(), QStringLiteral("png"));
    QJsonArray data = result(r).value("data").toArray();
    QCOMPARE(data.size(), 1);
    QByteArray png = c->lastBlobs.value(data[0].toObject().value("$blob").toInt());
    QCOMPARE(data[0].toObject().value("dtype").toString(), QStringLiteral("u1"));
    QCOMPARE(data[0].toObject().value("shape").toArray(), QJsonArray{png.size()});
    QVERIFY(png.startsWith("\x89PNG"));
    QImage image = QImage::fromData(png);
    QCOMPARE(image.size(), QSize(200, 100));

    // Height from the aspect ratio of one plot.
    r = c->call("session.export", obj({{"item", p}, {"size", QJsonArray{300, 0}}}));
    QVERIFY2(r.contains("result"), qPrintable(QJsonDocument(r).toJson()));
    image = QImage::fromData(c->lastBlobs.value(0));
    QCOMPARE(image.width(), 300);
    QVERIFY(image.height() > 0);

    r = c->call("session.export", obj({{"format", "svg"}, {"tabs", QJsonArray{0}}, {"size", QJsonArray{200, 100}}}));
    QVERIFY(c->lastBlobs.value(0).contains("<svg"));
    r = c->call("session.export", obj({{"format", "pdf"}, {"tabs", QJsonArray{0, 1}}, {"size", QJsonArray{200, 100}}}));
    QCOMPARE(result(r).value("data").toArray().size(), 1);
    QVERIFY(c->lastBlobs.value(0).startsWith("%PDF"));
    QCOMPARE(c->lastBlobs.value(0).count("/Type /Page\n") + c->lastBlobs.value(0).count("/Type /Page\r")
               + c->lastBlobs.value(0).count("/Type /Page "), qsizetype(2));

    // Files: one per tab for png, named after the tabs.
    const QString base = _dir.filePath("out.png");
    r = c->call("session.export", obj({{"file", base}, {"tabs", QJsonArray{0, 1}}, {"size", QJsonArray{64, 48}}}));
    QVERIFY2(r.contains("result"), qPrintable(QJsonDocument(r).toJson()));
    const QJsonArray files = result(r).value("files").toArray();
    QCOMPARE(files.size(), 2);
    QVERIFY(files[1].toString().endsWith("out_Second.png"));
    for (const QJsonValue &f : files) {
      QCOMPARE(QImage(f.toString()).size(), QSize(64, 48));
    }
    const QString pdf = _dir.filePath("all.pdf");
    r = c->call("session.export", obj({{"file", pdf}, {"tabs", QJsonArray{0, 1}}}));
    QCOMPARE(result(r).value("files").toArray(), QJsonArray{pdf});
    QVERIFY(QFileInfo(pdf).size() > 0);

    // Errors.
    QCOMPARE(errorName(c->call("session.export", obj({{"format", "doc"}}))), QStringLiteral("invalid_params"));
    QCOMPARE(errorName(c->call("session.export", obj({{"tabs", QJsonArray{7}}}))), QStringLiteral("invalid_params"));
    QCOMPARE(errorName(c->call("session.export", obj({{"size", QJsonArray{0, 0}}}))), QStringLiteral("invalid_params"));
    QCOMPARE(errorName(c->call("session.export", obj({{"item", p}, {"tabs", QJsonArray{0}}}))),
             QStringLiteral("invalid_params"));
    QCOMPARE(errorName(c->call("session.export", obj({{"file", "/nonexistent/dir/x.png"}}))),
             QStringLiteral("operation_failed"));
    QCOMPARE(errorName(c->call("session.export", obj({{"file", _dir.filePath("nosuffix")}}))),
             QStringLiteral("invalid_params"));
  }

  // ---- Batches

  void batchWithRefs() {
    auto c = connectClient();
    QJsonArray batch;
    batch << Client::makeRequest("object.create", obj({{"type", "generated_vector"},
                                                       {"props", obj({{"from", 0}, {"to", 1}, {"num_samples", 11}})}}), "x");
    batch << Client::makeRequest("object.create", obj({{"type", "equation"},
                                                       {"props", obj({{"x", obj({{"$ref", "x"}})}, {"equation", "x^2"}})}}), "e");
    batch << Client::makeRequest("object.get", obj({{"handle", obj({{"$ref", "e"}})}, {"props", QJsonArray{"x"}}}), "g");
    c->send(batch);
    const QJsonArray responses = c->waitFor("x").toArray();
    QCOMPARE(responses.size(), 3);
    const QString x = result(responses[0].toObject()).value("handle").toString();
    QCOMPARE(result(responses[2].toObject()).value("props").toObject().value("x").toString(), x);
  }

  void batchDependencyFailed() {
    auto c = connectClient();
    QJsonArray batch;
    batch << Client::makeRequest("object.create", obj({{"type", "no_such_type"}}), 1);
    batch << Client::makeRequest("object.create", obj({{"type", "curve"},
                                                       {"props", obj({{"x", obj({{"$ref", 1}})}, {"y", obj({{"$ref", 1}})}})}}), 2);
    batch << Client::makeRequest("object.get", obj({{"handle", obj({{"$ref", 7}})}}), 3);
    c->send(batch);
    const QJsonArray responses = c->waitFor(1).toArray();
    QCOMPARE(responses.size(), 3);
    QCOMPARE(errorName(responses[0].toObject()), QStringLiteral("no_such_type"));
    QCOMPARE(errorName(responses[1].toObject()), QStringLiteral("dependency_failed"));
    QCOMPARE(errorName(responses[2].toObject()), QStringLiteral("invalid_params"));
  }

  void batchBeforeHello() {
    auto c = connectClient(false);
    c->send(QJsonArray{Client::makeRequest("object.list", QJsonObject(), 1)});
    QCOMPARE(errorName(c->waitFor(QJsonValue(QJsonValue::Null)).toObject()), QStringLiteral("hello_required"));
  }

  // ---- Session

  void sessionCalls() {
    auto c = connectClient();
    QJsonObject r = c->call("session.add_tab", obj({{"name", "R&D"}}));
    const int index = result(r).value("index").toInt();
    QJsonObject tabs = result(c->call("session.tabs"));
    QCOMPARE(tabs.value("current").toInt(), index);
    QCOMPARE(tabs.value("tabs").toArray().at(index).toObject().value("name").toString(), QStringLiteral("R&D"));
    c->call("session.rename_tab", obj({{"index", index}, {"name", "Q&A"}}));
    tabs = result(c->call("session.tabs"));
    QCOMPARE(tabs.value("tabs").toArray().at(index).toObject().value("name").toString(), QStringLiteral("Q&A"));
    QCOMPARE(errorName(c->call("session.remove_tab", obj({{"index", 99}}))), QStringLiteral("invalid_params"));
    c->call("session.remove_tab", obj({{"index", index}}));
    QCOMPARE(result(c->call("session.tabs")).value("tabs").toArray().size(), index);

    r = c->call("session.set", obj({{"props", obj({{"name", "ipc test"}, {"paused", true}})}}));
    QVERIFY(r.contains("result"));
    QJsonObject props = result(c->call("session.get")).value("props").toObject();
    QCOMPARE(props.value("name").toString(), QStringLiteral("ipc test"));
    QCOMPARE(props.value("paused").toBool(), true);
    c->call("session.set", obj({{"props", obj({{"paused", false}})}}));
    QCOMPARE(errorName(c->call("session.set", obj({{"props", obj({{"bogus", 1}})}}))), QStringLiteral("invalid_params"));

    // Save without a file name fails; with one it works, and open reads it back.
    QCOMPARE(errorName(c->call("session.save")), QStringLiteral("invalid_params"));
    c->call("object.create", obj({{"type", "scalar"}, {"props", obj({{"value", 42}, {"name", "answer"}})}}));
    const QString file = _dir.filePath("session.kst");
    r = c->call("session.save", obj({{"file", file}}));
    QCOMPARE(result(r).value("file").toString(), file);
    QVERIFY(!window()->document()->isChanged());
    c->call("session.clear");
    QCOMPARE(result(c->call("object.list", obj({{"name", "answer"}}))).value("objects").toArray().size(), 0);
    QVERIFY(c->call("session.open", obj({{"file", file}})).contains("result"));
    QCOMPARE(result(c->call("object.list", obj({{"name", "answer"}}))).value("objects").toArray().size(), 1);
    QCOMPARE(result(c->call("session.info")).value("file").toString(), file);
    QCOMPARE(errorName(c->call("session.open", obj({{"file", _dir.filePath("missing.kst")}}))),
             QStringLiteral("operation_failed"));
  }

  void describe() {
    auto c = connectClient();
    const QJsonObject d = result(c->call("describe"));
    QCOMPARE(d.value("protocol_version").toString(), QStringLiteral("1.0"));
    const QJsonObject types = d.value("types").toObject();
    for (const char *t : {"object", "data_source", "vector", "data_vector", "generated_vector", "scalar",
                          "data_scalar", "vector_scalar", "string", "data_string", "matrix", "data_matrix",
                          "data_object", "equation", "histogram", "spectrum", "relation", "curve",
                          "view_item", "plot", "session"}) {
      QVERIFY2(types.contains(t), t);
    }
    const QJsonObject dv = types.value("data_vector").toObject();
    QCOMPARE(dv.value("inherits").toString(), QStringLiteral("vector"));
    QCOMPARE(dv.value("abstract").toBool(), false);
    QVERIFY(dv.value("properties").toObject().contains("handle"));   // inherited ones are listed
    QCOMPARE(dv.value("properties").toObject().value("field").toObject().value("required").toBool(), true);
    const QJsonArray order = dv.value("property_order").toArray();
    QCOMPARE(order.size(), dv.value("properties").toObject().size());
    QCOMPARE(order.first().toString(), QStringLiteral("handle"));
    QVERIFY(types.value("data_source").toObject().value("properties").toObject()
              .value("file").toObject().value("create_only").toBool());
    QCOMPARE(d.value("methods").toObject().value("object.get").toObject().value("writes").toBool(), false);
    QCOMPARE(d.value("errors").toObject().value("in_use").toInt(), 7);
    QCOMPARE(result(c->call("describe", obj({{"types", QJsonArray{"curve"}}}))).value("types").toObject().keys(),
             QStringList{"curve"});
  }

  // ---- Notifications (section 10.1)

  void notifications() {
    auto c = connectClient();
    auto quiet = connectClient();   // watches nothing: gets nothing
    QJsonObject r = c->call("session.watch", obj({{"data", true}}));
    QVERIFY(r.contains("result"));
    const qint64 generation = qint64(result(r).value("generation").toDouble());
    QVERIFY(result(r).contains("serial"));

    // Created by another client: one data.changed, nothing for the view.
    auto other = connectClient();
    other->call("object.create", obj({{"type", "generated_vector"}}));
    QJsonObject e = c->takeEvent("data.changed");
    QVERIFY(!e.isEmpty());
    QCOMPARE(qint64(e.value("params").toObject().value("generation").toDouble()), generation);
    QVERIFY(c->takeEvent("ui.changed", 300).isEmpty());

    // The view: a plot's shown range changes.
    c->call("session.watch", obj({{"ui", true}}));
    const QString plot = result(other->call("object.create", obj({{"type", "plot"}}))).value("handle").toString();
    QVERIFY(!c->takeEvent("ui.changed").isEmpty());
    c->dropEvents();
    other->call("object.set", obj({{"handle", plot}, {"props", obj({{"x_range", QJsonArray{2, 3}}})}}));
    QVERIFY(!c->takeEvent("ui.changed").isEmpty());
    // Nothing changes: nothing is sent.
    c->dropEvents();
    QVERIFY(c->takeEvent("ui.changed", 400).isEmpty());
    QVERIFY(c->takeEvent("data.changed", 100).isEmpty());

    // The view changed outside any request (the GUI): seen by the 100 ms check.
    PlotItem *p = nullptr;
    for (PlotItem *each : PlotItemManager::self()->plotsForView(window()->tabWidget()->currentView())) {
      p = each;
    }
    QVERIFY(p);
    p->setPos(p->pos() + QPointF(5, 5));
    QVERIFY(!c->takeEvent("ui.changed").isEmpty());

    // A new session: a new generation.
    c->dropEvents();
    other->call("session.clear");
    e = c->takeEvent("data.changed");
    QCOMPARE(qint64(e.value("params").toObject().value("generation").toDouble()), generation + 1);
    QCOMPARE(qint64(result(c->call("session.watch")).value("generation").toDouble()), generation + 1);

    // Off again.
    c->call("session.watch", obj({{"data", false}, {"ui", false}}));
    c->dropEvents();
    other->call("object.create", obj({{"type", "generated_vector"}}));
    QVERIFY(c->takeEvent("data.changed", 400).isEmpty());
    QVERIFY(quiet->events().isEmpty());
  }

  void readByFrame() {
    auto c = connectClient();
    const QString ds = result(c->call("object.create", obj({{"type", "data_source"},
                                                            {"props", obj({{"file", _data}})}}))).value("handle").toString();
    const QString v = result(c->call("object.create", obj({{"type", "data_vector"},
                                      {"props", obj({{"data_source", ds}, {"field", "Column 2"}})}}))).value("handle").toString();
    c->call("session.wait_for_data");
    QJsonObject p = result(c->call("object.get", obj({{"handle", v}, {"props", QJsonArray{"frame_start", "frame_end"}}})))
                      .value("props").toObject();
    QCOMPARE(p.value("frame_start").toInt(), 0);
    QCOMPARE(p.value("frame_end").toInt(), 100);

    auto read = [&](const QJsonObject &args) {
      const QJsonObject r = c->call("object.call", obj({{"handle", v}, {"method", "read"}, {"args", args}}));
      return std::make_pair(result(r).value("value").toObject(), c->lastBlobs);
    };
    auto [r, blobs] = read(obj({{"from_frame", 95}}));
    QCOMPARE(r.value("from_frame").toInt(), 95);
    QCOMPARE(r.value("to_frame").toInt(), 100);
    QCOMPARE(blobDoubles(r.value("values"), blobs), (QVector<double>{96 * 96, 97 * 97, 98 * 98, 99 * 99, 100 * 100}));
    std::tie(r, blobs) = read(obj({{"from_frame", 100}}));
    QCOMPARE(blobDoubles(r.value("values"), blobs).size(), 0);
    std::tie(r, blobs) = read(obj({{"from_frame", 10}, {"to_frame", 12}}));
    QCOMPARE(blobDoubles(r.value("values"), blobs), (QVector<double>{11 * 11, 12 * 12}));

    // A sliding window: data before it is gone, and from_frame says so.
    c->call("object.set", obj({{"handle", v}, {"props", obj({{"count_from_end", true}, {"num_frames", 10}})}}));
    c->call("session.wait_for_data");
    std::tie(r, blobs) = read(obj({{"from_frame", 50}}));
    QCOMPARE(r.value("from_frame").toInt(), 90);
    QCOMPARE(blobDoubles(r.value("values"), blobs).size(), 10);
    std::tie(r, blobs) = read(QJsonObject());
    QCOMPARE(r.value("from_frame").toInt(), 90);

    // Skipping: one sample per 'skip' frames.
    c->call("object.set", obj({{"handle", v}, {"props", obj({{"count_from_end", false}, {"num_frames", -1},
                                                              {"skip", 10}})}}));
    c->call("session.wait_for_data");
    std::tie(r, blobs) = read(obj({{"from_frame", 50}}));
    QCOMPARE(blobDoubles(r.value("values"), blobs).size(), 5);
  }

  void plotRangeAsShown() {
    // Section 10.3: x_range / y_range read what the plot shows, also when kst autoscales.
    auto c = connectClient();
    const QString ds = result(c->call("object.create", obj({{"type", "data_source"},
                                                            {"props", obj({{"file", _data}})}}))).value("handle").toString();
    auto vec = [&](const char *field) {
      return result(c->call("object.create", obj({{"type", "data_vector"},
                                                  {"props", obj({{"data_source", ds}, {"field", field}})}})))
               .value("handle").toString();
    };
    const QString x = vec("Column 1"), y = vec("Column 2");
    const QString curve = result(c->call("object.create", obj({{"type", "curve"}, {"props", obj({{"x", x}, {"y", y}})}})))
                            .value("handle").toString();
    const QString plot = result(c->call("object.create", obj({{"type", "plot"}, {"props", obj({{"x_zoom_mode", "auto"},
                                                                                               {"y_zoom_mode", "auto"}})}})))
                           .value("handle").toString();
    c->call("object.call", obj({{"handle", plot}, {"method", "add"}, {"args", obj({{"object", curve}})}}));
    c->call("session.wait_for_data");
    auto range = [&](const char *prop) {
      const QJsonArray a = result(c->call("object.get", obj({{"handle", plot}, {"props", QJsonArray{prop}}})))
                             .value("props").toObject().value(prop).toArray();
      return std::make_pair(a.at(0).toDouble(), a.at(1).toDouble());
    };
    QCOMPARE(range("x_range"), std::make_pair(1.0, 100.0));
    QCOMPARE(range("y_range"), std::make_pair(1.0, 10000.0));
    // The data changes; the plot follows, and so does what a client reads.
    c->call("object.set", obj({{"handle", x}, {"props", obj({{"count_from_end", true}, {"num_frames", 10}})}}));
    c->call("object.set", obj({{"handle", y}, {"props", obj({{"count_from_end", true}, {"num_frames", 10}})}}));
    c->call("session.wait_for_data");
    QCOMPARE(range("x_range"), std::make_pair(91.0, 100.0));
    QCOMPARE(range("y_range"), std::make_pair(91.0 * 91.0, 10000.0));
  }

  // ---- Temporary objects and replace (section 10.4)

  // A script's temporary objects leave the session unmodified, and a data
  // source read only by them is not saved (section 10.4).
  void temporaryObjectsLeaveSessionUnchanged() {
    Document *doc = window()->document();
    auto c = connectClient();
    auto handle = [](const QJsonObject &r) { return result(r).value("handle").toString(); };
    const QString ds = handle(c->call("object.create", obj({{"type", "data_source"}, {"props", obj({{"file", _data}})}})));
    QVERIFY(doc->isChanged());
    doc->setChanged(false);

    const QString v = handle(c->call("object.create", obj({{"type", "data_vector"}, {"temporary", true},
                                                           {"props", obj({{"data_source", ds}, {"field", "Column 2"}})}})));
    QVERIFY(!v.isEmpty());
    QVERIFY(!doc->isChanged());
    QVERIFY(c->call("object.set", obj({{"handle", v}, {"props", obj({{"name", "helper"}})}})).contains("result"));
    QVERIFY(!doc->isChanged());

    const QString file = _dir.filePath("temporary-source.kst");
    QVERIFY(c->call("session.save", obj({{"file", file}})).contains("result"));
    QFile f(file);
    QVERIFY(f.open(QIODevice::ReadOnly));
    const QByteArray saved = f.readAll();
    QVERIFY(!saved.contains("helper"));
    QVERIFY2(!saved.contains(QFileInfo(_data).fileName().toUtf8()), saved.constData());

    QVERIFY(c->call("object.delete", obj({{"handle", v}})).contains("result"));
    QVERIFY(!doc->isChanged());

    // Anything else does mark it.
    c->call("object.create", obj({{"type", "scalar"}}));
    QVERIFY(doc->isChanged());
  }

  // A client that does not read: its notifications wait, merged into one of
  // each kind, while more than 64 KiB is unread (section 10.1).
  // ---- IPC data sources (section 11)

  // The values of a vector, read by a client.
  QVector<double> vectorValues(Client *c, const QString &handle) {
    const QJsonObject r = c->call("object.get", obj({{"handle", handle}, {"props", QJsonArray{"values"}}}));
    return blobDoubles(result(r).value("props").toObject().value("values"), c->lastBlobs);
  }

  QJsonObject sourceProps(Client *c, const QString &handle) {
    return result(c->call("object.get", obj({{"handle", handle}}))).value("props").toObject();
  }

  static bool sameValues(const QVector<double> &a, const QVector<double> &b) {
    if (a.size() != b.size()) {
      return false;
    }
    for (int i = 0; i < a.size(); ++i) {
      if (!(a[i] == b[i] || (std::isnan(a[i]) && std::isnan(b[i])))) {
        return false;
      }
    }
    return true;
  }

  void streamOpenAppendRead() {
    auto p = connectClient();
    auto r = connectClient();
    const QJsonArray fields{
      obj({{"name", "t"}, {"quantity", "Time"}, {"units", "s"}}),
      obj({{"name", "x"}, {"spf", 2}, {"dtype", "i2"}}),
      obj({{"name", "img"}, {"matrix", true}, {"dtype", "u1"}, {"x_step", 0.5}, {"units", "counts"}})};
    // open and the first appends without waiting: the appends wait behind the open.
    const QJsonValue openId = p->request("stream.open", obj({{"name", "s1"}, {"fields", fields},
                                                            {"scalars", obj({{"gain", 2.5}})},
                                                            {"strings", obj({{"site", "lab"}})}}));
    QVector<qint16> x{1, 2, 3, 4};
    const QByteArray xb(reinterpret_cast<const char *>(x.constData()), int(x.size() * 2));
    const QByteArray img("\x01\x02\x03\x04\x05\x06\x07\x08\x09\x0a\x0b\x0c", 12);   // 2 frames of 2x3
    const QJsonValue a1 = p->requestWithBlobs("stream.append",
      obj({{"name", "s1"}, {"frames", 2},
           {"data", obj({{"t", blobRef(0, "f8", {2})}, {"x", blobRef(1, "i2", {4})},
                         {"img", blobRef(2, "u1", {2, 2, 3})}})}}),
      {doubles({0.5, 1.5}), xb, img});
    // Plain JSON too; matrices as a list of 2-d arrays of different sizes.
    const QJsonValue a2 = p->request("stream.append",
      obj({{"name", "s1"}, {"frames", 1},
           {"data", obj({{"t", QJsonArray{2.5}}, {"x", QJsonArray{5, 6}}, {"img", QJsonArray{QJsonArray{QJsonArray{9}}}}})}}));
    const QJsonObject opened = result(p->waitFor(openId).toObject());
    QCOMPARE(opened.value("run").toInt(), 1);
    const QString ds = opened.value("data_source").toString();
    QVERIFY(!ds.isEmpty());
    QCOMPARE(opened.value("buffer").toObject().value("frames"), QJsonValue(QJsonValue::Null));   // matrices: unknown
    QCOMPARE(result(p->waitFor(a1).toObject()).value("frame_count").toInt(), 2);
    QCOMPARE(result(p->waitFor(a2).toObject()).value("frame_count").toInt(), 3);

    QVERIFY(r->call("session.wait_for_data").contains("result"));
    QJsonObject props = sourceProps(r.get(), ds);
    QCOMPARE(props.value("type").toString(), QStringLiteral("ipc_source"));
    QCOMPARE(props.value("file").toString(), QStringLiteral("IPC:s1"));
    QCOMPARE(props.value("frame_count").toInt(), 3);
    QCOMPARE(props.value("producer").toBool(), true);
    QCOMPARE(props.value("initialized").toBool(), true);
    QCOMPARE(props.value("fields").toArray(), (QJsonArray{"INDEX", "t", "x"}));
    QCOMPARE(props.value("matrices").toArray(), QJsonArray{"img"});
    QCOMPARE(props.value("scalars").toArray(), QJsonArray{"gain"});
    QCOMPARE(props.value("strings").toArray(), QJsonArray{"site"});

    auto make = [&](const QString &type, const QJsonObject &p2) {
      return result(r->call("object.create", obj({{"type", type}, {"props", p2}}))).value("handle").toString();
    };
    const QString t = make("data_vector", obj({{"data_source", ds}, {"field", "t"}}));
    const QString xv = make("data_vector", obj({{"data_source", ds}, {"field", "x"}}));
    const QString index = make("data_vector", obj({{"data_source", ds}, {"field", "INDEX"}}));
    const QString m = make("data_matrix", obj({{"data_source", ds}, {"field", "img"}, {"frame", 1}}));
    const QString gain = make("data_scalar", obj({{"data_source", ds}, {"field", "gain"}}));
    QVERIFY(!m.isEmpty() && !gain.isEmpty());
    QVERIFY(r->call("session.wait_for_data").contains("result"));
    QCOMPARE(vectorValues(r.get(), t), (QVector<double>{0.5, 1.5, 2.5}));
    QCOMPARE(vectorValues(r.get(), xv), (QVector<double>{1, 2, 3, 4, 5}));   // last frame: first sample (kst's rule)
    QCOMPARE(vectorValues(r.get(), index), (QVector<double>{0, 1, 2}));
    const QJsonObject mp = result(r->call("object.get", obj({{"handle", m}, {"props", QJsonArray{"values", "width", "height", "x_step"}}})))
                             .value("props").toObject();
    QCOMPARE(mp.value("width").toInt(), 3);
    QCOMPARE(mp.value("height").toInt(), 2);
    QCOMPARE(mp.value("x_step").toDouble(), 0.5);
    QCOMPARE(blobDoubles(mp.value("values"), r->lastBlobs), (QVector<double>{7, 8, 9, 10, 11, 12}));
    QCOMPARE(result(r->call("object.get", obj({{"handle", gain}, {"props", QJsonArray{"value"}}})))
               .value("props").toObject().value("value").toDouble(), 2.5);
    // Quantity and units reach the vector's label.
    const QJsonObject lp = result(r->call("object.get", obj({{"handle", t}}))).value("props").toObject();
    Q_UNUSED(lp)
    DataVectorPtr tv = kst_cast<DataVector>(window()->document()->objectStore()->retrieveObject(t));
    QVERIFY(tv);
    QCOMPARE(tv->labelInfo().units, QStringLiteral("s"));
    QCOMPARE(tv->labelInfo().quantity, QStringLiteral("Time"));
  }

  void streamBufferDropsOldest() {
    auto p = connectClient();
    const QString ds = result(p->call("stream.open", obj({{"name", "s2"}, {"fields", QJsonArray{"a"}},
                                                         {"buffer", obj({{"frames", 4}})}})))
                         .value("data_source").toString();
    QVector<double> v;
    for (int i = 0; i < 10; ++i) {
      v << i * 10;
    }
    QCOMPARE(result(p->callWithBlobs("stream.append", obj({{"name", "s2"}, {"frames", 10},
                                                           {"data", obj({{"a", blobRef(0, "f8", {10})}})}}),
                                     {doubles(v)})).value("frame_count").toInt(), 10);
    const QString all = result(p->call("object.create", obj({{"type", "data_vector"},
                                 {"props", obj({{"data_source", ds}, {"field", "a"}})}}))).value("handle").toString();
    const QString last = result(p->call("object.create", obj({{"type", "data_vector"},
                                  {"props", obj({{"data_source", ds}, {"field", "a"}, {"count_from_end", true}, {"num_frames", 3}})}})))
                           .value("handle").toString();
    QVERIFY(p->call("session.wait_for_data").contains("result"));
    const double nan = std::numeric_limits<double>::quiet_NaN();
    QVERIFY(sameValues(vectorValues(p.get(), all), {nan, nan, nan, nan, nan, nan, 60, 70, 80, 90}));
    QCOMPARE(vectorValues(p.get(), last), (QVector<double>{70, 80, 90}));
    const QJsonObject props = sourceProps(p.get(), ds);
    QCOMPARE(props.value("first_frame").toInt(), 6);
    QCOMPARE(props.value("buffer_used").toInt(), 32);
    QCOMPARE(props.value("buffer").toObject().value("frames").toInt(), 4);
    // A buffer in bytes keeps what fits.
    QVERIFY(p->call("stream.open", obj({{"name", "s2"}, {"fields", QJsonArray{"a"}}, {"buffer", obj({{"bytes", 24}})}}))
              .contains("result"));
    QVERIFY(p->callWithBlobs("stream.append", obj({{"name", "s2"}, {"frames", 10}, {"data", obj({{"a", blobRef(0, "f8", {10})}})}}),
                             {doubles(v)}).contains("result"));
    QVERIFY(p->call("session.wait_for_data").contains("result"));
    QCOMPARE(sourceProps(p.get(), ds).value("first_frame").toInt(), 7);
    QCOMPARE(vectorValues(p.get(), last), (QVector<double>{70, 80, 90}));
  }

  void streamErrors() {
    auto p = connectClient();
    auto other = connectClient();
    auto code = [](const QJsonObject &resp) { return errorName(resp); };
    QCOMPARE(code(p->call("stream.append", obj({{"name", "nope"}, {"frames", 1}, {"data", obj({{"a", QJsonArray{1}}})}}))),
             QStringLiteral("invalid_params"));
    QCOMPARE(code(p->call("stream.open", obj({{"name", "bad name"}, {"fields", QJsonArray{"a"}}}))), QStringLiteral("invalid_params"));
    QCOMPARE(code(p->call("stream.open", obj({{"name", "e"}, {"fields", QJsonArray{"INDEX"}}}))), QStringLiteral("invalid_params"));
    QCOMPARE(code(p->call("stream.open", obj({{"name", "e"}, {"fields", QJsonArray{"a", "a"}}}))), QStringLiteral("invalid_params"));
    QCOMPARE(code(p->call("stream.open", obj({{"name", "e"}, {"fields", QJsonArray{}}}))), QStringLiteral("invalid_params"));
    QCOMPARE(code(p->call("stream.open", obj({{"name", "e"}, {"fields", QJsonArray{obj({{"name", "a"}, {"dtype", "f2"}})}}}))),
             QStringLiteral("invalid_params"));
    QCOMPARE(code(p->call("stream.open", obj({{"name", "e"}, {"fields", QJsonArray{"a"}}, {"buffer", obj({{"frames", 0}})}}))),
             QStringLiteral("invalid_params"));
    QVERIFY(p->call("stream.open", obj({{"name", "e"}, {"fields", QJsonArray{"a", obj({{"name", "b"}, {"spf", 2}, {"dtype", "u2"}})}}}))
              .contains("result"));
    // Another connection: not the producer, and cannot open it.
    QCOMPARE(code(other->call("stream.append", obj({{"name", "e"}, {"frames", 1}, {"data", obj({{"a", QJsonArray{1}}, {"b", QJsonArray{1, 2}}})}}))),
             QStringLiteral("invalid_params"));
    const QJsonObject inUse = other->call("stream.open", obj({{"name", "e"}, {"fields", QJsonArray{"a"}}}));
    QCOMPARE(code(inUse), QStringLiteral("in_use"));
    QVERIFY(other->call("stream.open", obj({{"name", "e2"}, {"fields", QJsonArray{"a"}}})).contains("result"));
    // Bad appends: missing field, unknown field, wrong count, wrong dtype, unused blob.
    auto append = [&](const QJsonObject &data, int frames = 1, const QList<QByteArray> &blobs = {}) {
      return code(p->callWithBlobs("stream.append", obj({{"name", "e"}, {"frames", frames}, {"data", data}}), blobs));
    };
    QCOMPARE(append(obj({{"a", QJsonArray{1}}})), QStringLiteral("invalid_params"));
    QCOMPARE(append(obj({{"a", QJsonArray{1}}, {"b", QJsonArray{1, 2}}, {"c", QJsonArray{1}}})), QStringLiteral("invalid_params"));
    QCOMPARE(append(obj({{"a", QJsonArray{1}}, {"b", QJsonArray{1}}})), QStringLiteral("invalid_params"));
    QCOMPARE(append(obj({{"a", QJsonArray{1}}, {"b", QJsonArray{1, -1}}})), QStringLiteral("invalid_params"));   // not a u2
    QCOMPARE(append(obj({{"a", blobRef(0, "f4", {1})}, {"b", QJsonArray{1, 2}}}), 1, {QByteArray(4, 0)}),
             QStringLiteral("invalid_params"));
    QCOMPARE(append(obj({{"a", QJsonArray{1}}, {"b", QJsonArray{1, 2}}}), 1, {QByteArray(8, 0)}), QStringLiteral("invalid_params"));
    QCOMPARE(append(obj({{"a", QJsonArray{1}}, {"b", QJsonArray{1, 2}}}), 0), QStringLiteral("invalid_params"));
    // Nothing was appended by the failures.
    QCOMPARE(result(p->call("stream.append", obj({{"name", "e"}, {"frames", 1}, {"data", obj({{"a", QJsonArray{1}}, {"b", QJsonArray{1, 2}}})}})))
               .value("frame_count").toInt(), 1);
  }

  void streamLifetime() {
    auto r = connectClient();
    auto names = [&]() {
      QStringList l;
      for (const QJsonValue &v : result(r->call("stream.list")).value("streams").toArray()) {
        l << v.toObject().value("name").toString();
      }
      return l;
    };
    auto settle = [&]() {
      for (int i = 0; i < 3; ++i) {
        QTest::qWait(20);
        QVERIFY(r->call("session.wait_for_data").contains("result"));
      }
    };
    QString ds;
    {
      auto p = connectClient();
      ds = result(p->call("stream.open", obj({{"name", "life"}, {"fields", QJsonArray{"a"}}}))).value("data_source").toString();
      QVERIFY(p->call("stream.append", obj({{"name", "life"}, {"frames", 3}, {"data", obj({{"a", QJsonArray{1, 2, 3}}})}}))
                .contains("result"));
      // Deleting the data source while the producer is connected leaves the source alone.
      QVERIFY(r->call("object.delete", obj({{"handle", ds}})).contains("result"));
      settle();
      QVERIFY(names().contains("life"));
      // A new data source sees what is buffered.
      ds = result(r->call("object.create", obj({{"type", "data_source"}, {"props", obj({{"file", "IPC:life"}})}})))
             .value("handle").toString();
      QVERIFY(r->call("session.wait_for_data").contains("result"));
      QCOMPARE(sourceProps(r.get(), ds).value("frame_count").toInt(), 3);
      // So does session.clear.
      QVERIFY(r->call("session.clear").contains("result"));
      settle();
      QVERIFY(names().contains("life"));
      ds = result(r->call("object.create", obj({{"type", "data_source"}, {"props", obj({{"file", "IPC:life"}})}})))
             .value("handle").toString();
      QVERIFY(r->call("session.wait_for_data").contains("result"));
      QCOMPARE(sourceProps(r.get(), ds).value("frame_count").toInt(), 3);
      const QString v = result(r->call("object.create", obj({{"type", "data_vector"},
                                 {"props", obj({{"data_source", ds}, {"field", "a"}})}}))).value("handle").toString();
      QVERIFY(!v.isEmpty());
      QVERIFY(r->call("session.save", obj({{"file", _dir.filePath("life.kst")}})).contains("result"));
    }
    // The producer went: the data stays.
    settle();
    QCOMPARE(sourceProps(r.get(), ds).value("producer").toBool(), false);
    QCOMPARE(sourceProps(r.get(), ds).value("frame_count").toInt(), 3);
    // Opening a session that refers to it keeps it, and shows the data.
    QVERIFY(r->call("session.open", obj({{"file", _dir.filePath("life.kst")}})).contains("result"));
    settle();
    QVERIFY(names().contains("life"));
    const QJsonArray vectors = result(r->call("object.list", obj({{"type", "data_vector"}}))).value("objects").toArray();
    QCOMPARE(vectors.size(), 1);
    QCOMPARE(vectorValues(r.get(), vectors.first().toObject().value("handle").toString()), (QVector<double>{1, 2, 3}));
    // Nothing refers to it any more: freed.
    QVERIFY(r->call("session.clear").contains("result"));
    settle();
    QVERIFY(!names().contains("life"));
    // A session that refers to a source nobody has opened loads and waits.
    QVERIFY(r->call("session.open", obj({{"file", _dir.filePath("life.kst")}})).contains("result"));
    settle();
    const QJsonArray sources = result(r->call("object.list", obj({{"type", "ipc_source"}}))).value("objects").toArray();
    QCOMPARE(sources.size(), 1);
    const QString waiting = sources.first().toObject().value("handle").toString();
    QCOMPARE(sourceProps(r.get(), waiting).value("initialized").toBool(), false);
    auto p2 = connectClient();
    QVERIFY(p2->call("stream.open", obj({{"name", "life"}, {"fields", QJsonArray{"a"}}})).contains("result"));
    QVERIFY(p2->call("stream.append", obj({{"name", "life"}, {"frames", 2}, {"data", obj({{"a", QJsonArray{7, 8}}})}}))
              .contains("result"));
    settle();
    const QString v2 = result(r->call("object.list", obj({{"type", "data_vector"}}))).value("objects").toArray()
                         .first().toObject().value("handle").toString();
    QCOMPARE(vectorValues(r.get(), v2), (QVector<double>{7, 8}));
    // stream.delete frees it at once.
    QVERIFY(r->call("stream.delete", obj({{"name", "life"}})).contains("result"));
    settle();
    QCOMPARE(sourceProps(r.get(), waiting).value("initialized").toBool(), false);
    QCOMPARE(sourceProps(r.get(), waiting).value("frame_count").toInt(), 0);
    QCOMPARE(errorName(p2->call("stream.append", obj({{"name", "life"}, {"frames", 1}, {"data", obj({{"a", QJsonArray{9}}})}}))),
             QStringLiteral("invalid_params"));
    QVERIFY(r->call("session.clear").contains("result"));
  }

  void streamReinitialize() {
    auto p = connectClient();
    const QString ds = result(p->call("stream.open", obj({{"name", "re"}, {"fields", QJsonArray{"a"}}, {"scalars", obj({{"k", 1}})}})))
                         .value("data_source").toString();
    QVERIFY(p->call("stream.append", obj({{"name", "re"}, {"frames", 2}, {"data", obj({{"a", QJsonArray{1, 2}}})}})).contains("result"));
    const QString v = result(p->call("object.create", obj({{"type", "data_vector"},
                               {"props", obj({{"data_source", ds}, {"field", "a"}})}}))).value("handle").toString();
    const QString k = result(p->call("object.create", obj({{"type", "data_scalar"},
                               {"props", obj({{"data_source", ds}, {"field", "k"}})}}))).value("handle").toString();
    QVERIFY(p->call("session.wait_for_data").contains("result"));
    QCOMPARE(vectorValues(p.get(), v), (QVector<double>{1, 2}));
    // A new run with another layout: a changes spf, b is new, k changes.
    QVERIFY(p->call("stream.open", obj({{"name", "re"}, {"fields", QJsonArray{obj({{"name", "a"}, {"spf", 2}}), "b"}},
                                        {"scalars", obj({{"k", 5}})}})).contains("result"));
    QVERIFY(p->call("stream.append", obj({{"name", "re"}, {"frames", 3}, {"data", obj({{"a", QJsonArray{10, 11, 12, 13, 14, 15}},
                                                                                       {"b", QJsonArray{0, 0, 0}}})}}))
              .contains("result"));
    QVERIFY(p->call("session.wait_for_data").contains("result"));
    QCOMPARE(vectorValues(p.get(), v), (QVector<double>{10, 11, 12, 13, 14}));
    QCOMPARE(result(p->call("object.get", obj({{"handle", k}, {"props", QJsonArray{"value"}}})))
               .value("props").toObject().value("value").toDouble(), 5.0);
    const QJsonObject props = sourceProps(p.get(), ds);
    QCOMPARE(props.value("run").toInt(), 2);
    QCOMPARE(props.value("fields").toArray(), (QJsonArray{"INDEX", "a", "b"}));
  }

  void streamAppendsNotGated() {
    auto p = connectClient();
    QVERIFY(p->call("stream.open", obj({{"name", "gate"}, {"fields", QJsonArray{"a"}}})).contains("result"));
    QVERIFY(p->call("session.set", obj({{"props", obj({{"paused", true}})}})).contains("result"));
    auto *dialog = new ApplicationSettingsDialog(window());
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->open();
    QTRY_VERIFY(QApplication::activeModalWidget() == dialog);
    // Appends go on while writes wait for the dialog, and while kst is paused.
    QJsonObject r = p->call("stream.append", obj({{"name", "gate"}, {"frames", 2}, {"data", obj({{"a", QJsonArray{1, 2}}})}}));
    QCOMPARE(result(r).value("frame_count").toInt(), 2);
    // Behind a waiting write, an append waits its turn.
    const QJsonValue write = p->request("object.create", obj({{"type", "scalar"}}));
    const QJsonValue append = p->request("stream.append", obj({{"name", "gate"}, {"frames", 1}, {"data", obj({{"a", QJsonArray{3}}})}}));
    QVERIFY(!p->arrivesWithin(append, 300));
    dialog->close();
    QVERIFY(p->waitFor(write).toObject().contains("result"));
    QCOMPARE(result(p->waitFor(append).toObject()).value("frame_count").toInt(), 3);
    QVERIFY(p->call("session.set", obj({{"props", obj({{"paused", false}})}})).contains("result"));
  }

  void notificationsHeldWhileNotReading() {
    auto slow = connectClient();
    auto reading = connectClient();
    auto other = connectClient();
    // Nothing else may change meanwhile (earlier tests' data sources update).
    QVERIFY(other->call("session.clear").contains("result"));
    QVERIFY(slow->call("session.watch", obj({{"data", true}})).contains("result"));
    QVERIFY(reading->call("session.watch", obj({{"data", true}})).contains("result"));
    const QString big = result(other->call("object.create", obj({{"type", "generated_vector"},
                                   {"props", obj({{"from", 0}, {"to", 1}, {"num_samples", 2000000}})}}))).value("handle").toString();
    QVERIFY(!big.isEmpty());
    QVERIFY(!slow->takeEvent("data.changed").isEmpty());
    QVERIFY(!reading->takeEvent("data.changed").isEmpty());

    // 16 MB that the slow client does not read.
    slow->stopReading();
    const QJsonValue id = slow->request("object.get", obj({{"handle", big}, {"props", QJsonArray{"values"}}}));
    // Requests run in order: once this is answered, the big reply is written.
    QVERIFY(other->call("object.list").contains("result"));
    for (int i = 0; i < 5; ++i) {
      QVERIFY(other->call("object.create", obj({{"type", "scalar"}})).contains("result"));
      QVERIFY(!reading->takeEvent("data.changed").isEmpty());   // one each time
    }

    slow->resumeReading();
    QVERIFY(!slow->waitFor(id, 4 * Timeout).isUndefined());
    QVERIFY(!slow->takeEvent("data.changed").isEmpty());          // the five, merged
    QVERIFY(slow->takeEvent("data.changed", 400).isEmpty());
    other->call("object.delete", obj({{"handle", big}}));
  }

  void temporaryObjects() {
    auto other = connectClient();
    auto handle = [](const QJsonObject &r) { return result(r).value("handle").toString(); };
    auto isTemporary = [&](const QString &h) {
      return result(other->call("object.get", obj({{"handle", h}, {"props", QJsonArray{"temporary"}}})))
               .value("props").toObject().value("temporary").toBool();
    };
    auto exists = [&](const QString &h) { return other->call("object.get", obj({{"handle", h}})).contains("result"); };
    QString a, aCurve, b, c3, plot;
    {
      auto c = connectClient();
      a = handle(c->call("object.create", obj({{"type", "generated_vector"}, {"temporary", true},
                                               {"props", obj({{"name", "tempvec"}})}})));
      QVERIFY(isTemporary(a));
      // Used only by temporary objects: still temporary.
      aCurve = handle(c->call("object.create", obj({{"type", "curve"}, {"temporary", true},
                                                    {"props", obj({{"x", a}, {"y", a}, {"name", "tempcurve"}})}})));
      QVERIFY(isTemporary(a));
      QVERIFY(isTemporary(aCurve));
      // Slave scalars follow their vector.
      const QJsonObject list = result(other->call("object.list", obj({{"type", "scalar"}})));
      bool slaveTemporary = false;
      for (const QJsonValue &o : list.value("objects").toArray()) {
        if (o.toObject().value("name").toString().startsWith("tempvec")) {
          slaveTemporary = isTemporary(o.toObject().value("handle").toString());
        }
      }
      QVERIFY(slaveTemporary);

      // Used by something permanent: promoted, for good.
      b = handle(c->call("object.create", obj({{"type", "generated_vector"}, {"temporary", true}})));
      const QString permanentCurve = handle(other->call("object.create", obj({{"type", "curve"},
                                                                              {"props", obj({{"x", b}, {"y", b}})}})));
      QVERIFY(!isTemporary(b));
      other->call("object.delete", obj({{"handle", permanentCurve}}));
      QVERIFY(!isTemporary(b));

      // Shown in a plot: promoted with what it uses.
      const QString v3 = handle(c->call("object.create", obj({{"type", "generated_vector"}, {"temporary", true}})));
      c3 = handle(c->call("object.create", obj({{"type", "curve"}, {"temporary", true},
                                                {"props", obj({{"x", v3}, {"y", v3}})}})));
      plot = handle(other->call("object.create", obj({{"type", "plot"}})));
      other->call("object.call", obj({{"handle", plot}, {"method", "add"}, {"args", obj({{"object", c3}})}}));
      QVERIFY(!isTemporary(c3));
      QVERIFY(!isTemporary(v3));

      // Never saved.
      const QString file = _dir.filePath("temporary.kst");
      QVERIFY(other->call("session.save", obj({{"file", file}})).contains("result"));
      QFile f(file);
      QVERIFY(f.open(QIODevice::ReadOnly));
      const QByteArray saved = f.readAll();
      QVERIFY(!saved.contains("tempvec"));
      QVERIFY(!saved.contains("tempcurve"));

      // Not for data sources and view items, and not with replace.
      QCOMPARE(errorName(c->call("object.create", obj({{"type", "data_source"}, {"temporary", true},
                                                       {"props", obj({{"file", _data}})}}))),
               QStringLiteral("invalid_params"));
      QCOMPARE(errorName(c->call("object.create", obj({{"type", "plot"}, {"temporary", true}}))),
               QStringLiteral("invalid_params"));
      QCOMPARE(errorName(c->call("object.create", obj({{"type", "scalar"}, {"temporary", true}, {"replace", true},
                                                       {"props", obj({{"name", "x"}})}}))),
               QStringLiteral("invalid_params"));
    }
    // The client has gone: so have its temporary objects, and only those.
    QTRY_VERIFY(!exists(a));
    QVERIFY(!exists(aCurve));
    QVERIFY(exists(b));
    QVERIFY(exists(c3));
    QVERIFY(exists(plot));
  }

  void replaceExisting() {
    auto c = connectClient();
    QJsonObject r = c->call("object.create", obj({{"type", "editable_vector"}, {"replace", true},
                                                  {"props", obj({{"name", "fit"}, {"values", QJsonArray{1, 2, 3}}})}}));
    QCOMPARE(result(r).value("replaced").toBool(), false);
    const QString h = result(r).value("handle").toString();
    r = c->call("object.create", obj({{"type", "editable_vector"}, {"replace", true},
                                      {"props", obj({{"name", "fit"}, {"values", QJsonArray{4, 5}}})}}));
    QCOMPARE(result(r).value("replaced").toBool(), true);
    QCOMPARE(result(r).value("handle").toString(), h);
    r = c->call("object.get", obj({{"handle", h}, {"props", QJsonArray{"values"}}}));
    QCOMPARE(blobDoubles(result(r).value("props").toObject().value("values"), c->lastBlobs), (QVector<double>{4, 5}));
    QCOMPARE(result(c->call("object.list", obj({{"name", "fit"}}))).value("objects").toArray().size(), 1);

    // Same name, another type: a new object.
    r = c->call("object.create", obj({{"type", "scalar"}, {"replace", true}, {"props", obj({{"name", "fit"}})}}));
    QCOMPARE(result(r).value("replaced").toBool(), false);

    QCOMPARE(errorName(c->call("object.create", obj({{"type", "scalar"}, {"replace", true}}))),
             QStringLiteral("invalid_params"));
    c->call("object.create", obj({{"type", "string"}, {"props", obj({{"name", "dup"}})}}));
    c->call("object.create", obj({{"type", "string"}, {"props", obj({{"name", "dup"}})}}));
    r = c->call("object.create", obj({{"type", "string"}, {"replace", true}, {"props", obj({{"name", "dup"}})}}));
    QCOMPARE(errorName(r), QStringLiteral("invalid_params"));
    QCOMPARE(r.value("error").toObject().value("data").toObject().value("handles").toArray().size(), 2);
  }

  void notify() {
    auto c = connectClient();
    NotificationLabel *label = window()->notificationLabel();
    QVERIFY(label);
    QVERIFY(c->call("session.notify", obj({{"message", "Battery over temperature"}, {"level", "error"},
                                           {"timeout_ms", 0}})).contains("result"));
    QCOMPARE(label->message(), QStringLiteral("Battery over temperature"));
    QCOMPARE(label->level(), NotificationLabel::Error);
    QVERIFY(!label->isHidden());
    // The mouse readout does not wipe it.
    window()->setStatusMessage("x: 1 y: 2");
    QCOMPARE(label->message(), QStringLiteral("Battery over temperature"));
    QVERIFY(c->call("session.notify", obj({{"message", "fyi"}, {"timeout_ms", 50}})).contains("result"));
    QCOMPARE(label->level(), NotificationLabel::Info);
    QTRY_VERIFY(label->isHidden());
    QCOMPARE(errorName(c->call("session.notify", obj({{"message", "x"}, {"level", "alarm"}}))),
             QStringLiteral("invalid_params"));
    QCOMPARE(errorName(c->call("session.notify")), QStringLiteral("invalid_params"));
  }

  void eventMonitor() {
    auto c = connectClient();
    const QString ds = result(c->call("object.create", obj({{"type", "data_source"},
                                                            {"props", obj({{"file", _data}})}}))).value("handle").toString();
    const QString v = result(c->call("object.create", obj({{"type", "data_vector"},
                                      {"props", obj({{"data_source", ds}, {"field", "Column 1"}})}}))).value("handle").toString();
    QJsonObject r = c->call("object.create", obj({{"type", "event_monitor"},
                                                  {"props", obj({{"expression", QStringLiteral("[%1] > 90").arg(v)},
                                                                 {"description", "high"}, {"log", false}})}}));
    const QString a = result(r).value("handle").toString();
    QVERIFY2(a.startsWith('A'), qPrintable(a));
    c->call("session.wait_for_data");
    QJsonObject p = result(c->call("object.get", obj({{"handle", a}}))).value("props").toObject();
    QCOMPARE(p.value("matches").toInt(), 10);
    QCOMPARE(p.value("last_match").toInt(), 99);
    QCOMPARE(p.value("level").toString(), QStringLiteral("warning"));
    QCOMPARE(p.value("description").toString(), QStringLiteral("high"));
    QVERIFY(p.value("triggered").toString().startsWith('V'));
    QCOMPARE(errorName(c->call("object.create", obj({{"type", "event_monitor"},
                                                     {"props", obj({{"expression", "[nonsense"}})}}))),
             QStringLiteral("operation_failed"));

    // Saved and opened again: the same handle and settings.
    const QString file = _dir.filePath("monitor.kst");
    QVERIFY(c->call("session.save", obj({{"file", file}})).contains("result"));
    QVERIFY(c->call("session.open", obj({{"file", file}})).contains("result"));
    const QJsonArray monitors = result(c->call("object.list", obj({{"type", "event_monitor"}}))).value("objects").toArray();
    QCOMPARE(monitors.size(), 1);
    QCOMPARE(monitors.at(0).toObject().value("handle").toString(), a);
    p = result(c->call("object.get", obj({{"handle", a}}))).value("props").toObject();
    QCOMPARE(p.value("description").toString(), QStringLiteral("high"));
    QCOMPARE(p.value("log").toBool(), false);
  }

  // ---- Interaction (section 12)

private:
  // A plot showing the curve x = 1..100, y = x^2, with fixed ranges [0, 100] x [0, 10000].
  struct PlotWithCurve {
    QString plot, curve;
    PlotItem *item = nullptr;
  };
  PlotWithCurve makePlotWithCurve(Client &c) {
    PlotWithCurve r;
    const QString ds = result(c.call("object.create", obj({{"type", "data_source"},
                                                           {"props", obj({{"file", _data}})}}))).value("handle").toString();
    auto vec = [&](const char *field) {
      return result(c.call("object.create", obj({{"type", "data_vector"},
                                                 {"props", obj({{"data_source", ds}, {"field", field}})}})))
               .value("handle").toString();
    };
    const QString x = vec("Column 1"), y = vec("Column 2");
    r.curve = result(c.call("object.create", obj({{"type", "curve"}, {"props", obj({{"x", x}, {"y", y}})}})))
                .value("handle").toString();
    r.plot = result(c.call("object.create", obj({{"type", "plot"}}))).value("handle").toString();
    c.call("object.call", obj({{"handle", r.plot}, {"method", "add"}, {"args", obj({{"object", r.curve}})}}));
    c.call("object.set", obj({{"handle", r.plot}, {"props", obj({{"x_range", QJsonArray{0, 100}},
                                                                 {"y_range", QJsonArray{0, 10000}}})}}));
    c.call("session.wait_for_data");
    r.item = qobject_cast<PlotItem *>(Ipc::Objects::find(window()->document()->objectStore(), r.plot).item.data());
    return r;
  }

  // The scene position of a point given in data coordinates.
  static QPointF sceneAt(PlotItem *plot, double x, double y) {
    return plot->mapToScene(plot->mapToPlot(QPointF(x, y)));
  }

  static QAction *findAction(const QMenu &menu, const QString &text) {
    for (QAction *a : menu.actions()) {
      if (a->text() == text) {
        return a;
      }
    }
    return nullptr;
  }

private Q_SLOTS:
  void actionsAddListSetRemove() {
    auto c = connectClient();
    Ipc::Interaction *in = Ipc::Interaction::self();
    QVERIFY(in);
    QVERIFY(c->call("action.add", obj({{"id", "run"}, {"text", "Start run"}, {"where", "toolbar"},
                                        {"checkable", true}, {"tooltip", "Starts it"}})).contains("result"));
    QVERIFY(c->call("action.add", obj({{"id", "m"}, {"text", "Menu entry"}, {"where", "menu"}})).contains("result"));
    QVERIFY(c->call("action.add", obj({{"id", "p"}, {"text", "On the plot"}})).contains("result"));
    QCOMPARE(errorName(c->call("action.add", obj({{"id", "x"}, {"text", "X"}, {"where", "nowhere"}}))),
             QStringLiteral("invalid_params"));
    QCOMPARE(errorName(c->call("action.add", obj({{"id", ""}, {"text", "X"}}))), QStringLiteral("invalid_params"));
    QCOMPARE(errorName(c->call("action.add", obj({{"id", "x"}}))), QStringLiteral("invalid_params"));

    QJsonArray list = result(c->call("action.list")).value("actions").toArray();
    QCOMPARE(list.size(), 3);
    QCOMPARE(list.at(0).toObject().value("id").toString(), QStringLiteral("run"));
    QCOMPARE(list.at(0).toObject().value("where").toString(), QStringLiteral("toolbar"));
    QCOMPARE(list.at(2).toObject().value("where").toString(), QStringLiteral("plot"));
    QVERIFY(list.at(0).toObject().value("icon").isNull());

    QVERIFY(in->toolBar());
    QVERIFY(!in->toolBar()->isHidden());
    QCOMPARE(in->toolBar()->actions().size(), 1);
    QCOMPARE(in->toolBar()->actions().first()->toolTip(), QStringLiteral("Starts it (testipcserver)"));
    QVERIFY(in->menu());
    QVERIFY(in->menu()->menuAction()->isVisible());

    // Another client's actions are its own.
    auto other = connectClient();
    QVERIFY(result(other->call("action.list")).value("actions").toArray().isEmpty());
    QCOMPARE(errorName(other->call("action.remove", obj({{"id", "run"}}))), QStringLiteral("invalid_params"));
    QVERIFY(other->call("action.add", obj({{"id", "run"}, {"text", "Other"}, {"where", "toolbar"}})).contains("result"));
    QCOMPARE(in->toolBar()->actions().size(), 3);   // with a separator between the clients

    // Choosing a toolbar entry: an event for its client only.
    QAction *run = nullptr;
    for (QAction *a : in->toolBar()->actions()) {
      if (a->text() == QLatin1String("Start run")) {
        run = a;
      }
    }
    QVERIFY(run);
    c->dropEvents();
    run->trigger();
    QJsonObject ev = c->takeEvent("action.triggered");
    QCOMPARE(ev.value("params").toObject().value("id").toString(), QStringLiteral("run"));
    QCOMPARE(ev.value("params").toObject().value("checked").toBool(), true);
    QCOMPARE(ev.value("params").toObject().value("tab").toInt(), 0);
    QVERIFY(ev.value("params").toObject().contains("plot"));
    QVERIFY(other->takeEvent("action.triggered", 200).isEmpty());
    run->trigger();
    ev = c->takeEvent("action.triggered");
    QCOMPARE(ev.value("params").toObject().value("checked").toBool(), false);

    // action.set
    QVERIFY(c->call("action.set", obj({{"id", "run"}, {"text", "Stop run"}, {"enabled", false},
                                        {"checked", true}})).contains("result"));
    list = result(c->call("action.list")).value("actions").toArray();
    QCOMPARE(list.at(0).toObject().value("text").toString(), QStringLiteral("Stop run"));
    QCOMPARE(list.at(0).toObject().value("enabled").toBool(), false);
    QCOMPARE(list.at(0).toObject().value("checked").toBool(), true);
    QCOMPARE(errorName(c->call("action.set", obj({{"id", "nope"}, {"text", "x"}}))), QStringLiteral("invalid_params"));
    QCOMPARE(errorName(c->call("action.set", obj({{"id", "run"}, {"where", "menu"}}))), QStringLiteral("invalid_params"));

    // An icon: a theme name, or image bytes (a 1x1 PNG).
    QVERIFY(c->call("action.set", obj({{"id", "m"}, {"icon", "no-such-icon-anywhere"}})).contains("result"));
    QImage img(1, 1, QImage::Format_ARGB32);
    img.fill(Qt::red);
    QByteArray png;
    QBuffer buf(&png);
    buf.open(QIODevice::WriteOnly);
    img.save(&buf, "PNG");
    QVERIFY(c->callWithBlobs("action.set", obj({{"id", "p"}, {"icon", blobRef(0, "u1", QJsonArray{png.size()})}}),
                             {png}).contains("result"));
    list = result(c->call("action.list")).value("actions").toArray();
    QCOMPARE(list.at(1).toObject().value("icon").toString(), QStringLiteral("no-such-icon-anywhere"));
    QCOMPARE(list.at(2).toObject().value("icon").toBool(), true);
    QVERIFY(c->call("action.set", obj({{"id", "p"}, {"icon", QJsonValue::Null}})).contains("result"));
    QVERIFY(result(c->call("action.list")).value("actions").toArray().at(2).toObject().value("icon").isNull());

    QVERIFY(c->call("action.remove", obj({{"id", "m"}})).contains("result"));
    QCOMPARE(result(c->call("action.list")).value("actions").toArray().size(), 2);
    QVERIFY(!in->menu()->menuAction()->isVisible());

    // A client's actions go with it.
    c.reset();
    other.reset();
    QVERIFY(QTest::qWaitFor([in]() { return in->toolBar()->isHidden(); }, Timeout));
  }

  void contextMenuActions() {
    auto c = connectClient();
    const PlotWithCurve p = makePlotWithCurve(*c);
    QVERIFY(p.item);
    QVERIFY(p.item->plotRect().width() > 50);
    c->call("action.add", obj({{"id", "fit"}, {"text", "Fit Lorentzian"}, {"where", "curve"}}));
    c->call("action.add", obj({{"id", "note"}, {"text", "Note"}, {"where", "plot"}}));
    c->call("action.add", obj({{"id", "img"}, {"text", "Image thing"}, {"where", "image"}}));
    c->call("action.add", obj({{"id", "bar"}, {"text", "Bar"}, {"where", "toolbar"}}));
    Ipc::Interaction *in = Ipc::Interaction::self();

    // On the curve (x = 50, y = 2500): the entry acts on it.
    {
      QMenu menu;
      in->addToContextMenu(menu, p.item, sceneAt(p.item, 50, 2500));
      QVERIFY(!findAction(menu, "Image thing"));   // no image in the plot
      QVERIFY(!findAction(menu, "Bar"));
      QAction *fit = findAction(menu, "Fit Lorentzian");
      QVERIFY(fit);
      QVERIFY(!fit->menu());
      c->dropEvents();
      fit->trigger();
      const QJsonObject ev = c->takeEvent("action.triggered").value("params").toObject();
      QCOMPARE(ev.value("id").toString(), QStringLiteral("fit"));
      QCOMPARE(ev.value("plot").toString(), p.plot);
      QCOMPARE(ev.value("curve").toString(), p.curve);
      QVERIFY(ev.value("image").isNull());
      QCOMPARE(ev.value("x_range").toArray(), (QJsonArray{0, 100}));
      QCOMPARE(ev.value("y_range").toArray(), (QJsonArray{0, 10000}));
      QVERIFY(qAbs(ev.value("point").toArray().at(0).toDouble() - 50) < 1);
      QVERIFY(ev.value("checked").isNull());
      QCOMPARE(ev.value("tab").toInt(), 0);
    }
    // Away from it (x = 80, y = 500): a submenu of the plot's curves.
    {
      QMenu menu;
      in->addToContextMenu(menu, p.item, sceneAt(p.item, 80, 500));
      QAction *fit = findAction(menu, "Fit Lorentzian");
      QVERIFY(fit);
      QVERIFY(fit->menu());
      QCOMPARE(fit->menu()->actions().size(), 1);
      QAction *note = findAction(menu, "Note");
      QVERIFY(note);
      c->dropEvents();
      note->trigger();
      QJsonObject ev = c->takeEvent("action.triggered").value("params").toObject();
      QCOMPARE(ev.value("id").toString(), QStringLiteral("note"));
      QVERIFY(ev.value("curve").isNull());
      fit->menu()->actions().first()->trigger();
      ev = c->takeEvent("action.triggered").value("params").toObject();
      QCOMPARE(ev.value("id").toString(), QStringLiteral("fit"));
      QCOMPARE(ev.value("curve").toString(), p.curve);
    }
    // A client that has gone: its entries are not offered, and a menu still open sends nothing.
    {
      QMenu menu;
      in->addToContextMenu(menu, p.item, sceneAt(p.item, 50, 2500));
      QAction *note = findAction(menu, "Note");
      QVERIFY(note);
      c.reset();
      QVERIFY(QTest::qWaitFor([in, &p]() {
        QMenu m;
        in->addToContextMenu(m, p.item, sceneAt(p.item, 50, 2500));
        return m.actions().isEmpty();
      }, Timeout));
      note->trigger();   // nothing to send it to; must not crash
    }
  }

  void viewClicks() {
    auto c = connectClient();
    const PlotWithCurve p = makePlotWithCurve(*c);
    Ipc::Interaction *in = Ipc::Interaction::self();
    const QPointF onCurve = p.item->mapToPlot(QPointF(50, 2500));
    // Not watching: nothing.
    in->plotClicked(p.item, onCurve, Qt::NoModifier);
    QVERIFY(c->takeEvent("view.clicked", 200).isEmpty());
    QVERIFY(c->call("session.watch", obj({{"clicks", true}})).contains("result"));
    in->plotClicked(p.item, onCurve, Qt::ShiftModifier | Qt::ControlModifier);
    QJsonObject ev = c->takeEvent("view.clicked").value("params").toObject();
    QCOMPARE(ev.value("plot").toString(), p.plot);
    QCOMPARE(ev.value("curve").toString(), p.curve);
    QVERIFY(ev.value("image").isNull());
    QCOMPARE(ev.value("modifiers").toArray(), (QJsonArray{"shift", "ctrl"}));
    QVERIFY(qAbs(ev.value("point").toArray().at(0).toDouble() - 50) < 1);
    QVERIFY(qAbs(ev.value("point").toArray().at(1).toDouble() - 2500) < 50);
    const QPointF px = onCurve - p.item->plotRect().topLeft();
    QCOMPARE(ev.value("pixel").toArray().at(0).toInt(), qRound(px.x()));
    // Away from the curve: no curve.
    in->plotClicked(p.item, p.item->mapToPlot(QPointF(80, 500)), Qt::NoModifier);
    ev = c->takeEvent("view.clicked").value("params").toObject();
    QVERIFY(ev.value("curve").isNull());
    QCOMPARE(ev.value("modifiers").toArray(), QJsonArray());
    // Several clicks are each sent, in order.
    for (int i = 0; i < 3; ++i) {
      in->plotClicked(p.item, p.item->mapToPlot(QPointF(10 + i, 500)), Qt::NoModifier);
    }
    for (int i = 0; i < 3; ++i) {
      ev = c->takeEvent("view.clicked").value("params").toObject();
      QVERIFY(qAbs(ev.value("point").toArray().at(0).toDouble() - (10 + i)) < 1);
    }
    QVERIFY(c->call("session.watch", obj({{"clicks", false}})).contains("result"));
    in->plotClicked(p.item, onCurve, Qt::NoModifier);
    QVERIFY(c->takeEvent("view.clicked", 200).isEmpty());
  }

  void imageClick() {
    auto c = connectClient();
    // A 4x3 matrix from x 0..4, y 0..3, value = 10*row + column.
    QVector<double> v;
    for (int row = 0; row < 3; ++row) {
      for (int col = 0; col < 4; ++col) {
        v << 10 * row + col;
      }
    }
    const QString m = result(c->callWithBlobs("object.create", obj({{"type", "editable_matrix"},
      {"props", obj({{"values", blobRef(0, "f8", QJsonArray{3, 4})}})}}), {doubles(v)})).value("handle").toString();
    const QString image = result(c->call("object.create", obj({{"type", "image"}, {"props", obj({{"matrix", m}})}})))
                            .value("handle").toString();
    const QString plot = result(c->call("object.create", obj({{"type", "plot"}}))).value("handle").toString();
    c->call("object.call", obj({{"handle", plot}, {"method", "add"}, {"args", obj({{"object", image}})}}));
    c->call("object.set", obj({{"handle", plot}, {"props", obj({{"x_range", QJsonArray{-1, 5}},
                                                                {"y_range", QJsonArray{-1, 4}}})}}));
    c->call("session.wait_for_data");
    PlotItem *item = qobject_cast<PlotItem *>(Ipc::Objects::find(window()->document()->objectStore(), plot).item.data());
    QVERIFY(item);
    c->call("session.watch", obj({{"clicks", true}}));
    Ipc::Interaction::self()->plotClicked(item, item->mapToPlot(QPointF(2.5, 1.5)), Qt::NoModifier);
    const QJsonObject ev = c->takeEvent("view.clicked").value("params").toObject();
    const QJsonObject im = ev.value("image").toObject();
    QCOMPARE(im.value("handle").toString(), image);
    QCOMPARE(im.value("matrix").toString(), m);
    QCOMPARE(im.value("index").toArray(), (QJsonArray{2, 1}));
    QCOMPARE(im.value("value").toDouble(), 12.0);
    // The image context action, with the image under the cursor.
    c->call("action.add", obj({{"id", "i"}, {"text", "Image thing"}, {"where", "image"}}));
    QMenu menu;
    Ipc::Interaction::self()->addToContextMenu(menu, item, sceneAt(item, 2.5, 1.5));
    QAction *a = findAction(menu, "Image thing");
    QVERIFY(a && !a->menu());
    a->trigger();
    QCOMPARE(c->takeEvent("action.triggered").value("params").toObject().value("image").toString(), image);
  }

  void rangeEvents() {
    auto c = connectClient();
    const PlotWithCurve p = makePlotWithCurve(*c);
    QVERIFY(c->call("session.watch", obj({{"ranges", true}})).contains("result"));
    QTest::qWait(150);
    c->dropEvents();
    // A zoom by a script (any zoom counts): one event, latest ranges.
    c->call("object.set", obj({{"handle", p.plot}, {"props", obj({{"x_range", QJsonArray{10, 20}}})}}));
    c->call("object.set", obj({{"handle", p.plot}, {"props", obj({{"x_range", QJsonArray{10, 30}}})}}));
    // The two zooms may straddle a check (every 100 ms): at most two events, the last with the
    // latest ranges.
    QJsonObject ev = c->takeEvent("view.range_changed").value("params").toObject();
    if (ev.value("plots").toArray().at(0).toObject().value("x_range").toArray() != QJsonArray{10, 30}) {
      ev = c->takeEvent("view.range_changed").value("params").toObject();
    }
    QJsonArray plots = ev.value("plots").toArray();
    QCOMPARE(plots.size(), 1);
    QJsonObject e = plots.at(0).toObject();
    QCOMPARE(e.value("plot").toString(), p.plot);
    QCOMPARE(e.value("x_range").toArray(), (QJsonArray{10, 30}));
    QCOMPARE(e.value("x_zoom_mode").toString(), QStringLiteral("fixed"));
    QCOMPARE(e.value("y_range").toArray(), (QJsonArray{0, 10000}));
    QVERIFY(ev.value("generation").isDouble());
    QVERIFY(c->takeEvent("view.range_changed", 300).isEmpty());
    // Back to autoscale: the mode changed, so an event.
    c->call("object.call", obj({{"handle", p.plot}, {"method", "auto_zoom"}}));
    ev = c->takeEvent("view.range_changed").value("params").toObject();
    QCOMPARE(ev.value("plots").toArray().at(0).toObject().value("x_zoom_mode").toString(), QStringLiteral("auto"));
    // Autoscaling that follows the data: no event.
    QTest::qWait(150);
    c->dropEvents();
    const QJsonArray vectors = result(c->call("object.list", obj({{"type", "data_vector"}}))).value("objects").toArray();
    for (const QJsonValue &v : vectors) {
      c->call("object.set", obj({{"handle", v.toObject().value("handle")},
                                 {"props", obj({{"count_from_end", true}, {"num_frames", 10}})}}));
    }
    c->call("session.wait_for_data");
    QVERIFY(c->takeEvent("view.range_changed", 400).isEmpty());
    QVERIFY(c->call("session.watch", obj({{"ranges", false}})).contains("result"));
    c->call("object.set", obj({{"handle", p.plot}, {"props", obj({{"x_range", QJsonArray{1, 2}}})}}));
    QVERIFY(c->takeEvent("view.range_changed", 300).isEmpty());
  }

  void curveData() {
    auto c = connectClient();
    const PlotWithCurve p = makePlotWithCurve(*c);
    auto data = [&](const QJsonObject &args) {
      const QJsonObject r = c->call("object.call", obj({{"handle", p.curve}, {"method", "data"}, {"args", args}}));
      return result(r).value("value").toObject();
    };
    QJsonObject d = data(obj({{"x_range", QJsonArray{20, 10}}}));   // either order
    QList<QByteArray> blobs = c->lastBlobs;
    QVector<double> x = blobDoubles(d.value("x"), blobs);
    QVector<double> y = blobDoubles(d.value("y"), blobs);
    QCOMPARE(x.size(), 11);
    QCOMPARE(x.first(), 10.0);
    QCOMPARE(x.last(), 20.0);
    QCOMPARE(y.first(), 100.0);
    QCOMPARE(d.value("index").toObject().value("dtype").toString(), QStringLiteral("i8"));
    const QByteArray ib = blobs.value(d.value("index").toObject().value("$blob").toInt());
    QCOMPARE(ib.size(), 11 * 8);
    QCOMPARE(qFromLittleEndian<qint64>(ib.constData()), qint64(9));
    QVERIFY(!d.contains("x_error"));
    // Both ranges: the rectangle.
    d = data(obj({{"x_range", QJsonArray{0, 100}}, {"y_range", QJsonArray{0, 50}}}));
    QCOMPARE(blobDoubles(d.value("x"), c->lastBlobs), (QVector<double>{1, 2, 3, 4, 5, 6, 7}));
    // No range: everything.
    d = data(QJsonObject());
    QCOMPARE(blobDoubles(d.value("y"), c->lastBlobs).size(), 100);
    // Nothing inside.
    d = data(obj({{"x_range", QJsonArray{1000, 2000}}}));
    QCOMPARE(d.value("x").toObject().value("shape").toArray(), (QJsonArray{0}));
    QCOMPARE(errorName(c->call("object.call", obj({{"handle", p.curve}, {"method", "data"},
                                                   {"args", obj({{"x_range", 3}})}}))),
             QStringLiteral("invalid_params"));
  }

  // ---- Session scripts (section 12.4)

  void sessionScriptsProperty() {
    auto c = connectClient();
    QCOMPARE(result(c->call("session.get", obj({{"props", QJsonArray{"scripts"}}}))).value("props").toObject()
               .value("scripts").toArray(), QJsonArray());
    const QJsonArray scripts{obj({{"command", "python3 alert.py --limit 45"}, {"restart", "on_crash"}}),
                             obj({{"command", "./producer"}})};
    QVERIFY(c->call("session.set", obj({{"props", obj({{"scripts", scripts}})}})).contains("result"));
    const QJsonArray got = result(c->call("session.get", obj({{"props", QJsonArray{"scripts"}}})))
                             .value("props").toObject().value("scripts").toArray();
    QCOMPARE(got.size(), 2);
    QCOMPARE(got.at(0).toObject().value("restart").toString(), QStringLiteral("on_crash"));
    QCOMPARE(got.at(1).toObject().value("restart").toString(), QStringLiteral("never"));
    QVERIFY(window()->document()->isChanged());
    // Nothing was started.
    const QJsonArray status = result(c->call("session.scripts")).value("scripts").toArray();
    QCOMPARE(status.size(), 2);
    QCOMPARE(status.at(0).toObject().value("state").toString(), QStringLiteral("not_started"));
    QCOMPARE(errorName(c->call("session.set", obj({{"props", obj({{"scripts", QJsonArray{obj({{"command", ""}})}}})}}))),
             QStringLiteral("invalid_params"));
    QCOMPARE(errorName(c->call("session.set", obj({{"props", obj({{"scripts",
               QJsonArray{obj({{"command", "x"}, {"restart", "always"}})}}})}}))), QStringLiteral("invalid_params"));
    QCOMPARE(errorName(c->call("session.set", obj({{"props", obj({{"scripts",
               QJsonArray{obj({{"command", "x"}, {"args", "y"}})}}})}}))), QStringLiteral("invalid_params"));
    // Saved and loaded with the session.
    const QString file = _dir.filePath("scripts-prop.kst");
    QVERIFY(c->call("session.save", obj({{"file", file}})).contains("result"));
    QFile f(file);
    QVERIFY(f.open(QIODevice::ReadOnly));
    const QByteArray xml = f.readAll();
    QVERIFY(xml.contains("<script command=\"python3 alert.py --limit 45\" restart=\"on_crash\"/>"));
    QVERIFY(xml.contains("<script command=\"./producer\"/>"));
    c->call("session.clear");
    QCOMPARE(result(c->call("session.scripts")).value("scripts").toArray().size(), 0);
    QVERIFY(c->call("session.open", obj({{"file", file}})).contains("result"));
    QCOMPARE(result(c->call("session.get", obj({{"props", QJsonArray{"scripts"}}}))).value("props").toObject()
               .value("scripts").toArray(), got);
    // Not interactive (the tests run offscreen) and no opt-in: not run.
    QVERIFY(QTest::qWaitFor([&]() {
      return result(c->call("session.scripts")).value("scripts").toArray().at(0).toObject()
               .value("state").toString() == QLatin1String("disabled");
    }, Timeout));
  }

private:
  // Writes a .kst file with these scripts (and nothing else) into dir.
  static QString writeKst(const QString &dir, const QStringList &commands, bool restart = false) {
    const QString file = QDir(dir).filePath("session.kst");
    QFile f(file);
    if (!f.open(QIODevice::WriteOnly)) {
      return QString();
    }
    QByteArray xml = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<kst version=\"2.0\">\n<data/><variables/>"
                     "<objects/><relations/><graphics currentTab=\"0\"><view name=\"Tab 1\" width=\"100\" "
                     "height=\"100\"/></graphics>\n<scripts>\n";
    for (const QString &cmd : commands) {
      xml += "<script command=\"" + cmd.toHtmlEscaped().toUtf8() + "\"" + (restart ? " restart=\"on_crash\"" : "")
             + "/>\n";
    }
    xml += "</scripts>\n</kst>\n";
    f.write(xml);
    return file;
  }

  static bool pidAlive(qint64 pid) {
#ifdef Q_OS_UNIX
    return pid > 0 && ::kill(pid_t(pid), 0) == 0;
#else
    Q_UNUSED(pid);
    return false;
#endif
  }

private Q_SLOTS:
  void sessionScriptWords() {
    // 12.4.2: split like a shell, nothing expanded.
    QCOMPARE(SessionScripts::commandWords("python3  alert.py --limit 45"),
             (QStringList{"python3", "alert.py", "--limit", "45"}));
    QCOMPARE(SessionScripts::commandWords("sh -c 'echo $HOME; ls'"), (QStringList{"sh", "-c", "echo $HOME; ls"}));
    QCOMPARE(SessionScripts::commandWords("a \"b \\\"c\\\\\" d\\ e '' ~/x"),
             (QStringList{"a", "b \"c\\", "d e", "", "~/x"}));
    QVERIFY(SessionScripts::commandWords("a 'b").isEmpty());
    QVERIFY(SessionScripts::commandWords("a \"b").isEmpty());
  }

  void sessionScriptsRun() {
#ifndef Q_OS_UNIX
    QSKIP("the test scripts are sh scripts");
#endif
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    SessionScripts::setGrantsFile(dir.filePath("grants.ini"));
    // A script that records its environment and working directory, starts a
    // child of its own (to check that stopping reaches it), and waits.
    const QString script = QDir(dir.path()).filePath("s.sh");
    {
      QFile f(script);
      QVERIFY(f.open(QIODevice::WriteOnly));
      f.write("echo \"$KST_SESSION\" > env.txt\n"
              "echo \"$KST_SESSION_FILE\" >> env.txt\n"
              "pwd >> env.txt\n"
              "echo \"arg=$1\" >> env.txt\n"
              "sleep 60 &\n"
              "echo $! > child.txt\n"
              "echo started\n"
              "echo oops >&2\n"
              "wait\n");
    }
    const QString kst = writeKst(dir.path(), {"sh s.sh \"two words\""});
    SessionScripts::setRunWithoutAsking(true);
    const auto restore = qScopeGuard([]() { SessionScripts::setRunWithoutAsking(false); });
    auto c = connectClient();
    QVERIFY(c->call("session.open", obj({{"file", kst}})).contains("result"));
    auto state = [&]() {
      return result(c->call("session.scripts")).value("scripts").toArray().at(0).toObject();
    };
    QVERIFY(QTest::qWaitFor([&]() { return QFileInfo::exists(dir.filePath("child.txt"))
                                           && QFileInfo(dir.filePath("child.txt")).size() > 0; }, Timeout));
    QJsonObject s = state();
    QCOMPARE(s.value("state").toString(), QStringLiteral("running"));
    QVERIFY(s.value("pid").toDouble() > 0);
    QCOMPARE(s.value("trusted").toBool(), false);   // --run-session-scripts records no grant
    QFile env(dir.filePath("env.txt"));
    QVERIFY(QTest::qWaitFor([&]() { env.open(QIODevice::ReadOnly); const int n = env.readAll().count('\n');
                                    env.close(); return n >= 4; }, Timeout));
    QVERIFY(env.open(QIODevice::ReadOnly));
    const QStringList lines = QString::fromUtf8(env.readAll()).split('\n');
    QCOMPARE(lines.at(0), _socket);
    QCOMPARE(lines.at(1), QFileInfo(kst).absoluteFilePath());
    QCOMPARE(lines.at(2), QFileInfo(dir.path()).canonicalFilePath());
    QCOMPARE(lines.at(3), QStringLiteral("arg=two words"));
    // Output goes to the log and the dialog's buffer.
    QVERIFY(QTest::qWaitFor([&]() { return window()->sessionScripts()->output(0).contains("oops"); }, Timeout));
    QVERIFY(window()->sessionScripts()->output(0).contains("started"));
    QFile childFile(dir.filePath("child.txt"));
    QVERIFY(childFile.open(QIODevice::ReadOnly));
    const qint64 child = childFile.readAll().trimmed().toLongLong();
    const qint64 pid = qint64(s.value("pid").toDouble());
    QVERIFY(pidAlive(child));
    // Closing the session stops it and what it started (its process group).
    c->call("session.clear");
    QVERIFY(QTest::qWaitFor([&]() { return !pidAlive(pid) && !pidAlive(child); }, Timeout));
    SessionScripts::setRunWithoutAsking(false);
  }

  void sessionScriptsRestart() {
#ifndef Q_OS_UNIX
    QSKIP("the test scripts are sh scripts");
#endif
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    SessionScripts::setGrantsFile(dir.filePath("grants.ini"));
    const QString kst = writeKst(dir.path(), {"sh -c 'echo x >> runs.txt; exit 3'", "sh -c 'echo y >> ok.txt'"}, true);
    SessionScripts::setRunWithoutAsking(true);
    const auto restore = qScopeGuard([]() { SessionScripts::setRunWithoutAsking(false); });
    auto c = connectClient();
    QVERIFY(c->call("session.open", obj({{"file", kst}})).contains("result"));
    auto status = [&](int i) { return result(c->call("session.scripts")).value("scripts").toArray().at(i).toObject(); };
    // The crashing one restarts after 1 s, then after 2 s.
    QVERIFY(QTest::qWaitFor([&]() { return status(0).value("restarts").toInt() >= 2; }, 8000));
    QFile runs(dir.filePath("runs.txt"));
    QVERIFY(runs.open(QIODevice::ReadOnly));
    QVERIFY(runs.readAll().count('x') >= 2);
    // The one that exits with 0 is done.
    QCOMPARE(status(1).value("state").toString(), QStringLiteral("exited"));
    QCOMPARE(status(1).value("exit_code").toInt(), 0);
    QCOMPARE(status(1).value("restarts").toInt(), 0);
    // Closing the session stops the restarting.
    c->call("session.clear");
    QTest::qWait(1500);
    runs.close();
    QVERIFY(runs.open(QIODevice::ReadOnly));
    const int before = int(runs.readAll().count('x'));
    QTest::qWait(2500);
    runs.close();
    QVERIFY(runs.open(QIODevice::ReadOnly));
    QCOMPARE(int(runs.readAll().count('x')), before);
    SessionScripts::setRunWithoutAsking(false);
  }

  void sessionScriptsTrust() {
#ifndef Q_OS_UNIX
    QSKIP("the test scripts are sh scripts");
#endif
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    SessionScripts::setGrantsFile(dir.filePath("grants.ini"));
    QDir(dir.path()).mkdir("sub");
    const QString kst = writeKst(dir.path(), {"sh -c 'echo $$ > pid.txt; exec sleep 60'"});
    const QString other = writeKst(dir.filePath("sub"), {"sh -c 'echo $$ > pid.txt; exec sleep 60'"});
    auto c = connectClient();
    auto status = [&]() { return result(c->call("session.scripts")).value("scripts").toArray().at(0).toObject(); };
    auto prompt = [&]() -> QDialog * {
      for (QWidget *w : QApplication::topLevelWidgets()) {
        if (QDialog *d = qobject_cast<QDialog *>(w); d && d->isVisible()
            && d->windowTitle() == QLatin1String("Kst: Run Session Scripts?")) {
          return d;
        }
      }
      return nullptr;
    };
    auto press = [&](const QString &text) {
      QDialog *d = prompt();
      if (!d) {
        return false;
      }
      for (QPushButton *b : d->findChildren<QPushButton *>()) {
        if (b->text() == text) {
          b->click();
          return true;
        }
      }
      return false;
    };
    const bool wasInteractive = isInteractive();
    setInteractive(true);
    const auto restore = qScopeGuard([wasInteractive]() { setInteractive(wasInteractive); });

    // First time: the prompt; "Don't Run" (the default button) runs nothing.
    QVERIFY(c->call("session.open", obj({{"file", kst}})).contains("result"));
    QVERIFY(QTest::qWaitFor([&]() { return prompt() != nullptr; }, Timeout));
    QCOMPARE(status().value("state").toString(), QStringLiteral("waiting_for_trust"));
    for (QPushButton *b : prompt()->findChildren<QPushButton *>()) {
      if (b->text() == QLatin1String("&Don't Run")) {
        QVERIFY(b->isDefault());
      }
    }
    QVERIFY(press("&Don't Run"));
    QCOMPARE(status().value("state").toString(), QStringLiteral("not_trusted"));

    // Again: Run Once starts it and records nothing.
    QVERIFY(c->call("session.open", obj({{"file", kst}})).contains("result"));
    QVERIFY(QTest::qWaitFor([&]() { return prompt() != nullptr; }, Timeout));
    QVERIFY(press("Run &Once"));
    QCOMPARE(status().value("state").toString(), QStringLiteral("running"));
    QCOMPARE(status().value("trusted").toBool(), false);

    // Again (which stops it first): Run and Trust.
    QVERIFY(c->call("session.open", obj({{"file", kst}})).contains("result"));
    QVERIFY(QTest::qWaitFor([&]() { return prompt() != nullptr; }, Timeout));
    QVERIFY(press("Run and &Trust"));
    QCOMPARE(status().value("state").toString(), QStringLiteral("running"));
    QCOMPARE(status().value("trusted").toBool(), true);
    QCOMPARE(window()->sessionScripts()->grants().size(), 1);
    QCOMPARE(window()->sessionScripts()->grants().first().folder, QFileInfo(dir.path()).canonicalFilePath());

    // From now on it runs without asking...
    QVERIFY(c->call("session.open", obj({{"file", kst}})).contains("result"));
    QVERIFY(QTest::qWaitFor([&]() { return status().value("state").toString() == QLatin1String("running"); }, Timeout));
    QVERIFY(!prompt());
    // ...but not from another folder,
    QVERIFY(c->call("session.open", obj({{"file", other}})).contains("result"));
    QVERIFY(QTest::qWaitFor([&]() { return prompt() != nullptr; }, Timeout));
    QVERIFY(press("&Don't Run"));
    // and not a changed command: extra spaces do not count, other words do.
    QVERIFY(window()->sessionScripts()->isTrusted(QFileInfo(dir.path()).canonicalFilePath(),
                                                  "sh  -c   'echo $$ > pid.txt; exec sleep 60'"));
    QVERIFY(!window()->sessionScripts()->isTrusted(QFileInfo(dir.path()).canonicalFilePath(),
                                                   "sh -c 'echo $$ > pid.txt; exec sleep 61'"));
    // A symlink to the folder is the same folder.
    const QString link = QDir(dir.path()).filePath("link");
    QVERIFY(QFile::link(dir.path(), link));
    QVERIFY(c->call("session.open", obj({{"file", QDir(link).filePath("session.kst")}})).contains("result"));
    QVERIFY(QTest::qWaitFor([&]() { return status().value("state").toString() == QLatin1String("running"); }, Timeout));
    QVERIFY(!prompt());
    // Replacing the session closes an open prompt.
    QVERIFY(c->call("session.open", obj({{"file", other}})).contains("result"));
    QVERIFY(QTest::qWaitFor([&]() { return prompt() != nullptr; }, Timeout));
    c->call("session.clear");
    QVERIFY(QTest::qWaitFor([&]() { return prompt() == nullptr; }, Timeout));
    // Revoking.
    window()->sessionScripts()->revoke(QFileInfo(dir.path()).canonicalFilePath(),
                                       "sh -c 'echo $$ > pid.txt; exec sleep 60'");
    QVERIFY(window()->sessionScripts()->grants().isEmpty());
    setInteractive(wasInteractive);
  }

  // ---- Execution model

  void severalClients() {
    auto a = connectClient();
    auto b = connectClient();
    const QJsonValue ida = a->request("object.create", obj({{"type", "scalar"}, {"props", obj({{"name", "from a"}})}}));
    const QJsonValue idb = b->request("object.create", obj({{"type", "scalar"}, {"props", obj({{"name", "from b"}})}}));
    QVERIFY(a->waitFor(ida).toObject().contains("result"));
    QVERIFY(b->waitFor(idb).toObject().contains("result"));
    QCOMPARE(result(b->call("object.list", obj({{"name", "from a"}}))).value("objects").toArray().size(), 1);
  }

  void modalDialogGate() {
    auto c = connectClient();
    auto *dialog = new ApplicationSettingsDialog(window());
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->open();
    QTRY_VERIFY(QApplication::activeModalWidget() == dialog);

    // Reads run.
    QVERIFY(c->call("object.list").contains("result"));
    // Writes asked to fail do.
    QJsonObject r = c->call("object.create", obj({{"type", "scalar"}, {"$if_blocked", "fail"}}));
    QCOMPARE(errorName(r), QStringLiteral("blocked"));
    QCOMPARE(r.value("error").toObject().value("data").toObject().value("reason").toString(),
             QStringLiteral("modal_dialog"));
    // Other writes wait, and ping says why.
    const QJsonValue waiting = c->request("object.create", obj({{"type", "scalar"}, {"props", obj({{"name", "waited"}})}}));
    QVERIFY(!c->arrivesWithin(waiting, 400));
    QJsonObject ping = result(c->call("ping"));
    QCOMPARE(ping.value("gui").toObject().value("blocked").toObject().value("reason").toString(),
             QStringLiteral("modal_dialog"));
    QCOMPARE(ping.value("queue").toObject().value("pending").toInt(), 1);
    // A queued write can be cancelled.
    const QJsonValue doomed = c->request("object.create", obj({{"type", "scalar"}}));
    r = c->call("cancel", obj({{"ids", QJsonArray{doomed, 12345}}}));
    QCOMPARE(result(r).value("cancelled").toArray(), QJsonArray{doomed});
    QCOMPARE(result(r).value("not_found").toArray(), QJsonArray{12345});
    QCOMPARE(errorName(c->waitFor(doomed).toObject()), QStringLiteral("cancelled"));

    dialog->close();
    QVERIFY(c->waitFor(waiting).toObject().contains("result"));
    QCOMPARE(result(c->call("object.list", obj({{"name", "waited"}}))).value("objects").toArray().size(), 1);
  }

  void nestedEventLoopGate() {
    auto c = connectClient();
    QJsonValue listId;
    QJsonObject ping;
    bool listRanInside = false;
    {
      NestedEventLoop nested;
      listId = c->request("object.list");
      // ping is answered by the I/O thread; object.list must wait for the loop to end.
      const QJsonValue pingId = c->request("ping");
      ping = c->waitFor(pingId).toObject();
      listRanInside = c->arrivesWithin(listId, 300);
    }
    QVERIFY(ping.contains("result"));
    QVERIFY(!listRanInside);
    QVERIFY(c->waitFor(listId).toObject().contains("result"));
  }

  void disconnectWithQueuedRequests() {
    // A client that goes away with requests still queued does not upset the others: its queue is
    // dropped, and theirs runs. Each step waits for what the server reports (ping is answered by
    // the I/O thread, so it gets through while writes are held), never for a fixed time.
    auto *dialog = new ApplicationSettingsDialog(window());
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->open();
    QTRY_VERIFY(QApplication::activeModalWidget() == dialog);

    auto ping = [](Client &c) { return result(c.call("ping")); };
    auto blockedReason = [&](Client &c) {
      return ping(c).value("gui").toObject().value("blocked").toObject().value("reason").toString();
    };
    auto queue = [&](Client &c, const char *key) { return ping(c).value("queue").toObject().value(key).toInt(); };

    auto stays = connectClient();
    QJsonValue kept;
    {
      auto gone = connectClient();
      gone->request("object.create", obj({{"type", "scalar"}, {"props", obj({{"name", "orphan"}})}}));
      // "blocked" is what the GUI thread found when it last looked at the queue, after the create
      // arrived: wait for that. The create is then held, not run: still pending.
      QTRY_COMPARE_WITH_TIMEOUT(blockedReason(*gone), QStringLiteral("modal_dialog"), Timeout);
      QCOMPARE(queue(*gone, "pending"), 1);

      kept = stays->request("object.create", obj({{"type", "scalar"}, {"props", obj({{"name", "kept"}})}}));
      QCOMPARE(queue(*stays, "position"), 1);   // behind the orphan
    }
    // Once the server has dropped the closed connection's queue, nothing is ahead of "kept".
    QTRY_COMPARE_WITH_TIMEOUT(queue(*stays, "position"), 0, Timeout);

    dialog->close();
    QVERIFY(stays->waitFor(kept).toObject().contains("result"));
    QCOMPARE(result(stays->call("object.list", obj({{"name", "kept"}}))).value("objects").toArray().size(), 1);
    QCOMPARE(result(stays->call("object.list", obj({{"name", "orphan"}}))).value("objects").toArray().size(), 0);
  }

  // ---- The kst binary

  void headlessOwnedProcess() {
    const QString kst = QDir(QCoreApplication::applicationDirPath()).filePath("kst");
    if (!QFileInfo(kst).isExecutable()) {
      QSKIP("the kst binary was not built");
    }
    const QString path = _dir.filePath("owned.sock");
    QProcess process;
    process.setProcessChannelMode(QProcess::ForwardedChannels);
    process.start(kst, {"--headless", "--ipc-socket", path, "--ipc-owned"});
    QVERIFY(process.waitForStarted());
    QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(path), Timeout);
    {
      Client c(path);
      QVERIFY(c.connected());
      const QJsonObject hello = result(c.hello());
      QCOMPARE(hello.value("session").toObject().value("headless").toBool(), true);
      QCOMPARE(hello.value("instance").toObject().value("pid").toInteger(), process.processId());
      QVERIFY(result(c.call("object.create", obj({{"type", "generated_vector"}}))).contains("handle"));
    }
    // The owner went away: kst exits, removing its socket.
    QVERIFY(finishes(process));
    QCOMPARE(process.exitStatus(), QProcess::NormalExit);
    QCOMPARE(process.exitCode(), 0);
    QVERIFY(!QFileInfo::exists(path));
  }

  void quitSendsClosing() {
    const QString kst = QDir(QCoreApplication::applicationDirPath()).filePath("kst");
    if (!QFileInfo(kst).isExecutable()) {
      QSKIP("the kst binary was not built");
    }
    const QString path = _dir.filePath("quit.sock");
    QProcess process;
    process.setProcessChannelMode(QProcess::ForwardedChannels);
    process.start(kst, {"--headless", "--ipc-socket", path});
    QVERIFY(process.waitForStarted());
    QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(path), Timeout);
    Client a(path);
    Client b(path);
    a.hello();
    b.hello();
    a.call("object.create", obj({{"type", "generated_vector"}}));   // unsaved changes: no question asked
    QVERIFY(a.call("session.quit").contains("result"));
    QVERIFY(b.waitForDisconnect());
    bool closing = false;
    for (const QJsonObject &e : b.events()) {
      closing = closing || (e.value("method").toString() == QLatin1String("session.closing")
                            && e.value("params").toObject().value("reason").toString() == QLatin1String("quit"));
    }
    QVERIFY(closing);
    QVERIFY(finishes(process));
    QCOMPARE(process.exitCode(), 0);
  }

  // ---- section 13 ----

  void parentsAreExplicit() {
    auto c = connectClient();
    const QString p = createObject(*c, "plot", obj({{"pos", QJsonArray{0.5, 0.5}}, {"size", QJsonArray{0.8, 0.8}}}));
    // A label placed wholly inside the plot stays on the tab: no parent, no parenting by geometry.
    const QString onTab = createObject(*c, "label", obj({{"text", "free"}, {"pos", QJsonArray{0.5, 0.5}}}));
    QVERIFY(viewItem(onTab));
    QCOMPARE(viewItem(onTab)->parentViewItem(), nullptr);
    QVERIFY(getProp(*c, onTab, "parent").isNull());
    const QString in = createObject(*c, "label", obj({{"text", "in"}, {"parent", p}}));
    QCOMPARE(plotOf(viewItem(in)), qobject_cast<PlotItem *>(viewItem(p)));
    QCOMPARE(getProp(*c, in, "parent").toString(), p);
    // Read-write: onto the tab and back, keeping its place on the tab.
    const QJsonValue pos = getProp(*c, in, "pos");
    QVERIFY(setProps(*c, in, obj({{"parent", QJsonValue::Null}})).contains("result"));
    QCOMPARE(viewItem(in)->parentViewItem(), nullptr);
    QCOMPARE(getProp(*c, in, "pos"), pos);
    QVERIFY(setProps(*c, onTab, obj({{"parent", p}})).contains("result"));
    QVERIFY(plotOf(viewItem(onTab)));
    // A child outside its parent is allowed.
    const QString box = createObject(*c, "box", obj({{"parent", p}, {"pos", QJsonArray{0.98, 0.98}},
                                                 {"size", QJsonArray{0.2, 0.2}}}));
    QVERIFY(plotOf(viewItem(box)));
    // No item can be its own ancestor.
    const QString outer = createObject(*c, "box", obj({{"pos", QJsonArray{0.3, 0.3}}}));
    const QString inner = createObject(*c, "box", obj({{"parent", outer}}));
    QCOMPARE(errorName(setProps(*c, outer, obj({{"parent", inner}}))), QStringLiteral("invalid_params"));
    // Children go with their parent.
    QVERIFY(c->call("object.delete", obj({{"handle", p}})).contains("result"));
    QCOMPARE(errorName(c->call("object.get", obj({{"handle", box}}))), QStringLiteral("no_such_object"));
    QCOMPARE(errorName(c->call("object.get", obj({{"handle", onTab}}))), QStringLiteral("no_such_object"));
  }

  void dataPosFollowsLogAxes() {
    auto c = connectClient();
    QJsonArray xs, ys;
    for (int i = 1; i <= 100; ++i) {
      xs << double(i);
      ys << double(i) * i;
    }
    const QString x = createObject(*c, "editable_vector", obj({{"values", xs}}));
    const QString y = createObject(*c, "editable_vector", obj({{"values", ys}}));
    const QString curve = createObject(*c, "curve", obj({{"x", x}, {"y", y}}));
    const QString p = createObject(*c, "plot", obj({{"pos", QJsonArray{0.5, 0.5}}, {"size", QJsonArray{1.0, 1.0}},
                                                {"y_log", true}}));
    QVERIFY(c->call("object.call", obj({{"handle", p}, {"method", "add"}, {"args", obj({{"object", curve}})}}))
                .contains("result"));
    c->call("session.wait_for_data");
    const QString l = createObject(*c, "label", obj({{"text", "here"}, {"parent", p}, {"data_pos", QJsonArray{50, 100}}}));
    QVERIFY(getProp(*c, l, "lock_to_data").toBool());
    LabelItem *label = qobject_cast<LabelItem *>(viewItem(l));
    QVERIFY(label);
    PlotItem *plot = qobject_cast<PlotItem *>(viewItem(p));
    auto anchor = [&]() { return label->mapToScene(label->rect().bottomLeft()); };
    QVERIFY((anchor() - sceneAt(plot, 50, 100)).manhattanLength() < 2);
    // Zoom: on a log axis the label stays at the same data point (it drifted with the old
    // linear formula).
    QVERIFY(setProps(*c, p, obj({{"x_range", QJsonArray{0, 200}}, {"y_range", QJsonArray{1, 1e5}}})).contains("result"));
    QVERIFY((anchor() - sceneAt(plot, 50, 100)).manhattanLength() < 2);
    const QJsonArray dp = getProp(*c, l, "data_pos").toArray();
    QVERIFY(std::abs(dp.at(0).toDouble() - 50) < 0.5);
    QVERIFY(std::abs(std::log10(dp.at(1).toDouble()) - 2) < 0.02);
    // pos and data_pos together are refused.
    QCOMPARE(errorName(setProps(*c, l, obj({{"pos", QJsonArray{0.1, 0.1}}, {"data_pos", QJsonArray{1, 1}}}))),
             QStringLiteral("invalid_params"));
  }

  void sharedAxisBox() {
    auto c = connectClient();
    const QString p1 = createObject(*c, "plot", obj({{"pos", QJsonArray{0.25, 0.5}}, {"size", QJsonArray{0.5, 1.0}}}));
    const QString p2 = createObject(*c, "plot", obj({{"pos", QJsonArray{0.75, 0.5}}, {"size", QJsonArray{0.5, 1.0}}}));
    const QString box = createObject(*c, "shared_axis_box", obj({{"plots", QJsonArray{p1, p2}}, {"share_x", false},
                                                             {"share_y", true}}));
    SharedAxisBoxItem *b = qobject_cast<SharedAxisBoxItem *>(viewItem(box));
    QVERIFY(b);
    QCOMPARE(viewItem(p1)->parentViewItem(), b);
    QCOMPARE(viewItem(p2)->parentViewItem(), b);
    QVERIFY(!b->isXAxisShared());
    QVERIFY(b->isYAxisShared());
    QCOMPARE(getProp(*c, p1, "shared_axis_box").toString(), box);
    // Deleting the box puts the plots back on the tab.
    QVERIFY(c->call("object.delete", obj({{"handle", box}})).contains("result"));
    QVERIFY(viewItem(p1));
    QCOMPARE(viewItem(p1)->parentViewItem(), nullptr);
    QVERIFY(getProp(*c, p2, "shared_axis_box").isNull());

    // A box made before its plots have data: the axis not shared still follows the data.
    const QString v = createObject(*c, "generated_vector", obj({{"from", -3}, {"to", 5}, {"num_samples", 50}}));
    const QString curve = createObject(*c, "curve", obj({{"x", v}, {"y", v}}));
    const QString p3 = createObject(*c, "plot", obj({{"pos", QJsonArray{0.5, 0.25}}, {"size", QJsonArray{1.0, 0.5}},
                                                       {"x_zoom_mode", "auto"}, {"y_zoom_mode", "auto"}}));
    const QString p4 = createObject(*c, "plot", obj({{"pos", QJsonArray{0.5, 0.75}}, {"size", QJsonArray{1.0, 0.5}},
                                                       {"x_zoom_mode", "auto"}, {"y_zoom_mode", "auto"}}));
    for (const QString &p : {p3, p4}) {
      QVERIFY(c->call("object.call", obj({{"handle", p}, {"method", "add"}, {"args", obj({{"object", curve}})}}))
                  .contains("result"));
    }
    createObject(*c, "shared_axis_box", obj({{"plots", QJsonArray{p3, p4}}, {"share_x", true}, {"share_y", false}}));
    c->call("session.wait_for_data");
    for (const QString &p : {p3, p4}) {
      QCOMPARE(getProp(*c, p, "y_zoom_mode").toString(), QStringLiteral("auto"));
      const QJsonArray y = getProp(*c, p, "y_range").toArray();
      QVERIFY2(y.at(0).toDouble() <= -3 && y.at(1).toDouble() >= 5, qPrintable(p));
    }
  }

  void newPlotsCopyLookOnly() {
    // A new plot looks like the plots already on its tab, but does not take how they map
    // data: a zoomed or log plot does not make the next plot fixed or log.
    auto c = connectClient();
    const int tab = result(c->call("session.add_tab", obj({{"name", "look"}}))).value("index").toInt();
    const QString a = createObject(*c, "plot", obj({{"tab", tab}}));
    QVERIFY(setProps(*c, a, obj({{"y_range", QJsonArray{-1, 1}}, {"x_log", true}, {"y_major_grid", true},
                                 {"y_reversed", true}})).contains("result"));
    QCOMPARE(getProp(*c, a, "y_zoom_mode").toString(), QStringLiteral("fixed"));
    const QString b = createObject(*c, "plot", obj({{"tab", tab}}));
    QCOMPARE(getProp(*c, b, "y_zoom_mode").toString(), QStringLiteral("auto"));
    QCOMPARE(getProp(*c, b, "x_log").toBool(), false);
    QCOMPARE(getProp(*c, b, "y_reversed").toBool(), false);
    QCOMPARE(getProp(*c, b, "y_major_grid").toBool(), true);
  }

  void viewItemsSaveAndOpen() {
    auto c = connectClient();
    const QString p = createObject(*c, "plot", obj({{"pos", QJsonArray{0.5, 0.5}}, {"size", QJsonArray{0.8, 0.8}}}));
    createObject(*c, "label", obj({{"text", "kept"}, {"parent", p}, {"pos", QJsonArray{0.4, 0.4}}, {"font_size", 14}}));
    createObject(*c, "circle", obj({{"pos", QJsonArray{0.1, 0.9}}, {"fill_color", "#ff0000"}, {"fill_style", "solid"}}));
    createObject(*c, "arrow", obj({{"start", QJsonArray{0.1, 0.1}}, {"end", QJsonArray{0.3, 0.2}}}));
    const QString file = _dir.filePath("items.kst");
    QVERIFY(c->call("session.save", obj({{"file", file}})).contains("result"));
    QVERIFY(c->call("session.clear").contains("result"));
    QVERIFY(c->call("session.open", obj({{"file", file}})).contains("result"));
    auto handles = [&](const QString &type) {
      QStringList out;
      for (const QJsonValue &o : result(c->call("object.list", obj({{"type", type}}))).value("objects").toArray()) {
        out << o.toObject().value("handle").toString();
      }
      return out;
    };
    const QStringList labels = handles("label");
    QCOMPARE(labels.size(), 1);
    QCOMPARE(getProp(*c, labels[0], "text").toString(), QStringLiteral("kept"));
    QVERIFY(plotOf(viewItem(labels[0])));
    QCOMPARE(handles("circle").size(), 1);
    QCOMPARE(getProp(*c, handles("circle")[0], "fill_color").toString(), QStringLiteral("#ff0000"));
    QCOMPARE(handles("arrow").size(), 1);
  }

  void asciiOptionsAreSticky() {
    auto c = connectClient();
    const QString asciiFile = _dir.filePath("commented.dat");
    {
      QFile f(asciiFile);
      QVERIFY(f.open(QIODevice::WriteOnly));
      f.write("# a comment\n");
      for (int i = 1; i <= 100; ++i) {
        f.write(QByteArray::number(i) + ' ' + QByteArray::number(i * i) + '\n');
      }
    }
    const int before = asciiFilesInSettings();
    const QString ds = createObject(*c, "ascii_source", obj({{"file", asciiFile}, {"comment_delimiters", "#"},
                                                         {"data_line", 2}}));
    QVERIFY(!ds.isEmpty());
    QCOMPARE(getProp(*c, ds, "data_line").toInt(), 2);
    // Written to kst's settings for that file, as the dialog does.
    QCOMPARE(asciiFilesInSettings(), before + 1);
    const QString v = createObject(*c, "data_vector", obj({{"data_source", ds}, {"field", "Column 1"}}));
    c->call("session.wait_for_data");
    QCOMPARE(getProp(*c, v, "length").toInt(), 100);
    // Bad values are refused, and change nothing.
    QCOMPARE(errorName(setProps(*c, ds, obj({{"data_line", 0}}))), QStringLiteral("invalid_params"));
    QCOMPARE(getProp(*c, ds, "data_line").toInt(), 2);
    // Opening a .kst carries its options but never writes settings.
    const QString file = _dir.filePath("ascii.kst");
    QVERIFY(c->call("session.save", obj({{"file", file}})).contains("result"));
    QVERIFY(c->call("session.clear").contains("result"));
    // Change this file's saved data line behind kst's back: opening must leave it alone.
    QSettings &cfg = Kst::createSettings("data");
    QString key;
    for (const QString &k : cfg.allKeys()) {
      if (k.contains(QLatin1String("commented.dat")) && k.endsWith(QLatin1String("/Data Start"))) {
        key = k;
      }
    }
    QVERIFY(!key.isEmpty());
    cfg.setValue(key, 5);
    cfg.sync();
    QVERIFY(c->call("session.open", obj({{"file", file}})).contains("result"));
    c->call("session.wait_for_data");
    cfg.sync();
    QCOMPARE(cfg.value(key).toInt(), 5);
    QCOMPARE(asciiFilesInSettings(), before + 1);
    const QJsonArray sources = result(c->call("object.list", obj({{"type", "ascii_source"}}))).value("objects").toArray();
    QCOMPARE(sources.size(), 1);
    QCOMPARE(getProp(*c, sources[0].toObject().value("handle").toString(), "data_line").toInt(), 2);
  }

  void sourceOptionsWrongPlugin() {
    auto c = connectClient();
    const QString asciiFile = _data;
    const QString ds = createObject(*c, "ascii_source", obj({{"file", asciiFile}}));
    QVERIFY(!ds.isEmpty());
    // Asking for the same file as another plugin's source.
    const QJsonObject r = c->call("object.create", obj({{"type", "ipc_source"}, {"props", obj({{"file", _data}})}}));
    QVERIFY(r.contains("error"));
  }
};


int main(int argc, char **argv) {
  QTemporaryDir settings;
  // Kst's settings and the plugins' go to a temporary directory, never the user's own; so do the
  // runtime directory and any child kst's settings.
  qputenv("XDG_CONFIG_HOME", settings.path().toLocal8Bit());
  qputenv("XDG_RUNTIME_DIR", settings.path().toLocal8Bit());
  QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, settings.path());
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
  // No real printer.
  qputenv("CUPS_SERVER", QFile::encodeName(settings.filePath("no-cups-here.sock")));
  qputenv("PRINTER", "");
  qputenv("LPDEST", "");
  Kst::Application application(argc, argv);
  Q_INIT_RESOURCE(icons);
  application.initMainWindow();
  // The server runs requests whatever the interactive flag says; keep it as offscreen sets it.
  TestIpcServer test;
  return QTest::qExec(&test, argc, argv);
}

#include "testipcserver.moc"
