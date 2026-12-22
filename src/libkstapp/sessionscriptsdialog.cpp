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

#include "sessionscriptsdialog.h"

#include "sessionscripts.h"

#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QScrollBar>
#include <QSplitter>
#include <QTableWidget>
#include <QVBoxLayout>

namespace Kst {

enum Column { CommandColumn = 0, RestartColumn, StateColumn, TrustedColumn };

static QString stateText(const QString &state) {
  if (state == QLatin1String("not_started")) return SessionScriptsDialog::tr("not started");
  if (state == QLatin1String("waiting_for_trust")) return SessionScriptsDialog::tr("asking whether to run");
  if (state == QLatin1String("not_trusted")) return SessionScriptsDialog::tr("not run (not trusted)");
  if (state == QLatin1String("disabled")) return SessionScriptsDialog::tr("not run (not interactive)");
  if (state == QLatin1String("restarting")) return SessionScriptsDialog::tr("restarting");
  if (state == QLatin1String("crashed")) return SessionScriptsDialog::tr("crashed (gave up)");
  return state;
}

SessionScriptsDialog::SessionScriptsDialog(SessionScripts *scripts, QWidget *parent)
  : QDialog(parent), _scripts(scripts) {
  setWindowTitle(tr("Session Scripts"));
  setAttribute(Qt::WA_DeleteOnClose);
  QVBoxLayout *layout = new QVBoxLayout(this);

  QLabel *intro = new QLabel(tr("Programs this session runs when it is opened, with the session file's folder as "
                                "their working directory. Write the interpreter in the command "
                                "(<tt>python3 alert.py</tt>); no shell runs it."), this);
  intro->setWordWrap(true);
  layout->addWidget(intro);
  _folder = new QLabel(this);
  _folder->setTextInteractionFlags(Qt::TextSelectableByMouse);
  layout->addWidget(_folder);

  QSplitter *split = new QSplitter(Qt::Vertical, this);
  _table = new QTableWidget(0, 4, split);
  _table->setHorizontalHeaderLabels({tr("Command"), tr("Restart on crash"), tr("State"), tr("Trusted")});
  _table->horizontalHeader()->setSectionResizeMode(CommandColumn, QHeaderView::Stretch);
  _table->setSelectionBehavior(QAbstractItemView::SelectRows);
  _table->setSelectionMode(QAbstractItemView::SingleSelection);
  _output = new QPlainTextEdit(split);
  _output->setReadOnly(true);
  _output->setPlaceholderText(tr("Output of the selected script"));
  layout->addWidget(split, 1);

  QHBoxLayout *row = new QHBoxLayout;
  QPushButton *add = new QPushButton(tr("&Add"), this);
  _remove = new QPushButton(tr("&Remove"), this);
  _once = new QPushButton(tr("Run &Once"), this);
  _trust = new QPushButton(tr("Run and &Trust"), this);
  _stop = new QPushButton(tr("&Stop"), this);
  _forget = new QPushButton(tr("&Forget Trust"), this);
  for (QPushButton *b : {add, _remove, _once, _trust, _stop, _forget}) {
    b->setAutoDefault(false);
    row->addWidget(b);
  }
  row->addStretch();
  layout->addLayout(row);

  layout->addWidget(new QLabel(tr("Commands you trust, in every folder:"), this));
  QHBoxLayout *grantRow = new QHBoxLayout;
  _grants = new QListWidget(this);
  _grants->setMaximumHeight(120);
  grantRow->addWidget(_grants, 1);
  _revoke = new QPushButton(tr("Re&voke"), this);
  _revoke->setAutoDefault(false);
  grantRow->addWidget(_revoke, 0, Qt::AlignTop);
  layout->addLayout(grantRow);

  QDialogButtonBox *close = new QDialogButtonBox(QDialogButtonBox::Close, this);
  connect(close, &QDialogButtonBox::rejected, this, &QDialog::close);
  layout->addWidget(close);

  connect(add, &QPushButton::clicked, this, &SessionScriptsDialog::addScript);
  connect(_remove, &QPushButton::clicked, this, &SessionScriptsDialog::removeScript);
  connect(_once, &QPushButton::clicked, this, &SessionScriptsDialog::runOnce);
  connect(_trust, &QPushButton::clicked, this, &SessionScriptsDialog::runAndTrust);
  connect(_stop, &QPushButton::clicked, this, &SessionScriptsDialog::stopScript);
  connect(_forget, &QPushButton::clicked, this, &SessionScriptsDialog::forgetTrust);
  connect(_revoke, &QPushButton::clicked, this, &SessionScriptsDialog::revokeGrant);
  connect(_table, &QTableWidget::cellChanged, this, &SessionScriptsDialog::cellChanged);
  connect(_table, &QTableWidget::itemSelectionChanged, this, &SessionScriptsDialog::selectionChanged);
  connect(_grants, &QListWidget::itemSelectionChanged, this, &SessionScriptsDialog::selectionChanged);
  connect(_scripts, &SessionScripts::changed, this, &SessionScriptsDialog::refresh);
  resize(760, 520);
  refresh();
}

int SessionScriptsDialog::currentRow() const {
  const QList<QTableWidgetSelectionRange> ranges = _table->selectedRanges();
  return ranges.isEmpty() ? -1 : ranges.first().topRow();
}

void SessionScriptsDialog::refresh() {
  _refreshing = true;
  const int keep = currentRow();
  const QString folder = _scripts->folder();
  _folder->setText(folder.isEmpty() ? tr("Working directory: none yet (save the session first)")
                                    : tr("Working directory: %1").arg(folder));
  const QJsonArray status = _scripts->status();
  _table->setRowCount(status.size());
  for (int i = 0; i < status.size(); ++i) {
    const QJsonObject s = status.at(i).toObject();
    auto item = [&](int column) {
      QTableWidgetItem *it = _table->item(i, column);
      if (!it) {
        it = new QTableWidgetItem;
        _table->setItem(i, column, it);
      }
      return it;
    };
    QTableWidgetItem *cmd = item(CommandColumn);
    if (cmd->text() != s.value(QStringLiteral("command")).toString()) {
      cmd->setText(s.value(QStringLiteral("command")).toString());
    }
    QTableWidgetItem *restart = item(RestartColumn);
    restart->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
    restart->setCheckState(s.value(QStringLiteral("restart")).toString() == QLatin1String("on_crash") ? Qt::Checked
                                                                                                       : Qt::Unchecked);
    QString state = stateText(s.value(QStringLiteral("state")).toString());
    if (s.value(QStringLiteral("pid")).isDouble()) {
      state += tr(" (pid %1)").arg(qint64(s.value(QStringLiteral("pid")).toDouble()));
    }
    if (s.value(QStringLiteral("exit_code")).isDouble()) {
      state += tr(", status %1").arg(s.value(QStringLiteral("exit_code")).toInt());
    }
    if (s.value(QStringLiteral("error")).isString()) {
      state += QStringLiteral(": ") + s.value(QStringLiteral("error")).toString();
    }
    QTableWidgetItem *st = item(StateColumn);
    st->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
    st->setText(state);
    QTableWidgetItem *tr_ = item(TrustedColumn);
    tr_->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
    tr_->setText(s.value(QStringLiteral("trusted")).toBool() ? tr("yes") : tr("no"));
  }
  if (keep >= 0 && keep < status.size()) {
    _table->selectRow(keep);
  }
  _grants->clear();
  for (const SessionScripts::Grant &g : _scripts->grants()) {
    QListWidgetItem *it = new QListWidgetItem(QStringLiteral("%1   in   %2").arg(g.words.join(QLatin1Char(' ')), g.folder));
    it->setData(Qt::UserRole, g.folder);
    it->setData(Qt::UserRole + 1, g.words);
    _grants->addItem(it);
  }
  _refreshing = false;
  selectionChanged();
}

void SessionScriptsDialog::selectionChanged() {
  const int row = currentRow();
  const QString state = row >= 0 ? _scripts->state(row) : QString();
  const bool running = state == QLatin1String("running") || state == QLatin1String("restarting");
  const bool canRun = row >= 0 && !running && !_scripts->folder().isEmpty();
  _remove->setEnabled(row >= 0);
  _once->setEnabled(canRun);
  _trust->setEnabled(canRun);
  _stop->setEnabled(running);
  const QJsonArray status = _scripts->status();
  _forget->setEnabled(row >= 0 && status.at(row).toObject().value(QStringLiteral("trusted")).toBool());
  _revoke->setEnabled(_grants->currentItem() != nullptr);
  const QString text = row >= 0 ? _scripts->output(row).join(QLatin1Char('\n')) : QString();
  if (_output->toPlainText() != text) {
    _output->setPlainText(text);
    _output->verticalScrollBar()->setValue(_output->verticalScrollBar()->maximum());
  }
}

void SessionScriptsDialog::commitTable() {
  QList<SessionScripts::Script> list;
  for (int i = 0; i < _table->rowCount(); ++i) {
    SessionScripts::Script s;
    s.command = _table->item(i, CommandColumn) ? _table->item(i, CommandColumn)->text().trimmed() : QString();
    s.restartOnCrash = _table->item(i, RestartColumn)
                       && _table->item(i, RestartColumn)->checkState() == Qt::Checked;
    list << s;
  }
  if (list != _scripts->scripts()) {
    _scripts->setScripts(list);
    emit edited();
  }
}

void SessionScriptsDialog::cellChanged(int, int) {
  if (!_refreshing) {
    commitTable();
  }
}

void SessionScriptsDialog::addScript() {
  QList<SessionScripts::Script> list = _scripts->scripts();
  SessionScripts::Script s;
  s.command = QStringLiteral("python3 script.py");
  list << s;
  _scripts->setScripts(list);
  emit edited();
  const int row = list.size() - 1;
  _table->selectRow(row);
  _table->editItem(_table->item(row, CommandColumn));
}

void SessionScriptsDialog::removeScript() {
  const int row = currentRow();
  QList<SessionScripts::Script> list = _scripts->scripts();
  if (row >= 0 && row < list.size()) {
    list.removeAt(row);
    _scripts->setScripts(list);
    emit edited();
  }
}

void SessionScriptsDialog::runOnce() {
  _scripts->start(currentRow(), false);
}

void SessionScriptsDialog::runAndTrust() {
  _scripts->start(currentRow(), true);
}

void SessionScriptsDialog::stopScript() {
  _scripts->stop(currentRow());
}

void SessionScriptsDialog::forgetTrust() {
  const int row = currentRow();
  const QList<SessionScripts::Script> list = _scripts->scripts();
  if (row >= 0 && row < list.size()) {
    _scripts->revoke(_scripts->folder(), list.at(row).command);
  }
}

void SessionScriptsDialog::revokeGrant() {
  QListWidgetItem *it = _grants->currentItem();
  if (!it) {
    return;
  }
  _scripts->revokeGrant(SessionScripts::Grant{it->data(Qt::UserRole).toString(),
                                              it->data(Qt::UserRole + 1).toStringList()});
}

}

// vim: ts=2 sw=2 et
