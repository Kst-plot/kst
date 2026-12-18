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

#ifndef KST_SESSIONSCRIPTS_H
#define KST_SESSIONSCRIPTS_H

#include <QDateTime>
#include <QJsonArray>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QString>
#include <QStringList>

#include "kstapp_export.h"

class QDialog;
class QTimer;

namespace Kst {

// Programs a .kst file runs with its session (devel-docs/ipc_protocol.md
// section 12.4): declared in the file, started when the session has loaded
// (after asking, unless the user trusts the command in that folder),
// stopped when it closes.  One instance, owned by the main window.
class KSTAPP_EXPORT SessionScripts : public QObject {
  Q_OBJECT
  public:
    struct Script {
      QString command;
      bool restartOnCrash = false;
      bool operator==(const Script &o) const { return command == o.command && restartOnCrash == o.restartOnCrash; }
    };

    explicit SessionScripts(QObject *parent = nullptr);
    ~SessionScripts() override;
    static SessionScripts *self();

    // --run-session-scripts: run every session's scripts once, without
    // asking (12.4.5).
    static void setRunWithoutAsking(bool run);
    static bool runWithoutAsking();

    // The session's declared scripts.  Setting them starts and stops nothing.
    QList<Script> scripts() const;
    void setScripts(const QList<Script> &scripts);

    // A session was loaded from kstFile with these scripts: start the
    // trusted ones, ask about the others.  Deferred to the event loop.
    void sessionLoaded(const QString &kstFile, const QList<Script> &scripts);
    // The session closes: stop everything, forget the scripts.
    void sessionClosing();
    // kst quits: stop everything, waiting at most 3 s.
    void shutdown();

    // The working directory (canonical folder of the .kst file), or empty.
    QString folder() const { return _folder; }
    QString kstFile() const { return _kstFile; }

    // State of each script (session.scripts).
    QJsonArray status() const;
    QString state(int index) const;
    QStringList output(int index) const;

    // Starting and stopping by hand (the dialog, the trust prompt).
    // trust: record a grant for (folder, command) first.
    void start(int index, bool trust);
    void stop(int index);

    // Trust grants (12.4.4): (canonical folder, command words).
    static QStringList commandWords(const QString &command);
    bool isTrusted(const QString &folder, const QString &command) const;
    void grant(const QString &folder, const QString &command);
    void revoke(const QString &folder, const QString &command);
    struct Grant {
      QString folder;
      QStringList words;
    };
    QList<Grant> grants() const;
    void revokeGrant(const Grant &grant);

    // For tests: where grants are kept (default: kst's settings).
    static void setGrantsFile(const QString &path);

  Q_SIGNALS:
    void changed();

  private:
    struct Entry {
      Script script;
      QString state = QStringLiteral("not_started");
      QPointer<QProcess> process;
      qint64 pid = 0;
      QJsonValue exitCode;
      QString error;
      int restarts = 0;
      QList<qint64> crashTimes;   // ms since epoch
      bool stopping = false;
      bool allowed = false;       // the user said run (once or trusted) this session
      QTimer *restartTimer = nullptr;
      QStringList lastLines;
      QByteArray partialOut, partialErr;
    };

    void startDeferred();
    void launch(int index);
    void finished(int index, QProcess *process, int exitCode, QProcess::ExitStatus status);
    void readOutput(int index, QProcess *process, bool err);
    void addLine(int index, const QString &line);
    void stopProcess(Entry &e, bool forget);
    void showTrustPrompt(const QList<int> &indices);
    void closePrompt();
    QString programName(const Entry &e) const;
    void setState(int index, const QString &state);

    QList<Entry> _entries;
    QString _folder;
    QString _kstFile;
    QString _folderError;
    bool _pendingStart = false;
    quint64 _sessionSerial = 0;   // grows at each load / close
    QPointer<QDialog> _prompt;
};

}

#endif

// vim: ts=2 sw=2 et
