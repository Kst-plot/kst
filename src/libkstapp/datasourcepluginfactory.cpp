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

#include "datasourcepluginfactory.h"

#include "application.h"
#include "debug.h"
#include "datasource.h"
#include "datacollection.h"
#include "objectstore.h"
#include "datasourcepluginmanager.h"
#include "baddatasourcedialog.h"
#include "interactive.h"

#include <QObject>

namespace Kst {

DataSourcePluginFactory::DataSourcePluginFactory()
: DataSourceFactory() {
  registerFactory(DataSource::staticTypeTag, this);
}


DataSourcePluginFactory::~DataSourcePluginFactory() {
}


DataSourcePtr DataSourcePluginFactory::generateDataSource(ObjectStore *store, QXmlStreamReader& xml) {

  Q_ASSERT(store);

  //QString fileType;
  QString fileName;
  QXmlStreamAttributes propertyAttributes;
  QString slaveShortNames;
  DataSource::UpdateCheckType updateCheckType = DataSource::Timer;

  while (!xml.atEnd()) {
    const QString n = xml.name().toString();
    if (xml.isStartElement()) {
      if (n == DataSource::staticTypeTag) {
        QXmlStreamAttributes attrs = xml.attributes();
        // Ignore "reader" and let kst figure out the file type based on whatever data source
        // plugins are currently installed.
        //fileType = attrs.value("reader").toString();
        fileName = DataPrimitive::readFilename(attrs);
        if (attrs.hasAttribute("updateType")) {
          updateCheckType = DataSource::UpdateCheckType(attrs.value("updateType").toString().toInt());
        }
        Object::processShortNameIndexAttributes(attrs);
        slaveShortNames = attrs.value(slaveShortNamesAttribute).toString();
      } else if (n == "properties") {
        propertyAttributes = xml.attributes();
        xml.readElementText();
      } else {
        return 0;
      }
    } else if (xml.isEndElement()) {
      if (n == DataSource::staticTypeTag) {
        break;
      } else {
        Debug::self()->log(QObject::tr("Error creating data source from Kst file."), Debug::Warning);
        return 0;
      }
    }
    xml.readNext();
  }

  if (xml.hasError()) {
    return 0;
  }

  if (!store->override.fileName.isEmpty()) {
    fileName = store->override.fileName;
  }

  DataSourcePtr dataSource = 0L;
  QString alternate_filename = fileName;
  do {
    dataSource = 0L;
    QString reason;
    dataSource = DataSourcePluginManager::loadSource(store, fileName, QString(), &reason);
    if (dataSource) {
      claimSlaveShortNames(slaveShortNames, dataSource->slavePrimitives);
      QObject::connect(dataSource, SIGNAL(progress(int,QString)), kstApp->mainWindow(), SLOT(updateProgress(int,QString)));
      dataSource->vector().prepareRead(0);
      dataSource->parseProperties(propertyAttributes);
      if (fileName != alternate_filename) {
        dataSource->setAlternateFilename(alternate_filename);
      }
      dataSource->setUpdateType(updateCheckType);
      dataSource->enableUpdates();
      return dataSource;
    } else if (!isInteractive()) {
      // Nobody can answer BadDatasourceDialog: skip this data source, as its
      // "Skip" button does.
      if (reason.isEmpty()) {
        Debug::error(QObject::tr("Data source %1 could not be loaded; skipping it.").arg(fileName));
      } else {
        Debug::error(QObject::tr("%1 Skipping this data source.").arg(reason));
      }
      return NULL;
    } else {
      if (!reason.isEmpty()) {
        Debug::self()->log(reason, Debug::Warning);
      }
      alternate_filename = fileName;
      BadDatasourceDialog dialog(&fileName, store);
      dialog.exec();
    }
  } while (!fileName.isEmpty());

  return NULL;
}

}

// vim: ts=2 sw=2 et
