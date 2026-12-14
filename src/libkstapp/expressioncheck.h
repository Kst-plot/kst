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

#ifndef EXPRESSIONCHECK_H
#define EXPRESSIONCHECK_H

#include <QObject>
#include <QTimer>

#include <functional>

class QLabel;
class QLineEdit;

namespace Kst {

/* Checks an expression field as the user types and says under it what is
 * wrong (devel-docs/messages_plan.md, 4.1), in a line kept above the field.  isValid() checks the current
 * text whenever it is asked, so a dialog can enable OK and Apply only while
 * it is valid.  The message appears after a short pause, so it does not
 * flash while the user is still typing, and goes as soon as the text is
 * fixed.  Nothing is said about an empty field: the disabled OK button is
 * enough there.
 */
class ExpressionCheck : public QObject {
  Q_OBJECT
  public:
    // Returns true if text can be used; otherwise sets *message.
    typedef std::function<bool(const QString &text, QString *message)> Checker;

    ExpressionCheck(QLineEdit *edit, QLabel *message, Checker check);

    // Whether the current text can be used.  An empty text is usable only
    // when emptyAllowed (editing several objects: empty leaves each one's
    // expression as it is).
    bool isValid(bool emptyAllowed = false) const;

    // Says at once what is wrong with the current text, if anything.  For
    // when the objects it names may have changed.
    void refresh();

    static const int pauseMs = 400;

  private Q_SLOTS:
    void textChanged();
    void showMessage();

  private:
    QLineEdit *_edit;
    QLabel *_message;
    Checker _check;
    QTimer _pause;
};

}

#endif

// vim: ts=2 sw=2 et
