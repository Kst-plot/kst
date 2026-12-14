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

#include <QLabel>
#include <QTimer>

#include "kstapp_export.h"

namespace Kst {

// A message in the status bar that stays put while the status bar's
// ordinary message (the mouse position over a plot, ...) changes: scripts'
// notifications (ipc_protocol.md section 10.5).  Info is plain, warnings
// orange, errors red.  Hidden when there is nothing to show; a click
// dismisses it.
class KSTAPP_EXPORT NotificationLabel : public QLabel {
  Q_OBJECT
  public:
    enum Level { Info, Warning, Error };

    explicit NotificationLabel(QWidget *parent = nullptr);

    // Shows message for timeoutMs (0: until the next one).
    void notify(const QString &message, Level level, int timeoutMs);
    void dismiss();

    Level level() const { return _level; }

  protected:
    void mousePressEvent(QMouseEvent *event) override;

  private:
    QTimer _timer;
    Level _level = Info;
};

}

#endif

// vim: ts=2 sw=2 et
