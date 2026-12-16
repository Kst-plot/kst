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

#include "ipcserver.h"
#include "ipcexport.h"
#include "ipcinteraction.h"
#include "sessionscripts.h"
#include "ipciothread.h"
#include "ipcprotocol.h"
#include "ipcqueue.h"
#include "ipcregistry.h"
#include "ipcstream.h"
#include "ipcstreamsource.h"
#include "datasourcepluginmanager.h"

#include "application.h"
#include "config.h"
#include "datawizard.h"
#include "debug.h"
#include "dialog.h"
#include "document.h"
#include "interactive.h"
#include "mainwindow.h"
#include "objectstore.h"
#include "plotitem.h"
#include "plotaxis.h"
#include "tabwidget.h"
#include "updatemanager.h"
#include "updateserver.h"
#include "view.h"
#include "viewitem.h"

#include <QCoreApplication>
#include <QDataStream>
#include <QGraphicsScene>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPixmap>
#include <QTabBar>

#include <climits>
#include <cmath>
#include <signal.h>
#include <sys/stat.h>
#include <unistd.h>

namespace Kst {
namespace Ipc {

static const int HeartbeatMs = 250;
// How often the view is compared, while a client watches it (section 10.1).
static const int UiCheckMs = 100;

/***************************************************************************/
/* Setup                                                                   */
/***************************************************************************/

Server::Options Server::optionsFromArguments(const QStringList &arguments) {
  Options o;
  for (int i = 1; i < arguments.size(); ++i) {
    const QString &a = arguments.at(i);
    if (a == QLatin1String("--no-ipc")) {
      o.enabled = false;
    } else if (a == QLatin1String("--ipc-socket") && i + 1 < arguments.size()) {
      o.socketPath = QFileInfo(arguments.at(++i)).absoluteFilePath();
    } else if (a == QLatin1String("--ipc-owned")) {
      o.owned = true;
    } else if (a == QLatin1String("--headless")) {
      o.headless = true;
    }
  }
  if (o.socketPath.isEmpty()) {
    o.owned = false;   // only a private session can be owned
  }
  return o;
}

QString Server::runtimeDirectory() {
  const QByteArray xdg = qgetenv("XDG_RUNTIME_DIR");
  if (!xdg.isEmpty()) {
    return QDir(QString::fromLocal8Bit(xdg)).filePath(QStringLiteral("kst"));
  }
  return QStringLiteral("/tmp/kst-%1").arg(getuid());
}

// Creates the runtime directory, or checks that the existing one is the
// user's and private.
static bool prepareRuntimeDirectory(const QString &dir, QString *error) {
  const QByteArray path = QFile::encodeName(dir);
  struct stat st;
  if (lstat(path.constData(), &st) != 0) {
    if (mkdir(path.constData(), 0700) != 0 || lstat(path.constData(), &st) != 0) {
      *error = QStringLiteral("cannot create %1").arg(dir);
      return false;
    }
  }
  if (!S_ISDIR(st.st_mode) || st.st_uid != getuid() || (st.st_mode & 077) != 0) {
    *error = QStringLiteral("%1 must be a directory owned by you with mode 0700").arg(dir);
    return false;
  }
  return true;
}

// Removes sockets of kst processes that no longer exist.
static void removeStaleSockets(const QString &dir) {
  const QFileInfoList entries = QDir(dir).entryInfoList({QStringLiteral("*.sock")}, QDir::System | QDir::Files);
  for (const QFileInfo &fi : entries) {
    bool ok = false;
    const pid_t pid = pid_t(fi.completeBaseName().toLong(&ok));
    if (ok && pid > 0 && kill(pid, 0) != 0 && errno == ESRCH) {
      QFile::remove(fi.absoluteFilePath());
    }
  }
}

Server::Server(const Options &options, QObject *parent)
  : QObject(parent), _options(options), _shared(new Shared) {
  _startTime = QDateTime::currentDateTimeUtc();
  registerStreamSource();
  connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
    if (state == Qt::ApplicationActive) {
      _lastFocusTime = QDateTime::currentDateTimeUtc();
    }
  });
}

Server::~Server() {
  shutdown();
}

bool Server::start() {
  if (!_options.enabled) {
    return false;
  }
  if (_options.socketPath.isEmpty()) {
    const QString dir = runtimeDirectory();
    QString error;
    if (!prepareRuntimeDirectory(dir, &error)) {
      Debug::self()->log(tr("Scripting is off: %1").arg(error), Debug::Warning);
      return false;
    }
    removeStaleSockets(dir);
    _socketPath = QDir(dir).filePath(QStringLiteral("%1.sock").arg(QCoreApplication::applicationPid()));
  } else {
    _socketPath = _options.socketPath;
  }

  Registry::self();   // built here, before the I/O thread can read it
  _shared->heartbeat();
  _shared->setSessionInfo(sessionSnapshot());

  _io = new IoServer(_shared.get(), _socketPath, _options.owned);
  _io->moveToThread(&_thread);
  connect(&_thread, &QThread::finished, _io, &QObject::deleteLater);
  connect(_io, &IoServer::jobQueued, this, &Server::schedule, Qt::QueuedConnection);
  connect(_io, &IoServer::ownerGone, this, &Server::ownerGone, Qt::QueuedConnection);
  bool ok = false;
  QString error;
  connect(_io, &IoServer::listening, _io, [&ok, &error](bool listening, const QString &why) {
    ok = listening;
    error = why;
  }, Qt::DirectConnection);
  _thread.setObjectName(QStringLiteral("kst IPC"));
  _thread.start();
  QMetaObject::invokeMethod(_io, &IoServer::start, Qt::BlockingQueuedConnection);
  disconnect(_io, &IoServer::listening, _io, nullptr);
  if (!ok) {
    Debug::self()->log(tr("Scripting is off: cannot listen on %1: %2").arg(_socketPath, error), Debug::Warning);
    _thread.quit();
    _thread.wait();
    _io = nullptr;
    return false;
  }
  _listening = true;
  qputenv("KST_SESSION", QFile::encodeName(_socketPath));

  connect(&_heartbeat, &QTimer::timeout, this, &Server::heartbeat);
  _heartbeat.start(HeartbeatMs);

  // Notifications (section 10.1).
  connect(_io, &IoServer::connectionClosed, this, &Server::connectionClosed, Qt::QueuedConnection);
  connect(UpdateManager::self(), &UpdateManager::objectsUpdated, this, [this]() {
    if (UpdateManager::self()->lastUpdateChanged()) {
      markChanged(true, false);
    }
  });
  // Objects created or deleted, edit dialogs applied, undo/redo: may have
  // changed data objects or the view, and may have made something
  // permanent use a temporary object (section 10.4).
  connect(UpdateServer::self(), &UpdateServer::objectListsChanged, this, [this]() {
    Objects::promoteTemporaries(store());
    markChanged(true, true);
  });
  connect(DialogSignals::self(), &DialogSignals::objectsChanged, this, [this]() {
    Objects::promoteTemporaries(store());
    markChanged(true, true);
  });
  if (kstApp && kstApp->mainWindow()) {
    connect(kstApp->mainWindow(), &MainWindow::sessionReset, this, [this]() { markChanged(true, true); });
  }
  // Section 12: events go to one connection, through the I/O thread.
  _interaction = new Interaction(
    [this](quint64 connection, const QString &method, const QJsonObject &params) {
      if (_io && !_shutDown) {
        QMetaObject::invokeMethod(_io, [io = _io, connection, method, params]() {
          io->queueEvent(connection, method, params);
        }, Qt::QueuedConnection);
      }
    },
    [this](quint64 connection) { return _shared->clientName(connection); }, this);
  _uiTimer.setInterval(UiCheckMs);
  connect(&_uiTimer, &QTimer::timeout, this, &Server::checkUi);
  connect(qApp, &QCoreApplication::aboutToQuit, this, &Server::shutdown);
  return true;
}

void Server::shutdown() {
  if (_shutDown) {
    return;
  }
  _shutDown = true;
  _heartbeat.stop();
  if (_io) {
    QJsonObject params;
    params.insert(QStringLiteral("reason"), QStringLiteral("quit"));
    const QByteArray closing = QJsonDocument(eventMessage(QStringLiteral("session.closing"), params))
                                 .toJson(QJsonDocument::Compact);
    QMetaObject::invokeMethod(_io, [io = _io, closing]() { io->shutdown(closing); },
                              Qt::BlockingQueuedConnection);
    _thread.quit();
    _thread.wait();
    _io = nullptr;
  }
  _listening = false;
}

void Server::ownerGone() {
  // The client that owns this private session has gone: kst goes too,
  // without asking about unsaved changes.
  if (MainWindow *mw = kstApp ? kstApp->mainWindow() : nullptr) {
    mw->document()->setChanged(false);
  }
  QCoreApplication::quit();
}

ObjectStore *Server::store() const {
  return kstApp->mainWindow()->document()->objectStore();
}

/***************************************************************************/
/* Executor                                                                */
/***************************************************************************/

Server::Gate Server::gate() const {
  Gate g;
  if (inNestedEventLoop()) {
    g.nested = true;
    return g;
  }
  QWidget *modal = QApplication::activeModalWidget();
  if (qobject_cast<Dialog *>(modal) || qobject_cast<DataWizard *>(modal)) {
    g.writesBlocked = true;
    g.dialog = modal->windowTitle();
  }
  return g;
}

