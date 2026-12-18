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

#include "ipcqueue.h"

#include <QMutexLocker>

#include <chrono>

namespace Kst {
namespace Ipc {

qint64 monotonicMs() {
  using namespace std::chrono;
  return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

void Shared::push(Job job) {
  QMutexLocker l(&_mutex);
  const quint64 c = job.connection;
  std::deque<Job> &q = _queues[c];
  q.push_back(std::move(job));
  if (!_ring.contains(c)) {
    _ring.append(c);
  }
}

std::optional<Job> Shared::take(const std::function<bool(const Job &)> &canRun) {
  QMutexLocker l(&_mutex);
  for (int tries = _ring.size(); tries > 0; --tries) {
    const quint64 c = _ring.takeFirst();
    auto it = _queues.find(c);
    if (it == _queues.end() || it->empty()) {
      continue;   // stale entry; drop it from the ring
    }
    if (!canRun(it->front())) {
      _ring.append(c);   // its turn passes; it keeps its jobs
      continue;
    }
    Job job = std::move(it->front());
    it->pop_front();
    if (!it->empty()) {
      _ring.append(c);
    }
    _running.active = true;
    _running.connection = c;
    _running.method = job.method;
    _running.startMs = monotonicMs();
    return job;
  }
  return std::nullopt;
}

void Shared::finished() {
  QMutexLocker l(&_mutex);
  _running.active = false;
}

bool Shared::hasQueued() const {
  QMutexLocker l(&_mutex);
  return !_ring.isEmpty();
}

bool Shared::connectionIdle(quint64 connection) const {
  QMutexLocker l(&_mutex);
  if (_running.active && _running.connection == connection) {
    return false;
  }
  auto it = _queues.constFind(connection);
  return it == _queues.constEnd() || it->empty();
}

Shared::CancelResult Shared::cancel(quint64 connection, const QJsonArray &ids) {
  QMutexLocker l(&_mutex);
  CancelResult r;
  auto it = _queues.find(connection);
  for (const QJsonValue &id : ids) {
    bool found = false;
    if (it != _queues.end()) {
      for (auto j = it->begin(); j != it->end(); ++j) {
        if (j->ids.contains(id)) {
          for (const QJsonValue &each : j->ids) {
            r.cancelled.append(each);
          }
          r.removed.append(std::move(*j));
          it->erase(j);
          found = true;
          break;
        }
      }
    }
    if (!found) {
      if (r.cancelled.contains(id)) {
        continue;   // in a batch removed for an earlier id
      }
      // We cannot see inside the running job, so report "running" only
      // when this connection has one.
      if (_running.active && _running.connection == connection) {
        r.running.append(id);
      } else {
        r.notFound.append(id);
      }
    }
  }
  if (it != _queues.end() && it->empty()) {
    _ring.removeAll(connection);
  }
  return r;
}

void Shared::dropConnection(quint64 connection) {
  QMutexLocker l(&_mutex);
  _queues.remove(connection);
  _ring.removeAll(connection);
  _clientNames.remove(connection);
}

QJsonObject Shared::status(quint64 connection) const {
  QMutexLocker l(&_mutex);
  const qint64 now = monotonicMs();
  QJsonObject gui;
  gui.insert(QStringLiteral("heartbeat_age_ms"), double(now - _heartbeatMs.load()));
  if (_running.active) {
    QJsonObject running;
    running.insert(QStringLiteral("client_id"), double(_running.connection));
    running.insert(QStringLiteral("client_name"), _clientNames.value(_running.connection));
    running.insert(QStringLiteral("method"), _running.method);
    running.insert(QStringLiteral("since_ms"), double(now - _running.startMs));
    gui.insert(QStringLiteral("running"), running);
  } else {
    gui.insert(QStringLiteral("running"), QJsonValue::Null);
  }
  if (_blockedReason.isEmpty()) {
    gui.insert(QStringLiteral("blocked"), QJsonValue::Null);
  } else {
    QJsonObject blocked;
    blocked.insert(QStringLiteral("reason"), _blockedReason);
    if (!_blockedDialog.isEmpty()) {
      blocked.insert(QStringLiteral("dialog"), _blockedDialog);
    }
    blocked.insert(QStringLiteral("since_ms"), double(now - _blockedSinceMs));
    gui.insert(QStringLiteral("blocked"), blocked);
  }

  // Round robin: every connection ahead of this one in the ring runs one
  // job before this one's next.
  const auto it = _queues.constFind(connection);
  const int pending = (it == _queues.constEnd()) ? 0 : int(it->size());
  int position = 0;
  if (pending > 0) {
    for (quint64 c : _ring) {
      if (c == connection) {
        break;
      }
      ++position;
    }
    if (_running.active) {
      ++position;
    }
  }
  QJsonObject queue;
  queue.insert(QStringLiteral("pending"),
               pending + ((_running.active && _running.connection == connection) ? 1 : 0));
  queue.insert(QStringLiteral("position"), position);

  QJsonObject result;
  result.insert(QStringLiteral("gui"), gui);
  result.insert(QStringLiteral("queue"), queue);
  return result;
}

void Shared::setClientName(quint64 connection, const QString &name) {
  QMutexLocker l(&_mutex);
  _clientNames.insert(connection, name);
}

QString Shared::clientName(quint64 connection) const {
  QMutexLocker l(&_mutex);
  return _clientNames.value(connection);
}

void Shared::setBlocked(const QString &reason, const QString &dialog) {
  QMutexLocker l(&_mutex);
  if (reason != _blockedReason || dialog != _blockedDialog) {
    _blockedReason = reason;
    _blockedDialog = dialog;
    _blockedSinceMs = monotonicMs();
  }
}

void Shared::setSessionInfo(const QJsonObject &info) {
  QMutexLocker l(&_mutex);
  _sessionInfo = info;
}

QJsonObject Shared::sessionInfo() const {
  QMutexLocker l(&_mutex);
  return _sessionInfo;
}

}
}

// vim: ts=2 sw=2 et
