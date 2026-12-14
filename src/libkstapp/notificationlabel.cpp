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

namespace Kst {

NotificationLabel::NotificationLabel(QWidget *parent) : QLabel(parent) {
  setObjectName(QStringLiteral("_notification"));
  setTextFormat(Qt::PlainText);
  setToolTip(tr("Click to dismiss"));
  _timer.setSingleShot(true);
  connect(&_timer, &QTimer::timeout, this, &NotificationLabel::dismiss);
  hide();
}

void NotificationLabel::notify(const QString &message, Level level, int timeoutMs) {
  _level = level;
  setText(message.simplified());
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
  show();
  if (timeoutMs > 0) {
    _timer.start(timeoutMs);
  } else {
    _timer.stop();
  }
}

void NotificationLabel::dismiss() {
  _timer.stop();
  clear();
  hide();
}

void NotificationLabel::mousePressEvent(QMouseEvent *event) {
  QLabel::mousePressEvent(event);
  dismiss();
}

}

// vim: ts=2 sw=2 et