static const QStringList &readMethods() {
  static const QStringList m{QStringLiteral("describe"), QStringLiteral("object.get"),
                             QStringLiteral("object.list"), QStringLiteral("session.info"),
                             QStringLiteral("session.get"), QStringLiteral("session.tabs"),
                             QStringLiteral("session.export"), QStringLiteral("session.watch"),
                             QStringLiteral("session.notify"), QStringLiteral("stream.list"),
                             QStringLiteral("action.add"), QStringLiteral("action.set"),
                             QStringLiteral("action.remove"), QStringLiteral("action.list"),
                             QStringLiteral("session.scripts"),
                             // not gated: it does not touch the session (section 11.4)
                             QStringLiteral("stream.append")};
  return m;
}

bool Server::requestWrites(const QJsonObject &request) const {
  const QString method = request.value(QStringLiteral("method")).toString();
  if (method == QLatin1String("object.call")) {
    return Objects::callWrites(store(), request.value(QStringLiteral("params")).toObject());
  }
  return !readMethods().contains(method);
}

bool Server::jobWrites(const Job &job) const {
  if (job.message.isArray()) {
    for (const QJsonValue &v : job.message.toArray()) {
      if (requestWrites(v.toObject())) {
        return true;
      }
    }
    return false;
  }
  return requestWrites(job.message.toObject());
}

static bool failsIfBlocked(const Job &job) {
  auto fails = [](const QJsonValue &request) {
    return request.toObject().value(QStringLiteral("params")).toObject()
             .value(QStringLiteral("$if_blocked")).toString() == QLatin1String("fail");
  };
  if (job.message.isArray()) {
    for (const QJsonValue &v : job.message.toArray()) {
      if (fails(v)) {
        return true;
      }
    }
    return false;
  }
  return fails(job.message);
}

void Server::schedule() {
  if (!_scheduled && !_shutDown) {
    _scheduled = true;
    QTimer::singleShot(0, this, &Server::runNext);
  }
}

void Server::runNext() {
  _scheduled = false;
  if (_shutDown) {
    return;
  }
  const Gate g = gate();
  if (g.nested) {
    _shared->setBlocked(QStringLiteral("nested_event_loop"), QString());
  } else if (g.writesBlocked) {
    _shared->setBlocked(QStringLiteral("modal_dialog"), g.dialog);
  } else {
    _shared->setBlocked(QString(), QString());
  }
  if (_executing || g.nested) {
    // Try again once the nested loop (or the running request) is done.
    QTimer::singleShot(20, this, &Server::schedule);
    return;
  }
  std::optional<Job> job = _shared->take([&](const Job &j) {
    return !g.writesBlocked || failsIfBlocked(j) || !jobWrites(j);
  });
  if (!job) {
    if (_shared->hasQueued()) {
      // Writes wait for the dialog to close; there is no signal for that.
      QTimer::singleShot(100, this, &Server::schedule);
    }
    return;
  }
  _executing = true;
  QList<QByteArray> blobs;
  const QByteArray reply = execute(*job, &blobs);
  _executing = false;
  _shared->finished();
  if (!reply.isEmpty() && _io) {
    const quint64 connection = job->connection;
    QMetaObject::invokeMethod(_io, [io = _io, connection, reply, blobs]() { io->send(connection, reply, blobs); },
                              Qt::QueuedConnection);
  }
  if (_shared->hasQueued()) {
    schedule();
  }
}

void Server::heartbeat() {
  _shared->heartbeat();
  _shared->setSessionInfo(sessionSnapshot());
  if (!_executing && !_scheduled && _shared->hasQueued()) {
    schedule();
  }
}

static QString idKey(const QJsonValue &id) {
  return id.isString() ? QStringLiteral("s:") + id.toString()
                       : QStringLiteral("n:") + QString::number(qint64(id.toDouble()));
}

// Replaces {"$ref": id} in a batch request's params by the handle that the
// earlier request with that id created.
static QJsonValue resolveRefs(const QJsonValue &v, const QHash<QString, QJsonValue> &results) {
  if (v.isArray()) {
    QJsonArray out;
    for (const QJsonValue &e : v.toArray()) {
      out.append(resolveRefs(e, results));
    }
    return out;
  }
  if (!v.isObject()) {
    return v;
  }
  const QJsonObject o = v.toObject();
  if (o.size() == 1 && o.contains(QStringLiteral("$ref"))) {
    const QJsonValue ref = o.value(QStringLiteral("$ref"));
    const QString key = idKey(ref);
    QJsonObject data;
    data.insert(QStringLiteral("ref"), ref);
    if (!results.contains(key)) {
      fail(ErrorCode::InvalidParams,
           QStringLiteral("$ref %1: no earlier request in this batch has that id")
             .arg(QString::fromUtf8(QJsonDocument(QJsonArray{ref}).toJson(QJsonDocument::Compact))),
           data);
    }
    const QJsonValue r = results.value(key);
    if (r.isNull()) {
      fail(ErrorCode::DependencyFailed, QStringLiteral("$ref: the request it refers to failed"), data);
    }
    const QJsonValue handle = r.toObject().value(QStringLiteral("handle"));
    if (!handle.isString()) {
      fail(ErrorCode::InvalidParams, QStringLiteral("$ref: the request it refers to returned no handle"), data);
    }
    return handle;
  }
  QJsonObject out;
  for (auto it = o.constBegin(); it != o.constEnd(); ++it) {
    out.insert(it.key(), resolveRefs(it.value(), results));
  }
  return out;
}

// Section 9.2: every blob of a frame is referred to exactly once.  Returns
// what is wrong, or an empty string.
static QString blobUseProblem(const Job &job) {
  QHash<qint64, int> counts;
  Objects::countBlobRefs(job.message, &counts);
  for (int i = 0; i < job.blobs.size(); ++i) {
    const int n = counts.value(i);
    if (n != 1) {
      return QStringLiteral("blob %1 is referred to %2 times; each blob must be referred to exactly once")
               .arg(i).arg(n);
    }
  }
  return QString();
}

QByteArray Server::execute(const Job &job, QList<QByteArray> *blobs) {
  Context ctx;
  ctx.connection = job.connection;
  ctx.blobsIn = &job.blobs;
  ctx.blobsOut = blobs;
  const QString blobProblem = blobUseProblem(job);
  if (!blobProblem.isEmpty()) {
    const Error e{ErrorCode::InvalidParams, blobProblem, QJsonObject()};
    if (job.message.isArray()) {
      QJsonArray responses;
      for (const QJsonValue &id : job.ids) {
        responses.append(errorResponse(id, e));
      }
      return responses.isEmpty() ? QByteArray() : QJsonDocument(responses).toJson(QJsonDocument::Compact);
    }
    if (job.ids.isEmpty()) {
      return QByteArray();
    }
    return QJsonDocument(errorResponse(job.ids.first(), e)).toJson(QJsonDocument::Compact);
  }
  const Gate g = gate();
  bool wrote = false;
  bool changedSession = false;
  QByteArray reply;
  if (job.message.isArray()) {
    QHash<QString, QJsonValue> results;
    QJsonArray responses;
    for (const QJsonValue &v : job.message.toArray()) {
      ctx.store = store();
      const QJsonObject response = runRequest(ctx, v.toObject(), &results, g, &wrote, &changedSession);
      if (!response.isEmpty()) {
        responses.append(response);
      }
    }
    if (!responses.isEmpty()) {
      reply = QJsonDocument(responses).toJson(QJsonDocument::Compact);
    }
  } else {
    ctx.store = store();
    const QJsonObject response = runRequest(ctx, job.message.toObject(), nullptr, g, &wrote, &changedSession);
    if (!response.isEmpty()) {
      reply = QJsonDocument(response).toJson(QJsonDocument::Compact);
    }
  }
  if (wrote) {
    // What an edit dialog's Apply does after changing objects.
    UpdateManager::self()->doUpdates();
    UpdateServer::self()->requestUpdateSignal();
    // Not for a script's temporary helpers alone: they are never saved.
    if (!changedSession && ctx.permanentWrite) {
      kstApp->mainWindow()->document()->setChanged(true);
    }
  }
  return reply;
}

