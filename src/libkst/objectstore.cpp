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
#include <algorithm>
#include <QList>
#include <QRegularExpression>
#include <QString>

#include "datamatrix.h"
#include "datascalar.h"
#include "datastring.h"
#include "datavector.h"
#include "debug.h"
#include "object.h"
#include "vscalar.h"

// NAMEDEBUG: 0 for no debug, 1 for some debug, 2 for more debug, 3 for all
// debug
#define NAMEDEBUG 0

namespace Kst {

const char ObjectStore::CurrentSessionVersionString[] = "2.1.0";

// Before session format 2.1.0, line widths were rough pixels, and anything
// below 1 drew as 1 pixel.  From 2.1.0 they are points on the reference page.
// 0.75 pt was chosen by eye to match the old 1-pixel look, so old widths
// below 1 become 0.75 and the rest scale by 0.75.
qreal ObjectStore::migratedLineWidth(qreal width, unsigned sessionVersion) {
  if (sessionVersion >= CurrentSessionVersion) {
    return width;
  }
  return width < 1.0 ? qreal(0.75) : width * qreal(0.75);
}

unsigned ObjectStore::encodedSessionVersion(const QString &versionString) {
  const QStringList version = versionString.split('.');
  unsigned encoded = 0;
  if (!version.isEmpty()) {
    encoded += version[0].toInt() * 10000;
  }
  if (version.size() > 1) {
    encoded += version[1].toInt() * 100;
  }
  if (version.size() > 2) {
    encoded += version[2].toInt();
  }
  return encoded;
}

ObjectStore::ObjectStore() {
  override.fileName.clear();
  override.hasF0 = override.hasN = override.hasSkip = override.hasDoAve = false;
  override.f0 = override.N = 0;
  override.skip = override.doAve = 0;
  override.countFromEnd = false;
  override.readToEnd = false;
  sessionVersion = 9999999;
  sessionVersionString = CurrentSessionVersionString;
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

// Descriptive names may or may not carry label escapes (a\_b for a_b):
// compare them without.
static QString unescapedName(QString name) {
  name.replace("\\_", "_");
  name.replace("\\[", "[");
  name.replace("\\]", "]");
  return name;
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
      descriptiveName = unescapedName(descriptiveName);
    }

    // 1) search for short names.  If the reference also carries a descriptive
    // name, prefer the object that matches both: short names in old session
    // files can be duplicated or shifted when a data source's automatic
    // primitives change.
    ObjectPtr shortNameMatch;
    for (int i = 0; i < size; ++i) {
      if (_list.at(i)->shortName() == shortName) {
        if (descriptiveName.isEmpty() ||
            unescapedName(_list.at(i)->descriptiveName()) == descriptiveName) {
          return _list.at(i);
        }
        if (!shortNameMatch) {
          shortNameMatch = _list.at(i);
        }
      }
    }

    // 2) the short name and descriptive name disagree, or the short name no
    // longer exists: use the descriptive name if it is unique among objects
    // of the short name's type (a field's vector and scalar often share a
    // name), otherwise fall back to the short name.
    if (!descriptiveName.isEmpty()) {
      const NamedObject::ShortNameIndex type = NamedObject::shortNameType(shortName);
      ObjectPtr descriptiveMatch;
      bool unique = true;
      for (int i = 0; i < size; ++i) {
        if (NamedObject::shortNameType(_list.at(i)->shortName()) == type &&
            unescapedName(_list.at(i)->descriptiveName()) == descriptiveName) {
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

const Object *ObjectStore::shortNameHolder(const QString &shortName, const Object *except) const {
  for (const ObjectPtr &object : _list) {
    if (object.data() != except && object->shortName() == shortName) {
      return object.data();
    }
  }
  for (const DataSourcePtr &ds : _dataSourceList) {
    if (ds.data() != except && ds->shortName() == shortName) {
      return ds.data();
    }
  }
  return 0;
}

void ObjectStore::ensureUniqueShortName(Object *o) {
  if (NamedObject::isSessionLoadActive()) {
    return;
  }
  const QString shortName = o->shortName();
  if (NamedObject::shortNameType(shortName) == 0) {
    return;
  }
  const Object *other = shortNameHolder(shortName, o);
  if (!other) {
    return;
  }
  // Nothing refers to an object that is only now being added, so it is the
  // one to rename.  Past the largest index used, the new name is unused.
  // Only short names in the message: the new object is not set up yet, and
  // its descriptive name may need what it does not have (a curve's vectors).
  advanceNameIndexesPastMax();
  o->renewShortName();
  Debug::self()->log(QString("Short name %1 was already used by %2; the new object is %3.")
                     .arg(shortName, other->Name(), o->shortName()), Debug::Warning);
}

QList<ObjectStore::ShortNameRepair> ObjectStore::repairDuplicateShortNames() {
  QList<ShortNameRepair> repairs;
  advanceNameIndexesPastMax();

  QList<ObjectPtr> objects;
  foreach (DataSourcePtr ds, _dataSourceList) {
    objects.append(ObjectPtr(ds));
  }
  objects.append(_list);

  QHash<QString, QList<ObjectPtr> > byShortName;
  foreach (const ObjectPtr &o, objects) {
    byShortName[o->shortName()].append(o);
  }

  // repair in order of short name, so the new names come out in a stable order
  QStringList duplicated;
  for (auto it = byShortName.constBegin(); it != byShortName.constEnd(); ++it) {
    if (it.value().size() > 1) {
      duplicated.append(it.key());
    }
  }
  std::sort(duplicated.begin(), duplicated.end(), [](const QString &a, const QString &b) {
    const int ta = NamedObject::shortNameType(a), tb = NamedObject::shortNameType(b);
    return ta != tb ? ta < tb : NamedObject::shortNameNumber(a) < NamedObject::shortNameNumber(b);
  });

  foreach (const QString &shortName, duplicated) {
    const QList<ObjectPtr> &holders = byShortName[shortName];

    // keep the object that claimed the short name itself; then one created
    // within the range of short names its file element claimed; then the
    // first, which is the one retrieveObject finds by short name.
    int keep = -1, keepRank = -1;
    for (int i = 0; i < holders.size(); ++i) {
      bool ownStart = false;
      const bool inRange = holders.at(i)->shortNameInLoadedRange(&ownStart);
      const int rank = ownStart ? 2 : (inRange ? 1 : 0);
      if (rank > keepRank) {
        keep = i;
        keepRank = rank;
      }
    }

    for (int i = 0; i < holders.size(); ++i) {
      if (i == keep) {
        continue;
      }
      ObjectPtr o = holders.at(i);
      ShortNameRepair repair;
      repair.object = o;
      repair.oldName = o->Name();
      o->renewShortName();
      repairs.append(repair);
#if NAMEDEBUG > 0
      qDebug() << "renamed duplicate" << repair.oldName << "to" << o->Name();
#endif
    }
  }

  return repairs;
}

QString ObjectStore::updateReferences(const QString &text) const {
  // innermost [...] ending in a short name, eg "[dsc:x (X12)]" or in "[=[a (X1)]*2]"
  static const QRegularExpression rx("\\[([^\\[\\]]*) \\(([A-Z]+\\d+)\\)\\]");

  QString updated;
  qsizetype last = 0;
  QRegularExpressionMatchIterator it = rx.globalMatch(text);
  while (it.hasNext()) {
    const QRegularExpressionMatch m = it.next();
    const QString descriptiveName = m.captured(1);
    const QString shortName = m.captured(2);
    ObjectPtr o = retrieveObject(descriptiveName + " (" + shortName + ')');
    if (o && o->shortName() != shortName &&
        unescapedName(o->descriptiveName()) == unescapedName(descriptiveName)) {
      updated += text.mid(last, m.capturedStart() - last);
      updated += '[' + descriptiveName + " (" + o->shortName() + ")]";
      last = m.capturedEnd();
    }
  }
  if (last == 0) {
    return text;
  }
  updated += text.mid(last);
  return updated;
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
