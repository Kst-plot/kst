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

#include "expressioncheck.h"

#include <QLabel>
#include <QLineEdit>
#include <QPalette>

namespace Kst {

ExpressionCheck::ExpressionCheck(QLineEdit *edit, QLabel *message, Checker check)
  : QObject(edit), _edit(edit), _message(message), _check(check) {
  QPalette palette = _message->palette();
  palette.setColor(QPalette::WindowText, QColor(0xd0, 0x30, 0x30));
  _message->setPalette(palette);
  _message->hide();

  _pause.setSingleShot(true);
  _pause.setInterval(pauseMs);
  connect(&_pause, &QTimer::timeout, this, &ExpressionCheck::showMessage);
  connect(_edit, &QLineEdit::textChanged, this, &ExpressionCheck::textChanged);
}


bool ExpressionCheck::isValid(bool emptyAllowed) const {
  const QString text = _edit->text();
  if (text.trimmed().isEmpty()) {
    return emptyAllowed;
  }
  return _check(text, nullptr);
}


void ExpressionCheck::textChanged() {
  if (_edit->text().trimmed().isEmpty() || _check(_edit->text(), nullptr)) {
    _pause.stop();
    _message->hide();
  } else {
    _pause.start();
  }
}


void ExpressionCheck::showMessage() {
  QString message;
  if (_edit->text().trimmed().isEmpty() || _check(_edit->text(), &message)) {
    _message->hide();
  } else {
    _message->setText(message);
    _message->show();
  }
}


void ExpressionCheck::refresh() {
  _pause.stop();
  showMessage();
}

}

// vim: ts=2 sw=2 et