QJsonObject Server::runRequest(Context &ctx, const QJsonObject &request, QHash<QString, QJsonValue> *batchResults,
                               const Gate &g, bool *wrote, bool *changedSession) {
  const bool hasId = request.contains(QStringLiteral("id"));
  const QJsonValue id = request.value(QStringLiteral("id"));
  const bool validId = id.isString() || (id.isDouble() && id.toDouble() >= 0
                                         && id.toDouble() == double(qint64(id.toDouble())));
  const QJsonValue replyId = (hasId && validId) ? id : QJsonValue(QJsonValue::Null);
  auto respond = [&](const QJsonObject &response, const QJsonValue &result) -> QJsonObject {
    if (batchResults && hasId && validId) {
      batchResults->insert(idKey(id), result);
    }
    return hasId ? response : QJsonObject();
  };
  // Batch elements reach here unchecked; single requests were checked by
  // the I/O thread, and checking again costs nothing.
  const QJsonValue method = request.value(QStringLiteral("method"));
  const QJsonValue params = request.value(QStringLiteral("params"));
  if (request.value(QStringLiteral("jsonrpc")) != QLatin1String("2.0") || !method.isString()
      || (hasId && !validId) || !(params.isUndefined() || params.isObject())) {
    const Error e{ErrorCode::InvalidRequest, QStringLiteral("not a valid JSON-RPC 2.0 request"), QJsonObject()};
    return respond(errorResponse(replyId, e), QJsonValue::Null);
  }
  // A request that fails takes back the blobs it attached.
  const int blobsBefore = ctx.blobsOut ? int(ctx.blobsOut->size()) : 0;
  auto dropBlobs = [&]() {
    if (ctx.blobsOut) {
      while (ctx.blobsOut->size() > blobsBefore) {
        ctx.blobsOut->removeLast();
      }
    }
  };
  try {
    QJsonObject p = params.toObject();
    if (batchResults) {
      p = resolveRefs(p, *batchResults).toObject();
    }
    const bool writes = requestWrites(request);
    if (writes && g.writesBlocked) {
      QJsonObject data;
      data.insert(QStringLiteral("reason"), QStringLiteral("modal_dialog"));
      data.insert(QStringLiteral("dialog"), g.dialog);
      fail(ErrorCode::Blocked, QStringLiteral("a modal dialog is open in kst: %1").arg(g.dialog), data);
    }
    ctx.temporaryOnly = false;
    const QJsonValue result = dispatch(ctx, method.toString(), p, changedSession);
    if (writes) {
      *wrote = true;
      if (!ctx.temporaryOnly) {
        ctx.permanentWrite = true;
      }
    }
    if (!hasId) {
      dropBlobs();   // nobody gets the reply
    }
    return respond(resultResponse(id, result), result);
  } catch (Error &e) {
    dropBlobs();
    if (!e.data.contains(QStringLiteral("method"))) {
      e.data.insert(QStringLiteral("method"), method.toString());
    }
    return respond(errorResponse(replyId, e), QJsonValue::Null);
  } catch (const std::exception &e) {
    dropBlobs();
    const Error err{ErrorCode::Internal, QStringLiteral("internal error: %1").arg(QString::fromUtf8(e.what())),
                    QJsonObject()};
    return respond(errorResponse(replyId, err), QJsonValue::Null);
  }
}

/***************************************************************************/
/* Methods                                                                 */
/***************************************************************************/

static QJsonObject paramData(const QString &method, const QString &param) {
  QJsonObject d;
  d.insert(QStringLiteral("method"), method);
  d.insert(QStringLiteral("param"), param);
  return d;
}

static void checkKnown(const QJsonObject &params, const QStringList &known, const QString &method) {
  for (auto it = params.constBegin(); it != params.constEnd(); ++it) {
    if (!it.key().startsWith(QLatin1Char('$')) && !known.contains(it.key())) {
      fail(ErrorCode::InvalidParams, QStringLiteral("%1: unknown parameter '%2'").arg(method, it.key()),
           paramData(method, it.key()));
    }
  }
}

static Value param(Context &ctx, const QJsonObject &params, const QString &name, TypeDesc::Kind kind,
                   const QString &method, bool required) {
  if (!params.contains(name)) {
    if (required) {
      fail(ErrorCode::InvalidParams, QStringLiteral("%1: '%2' is required").arg(method, name),
           paramData(method, name));
    }
    Value v;
    v.isNull = true;
    return v;
  }
  return Objects::convert(ctx, TypeDesc::make(kind), params.value(name), method, name);
}

// Tab text without the "&" that marks the keyboard shortcut.
static QString tabName(const QString &text) {
  QString s = text;
  s.replace(QStringLiteral("&&"), QStringLiteral("\x01"));
  s.remove(QLatin1Char('&'));
  s.replace(QStringLiteral("\x01"), QStringLiteral("&"));
  return s;
}

static int checkTab(const Value &v, const QString &method, const QString &name) {
  const int n = kstApp->mainWindow()->tabWidget()->count();
  if (v.i < 0 || v.i >= n) {
    fail(ErrorCode::InvalidParams, QStringLiteral("%1: there is no tab %2 (%3 tabs)").arg(method).arg(v.i).arg(n),
         paramData(method, name));
  }
  return int(v.i);
}

/***************************************************************************/
/* Client actions: action.* (section 12.1)                                 */
/***************************************************************************/

static const qsizetype MaxIconBytes = 1024 * 1024;

// The icon param: a theme name, or the bytes of an image (section 12.1).
static void readIcon(Context &ctx, const QJsonObject &params, const QString &method, Interaction::Action *a) {
  const QJsonValue v = params.value(QStringLiteral("icon"));
  a->icon = QIcon();
  a->iconName.clear();
  a->iconImage = false;
  if (v.isUndefined() || v.isNull()) {
    return;
  }
  if (v.isString()) {
    a->iconName = v.toString();
    if (QIcon::hasThemeIcon(a->iconName)) {
      a->icon = QIcon::fromTheme(a->iconName);
    } else {
      Debug::self()->log(QObject::tr("%1: the desktop has no icon '%2'").arg(method, a->iconName), Debug::Warning);
    }
    return;
  }
  const Value bytes = Objects::convert(ctx, TypeDesc::array(1), v, method, QStringLiteral("icon"));
  if (bytes.array.size() > MaxIconBytes) {
    fail(ErrorCode::InvalidParams, QStringLiteral("%1: 'icon' is larger than 1 MiB").arg(method),
         paramData(method, QStringLiteral("icon")));
  }
  QByteArray data;
  data.resize(bytes.array.size());
  for (qsizetype i = 0; i < bytes.array.size(); ++i) {
    data[i] = char(quint8(qBound(0.0, bytes.array.at(i), 255.0)));
  }
  a->iconImage = true;
  QPixmap pixmap;
  if (pixmap.loadFromData(data)) {
    a->icon = QIcon(pixmap);
  } else {
    Debug::self()->log(QObject::tr("%1: kst cannot read the icon image").arg(method), Debug::Warning);
  }
}

static QJsonObject actionJson(const Interaction::Action &a) {
  QJsonObject o;
  o.insert(QStringLiteral("id"), a.id);
  o.insert(QStringLiteral("text"), a.text);
  o.insert(QStringLiteral("where"), a.where);
  o.insert(QStringLiteral("tooltip"), a.tooltip);
  o.insert(QStringLiteral("checkable"), a.checkable);
  o.insert(QStringLiteral("checked"), a.checked);
  o.insert(QStringLiteral("enabled"), a.enabled);
  if (!a.iconName.isEmpty()) {
    o.insert(QStringLiteral("icon"), a.iconName);
  } else if (a.iconImage) {
    o.insert(QStringLiteral("icon"), true);
  } else {
    o.insert(QStringLiteral("icon"), QJsonValue::Null);
  }
  return o;
}

QJsonValue Server::actionMethod(Context &ctx, const QString &method, const QJsonObject &params) {
  if (!_interaction) {
    fail(ErrorCode::OperationFailed, QStringLiteral("%1: kst has no main window").arg(method), QJsonObject());
  }
  auto idOf = [&](bool mustExist) {
    const QString id = param(ctx, params, QStringLiteral("id"), TypeDesc::String, method, true).s;
    if (id.isEmpty() || id.size() > 64) {
      fail(ErrorCode::InvalidParams, QStringLiteral("%1: 'id' must have 1 to 64 characters").arg(method),
           paramData(method, QStringLiteral("id")));
    }
    if (mustExist && !_interaction->hasAction(ctx.connection, id)) {
      fail(ErrorCode::InvalidParams, QStringLiteral("%1: this connection has no action '%2'").arg(method, id),
           paramData(method, QStringLiteral("id")));
    }
    return id;
  };
  auto boolParam = [&](const QString &name, bool *out) {
    const Value v = param(ctx, params, name, TypeDesc::Bool, method, false);
    if (!v.isNull) {
      *out = v.b;
    }
  };
  auto stringParam = [&](const QString &name, QString *out) {
    const Value v = param(ctx, params, name, TypeDesc::String, method, false);
    if (!v.isNull) {
      *out = v.s;
    }
  };

  if (method == QLatin1String("action.add")) {
    checkKnown(params, {QStringLiteral("id"), QStringLiteral("text"), QStringLiteral("where"), QStringLiteral("tooltip"),
                        QStringLiteral("checkable"), QStringLiteral("checked"), QStringLiteral("enabled"),
                        QStringLiteral("icon")}, method);
    Interaction::Action a;
    a.id = idOf(false);
    a.text = param(ctx, params, QStringLiteral("text"), TypeDesc::String, method, true).s;
    a.where = QStringLiteral("plot");
    stringParam(QStringLiteral("where"), &a.where);
    if (!Interaction::places().contains(a.where)) {
      fail(ErrorCode::InvalidParams,
           QStringLiteral("%1: 'where' must be one of %2, not '%3'")
             .arg(method, Interaction::places().join(QStringLiteral(", ")), a.where),
           paramData(method, QStringLiteral("where")));
    }
    stringParam(QStringLiteral("tooltip"), &a.tooltip);
    boolParam(QStringLiteral("checkable"), &a.checkable);
    boolParam(QStringLiteral("checked"), &a.checked);
    boolParam(QStringLiteral("enabled"), &a.enabled);
    readIcon(ctx, params, method, &a);
    _interaction->addAction(ctx.connection, a);
    return QJsonObject();
  }
  if (method == QLatin1String("action.set")) {
    checkKnown(params, {QStringLiteral("id"), QStringLiteral("text"), QStringLiteral("tooltip"),
                        QStringLiteral("checked"), QStringLiteral("enabled"), QStringLiteral("icon")}, method);
    Interaction::Action a = _interaction->action(ctx.connection, idOf(true));
    stringParam(QStringLiteral("text"), &a.text);
    stringParam(QStringLiteral("tooltip"), &a.tooltip);
    boolParam(QStringLiteral("checked"), &a.checked);
    boolParam(QStringLiteral("enabled"), &a.enabled);
    if (params.contains(QStringLiteral("icon"))) {
      readIcon(ctx, params, method, &a);
    }
    _interaction->updateAction(ctx.connection, a);
    return QJsonObject();
  }
  if (method == QLatin1String("action.remove")) {
    checkKnown(params, {QStringLiteral("id")}, method);
    _interaction->removeAction(ctx.connection, idOf(true));
    return QJsonObject();
  }
  if (method == QLatin1String("action.list")) {
    checkKnown(params, {}, method);
    QJsonArray list;
    for (const Interaction::Action &a : _interaction->actions(ctx.connection)) {
      list.append(actionJson(a));
    }
    QJsonObject r;
    r.insert(QStringLiteral("actions"), list);
    return r;
  }
  QJsonObject d;
  d.insert(QStringLiteral("method"), method);
  fail(ErrorCode::UnknownMethod, QStringLiteral("no method '%1'").arg(method), d);
}

