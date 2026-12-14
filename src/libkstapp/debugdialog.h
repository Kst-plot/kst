/***************************************************************************
 *                                                                         *
 *   copyright : (C) 2007 The University of Toronto                        *
 *                   netterfield@astro.utoronto.ca                         *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#ifndef DEBUGDIALOG_H
#define DEBUGDIALOG_H

#include <QDialog>

#include "ui_debugdialog.h"
#include "debug.h"

#include "kstcore_export.h"
#include "objectstore.h"

namespace Kst {

class LogWidget;

class DebugDialog : public QDialog, Ui::DebugDialog
{
  Q_OBJECT
  public:
    explicit DebugDialog(QWidget *parent);
    virtual ~DebugDialog();

    void setObjectStore(ObjectStore* store) { _store = store; }

    // Shows the dialog on its Log tab, scrolled to the newest entry.
    void showLog();

  Q_SIGNALS:
    // Every message logged, in the GUI thread (devel-docs/messages_plan.md).
    void messageLogged(const Kst::Debug::LogMessage &message);
    void notifyAllClear();

  public Q_SLOTS:
    void clear();
    void show();
    void clearDSSettings();

  protected:
    bool event(QEvent *e);

  private:
    LogWidget *_log;
    ObjectStore *_store;
};

}

#endif

// vim: ts=2 sw=2 et
