/***************************************************************************
                             debugnotifier.h
                             ---------------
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

#ifndef DEBUGNOTIFIER_H
#define DEBUGNOTIFIER_H

#include <QLabel>
#include <QPixmap>

#include "debug.h"

class QMouseEvent;

namespace Kst {

// The log icon in the status bar (devel-docs/messages_plan.md, 4.6).  Always
// there; while warnings or errors have come since the user last looked at
// the log it carries an orange (warnings) or red (an error) mark, and it
// blinks a few times when an error comes.  A click opens the log.
class DebugNotifier : public QLabel {
  Q_OBJECT
  public:
    explicit DebugNotifier(QWidget *parent);
    ~DebugNotifier();

    int unreadErrors() const { return _errors; }
    int unreadWarnings() const { return _warnings; }

  Q_SIGNALS:
    void showDebugLog();

  public Q_SLOTS:
    // A message was logged.
    void logged(const Kst::Debug::LogMessage &message);
    // The user has seen the log (or it was cleared).
    void markRead();

  private Q_SLOTS:
    void blink();

  protected:
    void mousePressEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;

  private:
    void updateIcon(bool mark);

    int _errors;
    int _warnings;
    int _blinkStage;
    bool _gotPress;
    QPixmap _plain;
};

}

#endif

// vim: ts=2 sw=2 et
