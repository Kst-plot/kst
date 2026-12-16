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

#include "sessionscripts.h"

#include "debug.h"
#include "interactive.h"
#include "settings.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonObject>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QVBoxLayout>

#include <memory>

#ifdef Q_OS_UNIX
#include <signal.h>
#include <unistd.h>
#endif
#ifdef Q_OS_LINUX
#include <sys/prctl.h>
#endif

namespace Kst {

namespace {

// Stops a script and what it started: SIGTERM (or SIGKILL) to its process group (12.4.6).
// Elsewhere, only the process itself.
void signalScript(QProcess *p, bool hard) {
#ifdef Q_OS_UNIX
  ::kill(-pid_t(p->processId()), hard ? SIGKILL : SIGTERM);
#else
  if (hard) {
    p->kill();
  } else {
    p->terminate();
  }
#endif
}

}


static SessionScripts *s_self = nullptr;
static bool s_runWithoutAsking = false;
static QString s_grantsFile;

// 12.4.6
static const int KillAfterMs = 3000;
static const int MaxCrashes = 5;
static const qint64 CrashWindowMs = 10 * 60 * 1000;
static const int MaxDelayMs = 60 * 1000;
static const int OutputLines = 200;

SessionScripts::SessionScripts(QObject *parent) : QObject(parent) {
  s_self = this;
  connect(qApp, &QCoreApplication::aboutToQuit, this, &SessionScripts::shutdown);
}

SessionScripts::~SessionScripts() {
  shutdown();
  if (s_self == this) {
    s_self = nullptr;
  }
}

SessionScripts *SessionScripts::self() {
  return s_self;
}

void SessionScripts::setRunWithoutAsking(bool run) {
  s_runWithoutAsking = run;
}

bool SessionScripts::runWithoutAsking() {
  return s_runWithoutAsking;
}

void SessionScripts::setGrantsFile(const QString &path) {
  s_grantsFile = path;
}

QList<SessionScripts::Script> SessionScripts::scripts() const {
  QList<Script> list;
  for (const Entry &e : _entries) {
    list << e.script;
  }
  return list;
}

void SessionScripts::setScripts(const QList<Script> &scripts) {
  // Keep the entries (and their processes) of scripts still declared.
  QList<Entry> old = _entries;
  _entries.clear();
  for (const Script &s : scripts) {
    Entry e;
    for (int i = 0; i < old.size(); ++i) {
      if (old.at(i).script.command == s.command) {
        e = old.takeAt(i);
        break;
      }
    }
    e.script = s;
    _entries << e;
  }
  // Removing a running script stops it.
  for (Entry &e : old) {
    stopProcess(e, true);
  }
  // Reconnect handlers by index: rebuilt in launch(); finished() looks the
  // process up, so nothing to do here.
  emit changed();
}

/***************************************************************************/
/* Session lifetime                                                        */
/***************************************************************************/

void SessionScripts::sessionLoaded(const QString &kstFile, const QList<Script> &scripts) {
  sessionClosing();
  ++_sessionSerial;
  _kstFile = QFileInfo(kstFile).absoluteFilePath();
  _folder = QFileInfo(kstFile).canonicalPath();
  _folderError.clear();
  if (_folder.isEmpty()) {
    _folderError = tr("cannot resolve the folder of %1").arg(kstFile);
  }
  for (const Script &s : scripts) {
    Entry e;
    e.script = s;
    _entries << e;
  }
  emit changed();
  if (_entries.isEmpty()) {
    return;
  }
  // After the event loop has started (a session given on the command line
  // loads before the scripting server listens) and the load is finished.
  _pendingStart = true;
  const quint64 serial = _sessionSerial;
  QTimer::singleShot(0, this, [this, serial]() {
    if (serial == _sessionSerial && _pendingStart) {
      startDeferred();
    }
  });
}

void SessionScripts::startDeferred() {
  _pendingStart = false;
  if (!_folderError.isEmpty()) {
    Debug::self()->log(tr("Session scripts not run: %1").arg(_folderError), Debug::Error);
    return;
  }
  if (s_runWithoutAsking) {
    for (int i = 0; i < _entries.size(); ++i) {
      _entries[i].allowed = true;
      launch(i);
    }
    return;
  }
  if (!isInteractive()) {
    for (int i = 0; i < _entries.size(); ++i) {
      setState(i, QStringLiteral("disabled"));
    }
    Debug::self()->log(tr("Session scripts not run (kst is not interactive; use --run-session-scripts to run "
                          "them): %1").arg(scripts().size()), Debug::Notice);
    return;
  }
  QList<int> ask;
  for (int i = 0; i < _entries.size(); ++i) {
    if (isTrusted(_folder, _entries.at(i).script.command)) {
      _entries[i].allowed = true;
      launch(i);
    } else {
      ask << i;
      setState(i, QStringLiteral("waiting_for_trust"));
    }
  }
  if (!ask.isEmpty()) {
    showTrustPrompt(ask);
  }
}

void SessionScripts::sessionClosing() {
  ++_sessionSerial;
  _pendingStart = false;
  closePrompt();
  for (Entry &e : _entries) {
    stopProcess(e, true);
  }
  _entries.clear();
  _folder.clear();
  _kstFile.clear();
  _folderError.clear();
  emit changed();
}

void SessionScripts::shutdown() {
  closePrompt();
  QList<QPointer<QProcess>> running;
  for (Entry &e : _entries) {
    if (e.restartTimer) {
      e.restartTimer->stop();
    }
    if (e.process && e.process->state() != QProcess::NotRunning) {
      e.stopping = true;
      signalScript(e.process, false);
      running << e.process;
    }
  }
  QElapsedTimer timer;
  timer.start();
  for (const QPointer<QProcess> &p : running) {
    if (p) {
      p->waitForFinished(int(qMax<qint64>(0, KillAfterMs - timer.elapsed())));
    }
  }
  for (const QPointer<QProcess> &p : running) {
    if (p && p->state() != QProcess::NotRunning) {
      signalScript(p, true);
      p->waitForFinished(500);
    }
  }
}

/***************************************************************************/
/* Processes                                                               */
/***************************************************************************/

QString SessionScripts::programName(const Entry &e) const {
  const QStringList words = commandWords(e.script.command);
  if (words.isEmpty()) {
    return e.script.command;
  }
  // "python3 alert.py": alert.py says more than python3.
  const QString first = QFileInfo(words.first()).fileName();
  if (words.size() > 1 && !words.at(1).startsWith(QLatin1Char('-'))) {
    static const QStringList interpreters{QStringLiteral("python"), QStringLiteral("python3"), QStringLiteral("sh"),
                                          QStringLiteral("bash"), QStringLiteral("perl"), QStringLiteral("ruby"),
                                          QStringLiteral("node"), QStringLiteral("julia")};
    if (interpreters.contains(first)) {
      return QFileInfo(words.at(1)).fileName();
    }
  }
  return first;
}

void SessionScripts::setState(int index, const QString &state) {
  if (index >= 0 && index < _entries.size() && _entries.at(index).state != state) {
    _entries[index].state = state;
    emit changed();
  }
}

void SessionScripts::launch(int index) {
  if (index < 0 || index >= _entries.size()) {
    return;
  }
  Entry &e = _entries[index];
  if (e.process && e.process->state() != QProcess::NotRunning) {
    return;
  }
  if (_folder.isEmpty()) {
    e.state = QStringLiteral("not_started");
    e.error = _folderError.isEmpty() ? tr("the session has not been saved") : _folderError;
    Debug::self()->log(tr("Session script %1 not started: %2").arg(e.script.command, e.error), Debug::Error);
    emit changed();
    return;
  }
  QStringList words = commandWords(e.script.command);
  if (words.isEmpty()) {
    e.state = QStringLiteral("exited");
    e.error = tr("empty command");
    emit changed();
    return;
  }
  QString program = words.takeFirst();
  if (program.contains(QLatin1Char('/'))) {
    program = QDir(_folder).absoluteFilePath(program);
  } else {
    const QString found = QStandardPaths::findExecutable(program);
    if (found.isEmpty()) {
      e.state = QStringLiteral("exited");
      e.error = tr("%1 is not in $PATH").arg(program);
      Debug::self()->log(tr("Session script %1 not started: %2").arg(e.script.command, e.error), Debug::Error);
      emit changed();
      return;
    }
    program = found;
  }

  QProcess *p = new QProcess(this);
  p->setProgram(program);
  p->setArguments(words);
  p->setWorkingDirectory(_folder);
  p->setStandardInputFile(QProcess::nullDevice());
  QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
  env.insert(QStringLiteral("KST_SESSION_FILE"), _kstFile);
  p->setProcessEnvironment(env);
#ifdef Q_OS_UNIX
  p->setChildProcessModifier([]() {
    // Its own process group, so stopping it stops what it started; and
    // SIGTERM if kst dies (12.4.6).
    ::setpgid(0, 0);
#ifdef Q_OS_LINUX
    ::prctl(PR_SET_PDEATHSIG, SIGTERM);
#endif
  });
#endif

  e.process = p;
  e.stopping = false;
  e.error.clear();
  e.exitCode = QJsonValue::Null;
  e.partialOut.clear();
  e.partialErr.clear();
  const QString command = e.script.command;
  auto indexOf = [this, p]() {
    for (int i = 0; i < _entries.size(); ++i) {
      if (_entries.at(i).process == p) {
        return i;
      }
    }
    return -1;
  };
  connect(p, &QProcess::readyReadStandardOutput, this, [this, p, indexOf]() { readOutput(indexOf(), p, false); });
  connect(p, &QProcess::readyReadStandardError, this, [this, p, indexOf]() { readOutput(indexOf(), p, true); });
  connect(p, &QProcess::finished, this, [this, p, indexOf](int code, QProcess::ExitStatus status) {
    finished(indexOf(), p, code, status);
  });
  connect(p, &QProcess::errorOccurred, this, [this, p, indexOf, command](QProcess::ProcessError error) {
    if (error != QProcess::FailedToStart) {
      return;
    }
    const int i = indexOf();
    Debug::self()->log(tr("Session script %1 could not start: %2").arg(command, p->errorString()), Debug::Error);
    if (i >= 0) {
      _entries[i].state = QStringLiteral("exited");
      _entries[i].error = p->errorString();
      _entries[i].process = nullptr;
      emit changed();
    }
    p->deleteLater();
  });
  p->start();
  e.pid = p->processId();
  e.state = QStringLiteral("running");
  Debug::self()->log(tr("Started session script %1 (pid %2) in %3").arg(command).arg(e.pid).arg(_folder),
                     Debug::Notice);
  emit changed();
}

void SessionScripts::readOutput(int index, QProcess *p, bool err) {
  if (index < 0) {
    return;
  }
  Entry &e = _entries[index];
  QByteArray &buf = err ? e.partialErr : e.partialOut;
  buf += err ? p->readAllStandardError() : p->readAllStandardOutput();
  int nl;
  while ((nl = buf.indexOf('\n')) >= 0) {
    const QString line = QString::fromUtf8(buf.left(nl)).trimmed();
    buf.remove(0, nl + 1);
    addLine(index, line);
  }
  if (buf.size() > 64 * 1024) {   // a very long line: log it in pieces
    addLine(index, QString::fromUtf8(buf));
    buf.clear();
  }
}

void SessionScripts::addLine(int index, const QString &line) {
  if (line.isEmpty()) {
    return;
  }
  Entry &e = _entries[index];
  e.lastLines << line;
  while (e.lastLines.size() > OutputLines) {
    e.lastLines.removeFirst();
  }
  Debug::self()->log(QStringLiteral("%1: %2").arg(programName(e), line), Debug::Notice, false);
  emit changed();
}

void SessionScripts::finished(int index, QProcess *p, int exitCode, QProcess::ExitStatus status) {
  p->deleteLater();
  if (index < 0) {
    return;
  }
  // Whatever is left of the last line.
  readOutput(index, p, false);
  readOutput(index, p, true);
  Entry &e = _entries[index];
  for (QByteArray *buf : {&e.partialOut, &e.partialErr}) {
    if (!buf->isEmpty()) {
      addLine(index, QString::fromUtf8(*buf).trimmed());
      buf->clear();
    }
  }
  e.process = nullptr;
  e.pid = 0;
  const QString name = programName(e);
  if (e.stopping) {
    e.stopping = false;
    e.state = QStringLiteral("stopped");
    emit changed();
    return;
  }
  const bool crashed = status == QProcess::CrashExit || exitCode != 0;
  e.exitCode = status == QProcess::CrashExit ? QJsonValue(QJsonValue::Null) : QJsonValue(exitCode);
  if (!crashed) {
    e.state = QStringLiteral("exited");
    Debug::self()->log(tr("Session script %1 finished").arg(name), Debug::Notice);
    emit changed();
    return;
  }
  const QString how = status == QProcess::CrashExit ? tr("was killed") : tr("exited with status %1").arg(exitCode);
  if (!e.script.restartOnCrash || !e.allowed) {
    e.state = QStringLiteral("exited");
    Debug::self()->log(tr("Session script %1 %2").arg(name, how), Debug::Error);
    emit changed();
    return;
  }
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  e.crashTimes << now;
  while (!e.crashTimes.isEmpty() && now - e.crashTimes.first() > CrashWindowMs) {
    e.crashTimes.removeFirst();
  }
  if (e.crashTimes.size() >= MaxCrashes) {
    e.state = QStringLiteral("crashed");
    Debug::self()->log(tr("Session script %1 %2; it crashed %3 times in 10 minutes, so kst gave up restarting it")
                         .arg(name, how).arg(e.crashTimes.size()), Debug::Error);
    emit changed();
    return;
  }
  const int delay = qMin(MaxDelayMs, 1000 << qMin(e.restarts, 6));
  Debug::self()->log(tr("Session script %1 %2; restarting in %3 s").arg(name, how).arg(delay / 1000), Debug::Warning);
  ++e.restarts;
  e.state = QStringLiteral("restarting");
  if (!e.restartTimer) {
    e.restartTimer = new QTimer(this);
    e.restartTimer->setSingleShot(true);
  }
  QTimer *timer = e.restartTimer;
  disconnect(timer, nullptr, this, nullptr);
  const quint64 serial = _sessionSerial;
  connect(timer, &QTimer::timeout, this, [this, timer, serial]() {
    if (serial != _sessionSerial) {
      return;
    }
    for (int i = 0; i < _entries.size(); ++i) {
      if (_entries.at(i).restartTimer == timer && _entries.at(i).state == QLatin1String("restarting")) {
        launch(i);
      }
    }
  });
  timer->start(delay);
  emit changed();
}

void SessionScripts::stopProcess(Entry &e, bool forget) {
  if (e.restartTimer) {
    e.restartTimer->stop();
    if (forget) {
      e.restartTimer->deleteLater();
      e.restartTimer = nullptr;
    }
  }
  if (e.state == QLatin1String("restarting")) {
    e.state = QStringLiteral("stopped");
  }
  QProcess *p = e.process;
  if (!p || p->state() == QProcess::NotRunning) {
    return;
  }
  e.stopping = true;
  signalScript(p, false);
  QPointer<QProcess> guard(p);
  QTimer::singleShot(KillAfterMs, p, [guard]() {
    if (guard && guard->state() != QProcess::NotRunning) {
      signalScript(guard, true);
    }
  });
  if (forget) {
    // The entry goes; the process object stays until it has finished.
    disconnect(p, nullptr, this, nullptr);
    connect(p, &QProcess::finished, p, &QObject::deleteLater);
    e.process = nullptr;
  }
}

void SessionScripts::start(int index, bool trust) {
  if (index < 0 || index >= _entries.size()) {
    return;
  }
  if (trust && !_folder.isEmpty()) {
    grant(_folder, _entries.at(index).script.command);
  }
  _entries[index].allowed = true;
  _entries[index].crashTimes.clear();
  _entries[index].restarts = 0;
  launch(index);
}

void SessionScripts::stop(int index) {
  if (index < 0 || index >= _entries.size()) {
    return;
  }
  Entry &e = _entries[index];
  stopProcess(e, false);
  if (!e.process) {
    e.state = QStringLiteral("stopped");
  }
  emit changed();
}

/***************************************************************************/
/* Status                                                                  */
/***************************************************************************/

QJsonArray SessionScripts::status() const {
  QJsonArray list;
  for (const Entry &e : _entries) {
    QJsonObject o;
    o.insert(QStringLiteral("command"), e.script.command);
    o.insert(QStringLiteral("restart"), e.script.restartOnCrash ? QStringLiteral("on_crash") : QStringLiteral("never"));
    o.insert(QStringLiteral("state"), e.state);
    o.insert(QStringLiteral("pid"), e.pid ? QJsonValue(double(e.pid)) : QJsonValue(QJsonValue::Null));
    o.insert(QStringLiteral("exit_code"), e.exitCode);
    o.insert(QStringLiteral("restarts"), e.restarts);
    o.insert(QStringLiteral("trusted"), !_folder.isEmpty() && isTrusted(_folder, e.script.command));
    o.insert(QStringLiteral("error"), e.error.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(e.error));
    list.append(o);
  }
  return list;
}

QString SessionScripts::state(int index) const {
  return _entries.value(index).state;
}

QStringList SessionScripts::output(int index) const {
  return _entries.value(index).lastLines;
}

/***************************************************************************/
/* Trust                                                                   */
/***************************************************************************/

// Splits like a POSIX shell, without expanding anything (12.4.2): words are
// separated by unquoted white space; '...' is literal; "..." is literal
// except that \ escapes " \ $ ` and newline; outside quotes \ escapes the
// next character.  An unterminated quote: no words (the command is invalid).
QStringList SessionScripts::commandWords(const QString &command) {
  QStringList words;
  QString word;
  bool inWord = false;
  const int n = command.size();
  for (int i = 0; i < n; ++i) {
    const QChar ch = command.at(i);
    if (ch == QLatin1Char('\'')) {
      const int end = command.indexOf(QLatin1Char('\''), i + 1);
      if (end < 0) {
        return QStringList();
      }
      word += command.mid(i + 1, end - i - 1);
      inWord = true;
      i = end;
    } else if (ch == QLatin1Char('"')) {
      int j = i + 1;
      for (; j < n && command.at(j) != QLatin1Char('"'); ++j) {
        if (command.at(j) == QLatin1Char('\\') && j + 1 < n
            && QStringLiteral("\"\\$`\n").contains(command.at(j + 1))) {
          ++j;
        }
        word += command.at(j);
      }
      if (j >= n) {
        return QStringList();
      }
      inWord = true;
      i = j;
    } else if (ch == QLatin1Char('\\')) {
      if (i + 1 < n) {
        word += command.at(++i);
      }
      inWord = true;
    } else if (ch.isSpace()) {
      if (inWord) {
        words << word;
        word.clear();
        inWord = false;
      }
    } else {
      word += ch;
      inWord = true;
    }
  }
  if (inWord) {
    words << word;
  }
  return words;
}

static std::unique_ptr<QSettings> grantSettings() {
  if (!s_grantsFile.isEmpty()) {
    return std::make_unique<QSettings>(s_grantsFile, QSettings::IniFormat);
  }
  return std::make_unique<QSettings>(QStringLiteral("kst"), QStringLiteral("sessionscripts"));
}

QList<SessionScripts::Grant> SessionScripts::grants() const {
  QList<Grant> list;
  auto s = grantSettings();
  const int n = s->beginReadArray(QStringLiteral("grants"));
  for (int i = 0; i < n; ++i) {
    s->setArrayIndex(i);
    Grant g;
    g.folder = s->value(QStringLiteral("folder")).toString();
    g.words = s->value(QStringLiteral("command")).toStringList();
    list << g;
  }
  s->endArray();
  return list;
}

static void writeGrants(const QList<SessionScripts::Grant> &grants) {
  auto s = grantSettings();
  s->remove(QStringLiteral("grants"));
  s->beginWriteArray(QStringLiteral("grants"), grants.size());
  for (int i = 0; i < grants.size(); ++i) {
    s->setArrayIndex(i);
    s->setValue(QStringLiteral("folder"), grants.at(i).folder);
    s->setValue(QStringLiteral("command"), grants.at(i).words);
  }
  s->endArray();
  s->sync();
}

bool SessionScripts::isTrusted(const QString &folder, const QString &command) const {
  const QStringList words = commandWords(command);
  if (folder.isEmpty() || words.isEmpty()) {
    return false;
  }
  for (const Grant &g : grants()) {
    if (g.folder == folder && g.words == words) {
      return true;
    }
  }
  return false;
}

void SessionScripts::grant(const QString &folder, const QString &command) {
  if (isTrusted(folder, command)) {
    return;
  }
  QList<Grant> list = grants();
  list << Grant{folder, commandWords(command)};
  writeGrants(list);
  emit changed();
}

void SessionScripts::revoke(const QString &folder, const QString &command) {
  revokeGrant(Grant{folder, commandWords(command)});
}

void SessionScripts::revokeGrant(const Grant &grant) {
  const QString folder = grant.folder;
  const QStringList words = grant.words;
  QList<Grant> list = grants();
  for (int i = list.size() - 1; i >= 0; --i) {
    if (list.at(i).folder == folder && list.at(i).words == words) {
      list.removeAt(i);
    }
  }
  writeGrants(list);
  emit changed();
}

/***************************************************************************/
/* The trust prompt (12.4.3)                                               */
/***************************************************************************/

void SessionScripts::closePrompt() {
  if (_prompt) {
    _prompt->deleteLater();
    _prompt = nullptr;
  }
}

void SessionScripts::showTrustPrompt(const QList<int> &indices) {
  closePrompt();
  QWidget *parent = QApplication::activeWindow();
  QDialog *d = new QDialog(parent);
  d->setAttribute(Qt::WA_DeleteOnClose);
  d->setWindowTitle(tr("Kst: Run Session Scripts?"));
  QVBoxLayout *layout = new QVBoxLayout(d);
  QString text = tr("<p>The session <b>%1</b> wants to run these programs, with the folder<br><tt>%2</tt><br>"
                    "as their working directory:</p><ul>")
                   .arg(QFileInfo(_kstFile).fileName().toHtmlEscaped(), _folder.toHtmlEscaped());
  QStringList commands;
  for (int i : indices) {
    text += QStringLiteral("<li><tt>%1</tt></li>").arg(_entries.at(i).script.command.toHtmlEscaped());
    commands << _entries.at(i).script.command;
  }
  text += tr("</ul><p>They run with your permissions, like any program you start. Run them only if you "
             "trust where this session file came from.</p>");
  QLabel *label = new QLabel(text, d);
  label->setTextFormat(Qt::RichText);
  label->setWordWrap(true);
  label->setTextInteractionFlags(Qt::TextSelectableByMouse);
  layout->addWidget(label);
  QDialogButtonBox *buttons = new QDialogButtonBox(d);
  QPushButton *once = buttons->addButton(tr("Run &Once"), QDialogButtonBox::AcceptRole);
  QPushButton *trust = buttons->addButton(tr("Run and &Trust"), QDialogButtonBox::AcceptRole);
  QPushButton *no = buttons->addButton(tr("&Don't Run"), QDialogButtonBox::RejectRole);
  no->setDefault(true);
  no->setAutoDefault(true);
  no->setFocus();
  layout->addWidget(buttons);

  const quint64 serial = _sessionSerial;
  auto done = std::make_shared<bool>(false);
  auto answer = [this, serial, commands, d, done](int choice) {   // 0 don't, 1 once, 2 trust
    if (*done || serial != _sessionSerial) {
      return;
    }
    *done = true;
    for (int i = 0; i < _entries.size(); ++i) {
      if (!commands.contains(_entries.at(i).script.command)
          || _entries.at(i).state != QLatin1String("waiting_for_trust")) {
        continue;
      }
      if (choice == 0) {
        setState(i, QStringLiteral("not_trusted"));
      } else {
        start(i, choice == 2);
      }
    }
    _prompt = nullptr;
    d->close();
  };
  connect(once, &QPushButton::clicked, this, [answer]() { answer(1); });
  connect(trust, &QPushButton::clicked, this, [answer]() { answer(2); });
  connect(no, &QPushButton::clicked, this, [answer]() { answer(0); });
  connect(d, &QDialog::rejected, this, [answer]() { answer(0); });
  _prompt = d;
  d->setModal(false);
  d->show();
}

}

// vim: ts=2 sw=2 et
