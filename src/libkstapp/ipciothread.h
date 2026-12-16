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

#ifndef KST_IPCIOTHREAD_H
#define KST_IPCIOTHREAD_H

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QString>

#include <deque>

#include "ipcprotocol.h"
#include "kstapp_export.h"

class QLocalServer;
class QLocalSocket;
class QTimer;

namespace Kst {
namespace Ipc {

class Shared;

// The I/O side of the IPC server (section 6.1).  It lives in its own thread
// and owns the listening socket and every connection: framing, JSON parsing
// and serialization, hello, ping and cancel.  Every other request is queued
// in Shared for the GUI thread, which hands the response back through
// send().  It never touches a kst object.
class KSTAPP_EXPORT IoServer : public QObject {
  Q_OBJECT
  public:
    IoServer(Shared *shared, const QString &socketPath, bool owned);
    ~IoServer() override;

  public Q_SLOTS:
    // Starts listening; reports the outcome with listening().
    void start();
    // Sends a response (a JSON object or array) to a connection; dropped if
    // the connection has gone.
    void send(quint64 connection, const QByteArray &json, const QList<QByteArray> &blobs = {});
    // Answers the jobs a cancel removed, and others that will never run.
    void sendError(quint64 connection, const QJsonValue &id, int code, const QString &message);
    // Sends an event to every connection that said hello.
    void broadcast(const QByteArray &json);
    // Sends closingEvent to everyone, closes every connection and the
    // listening socket (which removes the socket file).
    void shutdown(const QByteArray &closingEvent);
    // session.watch (section 10.1): turns a connection's notifications on
    // or off; -1 leaves one as it is.
    void setWatch(quint64 connection, int data, int ui);
    // Marks data.changed and/or ui.changed pending for every connection
    // watching them, and sends what a connection can take now.
    void notify(bool data, bool ui, qint64 serial, qint64 generation);
    // Queues an event of section 12 (action.triggered, view.clicked,
    // view.range_changed) for one connection and sends what it can take now
    // (section 12.5).
    void queueEvent(quint64 connection, const QString &method, const QJsonObject &params);

  Q_SIGNALS:
    void listening(bool ok, const QString &error);
    void jobQueued();
    void connectionClosed(quint64 connection);
    // --ipc-owned: the owner disconnected, or nobody connected in time.
    void ownerGone();

  private Q_SLOTS:
    void newConnection();
    void readyRead();
    void disconnected();

  private:
    struct Connection {
      quint64 id = 0;
      QLocalSocket *socket = nullptr;
      FrameReader reader;
      bool hello = false;
      // Notifications (section 10.1): one pending flag of each kind.
      bool watchData = false;
      bool watchUi = false;
      bool pendingData = false;
      bool pendingUi = false;
      // Events of section 12, in order; at most MaxQueuedEvents.
      std::deque<std::pair<QString, QJsonObject>> events;
      qint64 dropped = 0;
    };

    void handleFrame(Connection *c, const QByteArray &json, const QList<QByteArray> &blobs);
    void handleHello(Connection *c, const QJsonValue &id, const QJsonObject &params);
    void handleCancel(Connection *c, const QJsonValue &id, const QJsonObject &params);
    void write(Connection *c, const QJsonObject &message);
    void writeRaw(Connection *c, const QByteArray &json, const QList<QByteArray> &blobs = {});
    void protocolError(Connection *c, const QString &message);
    void closeConnection(Connection *c);
    void flushNotifications(Connection *c);

    Shared *_shared;
    QString _socketPath;
    bool _owned;
    quint64 _owner = 0;
    QLocalServer *_server = nullptr;
    QTimer *_ownerTimer = nullptr;
    QHash<quint64, Connection *> _connections;
    quint64 _nextId = 1;
    qint64 _serial = 0;
    qint64 _generation = 0;
};

}
}

#endif

// vim: ts=2 sw=2 et
