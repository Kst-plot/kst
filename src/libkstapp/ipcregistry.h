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

#ifndef KST_IPCREGISTRY_H
#define KST_IPCREGISTRY_H

#include <QColor>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QPointF>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QVector>

#include <functional>
#include <memory>
#include <optional>

#include "object.h"
#include "kstapp_export.h"

namespace Kst {

class ObjectStore;
class ViewItem;

namespace Ipc {

// The type registry behind object.* and describe (sections 5.4 - 5.10).
// Each IPC type lists its properties and methods with getters, setters and
// handlers; validation, describe and the generic object calls are driven by
// it.  Types are registered in ipctypes.cpp.

// A type descriptor, {"kind": ...} in describe.
struct KSTAPP_EXPORT TypeDesc {
  enum Kind { Bool, Int, Float, String, Color, Path, Range, Point, Size, Object, Enum, Handle, List, Array, Image };
  Kind kind = String;
  QStringList values;                 // Enum
  QString of;                         // Handle: an IPC type name
  std::shared_ptr<TypeDesc> items;    // List
  int ndim = 1;                       // Array: 1 or 2
  bool nullable = false;
  // Handle of scalar or string: a number or string may be given instead
  // (section 8.2.2); the Value then has literal set.
  bool orValue = false;

  QJsonObject toJson() const;

  static TypeDesc make(Kind k) { TypeDesc t; t.kind = k; return t; }
  static TypeDesc enumOf(const QStringList &values) { TypeDesc t; t.kind = Enum; t.values = values; return t; }
  static TypeDesc handle(const QString &of, bool nullable = false) {
    TypeDesc t; t.kind = Handle; t.of = of; t.nullable = nullable; return t;
  }
  static TypeDesc array(int ndim) { TypeDesc t; t.kind = Array; t.ndim = ndim; return t; }
  static TypeDesc listOf(const TypeDesc &items) {
    TypeDesc t; t.kind = List; t.items = std::make_shared<TypeDesc>(items); return t;
  }
};

// An object named by a handle: a kst Object (data source, primitive, data
// object, relation) or a view item.
struct KSTAPP_EXPORT Target {
  mutable ObjectPtr object;   // SharedPtr propagates const; handlers change objects
  QPointer<ViewItem> item;

  bool isNull() const { return !object && item.isNull(); }   // !item needs ViewItem complete with Qt 6.4
  QString handle() const;
  QString name() const;
};

// A parameter or property value, converted from JSON and checked against
// its TypeDesc.  Only the members for its kind are set.
struct KSTAPP_EXPORT Value {
  QJsonValue json;
  bool isNull = false;   // a nullable value given as null
  bool b = false;
  qint64 i = 0;
  double d = 0.0;
  QString s;             // String, Path, Enum
  QColor color;
  Target target;         // Handle
  double x = 0.0, y = 0.0;   // Range (min, max), Point, Size
  QList<Value> list;
  QVector<double> array;   // Array: the elements, C order
  QList<qint64> shape;     // Array
  QByteArray bytes;        // Image given as bytes (a path is in s)
  // A Handle with orValue given a value instead of a handle: the number is
  // in d (scalar), the string in s (string).
  bool literal = false;
};

// What a handler can use.
struct KSTAPP_EXPORT Context {
  ObjectStore *store = nullptr;
  quint64 connection = 0;
  QJsonObject createExtra;   // extra members of an object.create result
  // Set by a writing handler that changed only temporary objects (section
  // 10.4): the session is then not marked modified.
  bool temporaryOnly = false;
  // Set by the server when a request of the job changed anything else.
  bool permanentWrite = false;
  // Binary attachments (section 9): the request frame's, and the reply's.
  const QList<QByteArray> *blobsIn = nullptr;
  QList<QByteArray> *blobsOut = nullptr;
};

using Getter = std::function<QJsonValue(const Target &)>;
using Setter = std::function<void(Context &, const Target &, const Value &)>;
// A getter that may attach blobs to the reply.
using BulkGetter = std::function<QJsonValue(Context &, const Target &)>;

struct KSTAPP_EXPORT PropInfo {
  QString name;
  TypeDesc type;
  bool readOnly = false;
  bool required = false;   // must be given to object.create
  QJsonValue def = QJsonValue(QJsonValue::Undefined);   // default when not given at creation (undefined: none)
  QString doc;
  Getter get;
  Setter set;
  // Large values (section 5.4): returned only when named; read with getBulk.
  bool bulk = false;
  BulkGetter getBulk;
  // Plugin inputs, outputs and settings: kst's own name (section 8.2.6).
  QString kstName;
};

struct KSTAPP_EXPORT ArgInfo {
  QString name;
  TypeDesc type;
  bool required = false;
  QJsonValue def = QJsonValue(QJsonValue::Undefined);
  QString doc;
};

using Call = std::function<QJsonValue(Context &, const Target &, const QHash<QString, Value> &)>;

struct KSTAPP_EXPORT MethodInfo {
  QString name;
  QString doc;
  QList<ArgInfo> args;
  std::optional<TypeDesc> returns;
  bool writes = true;
  Call call;
};

struct KSTAPP_EXPORT TypeInfo {
  QString name;
  QString inherits;
  QString prefix;          // handle prefix, e.g. "V"
  QString doc;
  bool abstract = false;
  QString plugin;          // plugin types: kst's plugin name
  QList<PropInfo> props;       // own, in the order they are applied
  QList<MethodInfo> methods;   // own
  // Does a target belong to this type (or a subtype)?
  std::function<bool(const Target &)> matches;
  // Concrete types: create the object, using whatever of the validated
  // props it needs at once (e.g. the file of a data source).  The other
  // props are then applied with their setters, between beginEdit and
  // endEdit.
  std::function<Target(Context &, const QHash<QString, Value> &)> create;
  // Called after props were applied by create or set; throws to report a
  // problem (e.g. an equation that does not parse).
  std::function<void(const Target &)> check;
  // Called with the props of a create (target null) or set, after each was
  // converted and before any is applied: rejects combinations (e.g. pos
  // with data_pos).  Called for the type and each of its ancestors.
  std::function<void(const Target &, const QHash<QString, Value> &)> validate;
  // object.create of this type does not take replace: true (a legend:
  // there is one per plot, nothing to match by name).
  bool noReplace = false;
};

class KSTAPP_EXPORT Registry {
  public:
    // Built on first use, on the GUI thread, before the I/O thread starts;
    // read-only afterwards.
    static const Registry &self();

