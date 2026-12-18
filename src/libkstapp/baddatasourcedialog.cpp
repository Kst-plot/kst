/***************************************************************************
 *                                                                         *
 *   copyright : (C) 2009 The University of Toronto                        *
 *                   netterfield@astro.utoronto.ca                         *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#include <config.h>
#include "baddatasourcedialog.h"
#include "datasourcepluginmanager.h"
#include "datasourceconfiguredialog.h"


#include <QDebug>
#include <QThreadPool>


namespace Kst {

BadDatasourceDialog::BadDatasourceDialog(QString *filename, ObjectStore *store, QWidget *parent)
  : QDialog(parent), _store(store), _dataSource(0), _requestID(0), _fileName(filename)  {
   setupUi(this);

   connect(_url, SIGNAL(changed(QString)), this, SLOT(fileNameChanged(QString)));
   connect(_configureSource, SIGNAL(clicked()), this, SLOT(showConfigWidget()));
   connect(_skip, SIGNAL(clicked()), this, SLOT(skip()));
   connect(_change, SIGNAL(clicked()), this, SLOT(change()));

   _label->setText(tr("%1: File not found.  ").arg(*filename));
   _url->setFile(*filename);
   filename->clear();
   QApplication::restoreOverrideCursor();
}


BadDatasourceDialog::~BadDatasourceDialog() {
}

void BadDatasourceDialog::showConfigWidget() {
  // Window-modal, without a nested event loop.
  DataSourceConfigureDialog *dialog = new DataSourceConfigureDialog(DataDialog::New, _dataSource, this);
  dialog->setAttribute(Qt::WA_DeleteOnClose);
  connect(dialog, &QDialog::accepted, this, [this, dialog]() {
    fileNameChanged(dialog->dataSource()->fileName());
  });
  dialog->open();
}


void BadDatasourceDialog::fileNameChanged(const QString &file) {
  _dataSource = 0;
  _configureSource->setEnabled(false);
  _change->setEnabled(false);
  _fileType->setText(QString());

  _requestID += 1;
  ValidateDataSourceThread *validateDSThread = new ValidateDataSourceThread(file, _requestID);
  connect(validateDSThread, SIGNAL(dataSourceValid(QString,int)), this, SLOT(sourceValid(QString,int)));
  QThreadPool::globalInstance()->start(validateDSThread);
}

void BadDatasourceDialog::sourceValid(QString filename, int requestID) {
  if (_requestID != requestID) {
    return;
  }
  _dataSource = DataSourcePluginManager::findOrLoadSource(_store, filename);
  if (!_dataSource || !_dataSource->isValid()) {
    _dataSource = nullptr;
    _fileType->clear();
    _configureSource->setEnabled(false);
    _change->setEnabled(false);
    return;
  }
  _fileType->setText(_dataSource->fileType());
  _configureSource->setEnabled(_dataSource->hasConfigWidget());
  _change->setEnabled(true);

}

void BadDatasourceDialog::skip() {
  _fileName->clear();
  close();
}

void BadDatasourceDialog::change() {
  *_fileName = _url->file();
  close();
}

}
// vim: ts=2 sw=2 et
