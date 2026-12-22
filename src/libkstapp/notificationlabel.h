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

#ifndef NOTIFICATIONLABEL_H
#define NOTIFICATIONLABEL_H

#include <QElapsedTimer>
#include <QLabel>
#include <QTimer>

#include "kstapp_export.h"

namespace Kst {

// A message in the status bar that stays put while the status bar's
// ordinary message (the mouse position over a plot, ...) changes.  Info is
// plain, warnings orange, errors red.  Hidden when there is nothing to show.
//
// Two sources:
// - scripts' notifications (ipc_protocol.md section 10.5), through notify():
//   each replaces what is shown;
// - kst's own logged warnings and errors (devel-docs/messages_plan.md), through
//   announce(): a burst is shown as one message with a count, and a warning
//   does not replace an error still on show.
//
// A click on a warning or error opens the log (openLog()); a click on any
// message dismisses it.
class KSTAPP_EXPORT NotificationLabel : public QLabel {
  Q_OBJECT
  public:
    enum Level { Info, Warning, Error };

    explicit NotificationLabel(QWidget *parent = nullptr);

    // Shows message for timeoutMs (0: until the next one), replacing what
    // is shown.
    void notify(const QString &message, Level level, int timeoutMs);

    // Shows one of kst's own warnings or errors for timeoutMs (restarted by
    // each message of a burst).  A message that comes while another is
    // shown is counted rather than shown, unless it is worse; a different
    // message of the same level replaces it once burstMs have passed since
    // the last one.  The same message again counts as a repeat.
    void announce(const QString &message, Level level, int timeoutMs = announceTimeoutMs);

    void dismiss();

    Level level() const { return _level; }
    // The message shown, without counts or hints (text() has those, and is
    // elided to fit).
    QString message() const { return _message; }
    int repeats() const { return _repeats; }
    int more() const { return _more; }

    static const int announceTimeoutMs = 20000;
    static const int burstMs = 1000;

  Q_SIGNALS:
    void openLog();

  protected:
    void mousePressEvent(QMouseEvent *event) override;

  private:
    void start(const QString &message, Level level);
    void restartTimer(int timeoutMs);
    void updateText();

    QTimer _timer;
    QElapsedTimer _last;
    Level _level = Info;
    QString _message;
    int _repeats = 0;
    int _more = 0;
};

}

#endif

// vim: ts=2 sw=2 et