/***************************************************************************/
/* IPC data sources: stream.* (section 11)                                 */
/***************************************************************************/

// The session's data source of a stream, or null.
static DataSourcePtr streamDataSource(ObjectStore *store, const QString &name) {
  const QString path = streamPath(name);
  for (const DataSourcePtr &ds : store->dataSourceList()) {
    if (ds->fileName() == path) {
      return ds;
    }
  }
  return DataSourcePtr();
}

static QJsonObject bufferJson(const StreamLayout &layout) {
  qint64 vectorBytes = 0;
  bool matrices = false;
  for (const StreamField &f : layout.fields) {
    if (f.matrix) {
      matrices = true;
    } else {
      vectorBytes += qint64(f.spf) * elementSize(f.dtype);
    }
  }
  QJsonObject b;
  const QJsonValue none(QJsonValue::Null);
  if (layout.bufferFrames > 0) {
    b.insert(QStringLiteral("frames"), double(layout.bufferFrames));
    b.insert(QStringLiteral("bytes"), matrices ? none : QJsonValue(double(layout.bufferFrames * vectorBytes)));
  } else {
    b.insert(QStringLiteral("bytes"), double(layout.bufferBytes));
    b.insert(QStringLiteral("frames"), (matrices || vectorBytes == 0)
                                         ? none
                                         : QJsonValue(double(std::max<qint64>(1, layout.bufferBytes / vectorBytes))));
  }
  return b;
}

QJsonValue Server::streamMethod(Context &ctx, const QString &method, const QJsonObject &params) {
  auto streamName = [&]() {
    const QJsonValue v = params.value(QStringLiteral("name"));
    if (!v.isString() || !validStreamName(v.toString())) {
      fail(ErrorCode::InvalidParams,
           QStringLiteral("%1: 'name' must be 1-64 characters from A-Z a-z 0-9 _ . -").arg(method),
           paramData(method, QStringLiteral("name")));
    }
    return v.toString();
  };

  if (method == QLatin1String("stream.open")) {
    const QString name = streamName();
    const StreamLayout layout = parseLayout(params, method);
    StreamPtr s = StreamRegistry::self()->find(name);
    if (s && s->producer() && s->producer() != ctx.connection) {
      QJsonObject d = paramData(method, QStringLiteral("name"));
      d.insert(QStringLiteral("producer"), double(s->producer()));
      fail(ErrorCode::InUse, QStringLiteral("%1: '%2' already has a producer (connection %3)")
                               .arg(method, name).arg(s->producer()), d);
    }
    s = StreamRegistry::self()->findOrCreate(name);
    s->initialize(layout, ctx.connection);
    DataSourcePtr ds = streamDataSource(ctx.store, name);
    if (!ds) {
      ds = DataSourcePluginManager::findOrLoadSource(ctx.store, streamPath(name));
      if (!ds) {
        fail(ErrorCode::Internal, QStringLiteral("%1: could not make the data source %2").arg(method, streamPath(name)));
      }
    }
    StreamRegistry::self()->dataArrived();
    QJsonObject r;
    r.insert(QStringLiteral("name"), name);
    r.insert(QStringLiteral("run"), double(s->run()));
    r.insert(QStringLiteral("data_source"), ds->shortName());
    r.insert(QStringLiteral("buffer"), bufferJson(layout));
    return r;
  }
  if (method == QLatin1String("stream.append")) {
    // Here only when it waited behind this connection's other requests.
    return StreamRegistry::self()->append(ctx.connection, params, ctx.blobsIn ? *ctx.blobsIn : QList<QByteArray>());
  }
  if (method == QLatin1String("stream.close")) {
    checkKnown(params, {QStringLiteral("name")}, method);
    const QString name = streamName();
    StreamPtr s = StreamRegistry::self()->find(name);
    if (s && s->producer() == ctx.connection) {
      s->setProducer(0);
      StreamRegistry::self()->scheduleCollect();
      StreamRegistry::self()->dataArrived();
    }
    return QJsonObject();
  }
  if (method == QLatin1String("stream.delete")) {
    checkKnown(params, {QStringLiteral("name")}, method);
    const QString name = streamName();
    StreamPtr s = StreamRegistry::self()->find(name);
    if (!s) {
      fail(ErrorCode::InvalidParams, QStringLiteral("%1: there is no IPC data source '%2'").arg(method, name),
           paramData(method, QStringLiteral("name")));
    }
    // Its data goes now; data sources that refer to it see an empty,
    // unopened source.  It leaves the registry once nothing refers to it.
    s->clear();
    StreamRegistry::self()->dataArrived();
    StreamRegistry::self()->scheduleCollect();
    return QJsonObject();
  }
  if (method == QLatin1String("stream.list")) {
    checkKnown(params, {}, method);
    QJsonArray list;
    for (const StreamPtr &s : StreamRegistry::self()->all()) {
      const Stream::Info i = s->info();
      QJsonObject o;
      o.insert(QStringLiteral("name"), s->name());
      o.insert(QStringLiteral("initialized"), i.initialized);
      o.insert(QStringLiteral("run"), double(i.run));
      o.insert(QStringLiteral("producer"), i.producer != 0);
      o.insert(QStringLiteral("frame_count"), double(i.frameCount));
      o.insert(QStringLiteral("first_frame"), double(i.firstFrame));
      DataSourcePtr ds = streamDataSource(ctx.store, s->name());
      o.insert(QStringLiteral("data_source"), ds ? QJsonValue(ds->shortName()) : QJsonValue(QJsonValue::Null));
      list.append(o);
    }
    QJsonObject r;
    r.insert(QStringLiteral("streams"), list);
    return r;
  }
  fail(ErrorCode::UnknownMethod, QStringLiteral("unknown method %1").arg(method), paramData(method, QString()));
}

