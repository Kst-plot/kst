/***************************************************************************
 *                                                                         *
 *   copyright : (C) 2007 The University of Toronto                        *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#ifndef TESTDATASOURCE_H
#define TESTDATASOURCE_H

#include <QObject>
#include <QStringList>
#include <QTemporaryDir>

class TestDataSource : public QObject
{
  Q_OBJECT
  private Q_SLOTS:
    void initTestCase();
    void cleanupTestCase();

    void testAscii();
    void testAsciiSpecialValues_data();
    void testAsciiSpecialValues();
    void testAsciiPreviousValue();
    void testAsciiUnreadableIsLogged();
    void testDirectoriesAreRejectedByFileSources();
    void testDirfile();
    void testQImageSource();
    void testFITSImage();

  private:
    QStringList _plugins;
    QTemporaryDir _settingsDir;
};

#endif

// vim: ts=2 sw=2 et
