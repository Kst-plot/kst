/***************************************************************************
              objectstore.cpp: store of Objects
                             -------------------
    begin                : November 22, 2006
    copyright            : (C) 2006 The University of Toronto
    email                : netterfield@astro.utoronto.ca
 ***************************************************************************/

/***************************************************************************
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/
#include "objectstore.h"

#include <QHash>
#include <QList>
#include <QRegularExpression>
#include <QString>

#include "datamatrix.h"
#include "datascalar.h"
#include "datastring.h"
#include "datavector.h"
#include "object.h"
#include "vscalar.h"

// NAMEDEBUG: 0 for no debug, 1 for some debug, 2 for more debug, 3 for all
// debug
#define NAMEDEBUG 0

namespace Kst {

ObjectStore::ObjectStore() {
  override.fileName.clear();
  override.hasF0 = override.hasN = override.hasSkip = override.hasDoAve = false;
  override.f0 = override.N = 0;
  override.skip = override.doAve = 0;
  override.countFromEnd = false;
  override.readToEnd = false;
  sessionVersion = 9999999;
}

ObjectStore::~ObjectStore() {}

bool ObjectStore::removeObject(Object *o) {
  // clang says, 'this' pointer cannot be null in well-defiened C++ code;
  // pointer may be assumed to always convert to true.
  // if (!this) {
  //  return false;
  //}

  if (!o) {
    return false;
  }

  KstWriteLocker l(&this->_lock);

  DataSourcePtr ds = kst_cast<DataSource>(o);
  if (ds) {
    if (!_dataSourceList.contains(ds)) {
      return false;
    }
  } else if (!_list.contains(o)) {
    return false;
  }

  if (ds) {
    ds->deleteDependents();
    _dataSourceList.removeAll(ds);
  } else {
    o->deleteDependents();
    _list.removeAll(o);
  }

  o->_store = 0;

  return true;
}

ObjectPtr ObjectStore::retrieveObject(const QString &name,
                                      bool enforceUnique) const {

  int match = -1;
  qsizetype idx = 0;

  if (name.isEmpty()) {
    return NULL;
  }

  QString shortName;
  QRegularExpression rx("(\\(|^)([A-Z]\\d+)(\\)$|$)");
  QRegularExpressionMatch match2;
  idx = name.indexOf(rx, 0, &match2);
  int size = _list.size();

  if (idx != -1) { // we found the short name pattern
    shortName = match2.captured(2);

    // the descriptive name part of "descriptive name (X12)", if there is one
    QString descriptiveName;
    if (!match2.captured(1).isEmpty()) {
      descriptiveName = name.left(idx);
      if (descriptiveName.endsWith(' ')) {
        descriptiveName.chop(1);
      }
    }

    // 1) search for short names.  If the reference also carries a descriptive
    // name, prefer the object that matches both: short names in old session
    // files can be duplicated or shifted when a data source's automatic
    // primitives change.
    ObjectPtr shortNameMatch;
    for (int i = 0; i < size; ++i) {
      if (_list.at(i)->shortName() == shortName) {
        if (descriptiveName.isEmpty() ||
            _list.at(i)->descriptiveName() == descriptiveName) {
          return _list.at(i);
        }
        if (!shortNameMatch) {
          shortNameMatch = _list.at(i);
        }
      }
    }

    // 2) the short name and descriptive name disagree, or the short name no
    // longer exists: use the descriptive name if it is unique, otherwise fall
    // back to the short name.
    if (!descriptiveName.isEmpty()) {
      ObjectPtr descriptiveMatch;
      bool unique = true;
      for (int i = 0; i < size; ++i) {
        if (_list.at(i)->descriptiveName() == descriptiveName) {
          if (descriptiveMatch) {
            unique = false;
            break;
          }
          descriptiveMatch = _list.at(i);
        }
      }
      if (descriptiveMatch && unique) {
        return descriptiveMatch;
      }
    }
    if (shortNameMatch) {
      return shortNameMatch;
    }
  }
  // 3) search for descriptive names: must be unique
  for (int i = 0; i < size; ++i) {
    if (_list.at(i)->descriptiveName() == name) {
      if (enforceUnique && (match != -1)) {
        return NULL; // not unique, so... no match
      }
      match = i;
    }
  }

  if (match > -1)
    return _list.at(match);

  return NULL;
}

void ObjectStore::resetDataSourceDependents(QString filename) {
  PrimitiveList allPrimitives = getObjects<Primitive>();

  foreach (PrimitivePtr P, allPrimitives) {
    DataPrimitive *dp = qobject_cast<DataPrimitive *>(P);
    if (dp) {
      if (filename == dp->filename()) {
        P->writeLock();
        P->reset();
        P->unlock();
      }
    }
  }
}

void ObjectStore::rebuildDataSourceList() {
  cleanUpDataSourceList();
  foreach (DataSourcePtr ds, _dataSourceList) {
    ds->writeLock();
    ds->reset();
    ds->unlock();
  }
  foreach (ObjectPtr object, _list) {
    object->writeLock();
    object->reset();
    object->unlock();
  }
}

void ObjectStore::cleanUpDataSourceList() {
  DataSourceList currentSourceList;

  currentSourceList.clear();
  currentSourceList.append(_dataSourceList);
  // clean up unused data sources
  for (DataSourceList::Iterator it = currentSourceList.begin();
       it != currentSourceList.end(); ++it) {
    if ((*it)->getUsage() <= 1) {
      removeObject(*it);
      // qDebug() << "remove" << (*it)->fileName() << "usage" <<
      // (*it)->getUsage();
    } else {
      // qDebug() << "  keep" << (*it)->fileName() << "usage" <<
      // (*it)->getUsage();
    }
  }
  currentSourceList.clear();
}

bool ObjectStore::isEmpty() const {
  KstReadLocker l(&_lock);
  return _list.isEmpty();
}

void ObjectStore::clear() {
  KstWriteLocker l(&_lock);
#if NAMEDEBUG > 0
  qDebug() << "Clearing object store " << (void *)this;
#endif
  foreach (DataSource *ds, _dataSourceList) {
    removeObject(ds);
  }
  foreach (Object *o, _list) {
    removeObject(o);
  }

  // Reset the named objects id's.
  NamedObject::resetNameIndex();
}

DataSourceList ObjectStore::dataSourceList() const {
  KstReadLocker l(&_lock);
  return _dataSourceList;
}

QList<ObjectPtr> ObjectStore::objectList() {
  KstReadLocker l(&_lock);
  return _list;
}

void ObjectStore::clearUsedFlags() {
  foreach (ObjectPtr p, _list) {
    p->setUsed(false);
  }
}

bool ObjectStore::deleteUnsetUsedFlags() {
  QList<ObjectPtr> list = _list;
  bool some_deleted = false;
  foreach (ObjectPtr p, list) {
    if (!p->used()) {
      removeObject(p);
      some_deleted = true;
    }
  }
  return some_deleted;
}

const PrimitiveList ObjectStore::getFramePrimitives() const {
  PrimitiveList primitives;
  DataVectorList data_vectors = getObjects<DataVector>();
  VScalarList vscalars = getObjects<VScalar>();
  DataMatrixList data_matrixes = getObjects<DataMatrix>();
  DataStringList data_strings = getObjects<DataString>();

  foreach (DataVectorPtr dv, data_vectors) {
    primitives.append(dv);
  }
  foreach (VScalarPtr vs, vscalars) {
    primitives.append(vs);
  }
  foreach (DataStringPtr ds, data_strings) {
    if (ds->isStream()) {
      primitives.append(ds);
    }
  }
  foreach (DataMatrixPtr dm, data_matrixes) {
    if (dm->isStream()) {
      primitives.append(dm);
    }
  }

  return primitives;
}

} // namespace Kst
// vim: ts=2 sw=2 et
