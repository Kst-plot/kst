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

#ifndef KST_SESSIONSCRIPTSDIALOG_H
#define KST_SESSIONSCRIPTSDIALOG_H

#include <QDialog>

#include "kstapp_export.h"

class QLabel;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QTableWidget;

namespace Kst {

class SessionScripts;

// File > Session Scripts...: the session's scripts (ipc_protocol.md 12.4),
// their state and output; add, edit, run, stop; the trusted commands.
class KSTAPP_EXPORT SessionScriptsDialog : public QDialog {
  Q_OBJECT
  public:
    SessionScriptsDialog(SessionScripts *scripts, QWidget *parent = nullptr);

  Q_SIGNALS:
    // The declared scripts were edited (the session is modified).
    void edited();

  private Q_SLOTS:
    void refresh();
    void cellChanged(int row, int column);
    void addScript();
    void removeScript();
    void runOnce();
    void runAndTrust();
    void stopScript();
    void forgetTrust();
    void revokeGrant();
    void selectionChanged();

  private:
    int currentRow() const;
    void commitTable();

    SessionScripts *_scripts;
    QLabel *_folder;
    QTableWidget *_table;
    QPlainTextEdit *_output;
    QListWidget *_grants;
    QPushButton *_remove, *_once, *_trust, *_stop, *_forget, *_revoke;
    bool _refreshing = false;
};

}

#endif

// vim: ts=2 sw=2 et
