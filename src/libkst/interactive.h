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

#ifndef KST_INTERACTIVE_H
#define KST_INTERACTIVE_H

#include <functional>

#include <QFileDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QString>

#include "kstcore_export.h"

class QWidget;

namespace Kst {

/*
 * Non-interactive mode and non-blocking dialogs.
 *
 * kst must never run a nested event loop for a dialog (exec(), the static
 * QMessageBox::warning(...) / QFileDialog::get...() / QInputDialog::get...()
 * calls), and must never show any dialog when nobody is there to answer it:
 * command-line export (--png, --print), QT_QPA_PLATFORM=offscreen, and later
 * a headless IPC start.  See devel-docs/demodal_plan.md.
 *
 * The flag is stored as a property of the application object, so that code
 * in libkst and in the data-source plugins, which cannot see Kst::Application,
 * can read it.  Kst::Application::isInteractive() reads the same flag.
 */

// True unless kst runs without a user who could answer a dialog.
KSTCORE_EXPORT bool isInteractive();
KSTCORE_EXPORT void setInteractive(bool interactive);

// Shows a message box with open() (no nested event loop; it deletes itself
// when closed) and returns at once.  The box comes up as soon as control
// returns to the event loop, window-modal on parent's window if that is
// still shown then, else on the window that window belongs to: a dialog's
// OK button often reports an error and then closes the dialog.  In
// non-interactive mode it shows nothing and logs the message instead:
// Critical as an error, Warning as a warning, anything else as a notice.
KSTCORE_EXPORT void showMessageBox(QWidget *parent, QMessageBox::Icon icon,
                                   const QString &title, const QString &text);

// Asks a question with open() and returns at once; onAnswer is called with
// the button the user chose (or with Cancel/Escape's button if the box was
// closed).  In non-interactive mode it shows nothing, logs the question, and
// calls onAnswer(defaultButton) before returning.
KSTCORE_EXPORT void askQuestion(QWidget *parent, QMessageBox::Icon icon,
                                const QString &title, const QString &text,
                                QMessageBox::StandardButtons buttons,
                                QMessageBox::StandardButton defaultButton,
                                std::function<void(QMessageBox::StandardButton)> onAnswer,
                                const QString &informativeText = QString());

// File dialogs shown with open(); onSelected is called with the chosen path
// only if the user accepts.  dir may be a directory or a file (whose
// directory is opened, with the file preselected), as for the static
// QFileDialog::get...() functions.  The dialog deletes itself when closed.
// In non-interactive mode nothing is shown, the request is logged, and
// onSelected is not called.
KSTCORE_EXPORT void openFileDialog(QWidget *parent, const QString &caption, const QString &dir,
                                   const QString &filter,
                                   std::function<void(const QString &)> onSelected);
KSTCORE_EXPORT void saveFileDialog(QWidget *parent, const QString &caption, const QString &dir,
                                   const QString &filter,
                                   std::function<void(const QString &)> onSelected);
KSTCORE_EXPORT void directoryDialog(QWidget *parent, const QString &caption, const QString &dir,
                                    std::function<void(const QString &)> onSelected);

// Input dialogs shown with open(); the callback is called only if the user
// accepts.  In non-interactive mode nothing is shown and it is not called.
KSTCORE_EXPORT void askInt(QWidget *parent, const QString &title, const QString &label,
                           int value, int minValue, int maxValue, int step,
                           std::function<void(int)> onValue);
KSTCORE_EXPORT void askText(QWidget *parent, const QString &title, const QString &label,
                            const QString &text, std::function<void(const QString &)> onText);

// The nested event loops that remain (processEvents() while the ascii source
// loads, the save prompt on quit) hold a NestedEventLoop while they run, so
// that the IPC server does not start script commands in the middle of them
// (devel-docs/ipc_plan.md, "Interim execution gate").
class KSTCORE_EXPORT NestedEventLoop {
  public:
    NestedEventLoop();
    ~NestedEventLoop();
    NestedEventLoop(const NestedEventLoop &) = delete;
    NestedEventLoop &operator=(const NestedEventLoop &) = delete;
};
KSTCORE_EXPORT bool inNestedEventLoop();

}

#endif

// vim: ts=2 sw=2 et
