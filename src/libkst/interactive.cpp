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

#include "interactive.h"

#include <atomic>

#include "debug.h"

#include <QCoreApplication>
#include <QInputDialog>
#include <QPointer>
#include <QTimer>

namespace Kst {

static const char *interactiveProperty = "kstInteractive";

bool isInteractive() {
  QCoreApplication *app = QCoreApplication::instance();
  if (!app) {
    return false;
  }
  const QVariant v = app->property(interactiveProperty);
  return v.isValid() ? v.toBool() : true;
}


static std::atomic<int> nestedEventLoops{0};

NestedEventLoop::NestedEventLoop() {
  nestedEventLoops.fetch_add(1);
}


NestedEventLoop::~NestedEventLoop() {
  nestedEventLoops.fetch_sub(1);
}


bool inNestedEventLoop() {
  return nestedEventLoops.load() > 0;
}


void setInteractive(bool interactive) {
  QCoreApplication *app = QCoreApplication::instance();
  if (app) {
    app->setProperty(interactiveProperty, interactive);
  }
}


static void logInstead(QMessageBox::Icon icon, const QString &title, const QString &text) {
  const QString msg = title.isEmpty() ? text : QString("%1: %2").arg(title, text);
  switch (icon) {
    case QMessageBox::Critical:
      Debug::self()->log(msg, Debug::Error);
      break;
    case QMessageBox::Warning:
      Debug::self()->log(msg, Debug::Warning);
      break;
    default:
      Debug::self()->log(msg, Debug::Notice);
      break;
  }
}


void showMessageBox(QWidget *parent, QMessageBox::Icon icon,
                    const QString &title, const QString &text) {
  if (!isInteractive()) {
    logInstead(icon, title, text);
    return;
  }
  QPointer<QWidget> window = parent ? parent->window() : nullptr;
  QPointer<QWidget> fallback = (window && window->parentWidget()) ? window->parentWidget()->window() : nullptr;
  QTimer::singleShot(0, QCoreApplication::instance(), [window, fallback, icon, title, text]() {
    QWidget *boxParent = nullptr;
    if (window && window->isVisible()) {
      boxParent = window;
    } else if (fallback && fallback->isVisible()) {
      boxParent = fallback;
    }
    QMessageBox *box = new QMessageBox(icon, title, text, QMessageBox::Ok, boxParent);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->open();
  });
}


void askQuestion(QWidget *parent, QMessageBox::Icon icon,
                 const QString &title, const QString &text,
                 QMessageBox::StandardButtons buttons,
                 QMessageBox::StandardButton defaultButton,
                 std::function<void(QMessageBox::StandardButton)> onAnswer,
                 const QString &informativeText) {
  if (!isInteractive()) {
    logInstead(QMessageBox::Information, title,
               QCoreApplication::translate("Kst", "%1 (non-interactive: answered with the default)").arg(text));
    if (onAnswer) {
      onAnswer(defaultButton);
    }
    return;
  }
  QMessageBox *box = new QMessageBox(icon, title, text, buttons, parent);
  box->setDefaultButton(defaultButton);
  if (!informativeText.isEmpty()) {
    box->setInformativeText(informativeText);
  }
  box->setAttribute(Qt::WA_DeleteOnClose);
  QPointer<QMessageBox> guard(box);
  QObject::connect(box, &QMessageBox::finished, box, [guard, onAnswer](int) {
    if (guard && onAnswer) {
      onAnswer(guard->standardButton(guard->clickedButton()));
    }
  });
  box->open();
}


static bool refuse(const QString &what, const QString &caption) {
  if (isInteractive()) {
    return false;
  }
  Debug::self()->log(QCoreApplication::translate("Kst", "Non-interactive: %1 '%2' not shown.").arg(what, caption),
                     Debug::Warning);
  return true;
}


static void showFileDialog(QWidget *parent, const QString &caption, const QString &dir,
                           const QString &filter, QFileDialog::AcceptMode acceptMode,
                           QFileDialog::FileMode fileMode,
                           std::function<void(const QString &)> onSelected) {
  if (refuse(QCoreApplication::translate("Kst", "file dialog"), caption)) {
    return;
  }
  // This constructor treats dir as the static QFileDialog::get...()
  // functions do: a file in it is preselected, a missing directory falls
  // back to the nearest existing one, and an empty one to the directory
  // last visited.
  QFileDialog *dialog = new QFileDialog(parent, caption, dir, filter);
  dialog->setAttribute(Qt::WA_DeleteOnClose);
  dialog->setAcceptMode(acceptMode);
  dialog->setFileMode(fileMode);
  if (fileMode == QFileDialog::Directory) {
    dialog->setOption(QFileDialog::ShowDirsOnly, true);
  }
  QObject::connect(dialog, &QFileDialog::fileSelected, dialog, [onSelected](const QString &file) {
    if (onSelected && !file.isEmpty()) {
      onSelected(file);
    }
  });
  dialog->open();
}


void openFileDialog(QWidget *parent, const QString &caption, const QString &dir,
                    const QString &filter, std::function<void(const QString &)> onSelected) {
  showFileDialog(parent, caption, dir, filter, QFileDialog::AcceptOpen,
                 QFileDialog::ExistingFile, onSelected);
}


void saveFileDialog(QWidget *parent, const QString &caption, const QString &dir,
                    const QString &filter, std::function<void(const QString &)> onSelected) {
  showFileDialog(parent, caption, dir, filter, QFileDialog::AcceptSave,
                 QFileDialog::AnyFile, onSelected);
}


void directoryDialog(QWidget *parent, const QString &caption, const QString &dir,
                     std::function<void(const QString &)> onSelected) {
  showFileDialog(parent, caption, dir, QString(), QFileDialog::AcceptOpen,
                 QFileDialog::Directory, onSelected);
}


void askInt(QWidget *parent, const QString &title, const QString &label,
            int value, int minValue, int maxValue, int step,
            std::function<void(int)> onValue) {
  if (refuse(QCoreApplication::translate("Kst", "input dialog"), title)) {
    return;
  }
  QInputDialog *dialog = new QInputDialog(parent);
  dialog->setAttribute(Qt::WA_DeleteOnClose);
  dialog->setWindowTitle(title);
  dialog->setLabelText(label);
  dialog->setInputMode(QInputDialog::IntInput);
  dialog->setIntRange(minValue, maxValue);
  dialog->setIntStep(step);
  dialog->setIntValue(value);
  QObject::connect(dialog, &QInputDialog::intValueSelected, dialog, [onValue](int v) {
    if (onValue) {
      onValue(v);
    }
  });
  dialog->open();
}


void askText(QWidget *parent, const QString &title, const QString &label,
             const QString &text, std::function<void(const QString &)> onText) {
  if (refuse(QCoreApplication::translate("Kst", "input dialog"), title)) {
    return;
  }
  QInputDialog *dialog = new QInputDialog(parent);
  dialog->setAttribute(Qt::WA_DeleteOnClose);
  dialog->setWindowTitle(title);
  dialog->setLabelText(label);
  dialog->setInputMode(QInputDialog::TextInput);
  dialog->setTextEchoMode(QLineEdit::Normal);
  dialog->setTextValue(text);
  QObject::connect(dialog, &QInputDialog::textValueSelected, dialog, [onText](const QString &t) {
    if (onText) {
      onText(t);
    }
  });
  dialog->open();
}

}

// vim: ts=2 sw=2 et
