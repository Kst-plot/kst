/***************************************************************************
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#include "dialogsourceloader.h"

#include "datasourcepluginmanager.h"
#include "datasourcepreparation.h"
#include "debug.h"
#include "objectstore.h"

#include <QThreadPool>

namespace Kst {

DialogSourceLoader::DialogSourceLoader(ObjectStore *store, QObject *parent)
  : QObject(parent), _store(store), _preparation(new DataSourcePreparationController(this)) {
  connect(_preparation, &DataSourcePreparationController::finished, this,
      [this](DataSourcePreparationPtr job) {
    if (job->requestId != _requestID) return;
    if (!job->prepared) {
      Debug::warning(QString("Source opening: %1: %2").arg(job->filename, job->error));
      emit loaded(nullptr);
      return;
    }
    DataSourcePtr source = DataSourcePluginManager::adoptPreparedSource(_store, job->filename,
        job->plugin, job->options, std::move(job->prepared));
    emit loaded(source && source->isValid() ? source : nullptr);
  });
}


DialogSourceLoader::~DialogSourceLoader() {
  cancel();
}


void DialogSourceLoader::cancel() {
  ++_requestID;
  _preparation->cancel();
}


void DialogSourceLoader::load(const QString &file) {
  cancel();
  auto plugin = DataSourcePluginManager::preparationPlugin(file);
  if (plugin) {
    auto reused = _store->dataSourceList().findReusableFileName(file);
    if (reused && reused->isValid()) {
      emit loaded(reused);
      return;
    }
    auto job = std::make_shared<DataSourcePreparation>();
    job->filename = file;
    job->requestId = _requestID;
    job->plugin = plugin;
    auto *capability = qobject_cast<PreparedDataSourcePluginInterface *>(dynamic_cast<QObject *>(plugin.data()));
    job->options = capability->prepareOptions(&DataSourcePluginManager::settingsObject(), file);
    _preparation->start(job);
    return;
  }

  ValidateDataSourceThread *validate = new ValidateDataSourceThread(file, _requestID);
  connect(validate, SIGNAL(dataSourceValid(QString,int)), this, SLOT(sourceValid(QString,int)));
  connect(validate, SIGNAL(dataSourceInvalid(int)), this, SLOT(sourceInvalid(int)));
  QThreadPool::globalInstance()->start(validate);
}


void DialogSourceLoader::sourceValid(QString filename, int requestID) {
  if (requestID != _requestID) return;
  DataSourcePtr source = DataSourcePluginManager::findOrLoadSource(_store, filename);
  emit loaded(source && source->isValid() ? source : nullptr);
}


void DialogSourceLoader::sourceInvalid(int requestID) {
  if (requestID != _requestID) return;
  emit loaded(nullptr);
}

}

// vim: ts=2 sw=2 et
