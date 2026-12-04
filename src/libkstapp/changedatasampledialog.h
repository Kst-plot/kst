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

#ifndef CHANGEDATASAMPLEDIALOG_H
#define CHANGEDATASAMPLEDIALOG_H

#include <QDialog>

#include "ui_changedatasampledialog.h"

#include "kstcore_export.h"

namespace Kst {

class ObjectStore;

class ChangeDataSampleDialog : public QDialog, Ui::ChangeDataSampleDialog
{
  Q_OBJECT
  public:
    explicit ChangeDataSampleDialog(QWidget *parent);
    virtual ~ChangeDataSampleDialog();

    void show();

  private slots:
    void addButtonClicked();
    void removeButtonClicked();
    void addAll();
    void removeAll();

    void availableDoubleClicked(QListWidgetItem * item);
    void selectedDoubleClicked(QListWidgetItem * item);

    void modified();
    void updateButtons();

    void initializeEntries();
    void updateDefaults(QListWidgetItem* item);

    void OKClicked();
    void apply();

    void updateCurveListDialog();

  private:

    void updateIndexEntries();
    bool lastSelectedFrame(DataSourcePtr dataSource, const QString &field,
                           qint64 availableFrames, qint64 *frame) const;

    ObjectStore *_store;
    QString _rangeSourceName;
    DataSourcePtr _rangeSourceDataSource;
    QString _rangeSourceField;


};

}

#endif

// vim: ts=2 sw=2 et
