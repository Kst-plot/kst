/***************************************************************************
 *                                                                         *
 *   copyright : (C) 2026 The University of Toronto                        *
 *                   netterfield@astro.utoronto.ca                         *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#ifndef KST_IPCTYPEUTIL_H
#define KST_IPCTYPEUTIL_H

// Helpers for declaring IPC types (ipctypes.cpp, ipcviewitems.cpp,
// ipcsourceoptions.cpp).  Internal to libkstapp.

#include "ipcregistry.h"
#include "ipcprotocol.h"

#include "application.h"
#include "mainwindow.h"
#include "tabwidget.h"
#include "view.h"
#include "viewitem.h"

namespace Kst {
namespace Ipc {
namespace TypeUtil {

using K = TypeDesc;

inline TypeDesc t(K::Kind k) { return TypeDesc::make(k); }

template<class T> SharedPtr<T> as(const Target &target) {
  return kst_cast<T>(target.object);
}

inline QJsonValue handleOf(Object *o) {
  return o ? QJsonValue(o->shortName()) : QJsonValue(QJsonValue::Null);
}

inline QJsonValue range(double a, double b) {
  return QJsonArray{encodeFloat(a), encodeFloat(b)};
}

inline PropInfo ro(const QString &name, const TypeDesc &type, Getter get, const QString &doc = QString()) {
  PropInfo p;
  p.name = name;
  p.type = type;
  p.readOnly = true;
  p.get = std::move(get);
  p.doc = doc;
  return p;
}

inline PropInfo rw(const QString &name, const TypeDesc &type, Getter get, Setter set,
                   const QJsonValue &def = QJsonValue(QJsonValue::Undefined), const QString &doc = QString()) {
  PropInfo p;
  p.name = name;
  p.type = type;
  p.get = std::move(get);
  p.set = std::move(set);
  p.def = def;
  p.doc = doc;
  return p;
}

inline PropInfo required(PropInfo p) {
  p.required = true;
  return p;
}

// A property only object.create takes (create uses it; no setter).
inline PropInfo createOnly(const QString &name, const TypeDesc &type, Getter get, bool req,
                           const QJsonValue &def = QJsonValue(QJsonValue::Undefined), const QString &doc = QString()) {
  PropInfo p;
  p.name = name;
  p.type = type;
  p.get = std::move(get);
  p.required = req;
  p.def = def;
  p.doc = doc;
  return p;
}

// A bulk property (section 5.4): returned by object.get only when named.
inline PropInfo bulk(PropInfo p, BulkGetter get) {
  p.bulk = true;
  p.getBulk = std::move(get);
  p.get = Getter();
  return p;
}

inline QJsonObject paramData(const QString &param) {
  QJsonObject d;
  d.insert(QStringLiteral("param"), param);
  return d;
}

inline void requireAtLeast(const Value &v, qint64 min, const QString &param) {
  if (v.i < min) {
    fail(ErrorCode::InvalidParams, QStringLiteral("'%1' must be at least %2").arg(param).arg(min),
         paramData(param));
  }
}

inline MainWindow *mainWindow() {
  return kstApp ? kstApp->mainWindow() : nullptr;
}

inline int tabOf(ViewItem *item) {
  if (!item || !item->view() || !mainWindow()) {
    return -1;
  }
  return mainWindow()->tabWidget()->views().indexOf(item->view());
}

// The tab a new view item goes on: props.tab, or the current tab.
inline View *tabView(const QHash<QString, Value> &props) {
  MainWindow *mw = mainWindow();
  if (!mw) {
    fail(ErrorCode::Internal, QStringLiteral("no main window"));
  }
  const QList<View *> views = mw->tabWidget()->views();
  int tab = views.indexOf(mw->tabWidget()->currentView());
  if (props.contains(QStringLiteral("tab"))) {
    tab = int(props.value(QStringLiteral("tab")).i);
    if (tab < 0 || tab >= views.size()) {
      fail(ErrorCode::InvalidParams, QStringLiteral("there is no tab %1 (%2 tabs)").arg(tab).arg(views.size()),
           paramData(QStringLiteral("tab")));
    }
  }
  return views.at(tab);
}

}
}
}

#endif

// vim: ts=2 sw=2 et
