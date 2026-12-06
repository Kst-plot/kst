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

#ifndef TESTDATAMATRIX_H
#define TESTDATAMATRIX_H

#include <QObject>
#include <QTemporaryDir>

class TestDataMatrix : public QObject
{
  Q_OBJECT
  private Q_SLOTS:
    void initTestCase();
    void cleanupTestCase();

    void testDataMatrix();

  private:
    QTemporaryDir _settingsDir;
};

#endif

// vim: ts=2 sw=2 et
