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

#ifndef KST_IPCQUEUE_H
#define KST_IPCQUEUE_H

#include <QByteArray>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QMutex>
#include <QString>

#include <atomic>
#include <deque>
#include <functional>
#include <optional>

#include "kstapp_export.h"

namespace Kst {
namespace Ipc {

// Milliseconds on a monotonic clock.
KSTAPP_EXPORT qint64 monotonicMs();

// One frame's worth of work for the GUI thread: a single request or a batch.
struct KSTAPP_EXPORT Job {
  quint64 connection = 0;
  QJsonValue message;        // a request object or a batch array
  QList<QJsonValue> ids;     // the ids of the requests in it
  QString method;            // the (first) method, for status reports
  QList<QByteArray> blobs;   // the frame's binary attachments (section 9)
};

// State shared by the I/O thread and the GUI thread: the per-connection
// request queues and what the GUI thread is doing.  Every member function is
// thread-safe.
class KSTAPP_EXPORT Shared {
  public:
    // I/O thread: queue a job.
    void push(Job job);

    // GUI thread: take the next job, going round the connections in turn.
    // canRun says whether a connection's next job may start now (the
    // execution gate); a connection whose next job may not start is skipped,
    // and its later jobs wait behind it.
    std::optional<Job> take(const std::function<bool(const Job &)> &canRun);
    void finished();   // GUI thread: the job taken last is done
    bool hasQueued() const;
    // No job of this connection is queued or running (section 11.4: its
    // stream.append may then run on the I/O thread).
    bool connectionIdle(quint64 connection) const;

    struct CancelResult {
      QList<Job> removed;   // jobs to answer with "cancelled"
      QJsonArray cancelled, notFound, running;
    };
    CancelResult cancel(quint64 connection, const QJsonArray &ids);
    // The connection closed: forget its queue.
    void dropConnection(quint64 connection);

    // The ping reply for a connection (section 5.2).
    QJsonObject status(quint64 connection) const;

    void setClientName(quint64 connection, const QString &name);
    QString clientName(quint64 connection) const;

    // GUI thread: why queued writes wait; empty reason = nothing blocks.
    void setBlocked(const QString &reason, const QString &dialog);
    void heartbeat() { _heartbeatMs.store(monotonicMs()); }

    // Session facts the I/O thread reports in the hello result, kept up to
    // date by the GUI thread.
    void setSessionInfo(const QJsonObject &info);
    QJsonObject sessionInfo() const;

    // Open connections (I/O thread writes, anyone reads).
    std::atomic<int> connections{0};

  private:
    mutable QMutex _mutex;
    QHash<quint64, std::deque<Job>> _queues;
    QList<quint64> _ring;          // connections with queued jobs, in turn order
    struct Running {
      bool active = false;
      quint64 connection = 0;
      QString method;
      qint64 startMs = 0;
    } _running;
    QString _blockedReason;
    QString _blockedDialog;
    qint64 _blockedSinceMs = 0;
    QHash<quint64, QString> _clientNames;
    QJsonObject _sessionInfo;
    std::atomic<qint64> _heartbeatMs{0};
};

}
}

#endif

// vim: ts=2 sw=2 et
