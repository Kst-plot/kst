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

#include "ipcregistry.h"
#include "ipcprotocol.h"

#include "application.h"
#include "datacollection.h"
#include "datasource.h"
#include "dataprimitive.h"
#include "dataobject.h"
#include "mainwindow.h"
#include "objectstore.h"
#include "plotitem.h"
#include "plotitemmanager.h"
#include "plotrenderitem.h"
#include "updateserver.h"
#include "primitive.h"
#include "relation.h"
#include "tabwidget.h"
#include "view.h"
#include "viewitem.h"
#include "ipcviewitems.h"

#include <QSet>

#include <cmath>

namespace Kst {
namespace Ipc {

static QString kindName(TypeDesc::Kind k) {
  switch (k) {
    case TypeDesc::Bool: return QStringLiteral("bool");
    case TypeDesc::Int: return QStringLiteral("int");
    case TypeDesc::Float: return QStringLiteral("float");
    case TypeDesc::String: return QStringLiteral("string");
    case TypeDesc::Color: return QStringLiteral("color");
    case TypeDesc::Path: return QStringLiteral("path");
    case TypeDesc::Range: return QStringLiteral("range");
    case TypeDesc::Point: return QStringLiteral("point");
    case TypeDesc::Size: return QStringLiteral("size");
    case TypeDesc::Object: return QStringLiteral("object");
    case TypeDesc::Enum: return QStringLiteral("enum");
    case TypeDesc::Handle: return QStringLiteral("handle");
    case TypeDesc::List: return QStringLiteral("list");
    case TypeDesc::Array: return QStringLiteral("array");
    case TypeDesc::Image: return QStringLiteral("image");
  }
  return QString();
}

QJsonObject TypeDesc::toJson() const {
  QJsonObject o;
  o.insert(QStringLiteral("kind"), kindName(kind));
  if (kind == Enum) {
    o.insert(QStringLiteral("values"), QJsonArray::fromStringList(values));
  }
  if (kind == Handle) {
    o.insert(QStringLiteral("of"), of);
    if (orValue) {
      o.insert(QStringLiteral("or_value"), true);
    }
  }
  if (kind == List && items) {
    o.insert(QStringLiteral("items"), items->toJson());
  }
  if (kind == Array) {
    o.insert(QStringLiteral("ndim"), ndim);
  }
  if (nullable) {
    o.insert(QStringLiteral("nullable"), true);
  }
  return o;
}

QString Target::handle() const {
  if (object) {
    return object->shortName();
  }
  if (item) {
    return item->shortName();
  }
  return QString();
}

QString Target::name() const {
  if (object) {
    return object->descriptiveName();
  }
  if (item) {
    return item->descriptiveName();
  }
  return QString();
}

/***************************************************************************/
/* Registry                                                                */
/***************************************************************************/

Registry::Registry() {
  registerTypes(*this);
}

const Registry &Registry::self() {
  static Registry registry;
  return registry;
}

void Registry::add(const TypeInfo &type) {
  Q_ASSERT(!_index.contains(type.name));
  Q_ASSERT(type.inherits.isEmpty() || _index.contains(type.inherits));
  _index.insert(type.name, _types.size());
  _types.append(type);
}

const TypeInfo *Registry::type(const QString &name) const {
  auto it = _index.constFind(name);
  return it == _index.constEnd() ? nullptr : &_types.at(*it);
}

QList<const TypeInfo *> Registry::types() const {
  QList<const TypeInfo *> r;
  for (const TypeInfo &t : _types) {
    r << &t;
  }
  return r;
}

QList<const PropInfo *> Registry::properties(const TypeInfo &t) const {
  QList<const PropInfo *> r;
  if (const TypeInfo *base = type(t.inherits)) {
    r = properties(*base);
  }
  for (const PropInfo &p : t.props) {
    // A type may redefine an inherited property (e.g. with a setter).
    for (int i = 0; i < r.size(); ++i) {
      if (r[i]->name == p.name) {
        r.removeAt(i);
        break;
      }
    }
    r << &p;
  }
  return r;
}

const PropInfo *Registry::property(const TypeInfo &t, const QString &name) const {
  for (const PropInfo &p : t.props) {
    if (p.name == name) {
      return &p;
    }
  }
  const TypeInfo *base = type(t.inherits);
  return base ? property(*base, name) : nullptr;
}

QList<const MethodInfo *> Registry::methods(const TypeInfo &t) const {
  QList<const MethodInfo *> r;
  if (const TypeInfo *base = type(t.inherits)) {
    r = methods(*base);
  }
  for (const MethodInfo &m : t.methods) {
    r << &m;
  }
  return r;
}

const MethodInfo *Registry::method(const TypeInfo &t, const QString &name) const {
  for (const MethodInfo &m : t.methods) {
    if (m.name == name) {
      return &m;
    }
  }
  const TypeInfo *base = type(t.inherits);
  return base ? method(*base, name) : nullptr;
}

bool Registry::isA(const QString &typeName, const QString &ancestor) const {
  for (const TypeInfo *t = type(typeName); t; t = type(t->inherits)) {
    if (t->name == ancestor) {
      return true;
    }
  }
  return false;
}

const TypeInfo *Registry::typeOf(const Target &target) const {
  const TypeInfo *best = nullptr;
  int bestDepth = -1;
  for (const TypeInfo &t : _types) {
    if (!t.matches || !t.matches(target)) {
      continue;
    }
    int depth = 0;
    for (const TypeInfo *a = type(t.inherits); a; a = type(a->inherits)) {
      ++depth;
    }
    if (depth > bestDepth) {
      best = &t;
      bestDepth = depth;
    }
  }
  return best;
}

static QJsonObject propJson(const PropInfo &p) {
  QJsonObject o;
  o.insert(QStringLiteral("type"), p.type.toJson());
  o.insert(QStringLiteral("access"), p.readOnly ? QStringLiteral("ro") : QStringLiteral("rw"));
  if (p.required) {
    o.insert(QStringLiteral("required"), true);
  }
  if (!p.readOnly && !p.set) {
    o.insert(QStringLiteral("create_only"), true);
  }
  if (!p.def.isUndefined()) {
    o.insert(QStringLiteral("default"), p.def);
  }
  if (p.bulk) {
    o.insert(QStringLiteral("bulk"), true);
  }
  if (!p.doc.isEmpty()) {
    o.insert(QStringLiteral("doc"), p.doc);
  }
  if (!p.kstName.isEmpty()) {
    o.insert(QStringLiteral("kst_name"), p.kstName);
  }
  return o;
}

static QJsonObject argJson(const ArgInfo &a) {
  QJsonObject o;
  o.insert(QStringLiteral("type"), a.type.toJson());
  if (a.required) {
    o.insert(QStringLiteral("required"), true);
  }
  if (!a.def.isUndefined()) {
    o.insert(QStringLiteral("default"), a.def);
  }
  if (!a.doc.isEmpty()) {
    o.insert(QStringLiteral("doc"), a.doc);
  }
  return o;
}

QJsonObject Registry::describeTypes(const QStringList &only) const {
  QJsonObject types;
  for (const TypeInfo &t : _types) {
    if (!only.isEmpty() && !only.contains(t.name)) {
      continue;
    }
    QJsonObject o;
    o.insert(QStringLiteral("abstract"), t.abstract || !t.create);
    o.insert(QStringLiteral("inherits"), t.inherits.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(t.inherits));
    if (!t.prefix.isEmpty()) {
      o.insert(QStringLiteral("handle_prefix"), t.prefix);
    }
    if (!t.doc.isEmpty()) {
      o.insert(QStringLiteral("doc"), t.doc);
    }
    if (!t.plugin.isEmpty()) {
      o.insert(QStringLiteral("plugin"), t.plugin);
    }
    if (t.noReplace) {
      o.insert(QStringLiteral("replace"), false);   // object.create does not take replace (0.7)
    }
    QJsonObject props;
    QJsonArray order;   // JSON objects lose their key order
    for (const PropInfo *p : properties(t)) {
      props.insert(p->name, propJson(*p));
      order.append(p->name);
    }
    o.insert(QStringLiteral("properties"), props);
    o.insert(QStringLiteral("property_order"), order);
    QJsonObject methods;
    for (const MethodInfo *m : this->methods(t)) {
      QJsonObject mo;
      QJsonObject args;
      for (const ArgInfo &a : m->args) {
        args.insert(a.name, argJson(a));
      }
      mo.insert(QStringLiteral("args"), args);
      mo.insert(QStringLiteral("returns"), m->returns ? QJsonValue(m->returns->toJson()) : QJsonValue(QJsonValue::Null));
      mo.insert(QStringLiteral("writes"), m->writes);
      if (!m->doc.isEmpty()) {
        mo.insert(QStringLiteral("doc"), m->doc);
      }
      methods.insert(m->name, mo);
    }
    o.insert(QStringLiteral("methods"), methods);
    types.insert(t.name, o);
  }
  return types;
}

/***************************************************************************/
/* Generic object calls                                                    */
/***************************************************************************/

namespace Objects {

static QJsonObject errData(const QString &method, const QString &param = QString(),
                           const QString &object = QString()) {
  QJsonObject d;
  d.insert(QStringLiteral("method"), method);
  if (!param.isEmpty()) {
    d.insert(QStringLiteral("param"), param);
  }
  if (!object.isEmpty()) {
    d.insert(QStringLiteral("object"), object);
  }
  return d;
}

static QString jsonTypeName(const QJsonValue &v) {
  switch (v.type()) {
    case QJsonValue::Null: return QStringLiteral("null");
    case QJsonValue::Bool: return QStringLiteral("a boolean");
    case QJsonValue::Double: return QStringLiteral("a number");
    case QJsonValue::String: return QStringLiteral("a string");
    case QJsonValue::Array: return QStringLiteral("a list");
    case QJsonValue::Object: return QStringLiteral("an object");
    case QJsonValue::Undefined: return QStringLiteral("nothing");
  }
  return QString();
}

static bool listedViewItem(ViewItem *item) {
  return item && !qobject_cast<PlotRenderItem *>(item);
}

static QList<ViewItem *> viewItems() {
  QList<ViewItem *> r;
  if (!kstApp || !kstApp->mainWindow()) {
    return r;
  }
  // Tab by tab, in tab order; within a tab, in creation (short name) order.
  const QList<View *> views = kstApp->mainWindow()->tabWidget()->views();
  for (View *view : views) {
    QList<ViewItem *> items;
    const QList<QGraphicsItem *> graphicsItems = view->scene()->items();
    for (QGraphicsItem *gi : graphicsItems) {
      ViewItem *vi = dynamic_cast<ViewItem *>(gi);
      if (listedViewItem(vi) && vi->isVisible()) {
        items << vi;
      }
    }
    std::sort(items.begin(), items.end(), [](ViewItem *a, ViewItem *b) {
      const QString sa = a->shortName(), sb = b->shortName();
      const QString pa = sa.left(1), pb = sb.left(1);
      if (pa != pb) {
        return pa < pb;
      }
      return sa.mid(1).toInt() < sb.mid(1).toInt();
    });
    r << items;
  }
  return r;
}

QList<Target> all(ObjectStore *store) {
  QList<Target> r;
  for (DataSourcePtr ds : store->dataSourceList()) {
    Target t;
    t.object = ds;
    r << t;
  }
  for (ObjectPtr o : store->objectList()) {
    Target t;
    t.object = o;
    r << t;
  }
  for (ViewItem *vi : viewItems()) {
    Target t;
    t.item = vi;
    r << t;
  }
  return r;
}

Target find(ObjectStore *store, const QString &handle) {
  Target t;
  if (handle.isEmpty()) {
    return t;
  }
  for (DataSourcePtr ds : store->dataSourceList()) {
    if (ds->shortName() == handle) {
      t.object = ds;
      return t;
    }
  }
  for (ObjectPtr o : store->objectList()) {
    if (o->shortName() == handle) {
      t.object = o;
      return t;
    }
  }
  for (ViewItem *vi : viewItems()) {
    if (vi->shortName() == handle) {
      t.item = vi;
      return t;
    }
  }
  return t;
}

static bool toPair(const QJsonValue &json, double *a, double *b) {
  const QJsonArray arr = json.toArray();
  return json.isArray() && arr.size() == 2 && decodeFloat(arr[0], a) && decodeFloat(arr[1], b);
}

static QString shapeText(const QList<qint64> &shape) {
  QStringList parts;
  for (qint64 n : shape) {
    parts << QString::number(n);
  }
  return QStringLiteral("(%1%2)").arg(parts.join(QStringLiteral(", ")), shape.size() == 1 ? QStringLiteral(",") : QString());
}

static bool isBlobRef(const QJsonValue &v) {
  return v.isObject() && v.toObject().contains(QStringLiteral("$blob"));
}

// An array value (section 9): a blob reference or nested JSON lists.
static void convertArray(Context &ctx, int ndim, const QJsonValue &json, const QString &method,
                         const QString &param, Value *v) {
  auto bad = [&](const QString &why) {
    fail(ErrorCode::InvalidParams, QStringLiteral("%1: '%2' %3").arg(method, param, why), errData(method, param));
  };
  if (isBlobRef(json)) {
    const QJsonObject ref = json.toObject();
    const QJsonValue index = ref.value(QStringLiteral("$blob"));
    const double di = index.toDouble(-1);
    const int nIn = ctx.blobsIn ? ctx.blobsIn->size() : 0;
    if (!index.isDouble() || di != std::floor(di) || di < 0 || di >= nIn) {
      bad(QStringLiteral("refers to blob %1, but the frame has %2 blob(s)")
            .arg(index.isDouble() ? QString::number(di) : jsonTypeName(index)).arg(nIn));
    }
    const QString dtype = ref.value(QStringLiteral("dtype")).toString();
    const int size = dtypeSize(dtype);
    if (size == 0) {
      bad(QStringLiteral("has an unknown dtype \"%1\" (use f8, f4, i8, i4, i2, i1, u8, u4, u2 or u1)").arg(dtype));
    }
    const QJsonValue shapeJson = ref.value(QStringLiteral("shape"));
    qint64 count = 1;
    for (const QJsonValue &d : shapeJson.toArray()) {
      const double dd = d.toDouble(-1);
      if (!d.isDouble() || dd != std::floor(dd) || dd < 0 || dd > 9.007199254740992e15) {
        bad(QStringLiteral("has a bad shape: dimensions must be non-negative integers"));
      }
      v->shape << qint64(dd);
      count *= qint64(dd);
    }
    if (!shapeJson.isArray() || v->shape.isEmpty()) {
      bad(QStringLiteral("needs a shape, e.g. [n]"));
    }
    if (v->shape.size() != ndim) {
      bad(QStringLiteral("must be %1-D, got shape %2").arg(ndim).arg(shapeText(v->shape)));
    }
    const QByteArray &bytes = ctx.blobsIn->at(int(di));
    if (qint64(bytes.size()) != count * size) {
      bad(QStringLiteral("shape %1 of %2 needs %3 bytes, but blob %4 has %5")
            .arg(shapeText(v->shape), dtype).arg(count * size).arg(int(di)).arg(bytes.size()));
    }
    v->array = decodeArray(bytes, dtype);
    return;
  }
  // Plain JSON: [x, ...] or [[x, ...], ...].
  if (!json.isArray()) {
    bad(QStringLiteral("must be an array (a blob reference or a list of numbers), got %1").arg(jsonTypeName(json)));
  }
  const QJsonArray outer = json.toArray();
  if (ndim == 1) {
    v->array.reserve(outer.size());
    for (const QJsonValue &e : outer) {
      double d;
      if (e.isArray()) {
        bad(QStringLiteral("must be 1-D, got a list of lists"));
      }
      if (!decodeFloat(e, &d)) {
        bad(QStringLiteral("must be a list of numbers, got %1 in it").arg(jsonTypeName(e)));
      }
      v->array << d;
    }
    v->shape << outer.size();
    return;
  }
  qint64 width = -1;
  for (const QJsonValue &row : outer) {
    if (!row.isArray()) {
      bad(QStringLiteral("must be 2-D: a list of equal-length lists of numbers"));
    }
    const QJsonArray r = row.toArray();
    if (width >= 0 && r.size() != width) {
      bad(QStringLiteral("must be 2-D: its rows have different lengths"));
    }
    width = r.size();
    for (const QJsonValue &e : r) {
      double d;
      if (!decodeFloat(e, &d)) {
        bad(QStringLiteral("must hold numbers, got %1 in it").arg(jsonTypeName(e)));
      }
      v->array << d;
    }
  }
  v->shape << outer.size() << qMax<qint64>(width, 0);
}

QJsonValue attach(Context &ctx, const QByteArray &bytes, const QString &dtype, const QList<qint64> &shape) {
  if (!ctx.blobsOut) {
    fail(ErrorCode::Internal, QStringLiteral("no reply to attach a blob to"));
  }
  const qint64 total = blobAreaSize(*ctx.blobsOut) + 8 + bytes.size() + 8;
  if (total > MaxFrameLength - MaxJsonLength || ctx.blobsOut->size() >= MaxBlobs) {
    QJsonObject d;
    d.insert(QStringLiteral("detail"), QStringLiteral("reply too large"));
    fail(ErrorCode::OperationFailed,
         QStringLiteral("the reply would be too large for one frame (%1 bytes of data)").arg(total), d);
  }
  QJsonObject ref;
  ref.insert(QStringLiteral("$blob"), ctx.blobsOut->size());
  ref.insert(QStringLiteral("dtype"), dtype);
  QJsonArray s;
  for (qint64 n : shape) {
    s.append(double(n));
  }
  ref.insert(QStringLiteral("shape"), s);
  ctx.blobsOut->append(bytes);
  return ref;
}

void countBlobRefs(const QJsonValue &message, QHash<qint64, int> *counts) {
  if (message.isArray()) {
    for (const QJsonValue &e : message.toArray()) {
      countBlobRefs(e, counts);
    }
  } else if (message.isObject()) {
    const QJsonObject o = message.toObject();
    if (o.contains(QStringLiteral("$blob"))) {
      const QJsonValue i = o.value(QStringLiteral("$blob"));
      const double d = i.toDouble(-1);
      if (i.isDouble() && d == std::floor(d) && d >= 0) {
        (*counts)[qint64(d)] += 1;
      }
      return;
    }
    for (auto it = o.constBegin(); it != o.constEnd(); ++it) {
      countBlobRefs(it.value(), counts);
    }
  }
}

Value convert(Context &ctx, const TypeDesc &type, const QJsonValue &json,
              const QString &method, const QString &param) {
  Value v;
  v.json = json;
  auto bad = [&](const QString &expected) {
    fail(ErrorCode::InvalidParams,
         QStringLiteral("%1: '%2' must be %3, got %4").arg(method, param, expected, jsonTypeName(json)),
         errData(method, param));
  };
  if (json.isNull() && type.nullable) {
    v.isNull = true;
    return v;
  }
  switch (type.kind) {
    case TypeDesc::Bool:
      if (!json.isBool()) bad(QStringLiteral("true or false"));
      v.b = json.toBool();
      break;
    case TypeDesc::Int: {
      const double d = json.toDouble();
      if (!json.isDouble() || d != std::floor(d) || std::fabs(d) > 9.007199254740992e15) {
        bad(QStringLiteral("an integer"));
      }
      v.i = qint64(d);
      break;
    }
    case TypeDesc::Float:
      if (!decodeFloat(json, &v.d)) bad(QStringLiteral("a number"));
      break;
    case TypeDesc::String:
    case TypeDesc::Path:
      if (!json.isString()) bad(QStringLiteral("a string"));
      v.s = json.toString();
      break;
    case TypeDesc::Color:
      if (!decodeColor(json, &v.color)) bad(QStringLiteral("a colour (\"#rrggbb\" or a colour name)"));
      break;
    case TypeDesc::Enum:
      if (!json.isString() || !type.values.contains(json.toString())) {
        fail(ErrorCode::InvalidParams,
             QStringLiteral("%1: '%2' must be one of %3, got %4")
               .arg(method, param, type.values.join(QStringLiteral(", ")),
                    json.isString() ? QStringLiteral("\"%1\"").arg(json.toString()) : jsonTypeName(json)),
             errData(method, param));
      }
      v.s = json.toString();
      break;
    case TypeDesc::Handle: {
      if (type.orValue) {
        const bool scalar = (type.of == QLatin1String("scalar"));
        QJsonValue literal(QJsonValue::Undefined);
        if (json.isObject() && json.toObject().contains(QStringLiteral("value"))) {
          literal = json.toObject().value(QStringLiteral("value"));
        } else if (scalar && !json.isString()) {
          literal = json;
        }
        if (!literal.isUndefined()) {
          v.literal = true;
          if (scalar) {
            if (!decodeFloat(literal, &v.d)) bad(QStringLiteral("a scalar handle or a number"));
          } else {
            if (!literal.isString()) bad(QStringLiteral("a string handle or {\"value\": a string}"));
            v.s = literal.toString();
          }
          break;
        }
      }
      if (!json.isString()) bad(type.orValue ? (type.of == QLatin1String("scalar") ? QStringLiteral("a scalar handle or a number")
                                                                                  : QStringLiteral("a string handle or {\"value\": a string}"))
                                             : QStringLiteral("a handle"));
      v.target = find(ctx.store, json.toString());
      QJsonObject d = errData(method, param);
      d.insert(QStringLiteral("handle"), json.toString());
      if (v.target.isNull()) {
        fail(ErrorCode::NoSuchObject,
             QStringLiteral("%1: '%2': no object %3").arg(method, param, json.toString()), d);
      }
      const TypeInfo *actual = Registry::self().typeOf(v.target);
      if (!type.of.isEmpty() && (!actual || !Registry::self().isA(actual->name, type.of))) {
        fail(ErrorCode::NoSuchObject,
             QStringLiteral("%1: '%2' must be a %3, but %4 is a %5")
               .arg(method, param, type.of, json.toString(), actual ? actual->name : QStringLiteral("?")),
             d);
      }
      break;
    }
    case TypeDesc::Range:
      if (!toPair(json, &v.x, &v.y)) bad(QStringLiteral("[min, max]"));
      break;
    case TypeDesc::Point:
      if (!toPair(json, &v.x, &v.y)) bad(QStringLiteral("[x, y]"));
      break;
    case TypeDesc::Size:
      if (!toPair(json, &v.x, &v.y) || !(v.x > 0) || !(v.y > 0)) bad(QStringLiteral("[width, height], both > 0"));
      break;
    case TypeDesc::Object:
      if (!json.isObject()) bad(QStringLiteral("an object"));
      break;
    case TypeDesc::Array:
      convertArray(ctx, type.ndim, json, method, param, &v);
      break;
    case TypeDesc::Image: {
      // A path, or the file's bytes (dtype u1).
      if (json.isString()) {
        v.s = json.toString();
        if (v.s.isEmpty()) bad(QStringLiteral("a path or an array of bytes"));
        break;
      }
      if (!json.isArray() && !isBlobRef(json)) bad(QStringLiteral("a path or an array of bytes (dtype u1)"));
      if (isBlobRef(json) && json.toObject().value(QStringLiteral("dtype")).toString() != QLatin1String("u1")) {
        bad(QStringLiteral("a path or an array of bytes (dtype u1)"));
      }
      Value a;
      convertArray(ctx, 1, json, method, param, &a);
      v.bytes.resize(a.array.size());
      for (qsizetype i = 0; i < a.array.size(); ++i) {
        const double b = a.array.at(i);
        if (!(b >= 0 && b <= 255) || b != std::floor(b)) {
          bad(QStringLiteral("a path or an array of bytes (0 to 255)"));
        }
        v.bytes[i] = char(quint8(b));
      }
      break;
    }
    case TypeDesc::List: {
      if (!json.isArray()) bad(QStringLiteral("a list"));
      const QJsonArray arr = json.toArray();
      for (int i = 0; i < arr.size(); ++i) {
        v.list << convert(ctx, *type.items, arr[i], method, QStringLiteral("%1[%2]").arg(param).arg(i));
      }
      break;
    }
  }
  return v;
}

static QString requireString(const QJsonObject &params, const QString &name, const QString &method) {
  const QJsonValue v = params.value(name);
  if (!v.isString()) {
    fail(ErrorCode::InvalidParams,
         v.isUndefined() ? QStringLiteral("%1: '%2' is required").arg(method, name)
                         : QStringLiteral("%1: '%2' must be a string, got %3").arg(method, name, jsonTypeName(v)),
         errData(method, name));
  }
  return v.toString();
}

static QJsonObject optionalObject(const QJsonObject &params, const QString &name, const QString &method) {
  const QJsonValue v = params.value(name);
  if (v.isUndefined()) {
    return QJsonObject();
  }
  if (!v.isObject()) {
    fail(ErrorCode::InvalidParams,
         QStringLiteral("%1: '%2' must be an object, got %3").arg(method, name, jsonTypeName(v)),
         errData(method, name));
  }
  return v.toObject();
}

// Rejects params the method does not know ($-prefixed options excepted).
static void checkParams(const QJsonObject &params, const QStringList &known, const QString &method) {
  for (auto it = params.constBegin(); it != params.constEnd(); ++it) {
    if (!it.key().startsWith(QLatin1Char('$')) && !known.contains(it.key())) {
      fail(ErrorCode::InvalidParams, QStringLiteral("%1: unknown parameter '%2'").arg(method, it.key()),
           errData(method, it.key()));
    }
  }
}

static Target requireTarget(Context &ctx, const QJsonObject &params, const QString &method) {
  const QString handle = requireString(params, QStringLiteral("handle"), method);
  Target t = find(ctx.store, handle);
  if (t.isNull()) {
    QJsonObject d = errData(method, QStringLiteral("handle"), handle);
    d.insert(QStringLiteral("handle"), handle);
    fail(ErrorCode::NoSuchObject, QStringLiteral("%1: no object %2").arg(method, handle), d);
  }
  return t;
}

static const TypeInfo &typeOfOrBase(const Target &t) {
  const TypeInfo *type = Registry::self().typeOf(t);
  Q_ASSERT(type);   // "object" and "view_item" match everything
  return *type;
}

// Validates props for create or set; returns them keyed by name.
static QHash<QString, Value> validateProps(Context &ctx, const TypeInfo &type, const QJsonObject &props,
                                           const QString &method, const QString &object, bool creating) {
  QHash<QString, Value> values;
  for (auto it = props.constBegin(); it != props.constEnd(); ++it) {
    const PropInfo *p = Registry::self().property(type, it.key());
    if (!p) {
      fail(ErrorCode::InvalidParams,
           QStringLiteral("%1: %2 has no property '%3'").arg(method, type.name, it.key()),
           errData(method, it.key(), object));
    }
    if (p->readOnly) {
      fail(ErrorCode::InvalidParams, QStringLiteral("%1: '%2' is read-only").arg(method, it.key()),
           errData(method, it.key(), object));
    }
    if (!creating && !p->set) {
      fail(ErrorCode::InvalidParams,
           QStringLiteral("%1: '%2' can only be given to object.create").arg(method, it.key()),
           errData(method, it.key(), object));
    }
    values.insert(it.key(), convert(ctx, p->type, it.value(), method, it.key()));
  }
  if (creating) {
    for (const PropInfo *p : Registry::self().properties(type)) {
      if (p->required && !values.contains(p->name)) {
        fail(ErrorCode::InvalidParams,
             QStringLiteral("%1: a %2 needs '%3'").arg(method, type.name, p->name),
             errData(method, p->name));
      }
    }
  }
  return values;
}

// The types' validate hooks (base first); target is null for a create.
static void validateCombination(const TypeInfo &type, const Target &target, const QHash<QString, Value> &values,
                                const QString &method, const QString &object) {
  QList<const TypeInfo *> chain;
  for (const TypeInfo *ty = &type; ty; ty = Registry::self().type(ty->inherits)) {
    chain.prepend(ty);
  }
  for (const TypeInfo *ty : chain) {
    if (!ty->validate) {
      continue;
    }
    try {
      ty->validate(target, values);
    } catch (Error &e) {
      if (!e.data.contains(QStringLiteral("method"))) {
        e.data.insert(QStringLiteral("method"), method);
      }
      if (!object.isEmpty() && !e.data.contains(QStringLiteral("object"))) {
        e.data.insert(QStringLiteral("object"), object);
      }
      throw;
    }
  }
}

// Applies validated props with their setters, in registry order, the way an
// edit dialog's Apply does: under the object's write lock, then
// registerChange().
static void applyProps(Context &ctx, const TypeInfo &type, const Target &t,
                       const QHash<QString, Value> &values, const QString &method) {
  if (t.object) {
    t.object->writeLock();
  }
  try {
    for (const PropInfo *p : Registry::self().properties(type)) {
      if (p->set && values.contains(p->name)) {
        try {
          p->set(ctx, t, values.value(p->name));
        } catch (Error &e) {
          if (!e.data.contains(QStringLiteral("param"))) {
            e.data.insert(QStringLiteral("param"), p->name);
          }
          if (!e.data.contains(QStringLiteral("method"))) {
            e.data.insert(QStringLiteral("method"), method);
          }
          throw;
        }
      }
    }
  } catch (...) {
    if (t.object) {
      t.object->registerChange();
      t.object->unlock();
    }
    throw;
  }
  if (t.object) {
    t.object->registerChange();
    t.object->unlock();
  }
  if (t.item) {
    t.item->update();
  }
}

static void check(const TypeInfo &type, const Target &t) {
  for (const TypeInfo *ty = &type; ty; ty = Registry::self().type(ty->inherits)) {
    if (ty->check) {
      ty->check(t);
    }
  }
}

static void destroy(ObjectStore *store, const Target &t) {
  if (t.object) {
    if (RelationPtr r = kst_cast<Relation>(t.object)) {
      Data::self()->removeCurveFromPlots(r);
    }
    store->removeObject(t.object);
  } else if (t.item) {
    t.item->remove();
  }
}

static QJsonObject replaceExisting(Context &ctx, const TypeInfo &type, const QJsonObject &props,
                                   const QString &method, bool *found);

QJsonObject create(Context &ctx, const QJsonObject &params) {
  const QString method = QStringLiteral("object.create");
  checkParams(params, {QStringLiteral("type"), QStringLiteral("props"), QStringLiteral("temporary"),
                       QStringLiteral("replace")}, method);
  const QString typeName = requireString(params, QStringLiteral("type"), method);
  auto flag = [&](const QString &name) {
    return params.contains(name)
             && convert(ctx, TypeDesc::make(TypeDesc::Bool), params.value(name), method, name).b;
  };
  const bool temporary = flag(QStringLiteral("temporary"));
  const bool replace = flag(QStringLiteral("replace"));
  const TypeInfo *type = Registry::self().type(typeName);
  if (!type || type->abstract || !type->create) {
    QJsonObject d = errData(method, QStringLiteral("type"));
    d.insert(QStringLiteral("type"), typeName);
    fail(ErrorCode::NoSuchType,
         type ? QStringLiteral("%1: %2 cannot be created").arg(method, typeName)
              : QStringLiteral("%1: no type '%2'").arg(method, typeName),
         d);
  }
  const QJsonObject props = optionalObject(params, QStringLiteral("props"), method);
  if (temporary && replace) {
    fail(ErrorCode::InvalidParams,
         QStringLiteral("%1: 'temporary' and 'replace' cannot be used together").arg(method),
         errData(method, QStringLiteral("replace")));
  }
  if (temporary && (Registry::self().isA(typeName, QStringLiteral("data_source"))
                    || Registry::self().isA(typeName, QStringLiteral("view_item")))) {
    fail(ErrorCode::InvalidParams,
         QStringLiteral("%1: a %2 cannot be temporary").arg(method, typeName),
         errData(method, QStringLiteral("temporary")));
  }
  if (replace && type->noReplace) {
    fail(ErrorCode::InvalidParams,
         QStringLiteral("%1: a %2 cannot be created with 'replace'").arg(method, typeName),
         errData(method, QStringLiteral("replace")));
  }
  if (replace) {
    bool found = false;
    QJsonObject r = replaceExisting(ctx, *type, props, method, &found);
    if (found) {
      return r;
    }
  }
  const QHash<QString, Value> values = validateProps(ctx, *type, props, method, QString(), true);
  validateCombination(*type, Target(), values, method, QString());

  ctx.createExtra = QJsonObject();
  Target t = type->create(ctx, values);
  Q_ASSERT(!t.isNull());
  if (!ctx.createExtra.value(QStringLiteral("existing")).toBool()) {
    try {
      applyProps(ctx, *type, t, values, method);
      check(*type, t);
    } catch (...) {
      destroy(ctx.store, t);   // nothing is left behind by a failed create
      throw;
    }
  }
  if (temporary && t.object) {
    t.object->setTemporaryOwner(ctx.connection);
    ctx.temporaryOnly = true;
  }
  QJsonObject result = ctx.createExtra;
  result.insert(QStringLiteral("handle"), t.handle());
  result.insert(QStringLiteral("type"), typeOfOrBase(t).name);
  if (replace) {
    result.insert(QStringLiteral("replaced"), false);
  }
  return result;
}

// replace: true (section 10.4).  Sets props on the one object of this type
// with props.name; *found is false if there is none.
static QJsonObject replaceExisting(Context &ctx, const TypeInfo &type, const QJsonObject &props,
                                   const QString &method, bool *found) {
  *found = false;
  const QJsonValue nameValue = props.value(QStringLiteral("name"));
  if (!nameValue.isString() || nameValue.toString().isEmpty()) {
    fail(ErrorCode::InvalidParams, QStringLiteral("%1: 'replace' needs props.name").arg(method),
         errData(method, QStringLiteral("name")));
  }
  const QString name = nameValue.toString();
  QList<Target> matches;
  for (const Target &t : all(ctx.store)) {
    if (typeOfOrBase(t).name == type.name && t.name() == name) {
      matches << t;
    }
  }
  if (matches.isEmpty()) {
    return QJsonObject();
  }
  if (matches.size() > 1) {
    QJsonArray handles;
    QStringList names;
    for (const Target &t : matches) {
      handles.append(t.handle());
      names << t.handle();
    }
    QJsonObject d = errData(method, QStringLiteral("name"));
    d.insert(QStringLiteral("handles"), handles);
    fail(ErrorCode::InvalidParams,
         QStringLiteral("%1: several %2 objects are named '%3' (%4); replace needs exactly one")
           .arg(method, type.name, name, names.join(QStringLiteral(", "))),
         d);
  }
  const Target t = matches.first();
  // Create-only properties cannot change: they must match the object's.
  QJsonObject settable;
  for (auto it = props.constBegin(); it != props.constEnd(); ++it) {
    const PropInfo *p = Registry::self().property(type, it.key());
    if (p && !p->readOnly && !p->set) {
      const QJsonValue now = p->get ? p->get(t) : QJsonValue(QJsonValue::Undefined);
      if (now != it.value()) {
        fail(ErrorCode::InvalidParams,
             QStringLiteral("%1: '%2' of %3 cannot be changed by replace; delete it and create it again")
               .arg(method, it.key(), t.handle()),
             errData(method, it.key(), t.handle()));
      }
      continue;
    }
    if (it.key() == QLatin1String("name")) {
      continue;
    }
    settable.insert(it.key(), it.value());
  }
  const QHash<QString, Value> values = validateProps(ctx, type, settable, method, t.handle(), false);
  validateCombination(type, t, values, method, t.handle());
  applyProps(ctx, type, t, values, method);
  check(type, t);
  *found = true;
  QJsonObject result;
  result.insert(QStringLiteral("handle"), t.handle());
  result.insert(QStringLiteral("type"), type.name);
  result.insert(QStringLiteral("replaced"), true);
  return result;
}

QJsonObject get(Context &ctx, const QJsonObject &params) {
  const QString method = QStringLiteral("object.get");
  checkParams(params, {QStringLiteral("handle"), QStringLiteral("props")}, method);
  const Target t = requireTarget(ctx, params, method);
  const TypeInfo &type = typeOfOrBase(t);
  QList<const PropInfo *> props;
  const QJsonValue wanted = params.value(QStringLiteral("props"));
  if (wanted.isUndefined()) {
    for (const PropInfo *p : Registry::self().properties(type)) {
      if (!p->bulk) {
        props << p;
      }
    }
  } else {
    if (!wanted.isArray()) {
      fail(ErrorCode::InvalidParams, QStringLiteral("%1: 'props' must be a list of names").arg(method),
           errData(method, QStringLiteral("props")));
    }
    for (const QJsonValue &n : wanted.toArray()) {
      const PropInfo *p = Registry::self().property(type, n.toString());
      if (!n.isString() || !p) {
        fail(ErrorCode::InvalidParams,
             QStringLiteral("%1: %2 has no property '%3'").arg(method, type.name, n.toString()),
             errData(method, n.toString(), t.handle()));
      }
      props << p;
    }
  }
  QJsonObject values;
  for (const PropInfo *p : props) {
    if (p->getBulk) {
      values.insert(p->name, p->getBulk(ctx, t));
    } else if (p->get) {
      values.insert(p->name, p->get(t));
    }
  }
  QJsonObject result;
  result.insert(QStringLiteral("handle"), t.handle());
  result.insert(QStringLiteral("type"), type.name);
  result.insert(QStringLiteral("props"), values);
  return result;
}

QJsonObject set(Context &ctx, const QJsonObject &params) {
  const QString method = QStringLiteral("object.set");
  checkParams(params, {QStringLiteral("handle"), QStringLiteral("props")}, method);
  const Target t = requireTarget(ctx, params, method);
  ctx.temporaryOnly = t.object && isTemporary(t.object.data());
  const TypeInfo &type = typeOfOrBase(t);
  const QJsonObject props = optionalObject(params, QStringLiteral("props"), method);
  const QHash<QString, Value> values = validateProps(ctx, type, props, method, t.handle(), false);
  validateCombination(type, t, values, method, t.handle());
  applyProps(ctx, type, t, values, method);
  check(type, t);
  return QJsonObject();
}

QJsonObject call(Context &ctx, const QJsonObject &params) {
  const QString method = QStringLiteral("object.call");
  checkParams(params, {QStringLiteral("handle"), QStringLiteral("method"), QStringLiteral("args")}, method);
  const Target t = requireTarget(ctx, params, method);
  ctx.temporaryOnly = t.object && isTemporary(t.object.data());
  const TypeInfo &type = typeOfOrBase(t);
  const QString name = requireString(params, QStringLiteral("method"), method);
  const MethodInfo *m = Registry::self().method(type, name);
  if (!m) {
    fail(ErrorCode::UnknownMethod, QStringLiteral("%1: %2 has no method '%3'").arg(method, type.name, name),
         errData(method, QStringLiteral("method"), t.handle()));
  }
  const QString where = QStringLiteral("%1.%2").arg(type.name, name);
  const QJsonObject args = optionalObject(params, QStringLiteral("args"), method);
  QHash<QString, Value> values;
  for (auto it = args.constBegin(); it != args.constEnd(); ++it) {
    const ArgInfo *a = nullptr;
    for (const ArgInfo &each : m->args) {
      if (each.name == it.key()) {
        a = &each;
      }
    }
    if (!a) {
      fail(ErrorCode::InvalidParams, QStringLiteral("%1: no argument '%2'").arg(where, it.key()),
           errData(method, it.key(), t.handle()));
    }
    values.insert(a->name, convert(ctx, a->type, it.value(), where, a->name));
  }
  for (const ArgInfo &a : m->args) {
    if (a.required && !values.contains(a.name)) {
      fail(ErrorCode::InvalidParams, QStringLiteral("%1: '%2' is required").arg(where, a.name),
           errData(method, a.name, t.handle()));
    }
  }
  const QJsonValue r = m->call(ctx, t, values);
  QJsonObject result;
  if (m->returns) {
    result.insert(QStringLiteral("value"), r);
  }
  return result;
}

bool callWrites(ObjectStore *store, const QJsonObject &params) {
  const Target t = find(store, params.value(QStringLiteral("handle")).toString());
  if (t.isNull()) {
    return false;   // it fails at once anyway
  }
  const MethodInfo *m = Registry::self().method(typeOfOrBase(t), params.value(QStringLiteral("method")).toString());
  return m && m->writes;
}

static int tabOf(ViewItem *item) {
  if (!item || !item->view() || !kstApp || !kstApp->mainWindow()) {
    return -1;
  }
  return kstApp->mainWindow()->tabWidget()->views().indexOf(item->view());
}

QJsonObject list(Context &ctx, const QJsonObject &params) {
  const QString method = QStringLiteral("object.list");
  checkParams(params, {QStringLiteral("type"), QStringLiteral("name"), QStringLiteral("tab")}, method);
  QString typeName;
  if (params.contains(QStringLiteral("type"))) {
    typeName = requireString(params, QStringLiteral("type"), method);
    if (!Registry::self().type(typeName)) {
      QJsonObject d = errData(method, QStringLiteral("type"));
      d.insert(QStringLiteral("type"), typeName);
      fail(ErrorCode::NoSuchType, QStringLiteral("%1: no type '%2'").arg(method, typeName), d);
    }
  }
  const bool byName = params.contains(QStringLiteral("name"));
  const QString name = byName ? requireString(params, QStringLiteral("name"), method) : QString();
  const bool byTab = params.contains(QStringLiteral("tab"));
  const int tab = byTab ? int(convert(ctx, TypeDesc::make(TypeDesc::Int), params.value(QStringLiteral("tab")),
                                      method, QStringLiteral("tab")).i)
                        : -1;
  QJsonArray objects;
  for (const Target &t : all(ctx.store)) {
    const TypeInfo &type = typeOfOrBase(t);
    if (!typeName.isEmpty() && !Registry::self().isA(type.name, typeName)) {
      continue;
    }
    if (byName && t.name() != name) {
      continue;
    }
    if (byTab && (!t.item || tabOf(t.item) != tab)) {
      continue;
    }
    QJsonObject o;
    o.insert(QStringLiteral("handle"), t.handle());
    o.insert(QStringLiteral("type"), type.name);
    o.insert(QStringLiteral("name"), t.name());
    objects.append(o);
  }
  QJsonObject result;
  result.insert(QStringLiteral("objects"), objects);
  return result;
}

// The objects that use o directly, apart from o's own outputs.
static QList<ObjectPtr> usersOf(ObjectStore *store, ObjectPtr o) {
  QList<ObjectPtr> targets;
  targets << o;
  if (PrimitivePtr p = kst_cast<Primitive>(o)) {
    for (PrimitivePtr out : p->outputPrimitives()) {
      targets << ObjectPtr(out);
    }
  } else if (DataObjectPtr d = kst_cast<DataObject>(o)) {
    for (PrimitivePtr out : d->outputPrimitives()) {
      targets << ObjectPtr(out);
    }
  }
  QList<ObjectPtr> users;
  DataSourcePtr ds = kst_cast<DataSource>(o);
  for (ObjectPtr candidate : store->objectList()) {
    if (targets.contains(candidate)) {
      continue;
    }
    PrimitivePtr cp = kst_cast<Primitive>(candidate);
    if (cp && targets.contains(cp->provider())) {
      continue;   // an output of o
    }
    bool uses = false;
    if (ds) {
      if (DataPrimitive *dp = qobject_cast<DataPrimitive *>(candidate.data())) {
        uses = (dp->dataSource() == ds);
      }
    } else {
      for (ObjectPtr t : targets) {
        if (candidate->uses(t)) {
          uses = true;
          break;
        }
      }
    }
    if (uses) {
      users << candidate;
    }
  }
  return users;
}

bool isTemporary(const Object *object) {
  for (int depth = 0; object && depth < 16; ++depth) {
    if (object->temporaryOwner()) {
      return true;
    }
    const Primitive *p = qobject_cast<const Primitive *>(object);
    object = p ? p->provider().data() : nullptr;
  }
  return false;
}

static QList<PlotItem *> allPlots() {
  QList<PlotItem *> plots;
  if (kstApp && kstApp->mainWindow()) {
    for (View *view : kstApp->mainWindow()->tabWidget()->views()) {
      plots << PlotItemManager::plotsForView(view);
    }
  }
  return plots;
}

void promoteTemporaries(ObjectStore *store) {
  bool any = false;
  for (ObjectPtr o : store->objectList()) {
    if (o->temporaryOwner()) {
      any = true;
      break;
    }
  }
  if (!any) {
    return;
  }
  // Until nothing changes: promoting a curve makes its vectors used by
  // something permanent.
  for (bool changed = true; changed;) {
    changed = false;
    for (PlotItem *plot : allPlots()) {
      for (PlotRenderItem *ri : plot->renderItems()) {
        for (RelationPtr rel : ri->relationList()) {
          if (rel->temporaryOwner()) {
            rel->setTemporaryOwner(0);
            changed = true;
          }
        }
      }
    }
    for (ObjectPtr o : store->objectList()) {
      if (!o->temporaryOwner()) {
        continue;
      }
      for (ObjectPtr user : usersOf(store, o)) {
        if (!isTemporary(user.data())) {
          o->setTemporaryOwner(0);
          changed = true;
          break;
        }
      }
    }
  }
}

bool usedOnlyByTemporaries(ObjectStore *store, ObjectPtr object) {
  const QList<ObjectPtr> users = usersOf(store, object);
  for (ObjectPtr user : users) {
    if (!isTemporary(user.data())) {
      return false;
    }
  }
  return !users.isEmpty();
}

void deleteTemporaries(ObjectStore *store, quint64 connection) {
  if (!store) {
    return;
  }
  promoteTemporaries(store);
  QList<ObjectPtr> owned;
  for (ObjectPtr o : store->objectList()) {
    if (o->temporaryOwner() == connection) {
      owned << o;
    }
  }
  if (owned.isEmpty()) {
    return;
  }
  // removeObject() also deletes what uses an object: only temporary
  // objects by now.
  for (ObjectPtr o : owned) {
    if (!store->objectList().contains(o)) {
      continue;   // went with an earlier one
    }
    if (RelationPtr r = kst_cast<Relation>(o)) {
      for (PlotItem *plot : allPlots()) {
        for (PlotRenderItem *ri : plot->renderItems()) {
          if (ri->relationList().contains(r)) {
            ri->removeRelation(r);
            plot->update();
          }
        }
      }
    }
    store->removeObject(o);
  }
  removeUnusedLiterals(store);
  UpdateServer::self()->requestUpdateSignal();
}

QJsonObject remove(Context &ctx, const QJsonObject &params) {
  const QString method = QStringLiteral("object.delete");
  checkParams(params, {QStringLiteral("handle"), QStringLiteral("cascade")}, method);
  const Target t = requireTarget(ctx, params, method);
  // Deleting a temporary object (and, with cascade, its temporary users).
  ctx.temporaryOnly = t.object && isTemporary(t.object.data());
  bool cascade = false;
  if (params.contains(QStringLiteral("cascade"))) {
    cascade = convert(ctx, TypeDesc::make(TypeDesc::Bool), params.value(QStringLiteral("cascade")),
                      method, QStringLiteral("cascade")).b;
  }
  QJsonArray deleted;
  if (t.item) {
    for (const QString &h : deleteViewItem(t)) {
      deleted.append(h);
    }
  } else {
    PrimitivePtr p = kst_cast<Primitive>(t.object);
    if (p && p->provider()) {
      fail(ErrorCode::InvalidParams,
           QStringLiteral("%1: %2 is an output of %3; delete that instead")
             .arg(method, t.handle(), p->provider()->shortName()),
           errData(method, QStringLiteral("handle"), t.handle()));
    }
    const QList<ObjectPtr> users = usersOf(ctx.store, t.object);
    if (!users.isEmpty() && !cascade) {
      QJsonArray usedBy;
      QStringList names;
      for (ObjectPtr u : users) {
        usedBy.append(u->shortName());
        names << u->shortName();
      }
      QJsonObject d = errData(method, QStringLiteral("handle"), t.handle());
      d.insert(QStringLiteral("used_by"), usedBy);
      fail(ErrorCode::InUse,
           QStringLiteral("%1: %2 is used by %3").arg(method, t.handle(), names.join(QStringLiteral(", "))), d);
    }
    // removeObject deletes everything that depends on it.
    const QList<Target> before = all(ctx.store);
    if (RelationPtr r = kst_cast<Relation>(t.object)) {
      Data::self()->removeCurveFromPlots(r);
    }
    ctx.store->removeObject(t.object);
    removeUnusedLiterals(ctx.store);
    QSet<Object *> after;
    for (const Target &a : all(ctx.store)) {
      if (a.object) {
        after.insert(a.object.data());
      }
    }
    for (const Target &b : before) {
      if (b.object && !after.contains(b.object.data())) {
        if (RelationPtr r = kst_cast<Relation>(b.object)) {
          Data::self()->removeCurveFromPlots(r);
        }
        // Slave outputs go silently with their provider.
        PrimitivePtr bp = kst_cast<Primitive>(b.object);
        if (!bp || !bp->provider()) {
          deleted.append(b.object->shortName());
        }
      }
    }
  }
  QJsonObject result;
  result.insert(QStringLiteral("deleted"), deleted);
  return result;
}

}

}
}

// vim: ts=2 sw=2 et
