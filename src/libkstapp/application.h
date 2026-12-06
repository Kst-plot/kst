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

#ifndef APPLICATION_H
#define APPLICATION_H

#include <QPointer>
#include <QApplication>


#include "mainwindow.h"

#define kstApp \
  (static_cast<Kst::Application*>(QCoreApplication::instance()))

namespace Kst {

class Application : public QApplication
{
  Q_OBJECT
  public:
    Application(int &argc, char **argv);
    virtual ~Application();

    MainWindow *mainWindow() const;

    void initMainWindow();
    QString userName() {return _userName;}

    // False when nobody can answer a dialog: a command-line export that
    // exits afterwards (--png, --print), QT_QPA_PLATFORM=offscreen, and
    // later a headless IPC start.  Then no code path may show a dialog:
    // errors go to the log and stderr, and questions take their defaults.
    // The flag is shared with libkst; see Kst::isInteractive().
    bool isInteractive() const;
    void setInteractive(bool interactive);
private:
    QPointer<MainWindow> _mainWindow;
    QString _userName;
};

}

#endif

// vim: ts=2 sw=2 et