QJsonValue Server::dispatch(Context &ctx, const QString &method, const QJsonObject &params, bool *changedSession) {
  MainWindow *mw = kstApp->mainWindow();
  TabWidget *tabs = mw->tabWidget();

  if (method == QLatin1String("describe")) return describe(params);
  if (method == QLatin1String("object.create")) return Objects::create(ctx, params);
  if (method == QLatin1String("object.get")) return Objects::get(ctx, params);
  if (method == QLatin1String("object.set")) return Objects::set(ctx, params);
  if (method == QLatin1String("object.call")) return Objects::call(ctx, params);
  if (method == QLatin1String("object.list")) return Objects::list(ctx, params);
  if (method == QLatin1String("object.delete")) return Objects::remove(ctx, params);

  if (method.startsWith(QLatin1String("stream."))) return streamMethod(ctx, method, params);
  if (method.startsWith(QLatin1String("action."))) return actionMethod(ctx, method, params);

  if (method == QLatin1String("session.info")) {
    checkKnown(params, {}, method);
    return sessionInfo();
  }
  if (method == QLatin1String("session.open")) {
    checkKnown(params, {QStringLiteral("file")}, method);
    const QString file = QFileInfo(param(ctx, params, QStringLiteral("file"), TypeDesc::Path, method, true).s)
                           .absoluteFilePath();
    if (!QFileInfo::exists(file)) {
      QJsonObject d = paramData(method, QStringLiteral("file"));
      d.insert(QStringLiteral("detail"), QStringLiteral("no such file"));
      fail(ErrorCode::OperationFailed, QStringLiteral("%1: no such file: %2").arg(method, file), d);
    }
    *changedSession = true;
    QString error;
    if (!mw->openSession(file, &error)) {
      QJsonObject d = paramData(method, QStringLiteral("file"));
      d.insert(QStringLiteral("detail"), error);
      fail(ErrorCode::OperationFailed, QStringLiteral("%1: cannot open %2: %3").arg(method, file, error), d);
    }
    return QJsonObject();
  }
  if (method == QLatin1String("session.save")) {
    checkKnown(params, {QStringLiteral("file")}, method);
    QString file = param(ctx, params, QStringLiteral("file"), TypeDesc::Path, method, false).s;
    if (file.isEmpty()) {
      file = mw->document()->fileName();
      if (file.isEmpty()) {
        fail(ErrorCode::InvalidParams, QStringLiteral("%1: the session has no file yet; give 'file'").arg(method),
             paramData(method, QStringLiteral("file")));
      }
    }
    file = QFileInfo(file).absoluteFilePath();
    *changedSession = true;
    QString error;
    if (!mw->saveSession(file, &error)) {
      QJsonObject d = paramData(method, QStringLiteral("file"));
      d.insert(QStringLiteral("detail"), error);
      fail(ErrorCode::OperationFailed, QStringLiteral("%1: cannot save %2: %3").arg(method, file, error), d);
    }
    QJsonObject r;
    r.insert(QStringLiteral("file"), file);
    return r;
  }
  if (method == QLatin1String("session.clear")) {
    checkKnown(params, {}, method);
    *changedSession = true;
    mw->clearSession();
    return QJsonObject();
  }
  if (method == QLatin1String("session.get")) return sessionGet(params);
  if (method == QLatin1String("session.set")) return sessionSet(ctx, params);
  if (method == QLatin1String("session.tabs")) {
    checkKnown(params, {}, method);
    QJsonArray list;
    for (int i = 0; i < tabs->count(); ++i) {
      QJsonObject t;
      t.insert(QStringLiteral("index"), i);
      t.insert(QStringLiteral("name"), tabName(tabs->tabText(i)));
      list.append(t);
    }
    QJsonObject r;
    r.insert(QStringLiteral("tabs"), list);
    r.insert(QStringLiteral("current"), tabs->currentIndex());
    return r;
  }
  if (method == QLatin1String("session.add_tab")) {
    checkKnown(params, {QStringLiteral("name")}, method);
    const Value name = param(ctx, params, QStringLiteral("name"), TypeDesc::String, method, false);
    View *view = tabs->createView();   // becomes the current tab
    const int index = tabs->indexOf(view);
    if (!name.isNull && !name.s.isEmpty()) {
      tabs->setTabText(index, QString(name.s).replace(QStringLiteral("&"), QStringLiteral("&&")));
    }
    QJsonObject r;
    r.insert(QStringLiteral("index"), index);
    return r;
  }
  if (method == QLatin1String("session.remove_tab")) {
    checkKnown(params, {QStringLiteral("index")}, method);
    const int index = checkTab(param(ctx, params, QStringLiteral("index"), TypeDesc::Int, method, true),
                               method, QStringLiteral("index"));
    tabs->deleteView(tabs->views().at(index));
    if (tabs->count() == 0) {
      tabs->createView();
    }
    return QJsonObject();
  }
  if (method == QLatin1String("session.rename_tab")) {
    checkKnown(params, {QStringLiteral("index"), QStringLiteral("name")}, method);
    const int index = checkTab(param(ctx, params, QStringLiteral("index"), TypeDesc::Int, method, true),
                               method, QStringLiteral("index"));
    const QString name = param(ctx, params, QStringLiteral("name"), TypeDesc::String, method, true).s;
    tabs->setTabText(index, QString(name).replace(QStringLiteral("&"), QStringLiteral("&&")));
    return QJsonObject();
  }
  if (method == QLatin1String("session.cleanup_layout")) {
    checkKnown(params, {QStringLiteral("tab"), QStringLiteral("columns")}, method);
    const Value tab = param(ctx, params, QStringLiteral("tab"), TypeDesc::Int, method, false);
    const int index = tab.isNull ? tabs->currentIndex() : checkTab(tab, method, QStringLiteral("tab"));
    const Value columns = param(ctx, params, QStringLiteral("columns"), TypeDesc::Int, method, false);
    View *view = tabs->views().at(index);
    if (columns.isNull) {
      view->createLayout();
    } else {
      if (columns.i < 1) {
        fail(ErrorCode::InvalidParams, QStringLiteral("%1: 'columns' must be at least 1").arg(method),
             paramData(method, QStringLiteral("columns")));
      }
      view->createLayout(int(columns.i));
    }
    return QJsonObject();
  }
  if (method == QLatin1String("session.export")) return sessionExport(ctx, params);
  if (method == QLatin1String("session.watch")) return sessionWatch(ctx, params);
  if (method == QLatin1String("session.notify")) {
    checkKnown(params, {QStringLiteral("message"), QStringLiteral("level"), QStringLiteral("timeout_ms")}, method);
    const QString message = param(ctx, params, QStringLiteral("message"), TypeDesc::String, method, true).s;
    const Value levelValue = param(ctx, params, QStringLiteral("level"), TypeDesc::String, method, false);
    const QString level = levelValue.isNull ? QStringLiteral("info") : levelValue.s;
    const QStringList levels{QStringLiteral("info"), QStringLiteral("warning"), QStringLiteral("error")};
    if (!levels.contains(level)) {
      fail(ErrorCode::InvalidParams,
           QStringLiteral("%1: level must be info, warning or error, not '%2'").arg(method, level),
           paramData(method, QStringLiteral("level")));
    }
    const Value timeout = param(ctx, params, QStringLiteral("timeout_ms"), TypeDesc::Int, method, false);
    if (!timeout.isNull && timeout.i < 0) {
      fail(ErrorCode::InvalidParams, QStringLiteral("%1: timeout_ms must be 0 or more").arg(method),
           paramData(method, QStringLiteral("timeout_ms")));
    }
    mw->notify(message, levels.indexOf(level), timeout.isNull ? 10000 : int(qMin<qint64>(timeout.i, INT_MAX)));
    return QJsonObject();
  }
  if (method == QLatin1String("session.scripts")) {
    checkKnown(params, {}, method);
    QJsonObject r;
    r.insert(QStringLiteral("scripts"), mw->sessionScripts()->status());
    return r;
  }
  if (method == QLatin1String("session.data_range")) {
    // The Range menu (section 13.6), for every data vector and matrix.
    checkKnown(params, {QStringLiteral("action"), QStringLiteral("scale")}, method);
    static const QStringList actions{QStringLiteral("back"), QStringLiteral("forward"),
                                     QStringLiteral("read_from_end"), QStringLiteral("read_to_end"),
                                     QStringLiteral("reload")};
    const Value action = param(ctx, params, QStringLiteral("action"), TypeDesc::String, method, true);
    if (!actions.contains(action.s)) {
      QJsonObject d = paramData(method, QStringLiteral("action"));
      d.insert(QStringLiteral("allowed"), QJsonArray::fromStringList(actions));
      fail(ErrorCode::InvalidParams,
           QStringLiteral("%1: action is one of %2").arg(method, actions.join(QStringLiteral(", "))), d);
    }
    const Value scale = param(ctx, params, QStringLiteral("scale"), TypeDesc::Float, method, false);
    if (!scale.isNull && (!(scale.d > 0) || !std::isfinite(scale.d))) {
      fail(ErrorCode::InvalidParams, QStringLiteral("%1: scale is > 0").arg(method),
           paramData(method, QStringLiteral("scale")));
    }
    if (!scale.isNull && action.s != QLatin1String("back") && action.s != QLatin1String("forward")) {
      fail(ErrorCode::InvalidParams, QStringLiteral("%1: scale is for back and forward").arg(method),
           paramData(method, QStringLiteral("scale")));
    }
    const double s = scale.isNull ? 1.0 : scale.d;
    *changedSession = true;
    if (action.s == QLatin1String("back")) mw->back(s);
    else if (action.s == QLatin1String("forward")) mw->forward(s);
    else if (action.s == QLatin1String("read_from_end")) mw->readFromEnd();
    else if (action.s == QLatin1String("read_to_end")) mw->readToEnd();
    else mw->reload();
    return QJsonObject();
  }
  if (method == QLatin1String("session.wait_for_data")) {
    checkKnown(params, {}, method);
    UpdateManager::self()->doUpdates(true);
    return QJsonObject();
  }
  if (method == QLatin1String("session.quit")) {
    checkKnown(params, {}, method);
    *changedSession = true;
    // After this reply is on its way: the I/O thread sends queued replies
    // before it handles shutdown().
    QTimer::singleShot(0, qApp, [mw]() {
      mw->document()->setChanged(false);
      QCoreApplication::quit();
    });
    return QJsonObject();
  }
  QJsonObject d;
  d.insert(QStringLiteral("method"), method);
  fail(ErrorCode::UnknownMethod, QStringLiteral("no method '%1'").arg(method), d);
}

/***************************************************************************/
/* Session                                                                 */
/***************************************************************************/

static QString iso(const QDateTime &t) {
  return t.toUTC().toString(Qt::ISODateWithMs);
}

/***************************************************************************/
/* Notifications (section 10.1)                                            */
/***************************************************************************/

QJsonObject Server::sessionWatch(Context &ctx, const QJsonObject &params) {
  const QString method = QStringLiteral("session.watch");
  checkKnown(params, {QStringLiteral("data"), QStringLiteral("ui"), QStringLiteral("clicks"),
                      QStringLiteral("ranges")}, method);
  const Value data = param(ctx, params, QStringLiteral("data"), TypeDesc::Bool, method, false);
  const Value ui = param(ctx, params, QStringLiteral("ui"), TypeDesc::Bool, method, false);
  const Value clicks = param(ctx, params, QStringLiteral("clicks"), TypeDesc::Bool, method, false);
  const Value ranges = param(ctx, params, QStringLiteral("ranges"), TypeDesc::Bool, method, false);
  const int d = data.isNull ? -1 : int(data.b);
  const int u = ui.isNull ? -1 : int(ui.b);
  if (_interaction) {
    _interaction->setWatch(ctx.connection, clicks.isNull ? -1 : int(clicks.b), ranges.isNull ? -1 : int(ranges.b));
  }
  // Queued before this request's response, so the I/O thread has the new
  // flags by the time the client reads the response.
  QMetaObject::invokeMethod(_io, [io = _io, c = ctx.connection, d, u]() { io->setWatch(c, d, u); },
                            Qt::QueuedConnection);
  if (u == 1) {
    _uiWatchers.insert(ctx.connection);
  } else if (u == 0) {
    _uiWatchers.remove(ctx.connection);
  }
  if (_uiWatchers.isEmpty()) {
    _uiTimer.stop();
  } else if (!_uiTimer.isActive()) {
    _uiPrint = uiFingerprint();
    _uiTimer.start();
  }
  QJsonObject r;
  r.insert(QStringLiteral("generation"), double(kstApp->mainWindow()->sessionGeneration()));
  r.insert(QStringLiteral("serial"), double(UpdateManager::self()->serial()));
  return r;
}

