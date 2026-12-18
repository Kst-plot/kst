/***************************************************************************
 *                                                                         *
 *   copyright : (C) 2007 The University of Toronto                        *
 *               netterfield@astro.utoronto.ca                             *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#include "application.h"
#include "settings.h"
#include "debug.h"
#include "ipcserver.h"
#include "ipcstream.h"
#include "translations.h"

#include <QLoggingCategory>
#include <QDebug>
#include <time.h>

#ifdef Q_CC_MSVC
__declspec(dllexport)
#endif

void nullMessageOutput(QtMsgType type, const QMessageLogContext &context, const QString &msg)
{
  Q_UNUSED(type)
  Q_UNUSED(context)
  Q_UNUSED(msg)
}

int main(int argc, char *argv[]) {

  QLoggingCategory::setFilterRules(QStringLiteral("qt.svg.draw.warning=false"));

#ifdef QT_NO_WARNING_OUTPUT
  qInstallMessageHandler(nullMessageOutput);
#endif
  srand(time(NULL));

  // --headless: no window system.  This must be decided before the
  // application object exists.
  for (int i = 1; i < argc; ++i) {
    if (qstrcmp(argv[i], "--headless") == 0) {
      qputenv("QT_QPA_PLATFORM", "offscreen");
    }
  }
  Kst::Application app(argc, argv);

  Q_INIT_RESOURCE(icons);
  Kst::installTranslations(app);

  // IPC data sources (IPC:<name>) can be in a session given on the command line.
  Kst::Ipc::registerStreamSource();
  app.initMainWindow();
  if (app.mainWindow()->initFromCommandLine()) {
    Kst::Ipc::Server server(Kst::Ipc::Server::optionsFromArguments(app.arguments()));
    server.start();
    app.mainWindow()->show();
    const int status = app.exec();
    server.shutdown();
    return status;
  }
  // Command-line export (--png, --print) or bad arguments: done.  When run
  // non-interactively, errors went to stderr; report them in the exit status.
  if (!app.isInteractive() && Kst::Debug::self()->hasNewError()) {
    return 1;
  }
  return 0;
}
