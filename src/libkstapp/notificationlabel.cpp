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

#include "notificationlabel.h"

#include <QFontMetrics>

namespace Kst {

NotificationLabel::NotificationLabel(QWidget *parent) : QLabel(parent) {
  setObjectName(QStringLiteral("_notification"));
  setTextFormat(Qt::PlainText);
  _timer.setSingleShot(true);
  connect(&_timer, &QTimer::timeout, this, &NotificationLabel::dismiss);
  hide();
}


void NotificationLabel::notify(const QString &message, Level level, int timeoutMs) {
  start(message, level);
  restartTimer(timeoutMs);
}


void NotificationLabel::announce(const QString &message, Level level, int timeoutMs) {
  const QString m = message.simplified();
  if (isHidden()) {
    start(m, level);
  } else if (m == _message && level == _level) {
    ++_repeats;
  } else if (level > _level) {
    // The worst message of a burst is the one shown.
    const int counted = _repeats + _more;
    start(m, level);
    _more = counted;
  } else if (level < _level || _last.elapsed() < burstMs) {
    ++_more;
  } else {
    start(m, level);
  }
  _last.restart();
  restartTimer(timeoutMs);
  updateText();
}


void NotificationLabel::start(const QString &message, Level level) {
  _level = level;
  _message = message.simplified();
  _repeats = 1;
  _more = 0;
  _last.restart();
  switch (level) {
  case Warning:
    setStyleSheet(QStringLiteral("QLabel { background: #f0a020; color: black; padding: 1px 6px; }"));
    break;
  case Error:
    setStyleSheet(QStringLiteral("QLabel { background: #d02020; color: white; padding: 1px 6px; }"));
    break;
  default:
    setStyleSheet(QStringLiteral("QLabel { padding: 1px 6px; }"));
    break;
  }
  updateText();
  show();
}


void NotificationLabel::restartTimer(int timeoutMs) {
  if (timeoutMs > 0) {
    _timer.start(timeoutMs);
  } else {
    _timer.stop();
  }
}


void NotificationLabel::updateText() {
  QString counts;
  if (_repeats > 1) {
    counts += QStringLiteral(" (×%1)").arg(_repeats);
  }
  if (_more > 0) {
    counts += tr(" (and %n more)", "", _more);
  }
  const QString hint = _level >= Warning ? tr(" — click for the log") : QString();

  // Elide the message, never the counts or the hint.
  const QWidget *bar = parentWidget();
  const int maxWidth = bar ? qMax(200, bar->width() * 3 / 5) : 600;
  const QFontMetrics fm(font());
  const int room = qMax(50, maxWidth - fm.horizontalAdvance(counts + hint));
  setText(fm.elidedText(_message, Qt::ElideRight, room) + counts + hint);
  setToolTip(_message + counts + '\n' +
             (_level >= Warning ? tr("Click to open the log.") : tr("Click to dismiss.")));
}


void NotificationLabel::dismiss() {
  _timer.stop();
  _message.clear();
  _repeats = 0;
  _more = 0;
  clear();
  hide();
}


void NotificationLabel::mousePressEvent(QMouseEvent *event) {
  QLabel::mousePressEvent(event);
  const bool logged = _level >= Warning;
  dismiss();
  if (logged) {
    emit openLog();
  }
}

}

// vim: ts=2 sw=2 et