void Server::connectionClosed(quint64 connection) {
  // Its streams have no producer any more; their data stays (section 11.2).
  StreamRegistry::self()->dropProducer(connection);
  // Its actions leave the menus and toolbar (section 12.1).
  if (_interaction && !_shutDown) {
    _interaction->connectionClosed(connection);
  }
  if (_shutDown || !kstApp || !kstApp->mainWindow()) {
    return;
  }
  // Its temporary objects go with it (section 10.4).  Not while a request
  // runs or kst is in a nested event loop: later, from the next pass.
  if (_executing || gate().nested) {
    QTimer::singleShot(HeartbeatMs, this, [this, connection]() { connectionClosed(connection); });
    return;
  }
  Objects::deleteTemporaries(store(), connection);
  _uiWatchers.remove(connection);
  if (_uiWatchers.isEmpty()) {
    _uiTimer.stop();
  }
}

void Server::markChanged(bool data, bool ui) {
  if (!_io) {
    return;
  }
  _pendingData = _pendingData || data;
  _pendingUi = _pendingUi || ui;
  if (!_notifyScheduled) {
    // Once per event loop pass, after the request or update that caused it
    // (and its response) is done.
    _notifyScheduled = true;
    QTimer::singleShot(0, this, &Server::sendNotifications);
  }
}

void Server::sendNotifications() {
  _notifyScheduled = false;
  if (!_io || !(_pendingData || _pendingUi)) {
    return;
  }
  const bool data = _pendingData;
  const bool ui = _pendingUi;
  _pendingData = _pendingUi = false;
  if (ui) {
    _uiPrint = uiFingerprint();   // already reported
  }
  const qint64 serial = UpdateManager::self()->serial();
  const qint64 generation = kstApp->mainWindow()->sessionGeneration();
  QMetaObject::invokeMethod(_io, [io = _io, data, ui, serial, generation]() {
    io->notify(data, ui, serial, generation);
  }, Qt::QueuedConnection);
}

// What a client could read from the view, condensed: the window size, the
// tabs, and every view item's geometry (plots: also the range shown and
// log axes).  Compared every 100 ms while someone watches the view.
QByteArray Server::uiFingerprint() const {
  QByteArray out;
  MainWindow *mw = kstApp ? kstApp->mainWindow() : nullptr;
  if (!mw) {
    return out;
  }
  QDataStream ds(&out, QIODevice::WriteOnly);
  TabWidget *tabs = mw->tabWidget();
  ds << mw->size() << tabs->count() << tabs->currentIndex();
  for (int i = 0; i < tabs->count(); ++i) {
    ds << tabs->tabText(i);
  }
  for (View *view : tabs->views()) {
    ds << view->size();
    if (!view->scene()) {
      continue;
    }
    for (QGraphicsItem *item : view->scene()->items()) {
      ViewItem *vi = dynamic_cast<ViewItem *>(item);
      if (!vi) {
        continue;
      }
      ds << vi->pos() << vi->rect() << vi->rotationAngle() << vi->isVisible();
      if (PlotItem *plot = qobject_cast<PlotItem *>(vi)) {
        ds << plot->projectionRect() << plot->xAxis()->axisLog() << plot->yAxis()->axisLog();
      }
    }
  }
  return out;
}

void Server::checkUi() {
  const QByteArray now = uiFingerprint();
  if (now != _uiPrint) {
    _uiPrint = now;
    markChanged(false, true);
  }
}

QJsonObject Server::sessionSnapshot() const {
  MainWindow *mw = kstApp ? kstApp->mainWindow() : nullptr;
  QJsonObject instance;
  const qint64 pid = QCoreApplication::applicationPid();
  instance.insert(QStringLiteral("id"), QStringLiteral("%1-%2").arg(pid).arg(_startTime.toMSecsSinceEpoch()));
  instance.insert(QStringLiteral("pid"), double(pid));
  instance.insert(QStringLiteral("start_time"), iso(_startTime));
  QJsonObject session;
  session.insert(QStringLiteral("name"), mw ? mw->sessionName() : QStringLiteral("kst"));
  const QString file = (mw && mw->document()) ? mw->document()->fileName() : QString();
  session.insert(QStringLiteral("file"), file.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(file));
  session.insert(QStringLiteral("private"), !_options.socketPath.isEmpty());
  session.insert(QStringLiteral("headless"), _options.headless || !isInteractive());
  session.insert(QStringLiteral("socket"), _socketPath);
  QJsonObject r;
  r.insert(QStringLiteral("kst_version"), QStringLiteral(KSTVERSION));
  r.insert(QStringLiteral("instance"), instance);
  r.insert(QStringLiteral("session"), session);
  return r;
}

QJsonObject Server::sessionInfo() const {
  const QJsonObject snap = sessionSnapshot();
  const QJsonObject session = snap.value(QStringLiteral("session")).toObject();
  const QJsonObject instance = snap.value(QStringLiteral("instance")).toObject();
  QJsonObject r;
  r.insert(QStringLiteral("name"), session.value(QStringLiteral("name")));
  r.insert(QStringLiteral("pid"), instance.value(QStringLiteral("pid")));
  r.insert(QStringLiteral("instance_id"), instance.value(QStringLiteral("id")));
  r.insert(QStringLiteral("kst_version"), snap.value(QStringLiteral("kst_version")));
  r.insert(QStringLiteral("file"), session.value(QStringLiteral("file")));
  r.insert(QStringLiteral("cwd"), QDir::currentPath());
  r.insert(QStringLiteral("start_time"), iso(_startTime));
  r.insert(QStringLiteral("last_focus_time"),
           _lastFocusTime.isValid() ? QJsonValue(iso(_lastFocusTime)) : QJsonValue(QJsonValue::Null));
  r.insert(QStringLiteral("headless"), session.value(QStringLiteral("headless")));
  r.insert(QStringLiteral("private"), session.value(QStringLiteral("private")));
  r.insert(QStringLiteral("socket"), _socketPath);
  if (kstApp && kstApp->mainWindow()) {
    r.insert(QStringLiteral("generation"), double(kstApp->mainWindow()->sessionGeneration()));
  }
  r.insert(QStringLiteral("clients"), _shared->connections.load());
  r.insert(QStringLiteral("export_formats"), QJsonArray::fromStringList(exportFormats()));
  return r;
}

static const QStringList &windowStates() {
  static const QStringList s{QStringLiteral("normal"), QStringLiteral("minimized"),
                             QStringLiteral("maximized"), QStringLiteral("hidden")};
  return s;
}

// The session's properties, also listed in describe as the pseudo-type
// "session".
static QList<PropInfo> sessionProps() {
  QList<PropInfo> props;
  auto add = [&](const QString &name, const TypeDesc &type, const QString &doc) {
    PropInfo p;
    p.name = name;
    p.type = type;
    p.doc = doc;
    props << p;
  };
  add(QStringLiteral("name"), TypeDesc::make(TypeDesc::String), QStringLiteral("The session name."));
  add(QStringLiteral("current_tab"), TypeDesc::make(TypeDesc::Int), QStringLiteral("Index of the current tab."));
  add(QStringLiteral("paused"), TypeDesc::make(TypeDesc::Bool), QStringLiteral("Data source updates paused."));
  add(QStringLiteral("update_period_ms"), TypeDesc::make(TypeDesc::Int),
      QStringLiteral("Minimum time between update cycles."));
  add(QStringLiteral("window_state"), TypeDesc::enumOf(windowStates()),
      QStringLiteral("The main window. Ignored when headless."));
  add(QStringLiteral("scripts"), TypeDesc::listOf(TypeDesc::make(TypeDesc::Object)),
      QStringLiteral("Programs the session runs when it is opened: [{command, restart}], restart \"never\" or "
                     "\"on_crash\". Setting it starts and stops nothing (removing a running script stops it)."));
  return props;
}