    const TypeInfo *type(const QString &name) const;
    QList<const TypeInfo *> types() const;
    // Properties and methods including inherited ones, base type first.
    QList<const PropInfo *> properties(const TypeInfo &type) const;
    const PropInfo *property(const TypeInfo &type, const QString &name) const;
    QList<const MethodInfo *> methods(const TypeInfo &type) const;
    const MethodInfo *method(const TypeInfo &type, const QString &name) const;
    bool isA(const QString &type, const QString &ancestor) const;
    // The most specific registered type of a target.
    const TypeInfo *typeOf(const Target &target) const;

    QJsonObject describeTypes(const QStringList &only) const;

    void add(const TypeInfo &type);

  private:
    Registry();
    QList<TypeInfo> _types;
    QHash<QString, int> _index;
};

// Registers every type (ipctypes.cpp).
void registerTypes(Registry &registry);
// Registers the abstract plugin, fit and filter types and one type per
// data-object plugin kst has loaded (ipcplugins.cpp).
void registerPluginTypes(Registry &registry);
// Plugins, inputs and outputs without a curated IPC name (section 8.2.6),
// e.g. "Gaussian Fit" or "Gaussian Fit: Offset".  Empty for a kst whose
// plugins are all in the table; a test checks that.
KSTAPP_EXPORT QStringList uncuratedPluginNames();
// Removes the scalars and strings kst made for values given instead of
// handles (section 8.2.2) that nothing uses any more.
void removeUnusedLiterals(ObjectStore *store);

// The generic object calls (ipcregistry.cpp).  They throw Error.
namespace Objects {
  KSTAPP_EXPORT Target find(ObjectStore *store, const QString &handle);
  KSTAPP_EXPORT QList<Target> all(ObjectStore *store);
  // Converts a JSON value to a Value of the given type; param names the
  // parameter in error messages.
  KSTAPP_EXPORT Value convert(Context &ctx, const TypeDesc &type, const QJsonValue &json,
                              const QString &method, const QString &param);
  // Attaches bytes to the reply as a blob and returns the reference to it
  // (section 9.2).  Fails with operation_failed if the reply would be too
  // large for one frame.
  KSTAPP_EXPORT QJsonValue attach(Context &ctx, const QByteArray &bytes, const QString &dtype,
                                  const QList<qint64> &shape);
  // Counts the blob references in a message; false if one is malformed
  // enough that it cannot be counted (its index is not an integer).
  KSTAPP_EXPORT void countBlobRefs(const QJsonValue &message, QHash<qint64, int> *counts);

  KSTAPP_EXPORT QJsonObject create(Context &ctx, const QJsonObject &params);
  KSTAPP_EXPORT QJsonObject get(Context &ctx, const QJsonObject &params);
  KSTAPP_EXPORT QJsonObject set(Context &ctx, const QJsonObject &params);
  KSTAPP_EXPORT QJsonObject call(Context &ctx, const QJsonObject &params);
  KSTAPP_EXPORT QJsonObject list(Context &ctx, const QJsonObject &params);
  KSTAPP_EXPORT QJsonObject remove(Context &ctx, const QJsonObject &params);
  // Does object.call of this request write?  (For the execution gate.)
  KSTAPP_EXPORT bool callWrites(ObjectStore *store, const QJsonObject &params);

  // Temporary objects (section 10.4).  Whether an object is temporary (its
  // own owner, or its provider's); makes permanent every temporary object
  // that something permanent uses (a data object, a primitive, a plot);
  // and deletes what a connection still owns.
  KSTAPP_EXPORT bool isTemporary(const Object *object);
  KSTAPP_EXPORT void promoteTemporaries(ObjectStore *store);
  KSTAPP_EXPORT void deleteTemporaries(ObjectStore *store, quint64 connection);
  // Whether something uses this object, and only temporary objects do: a
  // data source read only by a script's temporary vectors is not saved.
  KSTAPP_EXPORT bool usedOnlyByTemporaries(ObjectStore *store, ObjectPtr object);
}

}
}

#endif

// vim: ts=2 sw=2 et
