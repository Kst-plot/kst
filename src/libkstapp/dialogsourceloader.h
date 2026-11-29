/***************************************************************************
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#ifndef DIALOGSOURCELOADER_H
#define DIALOGSOURCELOADER_H

#include "datasource.h"

#include <QObject>

namespace Kst {

class ObjectStore;
class DataSourcePreparationController;

// Loads the data source named in a dialog's file field, off the GUI thread, by the same rule
// as the data wizard: a source already in the store is reused; a new source whose plugin
// prepares its sources (an SSDB address) must prepare successfully, so an unreachable address
// is rejected instead of becoming a disconnected source; any other source is validated and
// loaded as before. Only the latest request is answered.
class DialogSourceLoader : public QObject {
  Q_OBJECT
public:
  DialogSourceLoader(ObjectStore *store, QObject *parent);
  ~DialogSourceLoader() override;
  void load(const QString &file);
  void cancel();

Q_SIGNALS:
  // A valid source, or null when the file could not be loaded.
  void loaded(Kst::DataSourcePtr source);

private Q_SLOTS:
  void sourceValid(QString filename, int requestID);
  void sourceInvalid(int requestID);

private:
  ObjectStore *_store;
  DataSourcePreparationController *_preparation;
  int _requestID = 0;
};

}

#endif
