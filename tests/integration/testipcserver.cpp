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

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include <functional>
#include <memory>

#include "application.h"
#include "applicationsettingsdialog.h"
#include "config.h"
#include "document.h"
#include "interactive.h"
#include "ipcprotocol.h"
#include "ipcserver.h"
#include "mainwindow.h"
#include "objectstore.h"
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
    void send(const QJsonValue &message) {
      const QByteArray json = message.isArray() ? QJsonDocument(message.toArray()).toJson(QJsonDocument::Compact)
                                                : QJsonDocument(message.toObject()).toJson(QJsonDocument::Compact);
      sendRaw(Ipc::encodeFrame(json));
    }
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
            return true;
          }
        }
        return false;
      };
      if (!take()) {
        QTest::qWaitFor(take, timeout);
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
      p.insert("protocol_versions", QJsonArray{"0.1"});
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
        _buffer.remove(0, 4 + length);
        const QJsonDocument doc = QJsonDocument::fromJson(json);
        _inbox << (doc.isArray() ? QJsonValue(doc.array()) : QJsonValue(doc.object()));
      }
    }

    QLocalSocket _socket;
    bool _connected = false;
    QByteArray _buffer;
    QList<QJsonValue> _inbox;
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

    Ipc::Server::Options options;
    options.socketPath = _socket;
    _server = std::make_unique<Ipc::Server>(options);
    QVERIFY(_server->start());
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
    QCOMPARE(res.value("protocol_version").toString(), QStringLiteral("0.1"));
    QVERIFY(res.value("client_id").toInt() > 0);
    QCOMPARE(res.value("kst_version").toString(), QStringLiteral(KSTVERSION));
    QCOMPARE(res.value("session").toObject().value("private").toBool(), true);
    QCOMPARE(res.value("session").toObject().value("socket").toString(), _socket);
    QCOMPARE(res.value("limits").toObject().value("max_json_length").toDouble(), double(Ipc::MaxJsonLength));
    QVERIFY(result(c->call("session.info")).value("clients").toInt() >= 1);
  }

  void versionMismatch() {
    auto c = connectClient(false);
    const QJsonObject r = c->call("hello", obj({{"protocol_versions", QJsonArray{"0.2", "1.0"}}}));
    QCOMPARE(errorName(r), QStringLiteral("version_mismatch"));
    QCOMPARE(errorCode(r), 1);
    const QJsonObject data = r.value("error").toObject().value("data").toObject();
    QCOMPARE(data.value("server_version").toString(), QStringLiteral("0.1"));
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
    QTest::newRow("blobs") << (u32(8) + u32(2) + QByteArray("{}xx"));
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
    QCOMPARE(d.value("protocol_version").toString(), QStringLiteral("0.1"));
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
    // A client that goes away with requests still queued does not upset the others.
    auto *dialog = new ApplicationSettingsDialog(window());
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->open();
    {
      auto gone = connectClient();
      gone->request("object.create", obj({{"type", "scalar"}, {"props", obj({{"name", "orphan"}})}}));
      QTest::qWait(100);
    }
    dialog->close();
    auto c = connectClient();
    QCOMPARE(result(c->call("object.list", obj({{"name", "orphan"}}))).value("objects").toArray().size(), 0);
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
