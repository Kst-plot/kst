/***************************************************************************
                              debugnotifier.cpp
                              -----------------
    begin                : Sep 13 2005
    copyright            : (C) 2005 The University of Toronto
    email                : netterfield@astro.utoronto.ca
 ***************************************************************************/

/***************************************************************************
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#include "debugnotifier.h"

#include "geticon.h"

#include <QMouseEvent>
#include <QPainter>
#include <QTimer>

#define BLINK_TICK 250
#define BLINK_STAGES 10

namespace Kst {

DebugNotifier::DebugNotifier(QWidget *parent)
: QLabel(parent), _errors(0), _warnings(0), _blinkStage(BLINK_STAGES), _gotPress(false) {
  setObjectName(QStringLiteral("_logIcon"));
  _plain = KstGetIcon("text-x-log").pixmap(16, 16);
  updateIcon(false);
}


DebugNotifier::~DebugNotifier() {
}


void DebugNotifier::logged(const Debug::LogMessage &message) {
  if (message.level == Debug::Error) {
    ++_errors;
    if (_blinkStage >= BLINK_STAGES) {
      _blinkStage = 0;
      QTimer::singleShot(BLINK_TICK, this, SLOT(blink()));
    }
  } else if (message.level == Debug::Warning) {
    ++_warnings;
  } else {
    return;
  }
  updateIcon(true);
}


void DebugNotifier::markRead() {
  _errors = 0;
  _warnings = 0;
  _blinkStage = BLINK_STAGES;
  updateIcon(false);
}


void DebugNotifier::blink() {
  if (_blinkStage >= BLINK_STAGES || (_errors == 0 && _warnings == 0)) {
    return;
  }
  ++_blinkStage;
  // Ends with the mark on.
  updateIcon(_blinkStage % 2 == 0 || _blinkStage >= BLINK_STAGES);
  QTimer::singleShot(BLINK_TICK, this, SLOT(blink()));
}


void DebugNotifier::updateIcon(bool mark) {
  if (_errors == 0 && _warnings == 0) {
    setPixmap(_plain);
    setToolTip(tr("Log: click to open it."));
    return;
  }

  QPixmap pm = _plain;
  if (mark) {
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(Qt::white, 1));
    p.setBrush(_errors > 0 ? QColor(0xd0, 0x20, 0x20) : QColor(0xf0, 0xa0, 0x20));
    const qreal d = pm.width() / pm.devicePixelRatio() * 0.6;
    const qreal w = pm.width() / pm.devicePixelRatio();
    p.drawEllipse(QRectF(w - d - 0.5, w - d - 0.5, d, d));
  }
  setPixmap(pm);

  QString since;
  if (_errors > 0 && _warnings > 0) {
    since = tr("%n error(s) and ", "", _errors) + tr("%n warning(s)", "", _warnings);
  } else if (_errors > 0) {
    since = tr("%n error(s)", "", _errors);
  } else {
    since = tr("%n warning(s)", "", _warnings);
  }
  setToolTip(tr("%1 since you last looked at the log: click to open it.").arg(since));
}


void DebugNotifier::mousePressEvent(QMouseEvent *e) {
  if (rect().contains(e->pos())) {
    _gotPress = true;
  }
}


void DebugNotifier::mouseReleaseEvent(QMouseEvent *e) {
  if (_gotPress && rect().contains(e->pos()) && e->button() == Qt::LeftButton) {
    emit showDebugLog();
  }
  _gotPress = false;
}

}

#undef BLINK_TICK
#undef BLINK_STAGES

// vim: ts=2 sw=2 et
