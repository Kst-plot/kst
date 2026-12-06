// SPDX-License-Identifier: GPL-2.0-or-later
//
// Writes a session file in the current format from a Kst command line, as `kst` would plot it:
//
//   writesession <out.kst> <kst data options...>
//
// Used to make the current-format fixture in tests/data/sessions (see the README there); not a
// test. Run it from the directory of the data files, so the session refers to them relatively.

#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QTemporaryDir>

#include <cstdio>
#include <vector>

#include "application.h"
#include "document.h"
#include "mainwindow.h"
#include "updatemanager.h"

int main(int argc, char **argv) {
  if (argc < 3) {
    fprintf(stderr, "usage: writesession <out.kst> <kst data options...>\n");
    return 2;
  }
  const QString out = QString::fromLocal8Bit(argv[1]);

  // The command-line parser reads the application's arguments: give it the Kst options only.
  std::vector<char *> args{argv[0]};
  for (int i = 2; i < argc; ++i) {
    args.push_back(argv[i]);
  }
  args.push_back(nullptr);
  int n = int(args.size()) - 1;

  // No user settings (dialog defaults, ASCII options) may leak into the fixture.
  QTemporaryDir settings;
  qputenv("XDG_CONFIG_HOME", settings.path().toLocal8Bit());
  QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, settings.path());
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());

  Kst::Application application(n, args.data());
  Q_INIT_RESOURCE(icons);
  application.initMainWindow();
  if (!application.mainWindow()->initFromCommandLine()) {
    fprintf(stderr, "writesession: the Kst command line failed\n");
    return 1;
  }
  Kst::UpdateManager::self()->doUpdates(true);
  if (!application.mainWindow()->document()->save(out)) {
    fprintf(stderr, "writesession: could not save %s\n", qPrintable(out));
    return 1;
  }

  // Kst saves absolute paths too: replace this machine's directory with a placeholder, as if the
  // session came from another computer. Loading falls back to the fileRelative paths.
  QFile f(out);
  if (!f.open(QIODevice::ReadOnly)) {
    return 1;
  }
  QString text = QString::fromUtf8(f.readAll());
  f.close();
  text.replace(QFileInfo(out).absolutePath(), "/elsewhere/sessions");
  if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(text.toUtf8()) < 0) {
    return 1;
  }
  return 0;
}
