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

#ifndef KST_IPCSERVER_H
#define KST_IPCSERVER_H

#include <QDateTime>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QString>
#include <QThread>
#include <QTimer>

#include <memory>

#include "kstapp_export.h"

namespace Kst {

class ObjectStore;

namespace Ipc {

class IoServer;
class Shared;
class Interaction;
struct Job;
struct Context;

// The scripting server (devel-docs/ipc_protocol.md).  It runs the I/O thread
// (IoServer) and, on the GUI thread, executes the queued requests one at a
// time between event loop iterations, subject to the interim execution gate.
class KSTAPP_EXPORT Server : public QObject {
  Q_OBJECT
  public:
    struct Options {
      bool enabled = true;     // --no-ipc turns it off
      QString socketPath;      // --ipc-socket: a private session
      bool owned = false;      // --ipc-owned
      bool headless = false;   // --headless
    };
    // Reads --no-ipc, --ipc-socket <path>, --ipc-owned and --headless.
    static Options optionsFromArguments(const QStringList &arguments);

    // $XDG_RUNTIME_DIR/kst, or /tmp/kst-<uid>.
    static QString runtimeDirectory();

    explicit Server(const Options &options, QObject *parent = nullptr);
    ~Server() override;

    // Starts listening.  Returns false (and logs why) if it cannot.
    bool start();
    QString socketPath() const { return _socketPath; }
    bool isListening() const { return _listening; }

    // Tells every client kst is quitting, then closes all connections.
    void shutdown();

  private Q_SLOTS:
    void schedule();
    void runNext();
    void heartbeat();
    void ownerGone();
    void connectionClosed(quint64 connection);
    // Notifications (section 10.1).
    void markChanged(bool data, bool ui);
    void sendNotifications();
    void checkUi();

  private:
    struct Gate {
      bool nested = false;          // inside a nested event loop: nothing runs
      bool writesBlocked = false;   // a modal kst dialog is open (e.g. Settings)
      QString dialog;
    };
    Gate gate() const;
    bool jobWrites(const Job &job) const;
    bool requestWrites(const QJsonObject &request) const;
    QByteArray execute(const Job &job, QList<QByteArray> *blobs);
    QJsonObject runRequest(Context &ctx, const QJsonObject &request, QHash<QString, QJsonValue> *batchResults,
                           const Gate &gate, bool *wrote, bool *changedSession);
    QJsonValue dispatch(Context &ctx, const QString &method, const QJsonObject &params, bool *changedSession);

    QJsonObject sessionSnapshot() const;
    QJsonObject sessionInfo() const;
    QJsonObject sessionGet(const QJsonObject &params) const;
    QJsonObject sessionSet(Context &ctx, const QJsonObject &params);
    QJsonObject describe(const QJsonObject &params) const;
    QJsonObject sessionExport(Context &ctx, const QJsonObject &params);
    QJsonObject sessionWatch(Context &ctx, const QJsonObject &params);
    QJsonValue streamMethod(Context &ctx, const QString &method, const QJsonObject &params);
    QJsonValue actionMethod(Context &ctx, const QString &method, const QJsonObject &params);
    QByteArray uiFingerprint() const;

    ObjectStore *store() const;

    Options _options;
    QString _socketPath;
    bool _listening = false;
    bool _shutDown = false;
    std::unique_ptr<Shared> _shared;
    IoServer *_io = nullptr;
    QThread _thread;
    QTimer _heartbeat;
    bool _scheduled = false;
    bool _executing = false;
    QDateTime _startTime;
    QDateTime _lastFocusTime;
    // Notifications: what is pending for the next sendNotifications(), and
    // the connections that watch the view (polled every 100 ms).
    bool _pendingData = false;
    bool _pendingUi = false;
    bool _notifyScheduled = false;
    QSet<quint64> _uiWatchers;
    QTimer _uiTimer;
    QByteArray _uiPrint;
    // Client actions, clicks and zooms (section 12).
    Interaction *_interaction = nullptr;
};

}
}

#endif

// vim: ts=2 sw=2 et