QJsonObject Server::sessionGet(const QJsonObject &params) const {
  const QString method = QStringLiteral("session.get");
  checkKnown(params, {QStringLiteral("props")}, method);
  MainWindow *mw = kstApp->mainWindow();
  QStringList names;
  const QList<PropInfo> all = sessionProps();
  const QJsonValue wanted = params.value(QStringLiteral("props"));
  if (wanted.isUndefined()) {
    for (const PropInfo &p : all) {
      names << p.name;
    }
  } else {
    if (!wanted.isArray()) {
      fail(ErrorCode::InvalidParams, QStringLiteral("%1: 'props' must be a list of names").arg(method),
           paramData(method, QStringLiteral("props")));
    }
    for (const QJsonValue &v : wanted.toArray()) {
      bool known = false;
      for (const PropInfo &p : all) {
        known = known || p.name == v.toString();
      }
      if (!known) {
        fail(ErrorCode::InvalidParams, QStringLiteral("%1: the session has no property '%2'").arg(method, v.toString()),
             paramData(method, v.toString()));
      }
      names << v.toString();
    }
  }
  QJsonObject values;
  for (const QString &n : names) {
    if (n == QLatin1String("name")) {
      values.insert(n, mw->sessionName());
    } else if (n == QLatin1String("current_tab")) {
      values.insert(n, mw->tabWidget()->currentIndex());
    } else if (n == QLatin1String("paused")) {
      values.insert(n, UpdateManager::self()->paused());
    } else if (n == QLatin1String("update_period_ms")) {
      values.insert(n, UpdateManager::self()->minimumUpdatePeriod());
    } else if (n == QLatin1String("window_state")) {
      QString s = QStringLiteral("normal");
      if (mw->isHidden()) {
        s = QStringLiteral("hidden");
      } else if (mw->isMinimized()) {
        s = QStringLiteral("minimized");
      } else if (mw->isMaximized()) {
        s = QStringLiteral("maximized");
      }
      values.insert(n, s);
    } else if (n == QLatin1String("scripts")) {
      QJsonArray list;
      for (const SessionScripts::Script &script : mw->sessionScripts()->scripts()) {
        QJsonObject o;
        o.insert(QStringLiteral("command"), script.command);
        o.insert(QStringLiteral("restart"), script.restartOnCrash ? QStringLiteral("on_crash") : QStringLiteral("never"));
        list.append(o);
      }
      values.insert(n, list);
    }
  }
  QJsonObject r;
  r.insert(QStringLiteral("props"), values);
  return r;
}

QJsonObject Server::sessionSet(Context &ctx, const QJsonObject &params) {
  const QString method = QStringLiteral("session.set");
  checkKnown(params, {QStringLiteral("props")}, method);
  MainWindow *mw = kstApp->mainWindow();
  const QJsonObject props = params.value(QStringLiteral("props")).toObject();
  if (!params.value(QStringLiteral("props")).isObject()) {
    fail(ErrorCode::InvalidParams, QStringLiteral("%1: 'props' must be an object").arg(method),
         paramData(method, QStringLiteral("props")));
  }
  // Validate everything first.
  QHash<QString, Value> values;
  const QList<PropInfo> all = sessionProps();
  for (auto it = props.constBegin(); it != props.constEnd(); ++it) {
    const PropInfo *p = nullptr;
    for (const PropInfo &each : all) {
      if (each.name == it.key()) {
        p = &each;
      }
    }
    if (!p) {
      fail(ErrorCode::InvalidParams, QStringLiteral("%1: the session has no property '%2'").arg(method, it.key()),
           paramData(method, it.key()));
    }
    values.insert(it.key(), Objects::convert(ctx, p->type, it.value(), method, it.key()));
  }
  if (values.contains(QStringLiteral("current_tab"))) {
    checkTab(values.value(QStringLiteral("current_tab")), method, QStringLiteral("current_tab"));
  }
  QList<SessionScripts::Script> scripts;
  if (props.contains(QStringLiteral("scripts"))) {
    const QString name = QStringLiteral("scripts");
    for (const QJsonValue &v : props.value(name).toArray()) {
      const QJsonObject o = v.toObject();
      for (auto k = o.constBegin(); k != o.constEnd(); ++k) {
        if (k.key() != QLatin1String("command") && k.key() != QLatin1String("restart")) {
          fail(ErrorCode::InvalidParams, QStringLiteral("%1: a script has no member '%2'").arg(method, k.key()),
               paramData(method, name));
        }
      }
      SessionScripts::Script script;
      script.command = o.value(QStringLiteral("command")).toString();
      if (script.command.trimmed().isEmpty() || SessionScripts::commandWords(script.command).isEmpty()) {
        fail(ErrorCode::InvalidParams, QStringLiteral("%1: each script needs a 'command'").arg(method),
             paramData(method, name));
      }
      const QString restart = o.value(QStringLiteral("restart")).toString(QStringLiteral("never"));
      if (restart != QLatin1String("never") && restart != QLatin1String("on_crash")) {
        fail(ErrorCode::InvalidParams,
             QStringLiteral("%1: 'restart' must be never or on_crash, not '%2'").arg(method, restart),
             paramData(method, name));
      }
      script.restartOnCrash = restart == QLatin1String("on_crash");
      scripts << script;
    }
  }
  if (values.contains(QStringLiteral("update_period_ms")) && values.value(QStringLiteral("update_period_ms")).i < 0) {
    fail(ErrorCode::InvalidParams, QStringLiteral("%1: 'update_period_ms' must be >= 0").arg(method),
         paramData(method, QStringLiteral("update_period_ms")));
  }
  for (const PropInfo &p : all) {
    if (!values.contains(p.name)) {
      continue;
    }
    const Value v = values.value(p.name);
    if (p.name == QLatin1String("name")) {
      mw->setSessionName(v.s);
    } else if (p.name == QLatin1String("current_tab")) {
      mw->tabWidget()->setCurrentIndex(int(v.i));
    } else if (p.name == QLatin1String("paused")) {
      mw->setPaused(v.b);
    } else if (p.name == QLatin1String("update_period_ms")) {
      UpdateManager::self()->setMinimumUpdatePeriod(int(v.i));
    } else if (p.name == QLatin1String("window_state") && !_options.headless) {
      if (v.s == QLatin1String("normal")) {
        mw->showNormal();
      } else if (v.s == QLatin1String("minimized")) {
        mw->showMinimized();
      } else if (v.s == QLatin1String("maximized")) {
        mw->showMaximized();
      } else {
        mw->hide();
      }
    } else if (p.name == QLatin1String("scripts")) {
      if (scripts != mw->sessionScripts()->scripts()) {
        mw->sessionScripts()->setScripts(scripts);
        mw->document()->setChanged(true);
      }
    }
  }
  return QJsonObject();
}

/***************************************************************************/
/* describe                                                                */
/***************************************************************************/

namespace {
struct MethodDoc {
  const char *name;
  bool writes;
  const char *doc;
};
}

/***************************************************************************/
/* Export                                                                  */
/***************************************************************************/

QJsonObject Server::sessionExport(Context &ctx, const QJsonObject &params) {
  const QString method = QStringLiteral("session.export");
  checkKnown(params, {QStringLiteral("file"), QStringLiteral("format"), QStringLiteral("tabs"),
                      QStringLiteral("item"), QStringLiteral("size")}, method);
  TabWidget *tabWidget = kstApp->mainWindow()->tabWidget();

  const Value fileValue = param(ctx, params, QStringLiteral("file"), TypeDesc::Path, method, false);
  const QString file = fileValue.isNull ? QString() : QFileInfo(fileValue.s).absoluteFilePath();
  if (!fileValue.isNull && fileValue.s.isEmpty()) {
    fail(ErrorCode::InvalidParams, QStringLiteral("%1: 'file' is empty").arg(method),
         paramData(method, QStringLiteral("file")));
  }

  // Format: given, else from the file's suffix, else png.
  const QStringList formats = exportFormats();
  QString format;
  const Value formatValue = param(ctx, params, QStringLiteral("format"), TypeDesc::String, method, false);
  if (!formatValue.isNull) {
    format = formatValue.s.toLower();
  } else if (!file.isEmpty()) {
    format = QFileInfo(file).suffix().toLower();
    if (format.isEmpty()) {
      fail(ErrorCode::InvalidParams,
           QStringLiteral("%1: %2 has no suffix to tell the format from; give 'format'").arg(method, file),
           paramData(method, QStringLiteral("format")));
    }
  } else {
    format = QStringLiteral("png");
  }
  if (format == QLatin1String("jpeg")) {
    format = QStringLiteral("jpg");
  }
  if (!formats.contains(format)) {
    fail(ErrorCode::InvalidParams,
         QStringLiteral("%1: kst cannot export '%2'; it can write %3")
           .arg(method, format, formats.join(QStringLiteral(", "))),
         paramData(method, QStringLiteral("format")));
  }

  // What to draw: tabs, or one view item.
  QList<View *> views;
  QList<int> tabIndexes;
  ViewItem *item = nullptr;
  if (params.contains(QStringLiteral("item"))) {
    if (params.contains(QStringLiteral("tabs"))) {
      fail(ErrorCode::InvalidParams, QStringLiteral("%1: give 'tabs' or 'item', not both").arg(method),
           paramData(method, QStringLiteral("item")));
    }
    TypeDesc viewItem = TypeDesc::handle(QStringLiteral("view_item"));
    const Value v = Objects::convert(ctx, viewItem, params.value(QStringLiteral("item")), method,
                                     QStringLiteral("item"));
    item = v.target.item;
    View *view = item ? item->view() : nullptr;
    if (!view) {
      fail(ErrorCode::InvalidParams, QStringLiteral("%1: %2 is not on a tab").arg(method, v.target.handle()),
           paramData(method, QStringLiteral("item")));
    }
    views << view;
    tabIndexes << tabWidget->indexOf(view);
  } else if (params.contains(QStringLiteral("tabs"))) {
    const Value v = Objects::convert(ctx, TypeDesc::listOf(TypeDesc::make(TypeDesc::Int)),
                                     params.value(QStringLiteral("tabs")), method, QStringLiteral("tabs"));
    if (v.list.isEmpty()) {
      fail(ErrorCode::InvalidParams, QStringLiteral("%1: 'tabs' is empty").arg(method),
           paramData(method, QStringLiteral("tabs")));
    }
    for (const Value &t : v.list) {
      const int index = checkTab(t, method, QStringLiteral("tabs"));
      tabIndexes << index;
      views << tabWidget->views().at(index);
    }
  } else {
    tabIndexes << tabWidget->currentIndex();
    views << tabWidget->currentView();
  }

  // Size: given (0 = keep the aspect ratio), else the on-screen size.
  const QSizeF screen = onScreenSize(views.first(), item);
  QSize size(qMax(1, int(std::lround(screen.width()))), qMax(1, int(std::lround(screen.height()))));
  if (params.contains(QStringLiteral("size"))) {
    const Value v = Objects::convert(ctx, TypeDesc::make(TypeDesc::Point), params.value(QStringLiteral("size")),
                                     method, QStringLiteral("size"));
    if (!(v.x >= 0) || !(v.y >= 0) || (v.x == 0 && v.y == 0) || v.x > 100000 || v.y > 100000) {
      fail(ErrorCode::InvalidParams,
           QStringLiteral("%1: 'size' must be [width, height], each from 0 to 100000, not both 0").arg(method),
           paramData(method, QStringLiteral("size")));
    }
    const double aspect = screen.height() / qMax(1.0, screen.width());
    double w = v.x, h = v.y;
    if (w == 0) {
      w = h / qMax(1e-9, aspect);
    } else if (h == 0) {
      h = w * aspect;
    }
    size = QSize(qMax(1, int(std::lround(w))), qMax(1, int(std::lround(h))));
  }

  QString error;
  const QList<QByteArray> pages = renderExport(format, views, item, size, &error);
  if (pages.isEmpty()) {
    QJsonObject d = paramData(method, QStringLiteral("format"));
    d.insert(QStringLiteral("detail"), error);
    fail(ErrorCode::OperationFailed, QStringLiteral("%1: rendering %2 failed: %3").arg(method, format, error), d);
  }

  QJsonObject r;
  r.insert(QStringLiteral("format"), format);
  if (file.isEmpty()) {
    QJsonArray data;
    for (const QByteArray &bytes : pages) {
      data.append(Objects::attach(ctx, bytes, QStringLiteral("u1"), {qint64(bytes.size())}));
    }
    r.insert(QStringLiteral("data"), data);
    return r;
  }

  // One file, or one per tab named <base>_<tab name>.<ext> like the GUI.
  QStringList names;
  if (pages.size() == 1) {
    names << file;
  } else {
    const QFileInfo fi(file);
    for (int index : tabIndexes) {
      names << fi.dir().filePath(QStringLiteral("%1_%2.%3")
                                   .arg(fi.completeBaseName(), tabName(tabWidget->tabText(index)), fi.suffix()));
    }
  }
  QJsonArray files;
  for (int i = 0; i < pages.size(); ++i) {
    QFile out(names.at(i));
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) || out.write(pages.at(i)) != pages.at(i).size()
        || !out.flush()) {
      QJsonObject d = paramData(method, QStringLiteral("file"));
      d.insert(QStringLiteral("detail"), out.errorString());
      fail(ErrorCode::OperationFailed,
           QStringLiteral("%1: cannot write %2: %3").arg(method, names.at(i), out.errorString()), d);
    }
    files.append(names.at(i));
  }
  r.insert(QStringLiteral("files"), files);
  return r;
}

