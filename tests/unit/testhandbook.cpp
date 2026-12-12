/***************************************************************************
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

// The handbook built by docbook/CMakeLists.txt: Help finds it (tests run from build/bin, where it
// is at ../KST_HANDBOOK_DIR like an installed kst), and its pages' links all resolve. Without
// meinproc there is none, and Help goes to the web; in a Flatpak, Help always goes to the web.

#include <QtTest>

#include <QDir>
#include <QRegularExpression>

#include "handbook.h"

class TestHandbook : public QObject {
  Q_OBJECT

private Q_SLOTS:
  void helpFindsTheHandbook() {
    const QUrl url = Kst::handbookUrl();
#ifdef KST_HAVE_HANDBOOK
    QVERIFY2(url.isLocalFile(), qPrintable(url.toString()));
    QCOMPARE(url.toLocalFile(), Kst::handbookIndexPath());
#else
    QCOMPARE(url.scheme(), QStringLiteral("https"));
#endif
  }

  void flatpakUsesTheWebCopy() {
    qputenv("FLATPAK_ID", "org.kde.kst");
    const QUrl url = Kst::handbookUrl();
    qunsetenv("FLATPAK_ID");
    QCOMPARE(url.scheme(), QStringLiteral("https"));
  }

  void linksResolve() {
#ifndef KST_HAVE_HANDBOOK
    QSKIP("the handbook was not built (no meinproc)");
#endif
    const QDir html = QFileInfo(Kst::handbookIndexPath()).dir();
    const QStringList pages = html.entryList({QStringLiteral("*.html")}, QDir::Files);
    QVERIFY(pages.size() > 10);
    // Local links: no scheme (http:, mailto:, help:), anchor stripped.
    const QRegularExpression link(QStringLiteral("(?:href|src)=\"(?![a-z]+:)([^\"#]+)"));
    QStringList missing;
    for (const QString &page : pages) {
      QFile f(html.filePath(page));
      QVERIFY(f.open(QIODevice::ReadOnly));
      const QString text = QString::fromUtf8(f.readAll());
      for (auto it = link.globalMatch(text); it.hasNext();) {
        const QString target = it.next().captured(1);
        if (!QFileInfo::exists(html.filePath(target))) {
          missing << page + QStringLiteral(" -> ") + target;
        }
      }
      QVERIFY2(!text.contains(QStringLiteral("help:/")), qPrintable(page + " links help:/, which only KHelpCenter opens"));
    }
    missing.removeDuplicates();
    QVERIFY2(missing.isEmpty(), qPrintable(missing.join(QLatin1Char('\n'))));
  }
};

QTEST_GUILESS_MAIN(TestHandbook)
#include "testhandbook.moc"
