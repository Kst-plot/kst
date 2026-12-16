/***************************************************************************
 *                                                                         *
 *   copyright : (C) 2026 The University of Toronto                        *
 *                   netterfield@astro.utoronto.ca                         *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#include "ipciothread.h"
#include "ipcqueue.h"
#include "ipcstream.h"

#include <QDebug>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QTimer>

#ifdef Q_OS_LINUX
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace Kst {
namespace Ipc {

// With --ipc-owned, kst exits if nobody connects within this time.
static const int OwnerConnectTimeoutMs = 30000;

// Notifications wait while a client has more than this not yet read
// (section 10.1).
static const qint64 NotificationBacklog = 64 * 1024;
// Section 12.5: unsent action and click events kept per connection.
static const size_t MaxQueuedEvents = 1000;

IoServer::IoServer(Shared *shared, const QString &socketPath, bool owned)
  : _shared(shared), _socketPath(socketPath), _owned(owned) {
}

IoServer::~IoServer() {
  qDeleteAll(_connections);
}

void IoServer::start() {
  _server = new QLocalServer(this);
  _server->setSocketOptions(QLocalServer::UserAccessOption);
  connect(_server, &QLocalServer::newConnection, this, &IoServer::newConnection);
  QLocalServer::removeServer(_socketPath);
  if (!_server->listen(_socketPath)) {
    emit listening(false, _server->errorString());
    return;
  }
  if (_owned) {
    _ownerTimer = new QTimer(this);
    _ownerTimer->setSingleShot(true);
    connect(_ownerTimer, &QTimer::timeout, this, &IoServer::ownerGone);
    _ownerTimer->start(OwnerConnectTimeoutMs);
  }
  emit listening(true, QString());
}

static bool peerIsSameUser(QLocalSocket *socket) {
#ifdef Q_OS_LINUX
  struct ucred cred;
  socklen_t len = sizeof(cred);
  if (getsockopt(int(socket->socketDescriptor()), SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0) {
    return false;
  }
  return cred.uid == getuid();
#else
  Q_UNUSED(socket)
  return true;   // the socket's 0700 permissions are the only check here
#endif
}

void IoServer::newConnection() {
  while (QLocalSocket *socket = _server->nextPendingConnection()) {
    if (!peerIsSameUser(socket)) {
      qWarning() << "kst IPC: refused a connection from another user";
      socket->abort();
      socket->deleteLater();
      continue;
    }
    Connection *c = new Connection;
    c->id = _nextId++;
    c->socket = socket;
    socket->setProperty("kstIpcConnection", QVariant::fromValue(c->id));
    _connections.insert(c->id, c);
    _shared->connections.fetch_add(1);
    connect(socket, &QLocalSocket::readyRead, this, &IoServer::readyRead);
    connect(socket, &QLocalSocket::disconnected, this, &IoServer::disconnected);
    connect(socket, &QLocalSocket::bytesWritten, this, [this, id = c->id]() {
      if (Connection *conn = _connections.value(id)) {
        flushNotifications(conn);
      }
    });
    if (_owned && _owner == 0) {
      _owner = c->id;
      if (_ownerTimer) {
        _ownerTimer->stop();
      }
    }
    // Data may have arrived with the connection.
    if (socket->bytesAvailable() > 0) {
      QMetaObject::invokeMethod(socket, "readyRead", Qt::QueuedConnection);
    }
  }
}

void IoServer::readyRead() {
  QLocalSocket *socket = qobject_cast<QLocalSocket *>(sender());
  if (!socket) {
    return;
  }
  Connection *c = _connections.value(socket->property("kstIpcConnection").toULongLong());
  if (!c) {
    return;
  }
  c->reader.append(socket->readAll());
  forever {
    QByteArray json;
    QList<QByteArray> blobs;
    QString error;
    FrameReader::Status status = c->reader.next(&json, &blobs, &error);
    if (status == FrameReader::NeedMore) {
      break;
    }
    if (status == FrameReader::Bad) {
      protocolError(c, error);
      return;
    }
    handleFrame(c, json, blobs);
    if (!_connections.contains(c->id)) {
      return;   // closed while handling
    }
  }
}

void IoServer::disconnected() {
  QLocalSocket *socket = qobject_cast<QLocalSocket *>(sender());
  if (!socket) {
    return;
  }
  Connection *c = _connections.value(socket->property("kstIpcConnection").toULongLong());
  if (c) {
    closeConnection(c);
  }
}

void IoServer::closeConnection(Connection *c) {
  const quint64 id = c->id;
  _connections.remove(id);
  _shared->connections.fetch_sub(1);
  _shared->dropConnection(id);
  c->socket->disconnect(this);
  c->socket->abort();
  c->socket->deleteLater();
  delete c;
  emit connectionClosed(id);
  if (_owned && id == _owner) {
    emit ownerGone();
  }
}

void IoServer::protocolError(Connection *c, const QString &message) {
  QJsonObject params;
  params.insert(QStringLiteral("message"), message);
  const quint64 id = c->id;
  write(c, eventMessage(QStringLiteral("protocol_error"), params));
  if (_connections.contains(id)) {
    c->socket->flush();   // may close it: see shutdown()
  }
  if (_connections.contains(id)) {
    closeConnection(c);
  }
}

void IoServer::writeRaw(Connection *c, const QByteArray &json, const QList<QByteArray> &blobs) {
  c->socket->write(encodeFrame(json, blobs));
  if (c->socket->bytesToWrite() > MaxOutputBuffer) {
    qWarning() << "kst IPC: dropping client" << c->id << _shared->clientName(c->id)
               << "- it is not reading its replies";
    closeConnection(c);
  }
}

void IoServer::write(Connection *c, const QJsonObject &message) {
  writeRaw(c, QJsonDocument(message).toJson(QJsonDocument::Compact));
}

void IoServer::send(quint64 connection, const QByteArray &json, const QList<QByteArray> &blobs) {
  if (Connection *c = _connections.value(connection)) {
    writeRaw(c, json, blobs);
  }
}

void IoServer::sendError(quint64 connection, const QJsonValue &id, int code, const QString &message) {
  if (Connection *c = _connections.value(connection)) {
    write(c, errorResponse(id, Error{ErrorCode(code), message, QJsonObject()}));
  }
}

void IoServer::broadcast(const QByteArray &json) {
  const auto connections = _connections.values();
  for (Connection *c : connections) {
    if (c->hello) {
      writeRaw(c, json);
    }
  }
}

void IoServer::setWatch(quint64 connection, int data, int ui) {
  Connection *c = _connections.value(connection);
  if (!c) {
    return;
  }
  if (data >= 0) {
    c->watchData = data;
    if (!data) {
      c->pendingData = false;
    }
  }
  if (ui >= 0) {
    c->watchUi = ui;
    if (!ui) {
      c->pendingUi = false;
    }
  }
}

void IoServer::notify(bool data, bool ui, qint64 serial, qint64 generation) {
  _serial = serial;
  _generation = generation;
  const auto ids = _connections.keys();
  for (quint64 id : ids) {
    Connection *c = _connections.value(id);
    if (!c || !c->hello) {
      continue;
    }
    if (data && c->watchData) {
      c->pendingData = true;
    }
    if (ui && c->watchUi) {
      c->pendingUi = true;
    }
    flushNotifications(c);
  }
}

void IoServer::queueEvent(quint64 connection, const QString &method, const QJsonObject &params) {
  Connection *c = _connections.value(connection);
  if (!c || !c->hello) {
    return;
  }
  if (method == QLatin1String("view.range_changed")) {
    // Latest wins: merge into an unsent one (12.2.2).
    for (auto &e : c->events) {
      if (e.first != method) {
        continue;
      }
      QJsonArray plots = e.second.value(QStringLiteral("plots")).toArray();
      for (const QJsonValue &p : params.value(QStringLiteral("plots")).toArray()) {
        const QString handle = p.toObject().value(QStringLiteral("plot")).toString();
        bool replaced = false;
        for (int i = 0; i < plots.size(); ++i) {
          if (plots.at(i).toObject().value(QStringLiteral("plot")).toString() == handle) {
            plots.replace(i, p);
            replaced = true;
          }
        }
        if (!replaced) {
          plots.append(p);
        }
      }
      if (e.second.value(QStringLiteral("generation")) != params.value(QStringLiteral("generation"))) {
        plots = params.value(QStringLiteral("plots")).toArray();   // handles of an old session mean nothing
      }
      e.second = params;
      e.second.insert(QStringLiteral("plots"), plots);
      flushNotifications(c);
      return;
    }
  }
  c->events.emplace_back(method, params);
  while (c->events.size() > MaxQueuedEvents) {
    c->events.pop_front();
    ++c->dropped;
  }
  flushNotifications(c);
}

void IoServer::flushNotifications(Connection *c) {
  const quint64 id = c->id;
  while (!c->events.empty() && c->socket->bytesToWrite() <= NotificationBacklog) {
    auto e = std::move(c->events.front());
    c->events.pop_front();
    if (c->dropped > 0) {
      e.second.insert(QStringLiteral("dropped"), double(c->dropped));
      c->dropped = 0;
    }
    write(c, eventMessage(e.first, e.second));
    if (!_connections.contains(id)) {
      return;
    }
  }
  if (!(c->pendingData || c->pendingUi) || c->socket->bytesToWrite() > NotificationBacklog) {
    return;
  }
  if (c->pendingData) {
    c->pendingData = false;
    QJsonObject params;
    params.insert(QStringLiteral("serial"), double(_serial));
    params.insert(QStringLiteral("generation"), double(_generation));
    write(c, eventMessage(QStringLiteral("data.changed"), params));
  }
  if (!_connections.contains(id)) {
    return;
  }
  if (c->pendingUi) {
    c->pendingUi = false;
    QJsonObject params;
    params.insert(QStringLiteral("generation"), double(_generation));
    write(c, eventMessage(QStringLiteral("ui.changed"), params));
  }
}

void IoServer::shutdown(const QByteArray &closingEvent) {
  // By id: flush() and waitForBytesWritten() can emit disconnected() for a
  // client that has already hung up (one that asked to quit, say), and
  // disconnected() closes and deletes its Connection.
  const auto ids = _connections.keys();
  for (quint64 id : ids) {
    Connection *c = _connections.value(id);
    if (!c) {
      continue;
    }
    if (c->hello && !closingEvent.isEmpty()) {
      c->socket->write(encodeFrame(closingEvent));
    }
    c->socket->flush();
    if (_connections.contains(id)) {
      c->socket->waitForBytesWritten(200);
    }
    if (_connections.contains(id)) {
      closeConnection(c);
    }
  }
  if (_server) {
    _server->close();   // removes the socket file
  }
}

static bool validId(const QJsonValue &id) {
  if (id.isString()) {
    return true;
  }
  if (id.isDouble()) {
    const double d = id.toDouble();
    return d >= 0 && d == double(qint64(d));
  }
  return false;
}

void IoServer::handleFrame(Connection *c, const QByteArray &json, const QList<QByteArray> &blobs) {
  QJsonParseError parseError;
  QJsonDocument doc = QJsonDocument::fromJson(json, &parseError);
  if (parseError.error != QJsonParseError::NoError) {
    // QJsonDocument only parses objects and arrays; valid JSON of another
    // kind (5, "x", null) is an invalid request, not a parse error.
    const QJsonDocument wrapped = QJsonDocument::fromJson("[" + json + "]");
    if (wrapped.isArray() && wrapped.array().size() == 1) {
      write(c, errorResponse(QJsonValue::Null, Error{ErrorCode::InvalidRequest,
                                                     QStringLiteral("a message must be a JSON object or array"),
                                                     QJsonObject()}));
      return;
    }
    write(c, errorResponse(QJsonValue::Null,
                           Error{ErrorCode::ParseError,
                                 QStringLiteral("JSON parse error at offset %1: %2")
                                   .arg(parseError.offset).arg(parseError.errorString()),
                                 QJsonObject()}));
    return;
  }

  if (doc.isArray()) {
    const QJsonArray batch = doc.array();
    if (batch.isEmpty()) {
      write(c, errorResponse(QJsonValue::Null, Error{ErrorCode::InvalidRequest,
                                                     QStringLiteral("empty batch"), QJsonObject()}));
      return;
    }
    Job job;
    job.connection = c->id;
    job.message = batch;
    for (const QJsonValue &v : batch) {
      const QJsonObject r = v.toObject();
      const QString method = r.value(QStringLiteral("method")).toString();
      if (method == QLatin1String("hello") || method == QLatin1String("ping")
          || method == QLatin1String("cancel")) {
        write(c, errorResponse(QJsonValue::Null,
                               Error{ErrorCode::InvalidRequest,
                                     QStringLiteral("%1 cannot be part of a batch").arg(method),
                                     QJsonObject()}));
        return;
      }
      if (r.contains(QStringLiteral("id")) && validId(r.value(QStringLiteral("id")))) {
        job.ids.append(r.value(QStringLiteral("id")));
      }
      if (job.method.isEmpty()) {
        job.method = method;
      }
    }
    if (!c->hello) {
      write(c, errorResponse(QJsonValue::Null, Error{ErrorCode::HelloRequired,
                                                     QStringLiteral("send hello first"), QJsonObject()}));
      return;
    }
    job.method = QStringLiteral("batch (%1)").arg(job.method);
    job.blobs = blobs;
    _shared->push(std::move(job));
    emit jobQueued();
    return;
  }

  if (!doc.isObject()) {
    write(c, errorResponse(QJsonValue::Null, Error{ErrorCode::InvalidRequest,
                                                   QStringLiteral("a message must be a JSON object or array"),
                                                   QJsonObject()}));
    return;
  }

  // A single request.  Requests for the GUI thread are checked there in
  // full; here only what is needed to route them.
  const QJsonObject r = doc.object();
  const bool hasId = r.contains(QStringLiteral("id"));
  const QJsonValue id = r.value(QStringLiteral("id"));
  const QJsonValue replyId = (hasId && validId(id)) ? id : QJsonValue(QJsonValue::Null);
  const QJsonValue methodValue = r.value(QStringLiteral("method"));
  const QJsonValue paramsValue = r.value(QStringLiteral("params"));
  if (r.value(QStringLiteral("jsonrpc")) != QLatin1String("2.0") || !methodValue.isString()
      || (hasId && !validId(id))
      || !(paramsValue.isUndefined() || paramsValue.isObject())) {
    QString why = QStringLiteral("not a valid JSON-RPC 2.0 request");
    if (paramsValue.isArray()) {
      why = QStringLiteral("params must be an object (named parameters)");
    } else if (hasId && !validId(id)) {
      why = QStringLiteral("id must be a non-negative integer or a string");
    }
    write(c, errorResponse(replyId, Error{ErrorCode::InvalidRequest, why, QJsonObject()}));
    return;
  }
  const QString method = methodValue.toString();
  const QJsonObject params = paramsValue.toObject();

  if (!blobs.isEmpty() && (method == QLatin1String("ping") || method == QLatin1String("hello")
                           || method == QLatin1String("cancel"))) {
    // These take no arrays, so the blobs cannot be referred to (section 9.1).
    if (hasId) {
      write(c, errorResponse(id, Error{ErrorCode::InvalidParams,
                                       QStringLiteral("%1 takes no blobs; each blob must be referred to exactly once")
                                         .arg(method),
                                       QJsonObject()}));
    }
    return;
  }
  if (method == QLatin1String("ping")) {
    if (hasId) {
      write(c, resultResponse(id, _shared->status(c->id)));
    }
    return;
  }
  if (method == QLatin1String("hello")) {
    handleHello(c, hasId ? id : QJsonValue(QJsonValue::Undefined), params);
    return;
  }
  if (!c->hello) {
    if (hasId) {
      write(c, errorResponse(id, Error{ErrorCode::HelloRequired,
                                       QStringLiteral("send hello first"), QJsonObject()}));
    }
    return;
  }
  if (method == QLatin1String("cancel")) {
    handleCancel(c, hasId ? id : QJsonValue(QJsonValue::Undefined), params);
    return;
  }

  if (method == QLatin1String("stream.append") && _shared->connectionIdle(c->id)) {
    // Section 11.4: appends do not need the GUI thread.  Only when none of
    // this connection's requests waits for it, so they keep their order.
    try {
      const QJsonObject result = StreamRegistry::self()->append(c->id, params, blobs);
      if (hasId) {
        write(c, resultResponse(id, result));
      }
    } catch (Error &e) {
      if (!e.data.contains(QStringLiteral("method"))) {
        e.data.insert(QStringLiteral("method"), method);
      }
      if (hasId) {
        write(c, errorResponse(id, e));
      }
    } catch (const std::exception &e) {
      if (hasId) {
        write(c, errorResponse(id, Error{ErrorCode::Internal,
                                         QStringLiteral("internal error: %1").arg(QString::fromUtf8(e.what())),
                                         QJsonObject()}));
      }
    }
    return;
  }

  Job job;
  job.connection = c->id;
  job.message = r;
  if (hasId) {
    job.ids.append(id);
  }
  job.method = method;
  job.blobs = blobs;
  _shared->push(std::move(job));
  emit jobQueued();
}

void IoServer::handleHello(Connection *c, const QJsonValue &id, const QJsonObject &params) {
  const QJsonValue versionsValue = params.value(QStringLiteral("protocol_versions"));
  QStringList versions;
  bool valid = versionsValue.isArray();
  for (const QJsonValue &v : versionsValue.toArray()) {
    if (!v.isString()) {
      valid = false;
    }
    versions << v.toString();
  }
  if (!valid || versions.isEmpty()) {
    if (!id.isUndefined()) {
      QJsonObject data;
      data.insert(QStringLiteral("method"), QStringLiteral("hello"));
      data.insert(QStringLiteral("param"), QStringLiteral("protocol_versions"));
      write(c, errorResponse(id, Error{ErrorCode::InvalidParams,
                                       QStringLiteral("hello: protocol_versions must be a non-empty list of strings"),
                                       data}));
    }
    return;
  }
  const QString version = negotiateVersion(versions);
  if (version.isEmpty()) {
    if (!id.isUndefined()) {
      QJsonObject data;
      data.insert(QStringLiteral("server_version"), QString::fromLatin1(ProtocolVersion));
      data.insert(QStringLiteral("client_versions"), QJsonArray::fromStringList(versions));
      write(c, errorResponse(id, Error{ErrorCode::VersionMismatch,
                                       QStringLiteral("kst speaks protocol %1; the client speaks %2")
                                         .arg(QString::fromLatin1(ProtocolVersion), versions.join(QStringLiteral(", "))),
                                       data}));
    }
    return;
  }
  c->hello = true;
  // {"name", "version", "language"} (5.1); a plain string is taken as the name.
  const QJsonValue client = params.value(QStringLiteral("client"));
  _shared->setClientName(c->id, client.isString() ? client.toString()
                                                  : client.toObject().value(QStringLiteral("name")).toString());

  QJsonObject result = _shared->sessionInfo();
  result.insert(QStringLiteral("protocol_version"), version);
  result.insert(QStringLiteral("client_id"), double(c->id));
  QJsonObject limits;
  limits.insert(QStringLiteral("max_json_length"), double(MaxJsonLength));
  limits.insert(QStringLiteral("max_frame_length"), double(MaxFrameLength));
  limits.insert(QStringLiteral("max_blobs"), MaxBlobs);
  result.insert(QStringLiteral("limits"), limits);
  if (!id.isUndefined()) {
    write(c, resultResponse(id, result));
  }
}

void IoServer::handleCancel(Connection *c, const QJsonValue &id, const QJsonObject &params) {
  const QJsonValue ids = params.value(QStringLiteral("ids"));
  if (!ids.isArray()) {
    if (!id.isUndefined()) {
      QJsonObject data;
      data.insert(QStringLiteral("method"), QStringLiteral("cancel"));
      data.insert(QStringLiteral("param"), QStringLiteral("ids"));
      write(c, errorResponse(id, Error{ErrorCode::InvalidParams,
                                       QStringLiteral("cancel: ids must be a list"), data}));
    }
    return;
  }
  Shared::CancelResult r = _shared->cancel(c->id, ids.toArray());
  for (const Job &job : r.removed) {
    if (job.message.isArray()) {
      QJsonArray responses;
      for (const QJsonValue &each : job.ids) {
        responses.append(errorResponse(each, Error{ErrorCode::Cancelled,
                                                   QStringLiteral("cancelled before it started"),
                                                   QJsonObject()}));
      }
      if (!responses.isEmpty()) {
        writeRaw(c, QJsonDocument(responses).toJson(QJsonDocument::Compact));
      }
    } else if (!job.ids.isEmpty()) {
      write(c, errorResponse(job.ids.first(), Error{ErrorCode::Cancelled,
                                                    QStringLiteral("cancelled before it started"),
                                                    QJsonObject()}));
    }
  }
  if (!id.isUndefined()) {
    QJsonObject result;
    result.insert(QStringLiteral("cancelled"), r.cancelled);
    result.insert(QStringLiteral("not_found"), r.notFound);
    result.insert(QStringLiteral("running"), r.running);
    write(c, resultResponse(id, result));
  }
}

}
}

// vim: ts=2 sw=2 et