QJsonObject Server::describe(const QJsonObject &params) const {
  const QString method = QStringLiteral("describe");
  checkKnown(params, {QStringLiteral("types")}, method);
  QStringList only;
  const QJsonValue types = params.value(QStringLiteral("types"));
  if (!types.isUndefined()) {
    if (!types.isArray()) {
      fail(ErrorCode::InvalidParams, QStringLiteral("describe: 'types' must be a list of names"),
           paramData(method, QStringLiteral("types")));
    }
    for (const QJsonValue &v : types.toArray()) {
      only << v.toString();
    }
  }

  QJsonObject typeTable = Registry::self().describeTypes(only);
  if (only.isEmpty() || only.contains(QStringLiteral("session"))) {
    QJsonObject session;
    session.insert(QStringLiteral("abstract"), true);
    session.insert(QStringLiteral("inherits"), QJsonValue::Null);
    session.insert(QStringLiteral("doc"), QStringLiteral("The session's properties, for session.get and session.set."));
    QJsonObject props;
    QJsonArray order;
    for (const PropInfo &p : sessionProps()) {
      order.append(p.name);
      QJsonObject o;
      o.insert(QStringLiteral("type"), p.type.toJson());
      o.insert(QStringLiteral("access"), QStringLiteral("rw"));
      o.insert(QStringLiteral("doc"), p.doc);
      props.insert(p.name, o);
    }
    session.insert(QStringLiteral("properties"), props);
    session.insert(QStringLiteral("property_order"), order);
    session.insert(QStringLiteral("methods"), QJsonObject());
    typeTable.insert(QStringLiteral("session"), session);
  }

  static const MethodDoc methodDocs[] = {
    {"hello", false, "Handshake: negotiates the protocol version."},
    {"ping", false, "Liveness and status; answered at once, even while kst is busy."},
    {"cancel", false, "Removes requests that have not started from the queue."},
    {"describe", false, "This description."},
    {"object.create", true, "Creates an object: {type, props} -> {handle, type}."},
    {"object.get", false, "Reads properties: {handle, props?} -> {handle, type, props}."},
    {"object.set", true, "Sets properties: {handle, props}."},
    {"object.call", true, "Calls an object method: {handle, method, args} -> {value?}. "
                          "Whether it writes depends on the method."},
    {"object.list", false, "Lists objects: {type?, name?, tab?} -> {objects}."},
    {"object.delete", true, "Deletes an object: {handle, cascade?} -> {deleted}."},
    {"session.info", false, "Facts about this kst session."},
    {"session.open", true, "Replaces the session with a .kst file: {file}."},
    {"session.save", true, "Saves the session: {file?} -> {file}."},
    {"session.clear", true, "Clears the session (File > New Session)."},
    {"session.get", false, "Reads session properties: {props?} -> {props}."},
    {"session.set", true, "Sets session properties: {props}."},
    {"session.tabs", false, "Lists the tabs: -> {tabs: [{index, name}], current}."},
    {"session.add_tab", true, "Adds a tab, which becomes the current tab: {name?} -> {index}."},
    {"session.remove_tab", true, "Removes a tab and its view items: {index}."},
    {"session.rename_tab", true, "Renames a tab: {index, name}."},
    {"session.cleanup_layout", true, "Cleans up a tab's layout: {tab?, columns?}."},
    {"session.scripts", false, "The session scripts and their state: -> {scripts: [{command, restart, state, pid, "
                               "exit_code, restarts, trusted, error}]}."},
    {"session.data_range", true, "The Range menu, for every data vector and matrix: {action: back | forward | "
                                 "read_from_end | read_to_end | reload, scale?}. scale (default 1) is the "
                                 "fraction of the range shown that back and forward move by."},
    {"session.wait_for_data", true, "Runs an update cycle now and answers when it is done."},
    {"session.quit", true, "Quits kst without asking to save."},
    {"session.export", false, "Renders tabs or one view item to a graphics file, or returns the file's bytes: "
                              "{file?, format?, tabs?, item?, size?} -> {files} or {data}, and {format}."},
    {"stream.open", true, "Creates or re-initializes the IPC data source IPC:<name>, with this connection as its "
                          "producer: {name, fields, buffer?, scalars?, strings?} -> {name, run, data_source, buffer}."},
    {"stream.append", false, "Appends complete frames to a source this connection produces: "
                             "{name, frames, data} -> {frame_count}. Never waits for the GUI."},
    {"stream.close", true, "Stops producing a source; its data stays: {name}."},
    {"stream.delete", true, "Frees a source's data now: {name}."},
    {"stream.list", false, "Lists the IPC data sources: -> {streams}."},
    {"action.add", false, "Adds an entry to a plot's context menu, the Scripts toolbar or the Scripts menu: "
                          "{id, text, where?, tooltip?, checkable?, checked?, enabled?, icon?}. "
                          "Choosing it sends action.triggered."},
    {"action.set", false, "Changes an action of this connection: {id, text?, tooltip?, checked?, enabled?, icon?}."},
    {"action.remove", false, "Removes an action of this connection: {id}."},
    {"action.list", false, "Lists this connection's actions: -> {actions}."},
  };
  QJsonObject methods;
  for (const MethodDoc &m : methodDocs) {
    QJsonObject o;
    o.insert(QStringLiteral("writes"), m.writes);
    o.insert(QStringLiteral("doc"), QString::fromUtf8(m.doc));
    methods.insert(QString::fromUtf8(m.name), o);
  }

  QJsonObject errors;
  for (ErrorCode c : {ErrorCode::ParseError, ErrorCode::InvalidRequest, ErrorCode::UnknownMethod,
                      ErrorCode::InvalidParams, ErrorCode::Internal, ErrorCode::VersionMismatch,
                      ErrorCode::HelloRequired, ErrorCode::NoSuchObject, ErrorCode::NoSuchType,
                      ErrorCode::OperationFailed, ErrorCode::DataSourceError, ErrorCode::InUse,
                      ErrorCode::Blocked, ErrorCode::Cancelled, ErrorCode::DependencyFailed}) {
    errors.insert(errorName(c), int(c));
  }

  QJsonObject r;
  r.insert(QStringLiteral("protocol_version"), QString::fromLatin1(ProtocolVersion));
  r.insert(QStringLiteral("kst_version"), QStringLiteral(KSTVERSION));
  r.insert(QStringLiteral("types"), typeTable);
  r.insert(QStringLiteral("methods"), methods);
  r.insert(QStringLiteral("errors"), errors);
  return r;
}

}
}

// vim: ts=2 sw=2 et
