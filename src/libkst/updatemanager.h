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

#ifndef UPDATEMANAGER_H
#define UPDATEMANAGER_H

#include "object.h"

#include <QGraphicsRectItem>
#include <QTime>
#include <QElapsedTimer>

namespace Kst {
class ObjectStore;

class KSTCORE_EXPORT UpdateManager : public QObject
{
  Q_OBJECT
  public:
    static UpdateManager *self();

    void setMinimumUpdatePeriod(const int period) { _minUpdatePeriod = period; }
    int minimumUpdatePeriod() { return _minUpdatePeriod; }

    void setPaused(bool paused) { _paused = paused;}
    bool paused() { return _paused; }

    bool inDoUpdates() const { return _inDoUpdates; }

    void setStore(ObjectStore *store) {_store = store;}
    ObjectStore *store() const { return _store; }


  public Q_SLOTS:
    void doUpdates(bool forceImmediate = false);
    void delayedUpdates();
    void viewItemUpdateFinished() { _updateInProgress = false; }

  Q_SIGNALS:
    void objectsUpdated(qint64 serial);

  private:
    UpdateManager();
    ~UpdateManager();
    static void cleanup();
    QElapsedTimer _time;

  private:
    bool _delayedUpdate;
    int _minUpdatePeriod;
    bool _paused;
    bool _delayedUpdateScheduled;
    bool _updateInProgress;
    bool _inDoUpdates;
    qint64 _serial;
    ObjectStore *_store;
};

}

#endif

// vim: ts=2 sw=2 et
