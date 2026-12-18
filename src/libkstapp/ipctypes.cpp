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

// The IPC object types (devel-docs/ipc_protocol.md, section 8).  Setters do what the matching edit dialog does on Apply; they
// run under the object's write lock (see applyProps in ipcregistry.cpp).

#include "ipcregistry.h"
#include "ipcprotocol.h"
#include "ipctypeutil.h"
#include "ipcviewitems.h"
#include "ipcstreamsource.h"

#include "application.h"
#include "colorsequence.h"
#include "curve.h"
#include "curveplacement.h"
#include "csd.h"
#include "datamatrix.h"
#include "datascalar.h"
#include "datasource.h"
#include "datasourcepluginmanager.h"
#include "dataplugin.h"
#include "datastring.h"
#include "datavector.h"
#include "editablematrix.h"
#include "editablevector.h"
#include "equation.h"
#include "eventmonitorentry.h"
#include "generatedvector.h"
#include "histogram.h"
#include "image.h"
#include "mainwindow.h"
#include "matrix.h"
#include "objectstore.h"
#include "palette.h"
#include "plotaxis.h"
#include "plotdefines.h"
#include "plottickcalculator.h"
#include "ksttimezone.h"
#include "legenditem.h"
#include "sharedaxisboxitem.h"
#include "plotitem.h"
#include "plotrenderitem.h"
#include "psd.h"
#include "relation.h"
#include "scalar.h"
#include "string_kst.h"
#include "tabwidget.h"
#include "vector.h"
#include "view.h"
#include "viewitem.h"
#include "vscalar.h"

#include <QFileInfo>
#include <QRegularExpression>

#include <climits>
#include <cmath>
#include <QTransform>

namespace Kst {
namespace Ipc {

namespace {

using namespace TypeUtil;

/***************************************************************************/
/* object, data_source                                                     */
/***************************************************************************/

// Documentation for properties declared without it, by "type.property" (the
// type that declares the property) or "*.property" (wherever it is declared
// without a doc of its own).  It is what describe reports, so it becomes the
// clients' reference documentation (pykst's docstrings).
const QHash<QString, QString> &propertyDocs() {
  static const QHash<QString, QString> docs{
    {QStringLiteral("object.type"), QStringLiteral("The object's type, e.g. \"data_vector\".")},
    {QStringLiteral("*.data_source"), QStringLiteral("The data source it reads from.")},
    {QStringLiteral("*.field"), QStringLiteral("The field of the data source it reads.")},
    {QStringLiteral("*.editable"), QStringLiteral("Whether value can be set: true for scalars and strings created by a client, false for those kst computes or reads.")},
    {QStringLiteral("data_source.matrices"), QStringLiteral("Matrix fields.")},
    {QStringLiteral("data_source.scalars"), QStringLiteral("Scalar fields.")},
    {QStringLiteral("data_source.strings"), QStringLiteral("String fields.")},

    {QStringLiteral("vector.length"), QStringLiteral("Number of samples. A new vector holds a placeholder (length 1 or 2) until kst has read or computed it; wait_for_data waits for that.")},
    {QStringLiteral("vector.max"), QStringLiteral("Largest value (NaN samples are ignored).")},
    {QStringLiteral("vector.min"), QStringLiteral("Smallest value (NaN samples are ignored).")},
    {QStringLiteral("vector.mean"), QStringLiteral("Mean of the values (NaN samples are ignored).")},
    {QStringLiteral("data_vector.samples_per_frame"), QStringLiteral("Samples per frame of the field; each frame read adds this many samples.")},
    {QStringLiteral("generated_vector.from"), QStringLiteral("First value.")},
    {QStringLiteral("generated_vector.to"), QStringLiteral("Last value.")},
    {QStringLiteral("generated_vector.num_samples"), QStringLiteral("Number of values, at least 2.")},

    {QStringLiteral("scalar.value"), QStringLiteral("The value. Only editable scalars can be set.")},
    {QStringLiteral("string.value"), QStringLiteral("The value. Only editable strings can be set.")},

    {QStringLiteral("matrix.width"), QStringLiteral("Number of columns.")},
    {QStringLiteral("matrix.height"), QStringLiteral("Number of rows.")},
    {QStringLiteral("matrix.max"), QStringLiteral("Largest value.")},
    {QStringLiteral("matrix.min"), QStringLiteral("Smallest value.")},
    {QStringLiteral("data_matrix.skip_average"), QStringLiteral("With skip, average the skipped elements instead of dropping them.")},

    {QStringLiteral("equation.equation"), QStringLiteral("The expression, e.g. \"sin(x) * [X2]\". x is the x vector; other vectors and scalars are referred to by handle or name in brackets.")},
    {QStringLiteral("equation.x"), QStringLiteral("The vector the equation is evaluated at.")},
    {QStringLiteral("equation.x_out"), QStringLiteral("Output: the x values (a copy of x, or x interpolated).")},
    {QStringLiteral("equation.y_out"), QStringLiteral("Output: the equation's values.")},

    {QStringLiteral("histogram.vector"), QStringLiteral("The vector to histogram.")},
    {QStringLiteral("histogram.normalization"), QStringLiteral("How counts are scaled: number (the count in each bin), percent, fraction, or peak_one (the largest bin is 1).")},
    {QStringLiteral("histogram.bins"), QStringLiteral("Output: the bin centres.")},
    {QStringLiteral("histogram.counts"), QStringLiteral("Output: the (normalized) counts.")},

    {QStringLiteral("spectrum.vector"), QStringLiteral("The vector to take the spectrum of.")},
    {QStringLiteral("spectrum.sample_rate"), QStringLiteral("Samples per unit of rate_units (e.g. samples per second, for Hz).")},
    {QStringLiteral("spectrum.rate_units"), QStringLiteral("Units of sample_rate and of the frequency output, e.g. \"Hz\".")},
    {QStringLiteral("spectrum.vector_units"), QStringLiteral("Units of the vector, e.g. \"V\"; used in the spectrum's units.")},
    {QStringLiteral("spectrum.remove_mean"), QStringLiteral("Subtract the mean before the FFT.")},
    {QStringLiteral("spectrum.apodize"), QStringLiteral("Apply the apodize_function window before the FFT.")},
    {QStringLiteral("spectrum.apodize_function"), QStringLiteral("The window function, if apodize.")},
    {QStringLiteral("spectrum.gaussian_sigma"), QStringLiteral("Width of the gaussian window, if apodize_function is gaussian.")},
    {QStringLiteral("spectrum.fft_length_exponent"), QStringLiteral("The FFT length is 2 to this power.")},
    {QStringLiteral("spectrum.output"), QStringLiteral("What the spectrum output holds: amplitude or power, as a spectral density or a spectrum.")},
    {QStringLiteral("spectrum.frequency"), QStringLiteral("Output: the frequencies.")},
    {QStringLiteral("spectrum.spectrum"), QStringLiteral("Output: the spectrum.")},

    {QStringLiteral("relation.ignore_in_auto_scale"), QStringLiteral("Leave it out when the plot scales its axes automatically.")},
    {QStringLiteral("curve.x"), QStringLiteral("The x vector.")},
    {QStringLiteral("curve.y"), QStringLiteral("The y vector.")},
    {QStringLiteral("curve.x_error"), QStringLiteral("The + side of error bars in x; null for none. For symmetric error bars set x_minus_error to the same vector.")},
    {QStringLiteral("curve.y_error"), QStringLiteral("The + side of error bars in y; null for none. For symmetric error bars set y_minus_error to the same vector.")},
    {QStringLiteral("curve.x_minus_error"), QStringLiteral("The - side of error bars in x; null for none (only the + side is drawn). The same vector as x_error: symmetric error bars.")},
    {QStringLiteral("curve.y_minus_error"), QStringLiteral("The - side of error bars in y; null for none (only the + side is drawn). The same vector as y_error: symmetric error bars.")},
    {QStringLiteral("curve.color"), QStringLiteral("Colour of lines and points: a name (\"red\") or \"#rrggbb\". Default: the next colour of kst's sequence.")},
    {QStringLiteral("curve.line_width"), QStringLiteral("Line width, in points.")},
    {QStringLiteral("curve.line_style"), QStringLiteral("Line style.")},
    {QStringLiteral("curve.has_lines"), QStringLiteral("Draw lines between samples.")},
    {QStringLiteral("curve.has_points"), QStringLiteral("Draw a symbol at each sample.")},
    {QStringLiteral("curve.point_type"), QStringLiteral("The point symbol: 0 to 13, in the order of the curve dialog's list.")},
    {QStringLiteral("curve.point_size"), QStringLiteral("Point size, relative to the plot (the curve dialog's units).")},
    {QStringLiteral("curve.point_density"), QStringLiteral("With lines and points: 0 draws a point at every sample; 1 to 4 draw progressively fewer.")},
    {QStringLiteral("curve.has_bars"), QStringLiteral("Draw a bar from 0 to each sample (a bar chart).")},
    {QStringLiteral("curve.bar_fill_color"), QStringLiteral("Fill colour of the bars.")},
    {QStringLiteral("curve.has_head"), QStringLiteral("Mark the last sample.")},
    {QStringLiteral("curve.head_color"), QStringLiteral("Colour of the head mark.")},
    {QStringLiteral("curve.head_type"), QStringLiteral("The head mark's symbol: as point_type.")},

    {QStringLiteral("plot.title"), QStringLiteral("The plot's title; \"\" = automatic.")},
    {QStringLiteral("plot.show_legend"), QStringLiteral("Show a legend of the plot's curves.")},
    {QStringLiteral("plot.x_log"), QStringLiteral("Logarithmic x axis.")},
    {QStringLiteral("plot.y_log"), QStringLiteral("Logarithmic y axis.")},
    {QStringLiteral("plot.x_zoom_mode"), QStringLiteral("How the x axis follows the data: auto, auto_border (auto with a margin), fixed (x_range), spike_insensitive, or mean_centered (fixed width, centred on the mean).")},
    {QStringLiteral("plot.y_zoom_mode"), QStringLiteral("How the y axis follows the data: auto, auto_border (auto with a margin), fixed (y_range), spike_insensitive, or mean_centered (fixed width, centred on the mean).")},
  };
  return docs;
}

TypeInfo documented(TypeInfo type) {
  for (PropInfo &p : type.props) {
    if (p.doc.isEmpty()) {
      p.doc = propertyDocs().value(type.name + QLatin1Char('.') + p.name,
                                   propertyDocs().value(QStringLiteral("*.") + p.name));
    }
  }
  return type;
}

void addObject(Registry &r) {
  TypeInfo type;
  type.name = QStringLiteral("object");
  type.abstract = true;
  type.doc = QStringLiteral("Base of every kst object.");
  type.matches = [](const Target &target) { return !target.isNull(); };
  type.props << ro(QStringLiteral("handle"), t(K::String),
                   [](const Target &target) { return target.handle(); },
                   QStringLiteral("Short name, e.g. V3."));
  type.props << ro(QStringLiteral("type"), t(K::String), [](const Target &target) {
    const TypeInfo *ti = Registry::self().typeOf(target);
    return ti ? QJsonValue(ti->name) : QJsonValue(QJsonValue::Null);
  });
  type.props << rw(QStringLiteral("name"), t(K::String),
                   [](const Target &target) { return target.name(); },
                   [](Context &, const Target &target, const Value &v) {
                     if (target.object) {
                       target.object->setDescriptiveName(v.s);
                     } else if (target.item) {
                       target.item->setDescriptiveName(v.s);
                     }
                   },
                   QJsonValue(QJsonValue::Undefined),
                   QStringLiteral("Descriptive name. Setting it turns automatic naming off; "
                                  "setting \"\" turns it back on."));
  type.props << ro(QStringLiteral("temporary"), t(K::Bool),
                   [](const Target &target) { return target.object && Objects::isTemporary(target.object.data()); },
                   QStringLiteral("Made with temporary=True by a client that is still connected, and not used "
                                  "by anything permanent: deleted when that client disconnects, never saved."));
  r.add(documented(type));
}

qint64 sourceFrameCount(DataSourcePtr ds) {
  if (ds->vector().isValid(QStringLiteral("INDEX"))) {
    return qint64(ds->vector().dataInfo(QStringLiteral("INDEX")).frameCount);
  }
  const QStringList fields = ds->vector().list();
  return fields.isEmpty() ? 0 : qint64(ds->vector().dataInfo(fields.first()).frameCount);
}

void addDataSource(Registry &r) {
  TypeInfo type;
  type.name = QStringLiteral("data_source");
  type.inherits = QStringLiteral("object");
  type.prefix = QStringLiteral("DS");
  type.doc = QStringLiteral("A data file (or other source) opened by one of kst's data source plugins, "
                            "with its default configuration. kst keeps one per file.");
  type.matches = [](const Target &target) { return bool(as<DataSource>(target)); };
  type.props << createOnly(QStringLiteral("file"), t(K::Path),
                           [](const Target &target) { return as<DataSource>(target)->fileName(); }, true,
                           QJsonValue(QJsonValue::Undefined),
                           QStringLiteral("The file, on kst's machine."));
  type.props << ro(QStringLiteral("source_type"), t(K::String),
                   [](const Target &target) { return as<DataSource>(target)->fileType(); },
                   QStringLiteral("The data source plugin that reads it."));
  type.props << ro(QStringLiteral("fields"), TypeDesc::listOf(t(K::String)), [](const Target &target) {
    return QJsonArray::fromStringList(as<DataSource>(target)->vector().list());
  }, QStringLiteral("Vector fields."));
  type.props << ro(QStringLiteral("scalars"), TypeDesc::listOf(t(K::String)), [](const Target &target) {
    return QJsonArray::fromStringList(as<DataSource>(target)->scalar().list());
  });
  type.props << ro(QStringLiteral("strings"), TypeDesc::listOf(t(K::String)), [](const Target &target) {
    return QJsonArray::fromStringList(as<DataSource>(target)->string().list());
  });
  type.props << ro(QStringLiteral("matrices"), TypeDesc::listOf(t(K::String)), [](const Target &target) {
    return QJsonArray::fromStringList(as<DataSource>(target)->matrix().list());
  });
  type.props << ro(QStringLiteral("frame_count"), t(K::Int), [](const Target &target) {
    return double(sourceFrameCount(as<DataSource>(target)));
  }, QStringLiteral("Frames in the source (of its INDEX field, or else its first field)."));

  MethodInfo info;
  info.name = QStringLiteral("field_info");
  info.doc = QStringLiteral("Frame count and samples per frame of a vector field.");
  info.writes = false;
  info.args << ArgInfo{QStringLiteral("field"), t(K::String), true, QJsonValue(QJsonValue::Undefined), QString()};
  QJsonObject ret;
  info.returns = t(K::Object);
  info.call = [](Context &, const Target &target, const QHash<QString, Value> &args) -> QJsonValue {
    DataSourcePtr ds = as<DataSource>(target);
    const QString field = args.value(QStringLiteral("field")).s;
    if (!ds->vector().isValid(field)) {
      QJsonObject d = paramData(QStringLiteral("field"));
      d.insert(QStringLiteral("file"), ds->fileName());
      d.insert(QStringLiteral("field"), field);
      fail(ErrorCode::DataSourceError, QStringLiteral("%1 has no field '%2'").arg(ds->fileName(), field), d);
    }
    const DataVector::DataInfo di = ds->vector().dataInfo(field);
    QJsonObject o;
    o.insert(QStringLiteral("frame_count"), double(di.frameCount));
    o.insert(QStringLiteral("samples_per_frame"), di.samplesPerFrame);
    return o;
  };
  type.methods << info;

  type.create = [](Context &ctx, const QHash<QString, Value> &props) {
    const QString given = props.value(QStringLiteral("file")).s;
    // An IPC data source (section 11) is not a file: no path to resolve,
    // and it may be made before its producer exists.
    const bool ipc = given.startsWith(QLatin1String("IPC:"));
    // Nor is a source a plugin reads from elsewhere (ssdb://host:port).
    const bool nonFile = !ipc && DataSourcePluginManager::isNonFileSource(given);
    const QString file = ipc || nonFile ? given : QFileInfo(given).absoluteFilePath();
    QJsonObject d;
    d.insert(QStringLiteral("param"), QStringLiteral("file"));
    d.insert(QStringLiteral("file"), file);
    Target target;
    for (DataSourcePtr ds : ctx.store->dataSourceList()) {
      if (ds->fileName() == file) {
        target.object = ds;
        ctx.createExtra.insert(QStringLiteral("existing"), true);
        return target;
      }
    }
    if (ipc && streamNameFromPath(file).isEmpty()) {
      fail(ErrorCode::DataSourceError,
           QStringLiteral("%1: an IPC data source name is 1-64 characters from A-Z a-z 0-9 _ . -").arg(file), d);
    }
    if (!ipc && !nonFile && !QFileInfo::exists(file)) {
      fail(ErrorCode::DataSourceError, QStringLiteral("no such file: %1").arg(file), d);
    }
    DataSourcePtr ds = DataSourcePluginManager::findOrLoadSource(ctx.store, file);
    if (!ds) {
      fail(ErrorCode::DataSourceError, QStringLiteral("no data source plugin can read %1").arg(file), d);
    }
    target.object = ds;
    return target;
  };
  r.add(documented(type));
}

// An IPC data source (ipc_protocol.md, section 11).  Created through
// data_source (file "IPC:<name>") or stream.open; everything is read-only.
void addIpcSource(Registry &r) {
  TypeInfo type;
  type.name = QStringLiteral("ipc_source");
  type.inherits = QStringLiteral("data_source");
  type.prefix = QStringLiteral("DS");
  type.doc = QStringLiteral("An IPC data source, IPC:<name>: data a client streams into kst (stream.open, "
                            "stream.append). file is \"IPC:<name>\"; it can be made before any producer has "
                            "opened the source, and fills in when one does. Its producer sets everything else.");
  type.matches = [](const Target &target) { return bool(as<StreamSource>(target)); };
  auto info = [](const Target &target) { return as<StreamSource>(target)->stream()->info(); };
  // Made like a data_source (same "file" property), but only for IPC: paths.
  type.create = [](Context &ctx, const QHash<QString, Value> &props) {
    const QString file = props.value(QStringLiteral("file")).s;
    if (!file.startsWith(QLatin1String("IPC:"))) {
      QJsonObject d;
      d.insert(QStringLiteral("file"), file);
      fail(ErrorCode::InvalidParams, QStringLiteral("an ipc_source's file is IPC:<name>"), d);
    }
    return Registry::self().type(QStringLiteral("data_source"))->create(ctx, props);
  };
  type.props << ro(QStringLiteral("stream_name"), t(K::String), [](const Target &target) {
    return as<StreamSource>(target)->streamName();
  }, QStringLiteral("<name> of IPC:<name>."));
  type.props << ro(QStringLiteral("initialized"), t(K::Bool), [info](const Target &target) {
    return info(target).initialized;
  }, QStringLiteral("A producer has opened it (false for a source a session refers to before any producer made it)."));
  type.props << ro(QStringLiteral("producer"), t(K::Bool), [info](const Target &target) {
    return info(target).producer != 0;
  }, QStringLiteral("A producer is connected."));
  type.props << ro(QStringLiteral("run"), t(K::Int), [info](const Target &target) {
    return double(info(target).run);
  }, QStringLiteral("Grows each time the producer (re)initializes it; frames then start again at 0."));
  type.props << ro(QStringLiteral("first_frame"), t(K::Int), [info](const Target &target) {
    return double(info(target).firstFrame);
  }, QStringLiteral("Oldest frame held; earlier frames were dropped from the buffer and read as NaN."));
  TypeDesc buffer = t(K::Object);
  type.props << ro(QStringLiteral("buffer"), buffer, [info](const Target &target) {
    const Stream::Info i = info(target);
    QJsonObject b;
    b.insert(QStringLiteral("frames"), i.bufferFrames > 0 ? QJsonValue(double(i.bufferFrames)) : QJsonValue(QJsonValue::Null));
    b.insert(QStringLiteral("bytes"), i.bufferBytes > 0 ? QJsonValue(double(i.bufferBytes)) : QJsonValue(QJsonValue::Null));
    return b;
  }, QStringLiteral("The buffer size the producer chose: {\"frames\": n, \"bytes\": null} or {\"frames\": null, \"bytes\": n}."));
  type.props << ro(QStringLiteral("buffer_used"), t(K::Int), [info](const Target &target) {
    return double(info(target).used);
  }, QStringLiteral("Bytes of samples held now."));
  r.add(documented(type));
}

// Checks that a data primitive's field exists in its source.
void checkField(DataSourcePtr ds, const QString &field, bool exists) {
  if (!exists) {
    QJsonObject d = paramData(QStringLiteral("field"));
    d.insert(QStringLiteral("file"), ds ? ds->fileName() : QString());
    d.insert(QStringLiteral("field"), field);
    fail(ErrorCode::DataSourceError,
         QStringLiteral("%1 has no field '%2'").arg(ds ? ds->fileName() : QString(), field), d);
  }
}

/***************************************************************************/
/* vectors                                                                 */
/***************************************************************************/

QJsonValue vectorValues(Context &ctx, const Target &target) {
  VectorPtr v = as<Vector>(target);
  v->readLock();
  const int n = v->length();
  const QByteArray bytes = encodeDoubles(v->value(), n);
  v->unlock();
  return Objects::attach(ctx, bytes, QStringLiteral("f8"), {qint64(n)});
}

// A matrix's values as [height, width], row 0 at y_min (section 8.1).  kst
// stores them x-major: z[x * ny + y].
QJsonValue matrixValues(Context &ctx, const Target &target) {
  MatrixPtr m = as<Matrix>(target);
  m->readLock();
  const qint64 nx = qMax(0, m->xNumSteps()), ny = qMax(0, m->yNumSteps());
  const qint64 nz = m->sampleCount();
  QVector<double> out(nx * ny);
  for (qint64 j = 0; j < ny; ++j) {
    for (qint64 i = 0; i < nx; ++i) {
      const qint64 k = i * ny + j;
      out[j * nx + i] = k < nz ? m->Z(int(k)) : std::numeric_limits<double>::quiet_NaN();
    }
  }
  m->unlock();
  return Objects::attach(ctx, encodeDoubles(out.constData(), out.size()), QStringLiteral("f8"), {ny, nx});
}

// Data sources whose plugin's options scripts can set (ipc_protocol.md,
// section 13.5).  Each option's setter only collects the value: the type's
// check, run once all props of the call are applied, gives them to the
// plugin together, so a call re-reads the source at most once.
QHash<const DataSource *, QVariantMap> &pendingOptions() {
  static QHash<const DataSource *, QVariantMap> pending;
  return pending;
}

ScriptOptionsDataSourcePluginInterface *optionsPlugin(const QString &sourceType) {
  SharedPtr<DataSourcePluginInterface> plugin = DataSourcePluginManager::pluginProviding(sourceType);
  return qobject_cast<ScriptOptionsDataSourcePluginInterface *>(dynamic_cast<QObject *>(plugin.data()));
}

struct OptionSpec {
  QString name;
  TypeDesc type;
  QString doc;
};

// An option's value as the plugin takes it.
QVariant optionValue(const OptionSpec &o, const Value &v) {
  switch (o.type.kind) {
  case K::Bool: return v.b;
  case K::Int: return v.i;
  case K::Float: return v.d;
  default: return v.s;
  }
}

QJsonValue optionJson(const OptionSpec &o, const QVariant &v) {
  switch (o.type.kind) {
  case K::Bool: return v.toBool();
  case K::Int: return double(v.toLongLong());
  case K::Float: return encodeFloat(v.toDouble());
  default: return v.toString();
  }
}

void addOptionSource(Registry &r, const QString &name, const QString &sourceType, const QString &doc,
                     const QList<OptionSpec> &options) {
  TypeInfo type;
  type.name = name;
  type.inherits = QStringLiteral("data_source");
  type.prefix = QStringLiteral("DS");
  type.doc = doc;
  type.matches = [sourceType](const Target &target) {
    DataSourcePtr ds = as<DataSource>(target);
    return ds && ds->fileType() == sourceType;
  };
  QStringList optionNames;
  for (const OptionSpec &o : options) {
    optionNames << o.name;
  }
  // Opened by this plugin, with the options given in place before the first read.
  type.create = [name, sourceType, optionNames, options](Context &ctx, const QHash<QString, Value> &props) {
    const QString given = props.value(QStringLiteral("file")).s;
    const bool nonFile = DataSourcePluginManager::isNonFileSource(given, sourceType);
    const QString file = nonFile ? given : QFileInfo(given).absoluteFilePath();
    QJsonObject d = paramData(QStringLiteral("file"));
    d.insert(QStringLiteral("file"), file);
    Target target;
    for (DataSourcePtr ds : ctx.store->dataSourceList()) {
      if (ds->fileName() == file) {
        if (ds->fileType() != sourceType) {
          d.insert(QStringLiteral("source_type"), ds->fileType());
          fail(ErrorCode::InvalidParams, QStringLiteral("%1 is open as a %2 source, not as an %3")
                                             .arg(file, ds->fileType(), name), d);
        }
        target.object = ds;
        ctx.createExtra.insert(QStringLiteral("existing"), true);
        return target;   // the options given are set as on object.set
      }
    }
    if (!nonFile && !QFileInfo::exists(file)) {
      fail(ErrorCode::DataSourceError, QStringLiteral("no such file: %1").arg(file), d);
    }
    SharedPtr<DataSourcePluginInterface> plugin = DataSourcePluginManager::pluginProviding(sourceType);
    auto *opts = optionsPlugin(sourceType);
    if (!plugin || !opts) {
      fail(ErrorCode::DataSourceError, QStringLiteral("kst has no %1 plugin").arg(name), d);
    }
    QSettings *cfg = &DataSourcePluginManager::settingsObject();
    if (plugin->understands(cfg, file) <= 0) {
      fail(ErrorCode::DataSourceError, QStringLiteral("the %1 plugin cannot read %2").arg(name, file), d);
    }
    QVariantMap given_options;
    for (const OptionSpec &o : options) {
      if (props.contains(o.name)) {
        given_options.insert(o.name, optionValue(o, props.value(o.name)));
      }
    }
    if (!given_options.isEmpty()) {
      const QString error = opts->setScriptOptions(cfg, file, nullptr, given_options);
      if (!error.isEmpty()) {
        fail(ErrorCode::InvalidParams, error, d);
      }
    }
    QString reason;
    DataSourcePtr ds;
    {
      NamedObject::UnclaimedScope unclaimed;
      ds = DataSourcePluginManager::loadSource(ctx.store, file, sourceType, &reason);
    }
    if (!ds) {
      fail(ErrorCode::DataSourceError, reason.isEmpty() ? QStringLiteral("the %1 plugin cannot read %2").arg(name, file)
                                                        : reason, d);
    }
    ds->enableUpdates();
    target.object = ds;
    return target;
  };
  for (const OptionSpec &o : options) {
    const QString key = o.name;
    PropInfo p = rw(key, o.type, [sourceType, o](const Target &target) -> QJsonValue {
      auto *opts = optionsPlugin(sourceType);
      if (!opts) {
        return QJsonValue(QJsonValue::Null);
      }
      return optionJson(o, opts->scriptOptions(as<DataSource>(target).data()).value(o.name));
    }, [o](Context &, const Target &target, const Value &v) {
      pendingOptions()[as<DataSource>(target).data()].insert(o.name, optionValue(o, v));
    }, QJsonValue(QJsonValue::Undefined), o.doc);
    type.props << p;
  }
  type.validate = [](const Target &target, const QHash<QString, Value> &) {
    if (!target.isNull()) {
      pendingOptions().remove(as<DataSource>(target).data());
    }
  };
  type.check = [name, sourceType](const Target &target) {
    DataSourcePtr ds = as<DataSource>(target);
    const QVariantMap options = pendingOptions().take(ds.data());
    if (options.isEmpty()) {
      return;
    }
    auto *opts = optionsPlugin(sourceType);
    if (!opts) {
      fail(ErrorCode::DataSourceError, QStringLiteral("kst has no %1 plugin").arg(name));
    }
    const QString error = opts->setScriptOptions(&DataSourcePluginManager::settingsObject(), ds->fileName(),
                                                 ds.data(), options);
    if (!error.isEmpty()) {
      fail(ErrorCode::InvalidParams, error);
    }
  };
  r.add(type);
}

void addSourceOptions(Registry &r) {
  const auto line = [](const QString &name, const QString &doc) { return OptionSpec{name, t(K::Int), doc}; };
  addOptionSource(r, QStringLiteral("ascii_source"), QStringLiteral("ASCII file"),
                  QStringLiteral("A data file read by the ASCII plugin, with the options of its configuration "
                                 "dialog. Setting options is the dialog's OK: the file is read again, and kst "
                                 "keeps them for the file (in the session and in kst's settings). Line numbers "
                                 "count from 1."),
                  {
    {QStringLiteral("comment_delimiters"), t(K::String), QStringLiteral("Characters that start a comment.")},
    line(QStringLiteral("data_line"), QStringLiteral("The line the data starts on.")),
    {QStringLiteral("read_field_names"), t(K::Bool), QStringLiteral("Read field names from field_names_line.")},
    line(QStringLiteral("field_names_line"), QStringLiteral("The line holding the field names.")),
    {QStringLiteral("read_units"), t(K::Bool), QStringLiteral("Read units from units_line.")},
    line(QStringLiteral("units_line"), QStringLiteral("The line holding the units.")),
    {QStringLiteral("column_type"), TypeDesc::enumOf({"whitespace", "fixed", "custom"}),
     QStringLiteral("How columns are separated: whitespace, fixed width (column_width) or a delimiter "
                    "(column_delimiter).")},
    {QStringLiteral("column_delimiter"), t(K::String), QStringLiteral("The delimiter, for column_type custom.")},
    {QStringLiteral("column_width"), t(K::Int), QStringLiteral("Characters per column, for column_type fixed.")},
    {QStringLiteral("column_width_is_const"), t(K::Bool), QStringLiteral("Each column has its own constant width.")},
    {QStringLiteral("decimal_separator"), TypeDesc::enumOf({"dot", "comma"}), QString()},
    {QStringLiteral("nan_value"), TypeDesc::enumOf({"zero", "nan", "previous"}),
     QStringLiteral("What an empty value reads as.")},
    {QStringLiteral("index_field"), t(K::String), QStringLiteral("The field used as the X axis (INDEX).")},
    {QStringLiteral("index_interpretation"),
     TypeDesc::enumOf({"none", "ctime", "seconds", "formatted_time", "fixed_rate"}),
     QStringLiteral("How index_field is read as time.")},
    {QStringLiteral("time_format"), t(K::String), QStringLiteral("The time format, for formatted_time.")},
    {QStringLiteral("data_rate"), t(K::Float), QStringLiteral("Samples per second, for fixed_rate.")},
    {QStringLiteral("time_offset"), TypeDesc::enumOf({"date_time", "file_date", "relative"}),
     QStringLiteral("Where time starts, for seconds and fixed_rate.")},
    {QStringLiteral("date_time_offset"), t(K::String),
     QStringLiteral("The start, for time_offset date_time: ISO 8601, UTC.")},
    {QStringLiteral("relative_offset"), t(K::Float), QStringLiteral("Seconds, for time_offset relative.")},
    {QStringLiteral("update_type"), TypeDesc::enumOf({"timer", "file", "none"}),
     QStringLiteral("How kst notices the file growing: on change (file), by timer, or not at all.")},
    {QStringLiteral("limit_file_buffer"), t(K::Bool), QStringLiteral("Limit the read buffer to file_buffer_mb.")},
    {QStringLiteral("file_buffer_mb"), t(K::Int), QStringLiteral("The read buffer's size, MB.")},
    {QStringLiteral("use_threads"), t(K::Bool), QStringLiteral("Parse with several threads.")},
  });
  addOptionSource(r, QStringLiteral("ssdb_source"), QStringLiteral("SST Telemetry Database Reader (SSDB)"),
                  QStringLiteral("A telemetry server read by the ssdb plugin (file ssdb://host:port), with the "
                                 "options of its configuration dialog, kept for the server address."),
                  {
    {QStringLiteral("frame_rate"), t(K::Float),
     QStringLiteral("Frames per second, 0.001 to 1000000 (kept to 1 mHz). Changing it reloads the source.")},
    {QStringLiteral("cache_budget_mb"), t(K::Int),
     QStringLiteral("16 to 1048576 MB. Setting it does not reload the source: it applies at the next reload.")},
  });
}

void addVectors(Registry &r) {
  TypeInfo vector;
  vector.name = QStringLiteral("vector");
  vector.inherits = QStringLiteral("object");
  vector.prefix = QStringLiteral("V");
  vector.abstract = true;
  vector.doc = QStringLiteral("Any vector.");
  vector.matches = [](const Target &target) { return bool(as<Vector>(target)); };
  vector.props << ro(QStringLiteral("length"), t(K::Int),
                     [](const Target &target) { return double(as<Vector>(target)->length()); });
  vector.props << ro(QStringLiteral("min"), t(K::Float),
                     [](const Target &target) { return encodeFloat(as<Vector>(target)->min()); });
  vector.props << ro(QStringLiteral("max"), t(K::Float),
                     [](const Target &target) { return encodeFloat(as<Vector>(target)->max()); });
  vector.props << ro(QStringLiteral("mean"), t(K::Float),
                     [](const Target &target) { return encodeFloat(as<Vector>(target)->mean()); });
  vector.props << bulk(ro(QStringLiteral("values"), TypeDesc::array(1), Getter(),
                          QStringLiteral("All the values, as plotted (after skip or averaging), as float64. "
                                         "NaN marks a missing sample.")),
                       vectorValues);
  r.add(documented(vector));

  // editable_vector --------------------------------------------------------
  TypeInfo ev;
  ev.name = QStringLiteral("editable_vector");
  ev.inherits = QStringLiteral("vector");
  ev.prefix = QStringLiteral("V");
  ev.doc = QStringLiteral("A vector whose values the client sets. Setting values replaces them, length "
                          "included; curves using the vector follow.");
  ev.matches = [](const Target &target) { return bool(as<EditableVector>(target)); };
  ev.props << required(bulk(rw(QStringLiteral("values"), TypeDesc::array(1), Getter(),
    [](Context &, const Target &target, const Value &v) {
      if (v.array.isEmpty()) {
        fail(ErrorCode::InvalidParams, QStringLiteral("'values' must have at least one element"),
             paramData(QStringLiteral("values")));
      }
      if (v.array.size() > INT_MAX) {
        fail(ErrorCode::InvalidParams, QStringLiteral("'values' is too long for a kst vector"),
             paramData(QStringLiteral("values")));
      }
      as<EditableVector>(target)->setValues(v.array.constData(), int(v.array.size()));
    }, QJsonValue(QJsonValue::Undefined),
    QStringLiteral("The values (1-D). Any dtype is converted to float64; the length may change.")),
    vectorValues));
  ev.create = [](Context &ctx, const QHash<QString, Value> &) {
    EditableVectorPtr v = ctx.store->createObject<EditableVector>();
    Target target;
    target.object = v;
    return target;
  };
  r.add(documented(ev));

  // data_vector ------------------------------------------------------------
  struct Frames {
    DataSourcePtr ds;
    QString field;
    double f0, n;
    bool countFromEnd, readToEnd;
    int skip;
    bool doSkip, doAve;
  };
  auto frames = [](DataVectorPtr v) {
    return Frames{v->dataSource(), v->field(), v->reqStartFrame(), v->reqNumFrames(),
                  v->reqCountFromEnd(), v->reqReadToEnd(), v->skip(), v->doSkip(), v->doAve()};
  };
  auto apply = [](DataVectorPtr v, const Frames &f) {
    v->change(f.ds, f.field, f.f0, f.countFromEnd, f.n, f.readToEnd, f.skip, f.doSkip, f.doAve);
  };

  TypeInfo dv;
  dv.name = QStringLiteral("data_vector");
  dv.inherits = QStringLiteral("vector");
  dv.prefix = QStringLiteral("V");
  dv.doc = QStringLiteral("A vector read from a field of a data source.");
  dv.matches = [](const Target &target) { return bool(as<DataVector>(target)); };
  dv.props << required(rw(QStringLiteral("data_source"), TypeDesc::handle(QStringLiteral("data_source")),
    [](const Target &target) { return handleOf(as<DataVector>(target)->dataSource()); },
    [=](Context &, const Target &target, const Value &v) {
      DataVectorPtr dvp = as<DataVector>(target);
      Frames f = frames(dvp);
      f.ds = as<DataSource>(v.target);
      apply(dvp, f);
    }));
  dv.props << required(rw(QStringLiteral("field"), t(K::String),
    [](const Target &target) { return as<DataVector>(target)->field(); },
    [=](Context &, const Target &target, const Value &v) {
      DataVectorPtr dvp = as<DataVector>(target);
      Frames f = frames(dvp);
      f.field = v.s;
      apply(dvp, f);
    }));
  dv.props << rw(QStringLiteral("start"), t(K::Int),
    [](const Target &target) { return double(as<DataVector>(target)->reqStartFrame()); },
    [=](Context &, const Target &target, const Value &v) {
      requireAtLeast(v, 0, QStringLiteral("start"));
      DataVectorPtr dvp = as<DataVector>(target);
      Frames f = frames(dvp);
      f.f0 = double(v.i);
      apply(dvp, f);
    }, 0, QStringLiteral("First frame. Ignored if count_from_end."));
  dv.props << rw(QStringLiteral("num_frames"), t(K::Int),
    [](const Target &target) {
      DataVectorPtr dvp = as<DataVector>(target);
      return dvp->reqReadToEnd() ? -1.0 : double(dvp->reqNumFrames());
    },
    [=](Context &, const Target &target, const Value &v) {
      if (v.i != -1) {
        requireAtLeast(v, 1, QStringLiteral("num_frames"));
      }
      DataVectorPtr dvp = as<DataVector>(target);
      Frames f = frames(dvp);
      f.readToEnd = (v.i == -1);
      if (v.i != -1) {
        f.n = double(v.i);
      }
      apply(dvp, f);
    }, -1, QStringLiteral("Number of frames; -1 reads to the end."));
  dv.props << rw(QStringLiteral("count_from_end"), t(K::Bool),
    [](const Target &target) { return as<DataVector>(target)->reqCountFromEnd(); },
    [=](Context &, const Target &target, const Value &v) {
      DataVectorPtr dvp = as<DataVector>(target);
      Frames f = frames(dvp);
      f.countFromEnd = v.b;
      apply(dvp, f);
    }, false, QStringLiteral("Read the last num_frames frames (num_frames must not be -1)."));
  dv.props << rw(QStringLiteral("skip"), t(K::Int),
    [](const Target &target) {
      DataVectorPtr dvp = as<DataVector>(target);
      return dvp->doSkip() ? double(dvp->skip()) : 0.0;
    },
    [=](Context &, const Target &target, const Value &v) {
      requireAtLeast(v, 0, QStringLiteral("skip"));
      DataVectorPtr dvp = as<DataVector>(target);
      Frames f = frames(dvp);
      f.doSkip = v.i > 0;
      f.skip = v.i > 0 ? int(v.i) : 1;
      apply(dvp, f);
    }, 0, QStringLiteral("Read one frame in every skip; 0 reads every frame."));
  dv.props << rw(QStringLiteral("skip_average"), t(K::Bool),
    [](const Target &target) { return as<DataVector>(target)->doAve(); },
    [=](Context &, const Target &target, const Value &v) {
      DataVectorPtr dvp = as<DataVector>(target);
      Frames f = frames(dvp);
      f.doAve = v.b;
      apply(dvp, f);
    }, false, QStringLiteral("With skip, average the skipped frames instead of dropping them."));
  dv.props << ro(QStringLiteral("samples_per_frame"), t(K::Int),
                 [](const Target &target) { return as<DataVector>(target)->samplesPerFrame(); });
  dv.props << ro(QStringLiteral("frame_start"), t(K::Int),
                 [](const Target &target) { return double(qint64(as<DataVector>(target)->startFrame())); },
                 QStringLiteral("First frame of the data source the vector holds now (after the last update)."));
  dv.props << ro(QStringLiteral("frame_end"), t(K::Int),
                 [](const Target &target) {
                   DataVectorPtr v = as<DataVector>(target);
                   return double(qint64(v->startFrame()) + qint64(v->numFrames()));
                 },
                 QStringLiteral("One past the last frame the vector holds now."));

  MethodInfo read;
  read.name = QStringLiteral("read");
  read.doc = QStringLiteral("The vector's samples for frames from_frame <= f < to_frame: what a client has not "
                            "read yet, if it passes the to_frame it got last time as from_frame. Returns "
                            "{from_frame, to_frame, values}; from_frame is moved up to frame_start if that "
                            "data is no longer in the vector.");
  read.writes = false;
  ArgInfo fromFrame;
  fromFrame.name = QStringLiteral("from_frame");
  fromFrame.type = t(K::Int);
  fromFrame.doc = QStringLiteral("First frame wanted (default: frame_start).");
  read.args << fromFrame;
  ArgInfo toFrame;
  toFrame.name = QStringLiteral("to_frame");
  toFrame.type = t(K::Int);
  toFrame.doc = QStringLiteral("One past the last frame wanted (default: frame_end).");
  read.args << toFrame;
  read.returns = t(K::Object);
  read.call = [](Context &ctx, const Target &target, const QHash<QString, Value> &args) -> QJsonValue {
    DataVectorPtr v = as<DataVector>(target);
    v->readLock();
    const qint64 f0 = qint64(v->startFrame());
    const qint64 nf = qint64(v->numFrames());
    const qint64 n = v->length();
    qint64 from = args.contains(QStringLiteral("from_frame")) ? args.value(QStringLiteral("from_frame")).i : f0;
    qint64 to = args.contains(QStringLiteral("to_frame")) ? args.value(QStringLiteral("to_frame")).i : f0 + nf;
    from = qBound(f0, from, f0 + nf);
    to = qBound(from, to, f0 + nf);
    // Samples per frame held: samples_per_frame, or 1/skip when skipping.
    auto sample = [&](qint64 f) { return nf > 0 ? qBound<qint64>(0, qint64(std::llround(double(f - f0) * n / nf)), n) : 0; };
    const qint64 i0 = sample(from), i1 = sample(to);
    const QByteArray bytes = encodeDoubles(v->value() + i0, int(i1 - i0));
    v->unlock();
    QJsonObject r;
    r.insert(QStringLiteral("from_frame"), double(from));
    r.insert(QStringLiteral("to_frame"), double(to));
    r.insert(QStringLiteral("values"), Objects::attach(ctx, bytes, QStringLiteral("f8"), {i1 - i0}));
    return r;
  };
  dv.methods << read;
  dv.create = [=](Context &ctx, const QHash<QString, Value> &props) {
    DataVectorPtr dvp = ctx.store->createObject<DataVector>();
    dvp->writeLock();
    dvp->change(as<DataSource>(props.value(QStringLiteral("data_source")).target),
                props.value(QStringLiteral("field")).s, 0, false, 1, true, 1, false, false);
    dvp->registerChange();
    dvp->unlock();
    Target target;
    target.object = dvp;
    return target;
  };
  dv.check = [](const Target &target) {
    DataVectorPtr dvp = as<DataVector>(target);
    DataSourcePtr ds = dvp->dataSource();
    checkField(ds, dvp->field(), ds && ds->vector().isValid(dvp->field()));
    if (dvp->reqCountFromEnd() && dvp->reqReadToEnd()) {
      fail(ErrorCode::InvalidParams, QStringLiteral("count_from_end needs num_frames (not -1)"),
           paramData(QStringLiteral("count_from_end")));
    }
  };
  r.add(documented(dv));

  // generated_vector -------------------------------------------------------
  TypeInfo gv;
  gv.name = QStringLiteral("generated_vector");
  gv.inherits = QStringLiteral("vector");
  gv.prefix = QStringLiteral("V");
  gv.doc = QStringLiteral("Evenly spaced values from 'from' to 'to'.");
  gv.matches = [](const Target &target) { return bool(as<GeneratedVector>(target)); };
  struct Gen { double x0, x1; int n; };
  auto gen = [](GeneratedVectorPtr v) {
    const int n = v->length();
    return Gen{n > 0 ? v->value(0) : 0.0, n > 0 ? v->value(n - 1) : 1.0, n};
  };
  gv.props << rw(QStringLiteral("from"), t(K::Float),
    [](const Target &target) {
      GeneratedVectorPtr v = as<GeneratedVector>(target);
      return encodeFloat(v->length() > 0 ? v->value(0) : 0.0);
    },
    [=](Context &, const Target &target, const Value &v) {
      GeneratedVectorPtr g = as<GeneratedVector>(target);
      Gen cur = gen(g);
      g->changeRange(v.d, cur.x1, cur.n);
    }, 0.0);
  gv.props << rw(QStringLiteral("to"), t(K::Float),
    [](const Target &target) {
      GeneratedVectorPtr v = as<GeneratedVector>(target);
      return encodeFloat(v->length() > 0 ? v->value(v->length() - 1) : 1.0);
    },
    [=](Context &, const Target &target, const Value &v) {
      GeneratedVectorPtr g = as<GeneratedVector>(target);
      Gen cur = gen(g);
      g->changeRange(cur.x0, v.d, cur.n);
    }, 1.0);
  gv.props << rw(QStringLiteral("num_samples"), t(K::Int),
    [](const Target &target) { return double(as<GeneratedVector>(target)->length()); },
    [=](Context &, const Target &target, const Value &v) {
      requireAtLeast(v, 2, QStringLiteral("num_samples"));
      GeneratedVectorPtr g = as<GeneratedVector>(target);
      Gen cur = gen(g);
      g->changeRange(cur.x0, cur.x1, int(v.i));
    }, 100);
  gv.create = [](Context &ctx, const QHash<QString, Value> &) {
    GeneratedVectorPtr g = ctx.store->createObject<GeneratedVector>();
    g->writeLock();
    g->changeRange(0.0, 1.0, 100);
    g->registerChange();
    g->unlock();
    Target target;
    target.object = g;
    return target;
  };
  r.add(documented(gv));
}

/***************************************************************************/
/* scalars and strings                                                     */
/***************************************************************************/

void addScalarsAndStrings(Registry &r) {
  TypeInfo scalar;
  scalar.name = QStringLiteral("scalar");
  scalar.inherits = QStringLiteral("object");
  scalar.prefix = QStringLiteral("X");
  scalar.doc = QStringLiteral("A scalar. Created ones are editable; others (data object outputs, "
                              "vector statistics, data source scalars) are read-only.");
  scalar.matches = [](const Target &target) { return bool(as<Scalar>(target)); };
  scalar.props << rw(QStringLiteral("value"), t(K::Float),
    [](const Target &target) { return encodeFloat(as<Scalar>(target)->value()); },
    [](Context &, const Target &target, const Value &v) {
      ScalarPtr s = as<Scalar>(target);
      if (!s->editable()) {
        fail(ErrorCode::OperationFailed, QStringLiteral("%1 is computed by kst and cannot be set")
                                           .arg(s->shortName()));
      }
      s->setValue(v.d);
    }, 0.0);
  scalar.props << ro(QStringLiteral("editable"), t(K::Bool),
                     [](const Target &target) { return as<Scalar>(target)->editable(); });
  scalar.create = [](Context &ctx, const QHash<QString, Value> &) {
    ScalarPtr s = ctx.store->createObject<Scalar>();
    s->setOrphan(true);
    s->setEditable(true);
    Target target;
    target.object = s;
    return target;
  };
  r.add(documented(scalar));

  TypeInfo ds;
  ds.name = QStringLiteral("data_scalar");
  ds.inherits = QStringLiteral("scalar");
  ds.prefix = QStringLiteral("X");
  ds.doc = QStringLiteral("A scalar field of a data source.");
  ds.matches = [](const Target &target) { return bool(as<DataScalar>(target)); };
  ds.props << required(rw(QStringLiteral("data_source"), TypeDesc::handle(QStringLiteral("data_source")),
    [](const Target &target) { return handleOf(as<DataScalar>(target)->dataSource()); },
    [](Context &, const Target &target, const Value &v) {
      DataScalarPtr s = as<DataScalar>(target);
      s->change(as<DataSource>(v.target), s->field());
    }));
  ds.props << required(rw(QStringLiteral("field"), t(K::String),
    [](const Target &target) { return as<DataScalar>(target)->field(); },
    [](Context &, const Target &target, const Value &v) {
      DataScalarPtr s = as<DataScalar>(target);
      s->change(s->dataSource(), v.s);
    }));
  ds.create = [](Context &ctx, const QHash<QString, Value> &props) {
    DataScalarPtr s = ctx.store->createObject<DataScalar>();
    s->writeLock();
    s->change(as<DataSource>(props.value(QStringLiteral("data_source")).target),
              props.value(QStringLiteral("field")).s);
    s->unlock();
    Target target;
    target.object = s;
    return target;
  };
  ds.check = [](const Target &target) {
    DataScalarPtr s = as<DataScalar>(target);
    DataSourcePtr src = s->dataSource();
    checkField(src, s->field(), src && src->scalar().isValid(s->field()));
  };
  r.add(documented(ds));

  TypeInfo vs;
  vs.name = QStringLiteral("vector_scalar");
  vs.inherits = QStringLiteral("scalar");
  vs.prefix = QStringLiteral("X");
  vs.doc = QStringLiteral("One frame of a vector field of a data source.");
  vs.matches = [](const Target &target) { return bool(as<VScalar>(target)); };
  vs.props << required(rw(QStringLiteral("data_source"), TypeDesc::handle(QStringLiteral("data_source")),
    [](const Target &target) { return handleOf(as<VScalar>(target)->dataSource()); },
    [](Context &, const Target &target, const Value &v) {
      VScalarPtr s = as<VScalar>(target);
      s->change(as<DataSource>(v.target), s->field(), s->F0());
    }));
  vs.props << required(rw(QStringLiteral("field"), t(K::String),
    [](const Target &target) { return as<VScalar>(target)->field(); },
    [](Context &, const Target &target, const Value &v) {
      VScalarPtr s = as<VScalar>(target);
      s->change(s->dataSource(), v.s, s->F0());
    }));
  vs.props << rw(QStringLiteral("frame"), t(K::Int),
    [](const Target &target) { return double(as<VScalar>(target)->F0()); },
    [](Context &, const Target &target, const Value &v) {
      requireAtLeast(v, -1, QStringLiteral("frame"));
      VScalarPtr s = as<VScalar>(target);
      s->change(s->dataSource(), s->field(), v.i);
    }, -1, QStringLiteral("The frame; -1 is the last."));
  vs.create = [](Context &ctx, const QHash<QString, Value> &props) {
    VScalarPtr s = ctx.store->createObject<VScalar>();
    s->writeLock();
    s->change(as<DataSource>(props.value(QStringLiteral("data_source")).target),
              props.value(QStringLiteral("field")).s, -1);
    s->unlock();
    Target target;
    target.object = s;
    return target;
  };
  vs.check = [](const Target &target) {
    VScalarPtr s = as<VScalar>(target);
    DataSourcePtr src = s->dataSource();
    checkField(src, s->field(), src && src->vector().isValid(s->field()));
  };
  r.add(documented(vs));

  TypeInfo string;
  string.name = QStringLiteral("string");
  string.inherits = QStringLiteral("object");
  string.prefix = QStringLiteral("T");
  string.doc = QStringLiteral("A string. Created ones are editable; others are read-only.");
  string.matches = [](const Target &target) { return bool(as<String>(target)); };
  string.props << rw(QStringLiteral("value"), t(K::String),
    [](const Target &target) { return as<String>(target)->value(); },
    [](Context &, const Target &target, const Value &v) {
      StringPtr s = as<String>(target);
      if (!s->editable()) {
        fail(ErrorCode::OperationFailed, QStringLiteral("%1 is computed by kst and cannot be set")
                                           .arg(s->shortName()));
      }
      s->setValue(v.s);
    }, QString());
  string.props << ro(QStringLiteral("editable"), t(K::Bool),
                     [](const Target &target) { return as<String>(target)->editable(); });
  string.create = [](Context &ctx, const QHash<QString, Value> &) {
    StringPtr s = ctx.store->createObject<String>();
    s->setOrphan(true);
    s->setEditable(true);
    Target target;
    target.object = s;
    return target;
  };
  r.add(documented(string));

  TypeInfo dstr;
  dstr.name = QStringLiteral("data_string");
  dstr.inherits = QStringLiteral("string");
  dstr.prefix = QStringLiteral("T");
  dstr.doc = QStringLiteral("A string field of a data source.");
  dstr.matches = [](const Target &target) { return bool(as<DataString>(target)); };
  dstr.props << required(rw(QStringLiteral("data_source"), TypeDesc::handle(QStringLiteral("data_source")),
    [](const Target &target) { return handleOf(as<DataString>(target)->dataSource()); },
    [](Context &, const Target &target, const Value &v) {
      DataStringPtr s = as<DataString>(target);
      s->change(as<DataSource>(v.target), s->field(), 0);
    }));
  dstr.props << required(rw(QStringLiteral("field"), t(K::String),
    [](const Target &target) { return as<DataString>(target)->field(); },
    [](Context &, const Target &target, const Value &v) {
      DataStringPtr s = as<DataString>(target);
      s->change(s->dataSource(), v.s, 0);
    }));
  dstr.create = [](Context &ctx, const QHash<QString, Value> &props) {
    DataStringPtr s = ctx.store->createObject<DataString>();
    s->writeLock();
    s->change(as<DataSource>(props.value(QStringLiteral("data_source")).target),
              props.value(QStringLiteral("field")).s, 0);
    s->unlock();
    Target target;
    target.object = s;
    return target;
  };
  dstr.check = [](const Target &target) {
    DataStringPtr s = as<DataString>(target);
    DataSourcePtr src = s->dataSource();
    checkField(src, s->field(), src && src->string().isValid(s->field()));
  };
  r.add(documented(dstr));
}

/***************************************************************************/
/* matrices                                                                */
/***************************************************************************/

void addMatrices(Registry &r) {
  TypeInfo matrix;
  matrix.name = QStringLiteral("matrix");
  matrix.inherits = QStringLiteral("object");
  matrix.prefix = QStringLiteral("M");
  matrix.abstract = true;
  matrix.doc = QStringLiteral("Any matrix.");
  matrix.matches = [](const Target &target) { return bool(as<Matrix>(target)); };
  matrix.props << ro(QStringLiteral("width"), t(K::Int),
                     [](const Target &target) { return as<Matrix>(target)->xNumSteps(); });
  matrix.props << ro(QStringLiteral("height"), t(K::Int),
                     [](const Target &target) { return as<Matrix>(target)->yNumSteps(); });
  matrix.props << ro(QStringLiteral("min"), t(K::Float),
                     [](const Target &target) { return encodeFloat(as<Matrix>(target)->minValue()); });
  matrix.props << ro(QStringLiteral("max"), t(K::Float),
                     [](const Target &target) { return encodeFloat(as<Matrix>(target)->maxValue()); });
  matrix.props << ro(QStringLiteral("x_min"), t(K::Float),
                     [](const Target &target) { return encodeFloat(as<Matrix>(target)->minX()); });
  matrix.props << ro(QStringLiteral("y_min"), t(K::Float),
                     [](const Target &target) { return encodeFloat(as<Matrix>(target)->minY()); });
  matrix.props << ro(QStringLiteral("x_step"), t(K::Float),
                     [](const Target &target) { return encodeFloat(as<Matrix>(target)->xStepSize()); });
  matrix.props << ro(QStringLiteral("y_step"), t(K::Float),
                     [](const Target &target) { return encodeFloat(as<Matrix>(target)->yStepSize()); });
  matrix.props << bulk(ro(QStringLiteral("values"), TypeDesc::array(2), Getter(),
                          QStringLiteral("All the values as float64, shape [height, width]: values[j][i] is at "
                                         "x index i, y index j; row 0 is at y_min (the bottom).")),
                       matrixValues);
  r.add(documented(matrix));

  // editable_matrix --------------------------------------------------------
  TypeInfo em;
  em.name = QStringLiteral("editable_matrix");
  em.inherits = QStringLiteral("matrix");
  em.prefix = QStringLiteral("M");
  em.doc = QStringLiteral("A matrix whose values the client sets. Setting values replaces them, size "
                          "included; images using the matrix follow.");
  em.matches = [](const Target &target) { return bool(as<EditableMatrix>(target)); };
  em.props << required(bulk(rw(QStringLiteral("values"), TypeDesc::array(2), Getter(),
    [](Context &, const Target &target, const Value &v) {
      const qint64 ny = v.shape.value(0), nx = v.shape.value(1);
      if (nx < 1 || ny < 1) {
        fail(ErrorCode::InvalidParams, QStringLiteral("'values' must have at least one row and one column"),
             paramData(QStringLiteral("values")));
      }
      if (nx * ny > INT_MAX) {
        fail(ErrorCode::InvalidParams, QStringLiteral("'values' is too large for a kst matrix"),
             paramData(QStringLiteral("values")));
      }
      QVector<double> z(nx * ny);
      for (qint64 j = 0; j < ny; ++j) {
        for (qint64 i = 0; i < nx; ++i) {
          z[i * ny + j] = v.array.at(j * nx + i);
        }
      }
      as<EditableMatrix>(target)->setValues(z.constData(), int(nx), int(ny));
    }, QJsonValue(QJsonValue::Undefined),
    QStringLiteral("The values (2-D, [height, width]; row 0 at y_min). Any dtype is converted to float64; "
                   "the size may change.")),
    matrixValues));
  auto geometry = [](const QString &name, int which, double def, const QString &doc) {
    return rw(name, t(K::Float),
      [which](const Target &target) {
        MatrixPtr m = as<Matrix>(target);
        const double g[] = {m->minX(), m->minY(), m->xStepSize(), m->yStepSize()};
        return encodeFloat(g[which]);
      },
      [which, name](Context &, const Target &target, const Value &v) {
        MatrixPtr m = as<Matrix>(target);
        double g[] = {m->minX(), m->minY(), m->xStepSize(), m->yStepSize()};
        if (!std::isfinite(v.d) || (which >= 2 && !(v.d > 0))) {
          fail(ErrorCode::InvalidParams,
               which >= 2 ? QStringLiteral("'%1' must be a finite number > 0").arg(name)
                          : QStringLiteral("'%1' must be a finite number").arg(name),
               paramData(name));
        }
        g[which] = v.d;
        m->change(uint(m->xNumSteps()), uint(m->yNumSteps()), g[0], g[1], g[2], g[3]);
      }, def, doc);
  };
  em.props << geometry(QStringLiteral("x_min"), 0, 0.0, QStringLiteral("x of the left edge of column 0."));
  em.props << geometry(QStringLiteral("y_min"), 1, 0.0, QStringLiteral("y of the bottom edge of row 0."));
  em.props << geometry(QStringLiteral("x_step"), 2, 1.0, QStringLiteral("Width of a pixel in x."));
  em.props << geometry(QStringLiteral("y_step"), 3, 1.0, QStringLiteral("Height of a pixel in y."));
  em.create = [](Context &ctx, const QHash<QString, Value> &) {
    EditableMatrixPtr m = ctx.store->createObject<EditableMatrix>();
    Target target;
    target.object = m;
    return target;
  };
  r.add(documented(em));

  struct Params {
    DataSourcePtr ds;
    QString field;
    int xs, ys, xn, yn;
    bool doAve, doSkip;
    int skip;
    qint64 frame;
  };
  auto params = [](DataMatrixPtr m) {
    return Params{m->dataSource(), m->field(),
                  m->xCountFromEnd() ? -1 : m->reqXStart(), m->yCountFromEnd() ? -1 : m->reqYStart(),
                  m->xReadToEnd() ? -1 : m->reqXNumSteps(), m->yReadToEnd() ? -1 : m->reqYNumSteps(),
                  m->doAverage(), m->doSkip(), m->skip(), m->frame()};
  };
  auto apply = [](DataMatrixPtr m, const Params &p) {
    m->change(p.ds, p.field, p.xs, p.ys, p.xn, p.yn, p.doAve, p.doSkip, p.skip, p.frame,
              false, 0.0, 0.0, 1.0, 1.0);
  };
  using Field = std::function<void(Params &, const Value &)>;
  auto setter = [=](Field f) {
    return [=](Context &, const Target &target, const Value &v) {
      DataMatrixPtr m = as<DataMatrix>(target);
      Params p = params(m);
      f(p, v);
      apply(m, p);
    };
  };

  TypeInfo dm;
  dm.name = QStringLiteral("data_matrix");
  dm.inherits = QStringLiteral("matrix");
  dm.prefix = QStringLiteral("M");
  dm.doc = QStringLiteral("A matrix read from a matrix field of a data source.");
  dm.matches = [](const Target &target) { return bool(as<DataMatrix>(target)); };
  dm.props << required(rw(QStringLiteral("data_source"), TypeDesc::handle(QStringLiteral("data_source")),
    [](const Target &target) { return handleOf(as<DataMatrix>(target)->dataSource()); },
    setter([](Params &p, const Value &v) { p.ds = as<DataSource>(v.target); })));
  dm.props << required(rw(QStringLiteral("field"), t(K::String),
    [](const Target &target) { return as<DataMatrix>(target)->field(); },
    setter([](Params &p, const Value &v) { p.field = v.s; })));
  dm.props << rw(QStringLiteral("x_start"), t(K::Int),
    [=](const Target &target) { return double(params(as<DataMatrix>(target)).xs); },
    setter([](Params &p, const Value &v) { requireAtLeast(v, -1, QStringLiteral("x_start")); p.xs = int(v.i); }),
    0, QStringLiteral("First column; -1 counts from the end."));
  dm.props << rw(QStringLiteral("y_start"), t(K::Int),
    [=](const Target &target) { return double(params(as<DataMatrix>(target)).ys); },
    setter([](Params &p, const Value &v) { requireAtLeast(v, -1, QStringLiteral("y_start")); p.ys = int(v.i); }),
    0, QStringLiteral("First row; -1 counts from the end."));
  dm.props << rw(QStringLiteral("x_count"), t(K::Int),
    [=](const Target &target) { return double(params(as<DataMatrix>(target)).xn); },
    setter([](Params &p, const Value &v) { requireAtLeast(v, -1, QStringLiteral("x_count")); p.xn = int(v.i); }),
    -1, QStringLiteral("Columns; -1 reads to the end."));
  dm.props << rw(QStringLiteral("y_count"), t(K::Int),
    [=](const Target &target) { return double(params(as<DataMatrix>(target)).yn); },
    setter([](Params &p, const Value &v) { requireAtLeast(v, -1, QStringLiteral("y_count")); p.yn = int(v.i); }),
    -1, QStringLiteral("Rows; -1 reads to the end."));
  dm.props << rw(QStringLiteral("skip"), t(K::Int),
    [](const Target &target) {
      DataMatrixPtr m = as<DataMatrix>(target);
      return m->doSkip() ? double(m->skip()) : 0.0;
    },
    setter([](Params &p, const Value &v) {
      requireAtLeast(v, 0, QStringLiteral("skip"));
      p.doSkip = v.i > 0;
      p.skip = v.i > 0 ? int(v.i) : 1;
    }), 0, QStringLiteral("Read one element in every skip; 0 reads every element."));
  dm.props << rw(QStringLiteral("skip_average"), t(K::Bool),
    [](const Target &target) { return as<DataMatrix>(target)->doAverage(); },
    setter([](Params &p, const Value &v) { p.doAve = v.b; }), false);
  dm.props << rw(QStringLiteral("frame"), t(K::Int),
    [](const Target &target) { return double(as<DataMatrix>(target)->frame()); },
    setter([](Params &p, const Value &v) { requireAtLeast(v, -1, QStringLiteral("frame")); p.frame = v.i; }),
    -1, QStringLiteral("For image streams: the frame; -1 is the last."));
  dm.create = [=](Context &ctx, const QHash<QString, Value> &props) {
    DataMatrixPtr m = ctx.store->createObject<DataMatrix>();
    m->writeLock();
    apply(m, Params{as<DataSource>(props.value(QStringLiteral("data_source")).target),
                    props.value(QStringLiteral("field")).s, 0, 0, -1, -1, false, false, 1, -1});
    m->registerChange();
    m->unlock();
    Target target;
    target.object = m;
    return target;
  };
  dm.check = [](const Target &target) {
    DataMatrixPtr m = as<DataMatrix>(target);
    DataSourcePtr src = m->dataSource();
    checkField(src, m->field(), src && src->matrix().isValid(m->field()));
  };
  r.add(documented(dm));
}

/***************************************************************************/
/* data objects                                                            */
/***************************************************************************/

PropInfo output(const QString &name, std::function<VectorPtr(const Target &)> get) {
  return ro(name, TypeDesc::handle(QStringLiteral("vector")),
            [=](const Target &target) { return handleOf(get(target)); });
}

void addDataObjects(Registry &r) {
  TypeInfo dobj;
  dobj.name = QStringLiteral("data_object");
  dobj.inherits = QStringLiteral("object");
  dobj.abstract = true;
  dobj.doc = QStringLiteral("Anything that computes outputs from inputs.");
  dobj.matches = [](const Target &target) { return bool(as<DataObject>(target)); };
  dobj.props << ro(QStringLiteral("outputs"), t(K::Object), [](const Target &target) {
    DataObjectPtr d = as<DataObject>(target);
    QJsonObject o;
    for (auto it = d->outputVectors().constBegin(); it != d->outputVectors().constEnd(); ++it) {
      o.insert(it.key(), handleOf(it.value()));
    }
    for (auto it = d->outputScalars().constBegin(); it != d->outputScalars().constEnd(); ++it) {
      o.insert(it.key(), handleOf(it.value()));
    }
    for (auto it = d->outputStrings().constBegin(); it != d->outputStrings().constEnd(); ++it) {
      o.insert(it.key(), handleOf(it.value()));
    }
    for (auto it = d->outputMatrices().constBegin(); it != d->outputMatrices().constEnd(); ++it) {
      o.insert(it.key(), handleOf(it.value()));
    }
    return o;
  }, QStringLiteral("Output name -> handle."));
  r.add(documented(dobj));

  // equation ---------------------------------------------------------------
  TypeInfo eq;
  eq.name = QStringLiteral("equation");
  eq.inherits = QStringLiteral("data_object");
  eq.prefix = QStringLiteral("E");
  eq.doc = QStringLiteral("y = f(x), evaluated at each sample of x. Vectors and scalars are "
                          "referred to by name in brackets, e.g. \"sin([V1]) * [X2]\".");
  eq.matches = [](const Target &target) { return bool(as<Equation>(target)); };
  eq.props << required(rw(QStringLiteral("equation"), t(K::String),
    [](const Target &target) { return as<Equation>(target)->equation(); },
    [](Context &, const Target &target, const Value &v) { as<Equation>(target)->setEquation(v.s); }));
  eq.props << required(rw(QStringLiteral("x"), TypeDesc::handle(QStringLiteral("vector")),
    [](const Target &target) { return handleOf(as<Equation>(target)->inputVectors().value(QStringLiteral("X"))); },
    [](Context &, const Target &target, const Value &v) {
      EquationPtr e = as<Equation>(target);
      e->setExistingXVector(as<Vector>(v.target), e->doInterp());
    }));
  eq.props << rw(QStringLiteral("interpolate"), t(K::Bool),
    [](const Target &target) { return as<Equation>(target)->doInterp(); },
    [](Context &, const Target &target, const Value &v) {
      as<Equation>(target)->setDoInterp(v.b);
    }, true, QStringLiteral("Interpolate vectors of other lengths to x's length."));
  eq.props << output(QStringLiteral("x_out"), [](const Target &target) { return as<Equation>(target)->vX(); });
  eq.props << output(QStringLiteral("y_out"), [](const Target &target) { return as<Equation>(target)->vY(); });
  eq.create = [](Context &ctx, const QHash<QString, Value> &) {
    EquationPtr e = ctx.store->createObject<Equation>();
    Target target;
    target.object = e;
    return target;
  };
  eq.check = [](const Target &target) {
    EquationPtr e = as<Equation>(target);
    if (!e->isValid()) {
      QJsonObject d = paramData(QStringLiteral("equation"));
      d.insert(QStringLiteral("detail"), e->equation());
      fail(ErrorCode::OperationFailed, QStringLiteral("equation does not parse: %1").arg(e->equation()), d);
    }
  };
  r.add(documented(eq));

  // event_monitor (section 10.6) -------------------------------------------
  const QStringList levels{QStringLiteral("notice"), QStringLiteral("warning"), QStringLiteral("error")};
  auto levelOf = [](Debug::LogLevel l) {
    return l == Debug::Error ? 2 : (l == Debug::Warning ? 1 : 0);
  };
  TypeInfo em;
  em.name = QStringLiteral("event_monitor");
  em.inherits = QStringLiteral("data_object");
  em.prefix = QStringLiteral("A");
  em.doc = QStringLiteral("Evaluates an expression at every new sample and logs the samples where it is true "
                          "(non-zero), at full data rate. A client polls matches to learn how many were found.");
  em.matches = [](const Target &target) { return bool(as<EventMonitorEntry>(target)); };
  em.props << required(rw(QStringLiteral("expression"), t(K::String),
    [](const Target &target) { return as<EventMonitorEntry>(target)->kstEvent(); },
    [](Context &, const Target &target, const Value &v) {
      EventMonitorEntryPtr e = as<EventMonitorEntry>(target);
      e->setEvent(v.s);
      e->reparse();
    }, QJsonValue(QJsonValue::Undefined),
    QStringLiteral("An equation in kst's syntax, true where non-zero, e.g. \"[TEMP_BATT] > 45\".")));
  em.props << rw(QStringLiteral("description"), t(K::String),
    [](const Target &target) { return as<EventMonitorEntry>(target)->description(); },
    [](Context &, const Target &target, const Value &v) { as<EventMonitorEntry>(target)->setDescription(v.s); },
    QString(), QStringLiteral("Text of the log message (the expression if empty)."));
  em.props << rw(QStringLiteral("level"), TypeDesc::enumOf(levels),
    [=](const Target &target) { return levels.value(levelOf(as<EventMonitorEntry>(target)->level())); },
    [=](Context &, const Target &target, const Value &v) {
      const Debug::LogLevel l[] = {Debug::Notice, Debug::Warning, Debug::Error};
      as<EventMonitorEntry>(target)->setLevel(l[qBound(0, int(levels.indexOf(v.s)), 2)]);
    }, QStringLiteral("warning"), QStringLiteral("Log level of its messages."));
  em.props << rw(QStringLiteral("log"), t(K::Bool),
    [](const Target &target) { return as<EventMonitorEntry>(target)->logDebug(); },
    [](Context &, const Target &target, const Value &v) { as<EventMonitorEntry>(target)->setLogDebug(v.b); },
    true, QStringLiteral("Write a message to kst's log when it finds matches."));
  em.props << ro(QStringLiteral("matches"), t(K::Int),
    [](const Target &target) { return double(as<EventMonitorEntry>(target)->matchCount()); },
    QStringLiteral("Matching samples found since it was created. Only grows: compare with the value read last "
                   "time to know how many are new."));
  em.props << ro(QStringLiteral("last_match"), t(K::Int),
    [](const Target &target) { return double(as<EventMonitorEntry>(target)->lastMatch()); },
    QStringLiteral("Sample index of the latest match; -1 if none."));
  em.props << output(QStringLiteral("index"), [](const Target &target) {
    return as<EventMonitorEntry>(target)->outputVectors().value(QStringLiteral("X"));
  });
  em.props << output(QStringLiteral("triggered"), [](const Target &target) {
    return as<EventMonitorEntry>(target)->outputVectors().value(QStringLiteral("Y"));
  });
  em.create = [](Context &ctx, const QHash<QString, Value> &) {
    EventMonitorEntryPtr e = ctx.store->createObject<EventMonitorEntry>();
    Target target;
    target.object = e;
    return target;
  };
  em.check = [](const Target &target) {
    EventMonitorEntryPtr e = as<EventMonitorEntry>(target);
    if (!e->isValid()) {
      QJsonObject d = paramData(QStringLiteral("expression"));
      d.insert(QStringLiteral("detail"), e->kstEvent());
      fail(ErrorCode::OperationFailed, QStringLiteral("expression does not parse: %1").arg(e->kstEvent()), d);
    }
  };
  r.add(documented(em));

  // histogram --------------------------------------------------------------
  const QStringList norms{QStringLiteral("number"), QStringLiteral("percent"),
                          QStringLiteral("fraction"), QStringLiteral("peak_one")};
  TypeInfo hist;
  hist.name = QStringLiteral("histogram");
  hist.inherits = QStringLiteral("data_object");
  hist.prefix = QStringLiteral("H");
  hist.doc = QStringLiteral("A histogram of a vector.");
  hist.matches = [](const Target &target) { return bool(as<Histogram>(target)); };
  hist.props << required(rw(QStringLiteral("vector"), TypeDesc::handle(QStringLiteral("vector")),
    [](const Target &target) { return handleOf(as<Histogram>(target)->vector()); },
    [](Context &, const Target &target, const Value &v) { as<Histogram>(target)->setVector(as<Vector>(v.target)); }));
  hist.props << rw(QStringLiteral("num_bins"), t(K::Int),
    [](const Target &target) { return as<Histogram>(target)->numberOfBins(); },
    [](Context &, const Target &target, const Value &v) {
      requireAtLeast(v, 2, QStringLiteral("num_bins"));
      as<Histogram>(target)->setNumberOfBins(int(v.i));
    }, QJsonValue(QJsonValue::Undefined), QStringLiteral("Default: chosen from the vector."));
  hist.props << rw(QStringLiteral("range"), t(K::Range),
    [](const Target &target) {
      HistogramPtr h = as<Histogram>(target);
      return range(h->xMin(), h->xMax());
    },
    [](Context &, const Target &target, const Value &v) { as<Histogram>(target)->setXRange(v.x, v.y); },
    QJsonValue(QJsonValue::Undefined), QStringLiteral("Default: the vector's range."));
  hist.props << rw(QStringLiteral("auto_range"), t(K::Bool),
    [](const Target &target) { return as<Histogram>(target)->realTimeAutoBin(); },
    [](Context &, const Target &target, const Value &v) { as<Histogram>(target)->setRealTimeAutoBin(v.b); },
    false, QStringLiteral("Recompute bins and range whenever the vector changes."));
  hist.props << rw(QStringLiteral("normalization"), TypeDesc::enumOf(norms),
    [=](const Target &target) { return norms.value(int(as<Histogram>(target)->normalizationType())); },
    [=](Context &, const Target &target, const Value &v) {
      as<Histogram>(target)->setNormalizationType(Histogram::NormalizationType(norms.indexOf(v.s)));
    }, QStringLiteral("number"));
  hist.props << output(QStringLiteral("bins"), [](const Target &target) { return as<Histogram>(target)->vX(); });
  hist.props << output(QStringLiteral("counts"), [](const Target &target) { return as<Histogram>(target)->vY(); });
  hist.create = [](Context &ctx, const QHash<QString, Value> &props) {
    HistogramPtr h = ctx.store->createObject<Histogram>();
    VectorPtr v = as<Vector>(props.value(QStringLiteral("vector")).target);
    int n = 60;
    double xmax = 1.0, xmin = 0.0;
    Histogram::AutoBin(v, &n, &xmax, &xmin);
    h->writeLock();
    h->change(v, xmin, xmax, n, Histogram::Number, false);
    h->registerChange();
    h->unlock();
    Target target;
    target.object = h;
    return target;
  };
  r.add(documented(hist));

  // spectrum ---------------------------------------------------------------
  const QStringList windows{QStringLiteral("original"), QStringLiteral("bartlett"), QStringLiteral("blackman"),
                            QStringLiteral("connes"), QStringLiteral("cosine"), QStringLiteral("gaussian"),
                            QStringLiteral("hamming"), QStringLiteral("hann"), QStringLiteral("welch"),
                            QStringLiteral("uniform")};
  const QStringList outputs{QStringLiteral("amplitude_spectral_density"),
                            QStringLiteral("power_spectral_density"),
                            QStringLiteral("amplitude_spectrum"), QStringLiteral("power_spectrum")};
  TypeInfo psd;
  psd.name = QStringLiteral("spectrum");
  psd.inherits = QStringLiteral("data_object");
  psd.prefix = QStringLiteral("S");
  psd.doc = QStringLiteral("The spectrum of a vector.");
  psd.matches = [](const Target &target) { return bool(as<PSD>(target)); };
  psd.props << required(rw(QStringLiteral("vector"), TypeDesc::handle(QStringLiteral("vector")),
    [](const Target &target) { return handleOf(as<PSD>(target)->vector()); },
    [](Context &, const Target &target, const Value &v) { as<PSD>(target)->setVector(as<Vector>(v.target)); }));
  psd.props << rw(QStringLiteral("sample_rate"), t(K::Float),
    [](const Target &target) { return encodeFloat(as<PSD>(target)->frequency()); },
    [](Context &, const Target &target, const Value &v) {
      if (!(v.d > 0)) {
        fail(ErrorCode::InvalidParams, QStringLiteral("'sample_rate' must be > 0"),
             paramData(QStringLiteral("sample_rate")));
      }
      as<PSD>(target)->setFrequency(v.d);
    }, 100.0);
  psd.props << rw(QStringLiteral("average"), t(K::Bool),
    [](const Target &target) { return as<PSD>(target)->average(); },
    [](Context &, const Target &target, const Value &v) { as<PSD>(target)->setAverage(v.b); },
    true, QStringLiteral("Interleaved average of FFTs of length 2^fft_length_exponent."));
  psd.props << rw(QStringLiteral("fft_length_exponent"), t(K::Int),
    [](const Target &target) { return as<PSD>(target)->length(); },
    [](Context &, const Target &target, const Value &v) {
      if (v.i < 2 || v.i > 30) {
        fail(ErrorCode::InvalidParams, QStringLiteral("'fft_length_exponent' must be 2 to 30"),
             paramData(QStringLiteral("fft_length_exponent")));
      }
      as<PSD>(target)->setLength(int(v.i));
    }, 12);
  psd.props << rw(QStringLiteral("apodize"), t(K::Bool),
    [](const Target &target) { return as<PSD>(target)->apodize(); },
    [](Context &, const Target &target, const Value &v) { as<PSD>(target)->setApodize(v.b); }, true);
  psd.props << rw(QStringLiteral("apodize_function"), TypeDesc::enumOf(windows),
    [=](const Target &target) { return windows.value(int(as<PSD>(target)->apodizeFxn())); },
    [=](Context &, const Target &target, const Value &v) {
      as<PSD>(target)->setApodizeFxn(ApodizeFunction(windows.indexOf(v.s)));
    }, QStringLiteral("original"));
  psd.props << rw(QStringLiteral("gaussian_sigma"), t(K::Float),
    [](const Target &target) { return encodeFloat(as<PSD>(target)->gaussianSigma()); },
    [](Context &, const Target &target, const Value &v) { as<PSD>(target)->setGaussianSigma(v.d); }, 1.0);
  psd.props << rw(QStringLiteral("remove_mean"), t(K::Bool),
    [](const Target &target) { return as<PSD>(target)->removeMean(); },
    [](Context &, const Target &target, const Value &v) { as<PSD>(target)->setRemoveMean(v.b); }, true);
  psd.props << rw(QStringLiteral("output"), TypeDesc::enumOf(outputs),
    [=](const Target &target) { return outputs.value(int(as<PSD>(target)->output())); },
    [=](Context &, const Target &target, const Value &v) {
      as<PSD>(target)->setOutput(PSDType(outputs.indexOf(v.s)));
    }, QStringLiteral("power_spectral_density"));
  psd.props << rw(QStringLiteral("vector_units"), t(K::String),
    [](const Target &target) { return as<PSD>(target)->vectorUnits(); },
    [](Context &, const Target &target, const Value &v) { as<PSD>(target)->setVectorUnits(v.s); },
    QStringLiteral("V"));
  psd.props << rw(QStringLiteral("rate_units"), t(K::String),
    [](const Target &target) { return as<PSD>(target)->rateUnits(); },
    [](Context &, const Target &target, const Value &v) { as<PSD>(target)->setRateUnits(v.s); },
    QStringLiteral("Hz"));
  psd.props << output(QStringLiteral("frequency"), [](const Target &target) { return as<PSD>(target)->vX(); });
  psd.props << output(QStringLiteral("spectrum"), [](const Target &target) { return as<PSD>(target)->vY(); });
  psd.create = [](Context &ctx, const QHash<QString, Value> &props) {
    PSDPtr p = ctx.store->createObject<PSD>();
    p->writeLock();
    p->change(as<Vector>(props.value(QStringLiteral("vector")).target), 100.0, true, 12, true, true,
              QStringLiteral("V"), QStringLiteral("Hz"), WindowOriginal, 1.0, PSDPowerSpectralDensity);
    p->registerChange();
    p->unlock();
    Target target;
    target.object = p;
    return target;
  };
  r.add(documented(psd));

  // spectrogram ------------------------------------------------------------
  TypeInfo csd;
  csd.name = QStringLiteral("spectrogram");
  csd.inherits = QStringLiteral("data_object");
  csd.prefix = QStringLiteral("G");
  csd.doc = QStringLiteral("A spectrogram: the spectrum of successive windows of a vector, as a matrix with one "
                           "column per window (show it with an image).");
  csd.matches = [](const Target &target) { return bool(as<CSD>(target)); };
  csd.props << required(rw(QStringLiteral("vector"), TypeDesc::handle(QStringLiteral("vector")),
    [](const Target &target) { return handleOf(as<CSD>(target)->vector()); },
    [](Context &, const Target &target, const Value &v) { as<CSD>(target)->setVector(as<Vector>(v.target)); },
    QJsonValue(QJsonValue::Undefined), QStringLiteral("The vector to take the spectrogram of.")));
  csd.props << rw(QStringLiteral("sample_rate"), t(K::Float),
    [](const Target &target) { return encodeFloat(as<CSD>(target)->frequency()); },
    [](Context &, const Target &target, const Value &v) {
      if (!(v.d > 0)) {
        fail(ErrorCode::InvalidParams, QStringLiteral("'sample_rate' must be > 0"),
             paramData(QStringLiteral("sample_rate")));
      }
      as<CSD>(target)->setFrequency(v.d);
    }, 100.0, propertyDocs().value(QStringLiteral("spectrum.sample_rate")));
  csd.props << rw(QStringLiteral("window_size"), t(K::Int),
    [](const Target &target) { return as<CSD>(target)->windowSize(); },
    [](Context &, const Target &target, const Value &v) {
      requireAtLeast(v, 2, QStringLiteral("window_size"));
      as<CSD>(target)->setWindowSize(int(v.i));
    }, 500, QStringLiteral("Samples per window, i.e. per column of the matrix."));
  csd.props << rw(QStringLiteral("average"), t(K::Bool),
    [](const Target &target) { return as<CSD>(target)->average(); },
    [](Context &, const Target &target, const Value &v) { as<CSD>(target)->setAverage(v.b); },
    true, QStringLiteral("Interleaved average of FFTs of length 2^fft_length_exponent within each window."));
  csd.props << rw(QStringLiteral("fft_length_exponent"), t(K::Int),
    [](const Target &target) { return as<CSD>(target)->length(); },
    [](Context &, const Target &target, const Value &v) {
      if (v.i < 2 || v.i > 30) {
        fail(ErrorCode::InvalidParams, QStringLiteral("'fft_length_exponent' must be 2 to 30"),
             paramData(QStringLiteral("fft_length_exponent")));
      }
      as<CSD>(target)->setLength(int(v.i));
    }, 12, propertyDocs().value(QStringLiteral("spectrum.fft_length_exponent")));
  csd.props << rw(QStringLiteral("apodize"), t(K::Bool),
    [](const Target &target) { return as<CSD>(target)->apodize(); },
    [](Context &, const Target &target, const Value &v) { as<CSD>(target)->setApodize(v.b); }, true,
    propertyDocs().value(QStringLiteral("spectrum.apodize")));
  csd.props << rw(QStringLiteral("apodize_function"), TypeDesc::enumOf(windows),
    [=](const Target &target) { return windows.value(int(as<CSD>(target)->apodizeFxn())); },
    [=](Context &, const Target &target, const Value &v) {
      as<CSD>(target)->setApodizeFxn(ApodizeFunction(windows.indexOf(v.s)));
    }, QStringLiteral("original"), propertyDocs().value(QStringLiteral("spectrum.apodize_function")));
  csd.props << rw(QStringLiteral("gaussian_sigma"), t(K::Float),
    [](const Target &target) { return encodeFloat(as<CSD>(target)->gaussianSigma()); },
    [](Context &, const Target &target, const Value &v) { as<CSD>(target)->setGaussianSigma(v.d); }, 1.0,
    propertyDocs().value(QStringLiteral("spectrum.gaussian_sigma")));
  csd.props << rw(QStringLiteral("remove_mean"), t(K::Bool),
    [](const Target &target) { return as<CSD>(target)->removeMean(); },
    [](Context &, const Target &target, const Value &v) { as<CSD>(target)->setRemoveMean(v.b); }, true,
    propertyDocs().value(QStringLiteral("spectrum.remove_mean")));
  csd.props << rw(QStringLiteral("output"), TypeDesc::enumOf(outputs),
    [=](const Target &target) { return outputs.value(int(as<CSD>(target)->output())); },
    [=](Context &, const Target &target, const Value &v) {
      as<CSD>(target)->setOutput(PSDType(outputs.indexOf(v.s)));
    }, QStringLiteral("power_spectral_density"), QStringLiteral("What each column holds: amplitude or power, as a spectral density or a spectrum."));
  csd.props << rw(QStringLiteral("vector_units"), t(K::String),
    [](const Target &target) { return as<CSD>(target)->vectorUnits(); },
    [](Context &, const Target &target, const Value &v) { as<CSD>(target)->setVectorUnits(v.s); },
    QStringLiteral("V"), propertyDocs().value(QStringLiteral("spectrum.vector_units")));
  csd.props << rw(QStringLiteral("rate_units"), t(K::String),
    [](const Target &target) { return as<CSD>(target)->rateUnits(); },
    [](Context &, const Target &target, const Value &v) { as<CSD>(target)->setRateUnits(v.s); },
    QStringLiteral("Hz"), propertyDocs().value(QStringLiteral("spectrum.rate_units")));
  csd.props << ro(QStringLiteral("matrix"), TypeDesc::handle(QStringLiteral("matrix")),
    [](const Target &target) { return handleOf(as<CSD>(target)->outputMatrix()); },
    QStringLiteral("Output: the spectrogram, x = time (window), y = frequency."));
  csd.create = [](Context &ctx, const QHash<QString, Value> &props) {
    CSDPtr c = ctx.store->createObject<CSD>();
    c->writeLock();
    c->change(as<Vector>(props.value(QStringLiteral("vector")).target), 100.0, true, true, true, WindowOriginal,
              500, 12, 1.0, PSDPowerSpectralDensity, QStringLiteral("V"), QStringLiteral("Hz"));
    c->registerChange();
    c->unlock();
    Target target;
    target.object = c;
    return target;
  };
  r.add(documented(csd));
}

/***************************************************************************/
/* relations                                                               */
/***************************************************************************/

// Curve's xErrorVector() and friends dereference a missing entry, so the
// getters read the input vector map.
PropInfo vectorProp(const QString &name, bool isRequired,
                    std::function<VectorPtr(CurvePtr )> get,
                    std::function<void(CurvePtr , VectorPtr )> set) {
  PropInfo p = rw(name, TypeDesc::handle(QStringLiteral("vector"), !isRequired),
    [=](const Target &target) { return handleOf(get(as<Curve>(target))); },
    [=](Context &, const Target &target, const Value &v) {
      set(as<Curve>(target), v.isNull ? VectorPtr() : as<Vector>(v.target));
    });
  p.required = isRequired;
  if (!isRequired) {
    p.def = QJsonValue(QJsonValue::Null);
  }
  return p;
}

template<class V>
PropInfo curveProp(const QString &name, const TypeDesc &type,
                   std::function<QJsonValue(CurvePtr )> get,
                   std::function<void(CurvePtr , const Value &)> set,
                   const QJsonValue &def = QJsonValue(QJsonValue::Undefined)) {
  return rw(name, type,
            [=](const Target &target) { return get(as<Curve>(target)); },
            [=](Context &, const Target &target, const Value &v) { set(as<Curve>(target), v); }, def);
}

void addRelations(Registry &r) {
  TypeInfo rel;
  rel.name = QStringLiteral("relation");
  rel.inherits = QStringLiteral("object");
  rel.abstract = true;
  rel.doc = QStringLiteral("Something a plot shows: a curve or an image.");
  rel.matches = [](const Target &target) { return bool(as<Relation>(target)); };
  rel.props << rw(QStringLiteral("ignore_in_auto_scale"), t(K::Bool),
    [](const Target &target) { return as<Relation>(target)->ignoreAutoScale(); },
    [](Context &, const Target &target, const Value &v) { as<Relation>(target)->setIgnoreAutoScale(v.b); },
    false);
  r.add(documented(rel));

  const QStringList styles{QStringLiteral("solid"), QStringLiteral("dash"), QStringLiteral("dot"),
                           QStringLiteral("dash_dot"), QStringLiteral("dash_dot_dot")};
  TypeInfo curve;
  curve.name = QStringLiteral("curve");
  curve.inherits = QStringLiteral("relation");
  curve.prefix = QStringLiteral("C");
  curve.doc = QStringLiteral("y against x, with optional error bars.");
  curve.matches = [](const Target &target) { return bool(as<Curve>(target)); };
  curve.props << vectorProp(QStringLiteral("x"), true, [](CurvePtr c) { return c->inputVectors().value(QStringLiteral("X")); },
                            [](CurvePtr c, VectorPtr v) { c->setXVector(v); });
  curve.props << vectorProp(QStringLiteral("y"), true, [](CurvePtr c) { return c->inputVectors().value(QStringLiteral("Y")); },
                            [](CurvePtr c, VectorPtr v) { c->setYVector(v); });
  curve.props << vectorProp(QStringLiteral("x_error"), false, [](CurvePtr c) { return c->inputVectors().value(QStringLiteral("EX")); },
                            [](CurvePtr c, VectorPtr v) { c->setXError(v); });
  curve.props << vectorProp(QStringLiteral("y_error"), false, [](CurvePtr c) { return c->inputVectors().value(QStringLiteral("EY")); },
                            [](CurvePtr c, VectorPtr v) { c->setYError(v); });
  curve.props << vectorProp(QStringLiteral("x_minus_error"), false,
                            [](CurvePtr c) { return c->inputVectors().value(QStringLiteral("EXMinus")); },
                            [](CurvePtr c, VectorPtr v) { c->setXMinusError(v); });
  curve.props << vectorProp(QStringLiteral("y_minus_error"), false,
                            [](CurvePtr c) { return c->inputVectors().value(QStringLiteral("EYMinus")); },
                            [](CurvePtr c, VectorPtr v) { c->setYMinusError(v); });
  curve.props << curveProp<QColor>(QStringLiteral("color"), t(K::Color),
    [](CurvePtr c) { return encodeColor(c->color()); },
    [](CurvePtr c, const Value &v) { c->setColor(v.color); });
  curve.props << curveProp<double>(QStringLiteral("line_width"), t(K::Float),
    [](CurvePtr c) { return encodeFloat(c->lineWidth()); },
    [](CurvePtr c, const Value &v) {
      if (!(v.d >= 0)) {
        fail(ErrorCode::InvalidParams, QStringLiteral("'line_width' must be >= 0"),
             paramData(QStringLiteral("line_width")));
      }
      c->setLineWidth(v.d);
    }, 1.0);
  curve.props << curveProp<int>(QStringLiteral("line_style"), TypeDesc::enumOf(styles),
    [=](CurvePtr c) { return styles.value(c->lineStyle()); },
    [=](CurvePtr c, const Value &v) { c->setLineStyle(styles.indexOf(v.s)); },
    QStringLiteral("solid"));
  curve.props << curveProp<bool>(QStringLiteral("has_lines"), t(K::Bool),
    [](CurvePtr c) { return c->hasLines(); },
    [](CurvePtr c, const Value &v) { c->setHasLines(v.b); }, true);
  curve.props << curveProp<bool>(QStringLiteral("has_points"), t(K::Bool),
    [](CurvePtr c) { return c->hasPoints(); },
    [](CurvePtr c, const Value &v) { c->setHasPoints(v.b); }, false);
  curve.props << curveProp<int>(QStringLiteral("point_type"), t(K::Int),
    [](CurvePtr c) { return c->pointType(); },
    [](CurvePtr c, const Value &v) {
      requireAtLeast(v, 0, QStringLiteral("point_type"));
      c->setPointType(int(v.i));
    }, 0);
  curve.props << curveProp<double>(QStringLiteral("point_size"), t(K::Float),
    [](CurvePtr c) { return encodeFloat(c->pointSize()); },
    [](CurvePtr c, const Value &v) { c->setPointSize(v.d); });
  curve.props << curveProp<int>(QStringLiteral("point_density"), t(K::Int),
    [](CurvePtr c) { return c->pointDensity(); },
    [](CurvePtr c, const Value &v) {
      requireAtLeast(v, 0, QStringLiteral("point_density"));
      c->setPointDensity(int(v.i));
    }, 0);
  curve.props << curveProp<bool>(QStringLiteral("has_bars"), t(K::Bool),
    [](CurvePtr c) { return c->hasBars(); },
    [](CurvePtr c, const Value &v) { c->setHasBars(v.b); }, false);
  curve.props << curveProp<QColor>(QStringLiteral("bar_fill_color"), t(K::Color),
    [](CurvePtr c) { return encodeColor(c->barFillColor()); },
    [](CurvePtr c, const Value &v) { c->setBarFillColor(v.color); });
  curve.props << curveProp<bool>(QStringLiteral("has_head"), t(K::Bool),
    [](CurvePtr c) { return c->hasHead(); },
    [](CurvePtr c, const Value &v) { c->setHasHead(v.b); }, false);
  curve.props << curveProp<QColor>(QStringLiteral("head_color"), t(K::Color),
    [](CurvePtr c) { return encodeColor(c->headColor()); },
    [](CurvePtr c, const Value &v) { c->setHeadColor(v.color); });
  curve.props << curveProp<int>(QStringLiteral("head_type"), t(K::Int),
    [](CurvePtr c) { return c->headType(); },
    [](CurvePtr c, const Value &v) {
      requireAtLeast(v, 0, QStringLiteral("head_type"));
      c->setHeadType(int(v.i));
    }, QJsonValue(QJsonValue::Undefined));
  MethodInfo data;
  data.name = QStringLiteral("data");
  data.doc = QStringLiteral("The curve's samples inside x_range and/or y_range (all without either), in their "
                            "order: {x, y, index}, and with errors=true the error vectors it has. index is each "
                            "sample's position in the curve. Selected in kst, so only those samples are sent.");
  data.writes = false;
  {
    ArgInfo a;
    a.name = QStringLiteral("x_range");
    a.type = t(K::Range);
    a.doc = QStringLiteral("Keep samples with x_min <= x <= x_max.");
    data.args << a;
    a.name = QStringLiteral("y_range");
    a.doc = QStringLiteral("Keep samples with y_min <= y <= y_max.");
    data.args << a;
    a.name = QStringLiteral("errors");
    a.type = t(K::Bool);
    a.def = false;
    a.doc = QStringLiteral("Also return x_error, y_error, x_minus_error, y_minus_error, those the curve has.");
    data.args << a;
  }
  data.returns = t(K::Object);
  data.call = [](Context &ctx, const Target &target, const QHash<QString, Value> &args) -> QJsonValue {
    CurvePtr c = as<Curve>(target);
    const bool hasX = args.contains(QStringLiteral("x_range"));
    const bool hasY = args.contains(QStringLiteral("y_range"));
    const Value xr = args.value(QStringLiteral("x_range"));
    const Value yr = args.value(QStringLiteral("y_range"));
    const double x0 = qMin(xr.x, xr.y), x1 = qMax(xr.x, xr.y);
    const double y0 = qMin(yr.x, yr.y), y1 = qMax(yr.x, yr.y);
    const bool errors = args.value(QStringLiteral("errors")).b;
    c->readLock();
    VectorPtr xv = c->xVector(), yv = c->yVector();
    QVector<double> xs, ys;
    QVector<qint64> idx;
    const QList<std::pair<QString, VectorPtr>> errorVectors{
      {QStringLiteral("x_error"), c->xErrorVector()}, {QStringLiteral("y_error"), c->yErrorVector()},
      {QStringLiteral("x_minus_error"), c->xMinusErrorVector()},
      {QStringLiteral("y_minus_error"), c->yMinusErrorVector()}};
    QList<QVector<double>> errs(errorVectors.size());
    if (xv && yv) {
      xv->readLock();
      yv->readLock();
      // As kst draws it: the shorter vector is interpolated to the longer one's length.
      const int ns = qMax(xv->length(), yv->length());
      for (int i = 0; i < ns; ++i) {
        const double x = xv->interpolate(i, ns);
        const double y = yv->interpolate(i, ns);
        if (hasX && !(x >= x0 && x <= x1)) {
          continue;
        }
        if (hasY && !(y >= y0 && y <= y1)) {
          continue;
        }
        xs << x;
        ys << y;
        idx << i;
        if (errors) {
          for (int e = 0; e < errorVectors.size(); ++e) {
            if (VectorPtr ev = errorVectors.at(e).second) {
              errs[e] << ev->interpolate(i, ns);
            }
          }
        }
      }
      yv->unlock();
      xv->unlock();
    }
    c->unlock();
    QJsonObject r;
    const qint64 n = xs.size();
    r.insert(QStringLiteral("x"), Objects::attach(ctx, encodeDoubles(xs.constData(), int(n)), QStringLiteral("f8"), {n}));
    r.insert(QStringLiteral("y"), Objects::attach(ctx, encodeDoubles(ys.constData(), int(n)), QStringLiteral("f8"), {n}));
    QByteArray ib(reinterpret_cast<const char *>(idx.constData()), int(n * qint64(sizeof(qint64))));
    r.insert(QStringLiteral("index"), Objects::attach(ctx, ib, QStringLiteral("i8"), {n}));
    if (errors) {
      for (int e = 0; e < errorVectors.size(); ++e) {
        if (errorVectors.at(e).second) {
          r.insert(errorVectors.at(e).first,
                   Objects::attach(ctx, encodeDoubles(errs.at(e).constData(), int(n)), QStringLiteral("f8"), {n}));
        }
      }
    }
    return r;
  };
  curve.methods << data;
  curve.create = [](Context &ctx, const QHash<QString, Value> &) {
    CurvePtr c = ctx.store->createObject<Curve>();
    c->setColor(ColorSequence::self().next());
    Target target;
    target.object = c;
    return target;
  };
  r.add(documented(curve));
}

/***************************************************************************/
/* view items                                                              */
/***************************************************************************/

void addViewItems(Registry &r) {
  addViewItemBase(r);

  const QStringList zoomModes{QStringLiteral("auto"), QStringLiteral("auto_border"), QStringLiteral("fixed"),
                              QStringLiteral("spike_insensitive"), QStringLiteral("mean_centered")};
  auto plotOf = [](const Target &target) { return qobject_cast<PlotItem *>(target.item.data()); };

  TypeInfo plot;
  plot.name = QStringLiteral("plot");
  plot.inherits = QStringLiteral("view_item");
  plot.prefix = QStringLiteral("P");
  plot.doc = QStringLiteral("A plot. Without pos and size at creation it joins the tab's automatic layout.");
  plot.matches = [=](const Target &target) { return plotOf(target) != nullptr; };

  auto label = [=](const QString &name, std::function<PlotLabel *(PlotItem *)> which, const QString &doc) {
    return rw(name, t(K::String),
      [=](const Target &target) {
        PlotLabel *l = which(plotOf(target));
        return l->isAuto() ? QString() : l->text();
      },
      [=](Context &, const Target &target, const Value &v) {
        PlotLabel *l = which(plotOf(target));
        l->setIsAuto(v.s.isEmpty());
        if (!v.s.isEmpty()) {
          l->setText(v.s);
        }
      }, QString(), doc);
  };
  plot.props << label(QStringLiteral("title"), [](PlotItem *p) { return p->topLabelDetails(); },
                      QStringLiteral("\"\" = automatic."));
  plot.props << label(QStringLiteral("x_label"), [](PlotItem *p) { return p->bottomLabelDetails(); },
                      QStringLiteral("\"\" = automatic."));
  plot.props << label(QStringLiteral("y_label"), [](PlotItem *p) { return p->leftLabelDetails(); },
                      QStringLiteral("\"\" = automatic."));
  plot.props << rw(QStringLiteral("x_log"), t(K::Bool),
    [=](const Target &target) { return plotOf(target)->xAxis()->axisLog(); },
    [=](Context &, const Target &target, const Value &v) { plotOf(target)->zoomLogX(false, false, v.b); }, false);
  plot.props << rw(QStringLiteral("y_log"), t(K::Bool),
    [=](const Target &target) { return plotOf(target)->yAxis()->axisLog(); },
    [=](Context &, const Target &target, const Value &v) { plotOf(target)->zoomLogY(false, false, v.b); }, false);
  plot.props << rw(QStringLiteral("x_range"), t(K::Range),
    [=](const Target &target) {
      // In data coordinates (xMin() is log10 of it on a log axis).
      const QRectF r = plotOf(target)->projectionRect();
      return range(r.left(), r.right());
    },
    [=](Context &, const Target &target, const Value &v) {
      PlotItem *p = plotOf(target);
      double lo = qMin(v.x, v.y), hi = qMax(v.x, v.y);
      if (lo == hi) {
        lo -= 0.1;
        hi += 0.1;
      }
      const QRectF r = p->projectionRect();
      p->zoomXRange(QRectF(QPointF(lo, r.top()), QPointF(hi, r.bottom())));
    }, QJsonValue(QJsonValue::Undefined),
    QStringLiteral("The range shown, also while kst autoscales. Setting it makes the x axis fixed."));
  plot.props << rw(QStringLiteral("y_range"), t(K::Range),
    [=](const Target &target) {
      const QRectF r = plotOf(target)->projectionRect();
      return range(r.top(), r.bottom());
    },
    [=](Context &, const Target &target, const Value &v) {
      PlotItem *p = plotOf(target);
      double lo = qMin(v.x, v.y), hi = qMax(v.x, v.y);
      if (lo == hi) {
        lo -= 0.1;
        hi += 0.1;
      }
      const QRectF r = p->projectionRect();
      p->zoomYRange(QRectF(QPointF(r.left(), lo), QPointF(r.right(), hi)));
    }, QJsonValue(QJsonValue::Undefined),
    QStringLiteral("The range shown, also while kst autoscales. Setting it makes the y axis fixed."));
  auto zoomMode = [=](bool x) {
    return rw(x ? QStringLiteral("x_zoom_mode") : QStringLiteral("y_zoom_mode"), TypeDesc::enumOf(zoomModes),
      [=](const Target &target) {
        PlotItem *p = plotOf(target);
        return zoomModes.value(int((x ? p->xAxis() : p->yAxis())->axisZoomMode()));
      },
      [=](Context &, const Target &target, const Value &v) {
        PlotItem *p = plotOf(target);
        const int mode = zoomModes.indexOf(v.s);
        switch (mode) {
          case PlotAxis::Auto: x ? p->zoomXMaximum() : p->zoomYMaximum(); break;
          case PlotAxis::AutoBorder: x ? p->zoomXAutoBorder() : p->zoomYAutoBorder(); break;
          case PlotAxis::SpikeInsensitive: x ? p->zoomXNoSpike() : p->zoomYNoSpike(); break;
          case PlotAxis::MeanCentered:
            x ? p->zoomXMeanCentered(p->projectionRect().width()) : p->zoomYMeanCentered(p->projectionRect().height());
            break;
          default:   // fixed: keep the current range
            x ? p->zoomXRange(p->projectionRect()) : p->zoomYRange(p->projectionRect());
        }
      });
  };
  plot.props << zoomMode(true);
  plot.props << zoomMode(false);
  plot.props << rw(QStringLiteral("show_legend"), t(K::Bool),
    [=](const Target &target) { return plotOf(target)->showLegend(); },
    [=](Context &, const Target &target, const Value &v) { plotOf(target)->setShowLegend(v.b, true); }, false);
  plot.props << ro(QStringLiteral("relations"), TypeDesc::listOf(TypeDesc::handle(QStringLiteral("relation"))),
    [=](const Target &target) {
      QJsonArray a;
      for (RelationPtr rel : plotOf(target)->renderItem(PlotRenderItem::Cartesian)->relationList()) {
        a.append(rel->shortName());
      }
      return a;
    }, QStringLiteral("The curves and images it shows."));

  // 0.7 (section 13.4).
  plot.props << label(QStringLiteral("right_label"), [](PlotItem *p) { return p->rightLabelDetails(); },
                      QStringLiteral("The label on the right; \"\" = automatic."));
  {
    FontAccess f;
    f.font = [=](const Target &target) { return plotOf(target)->globalFont(); };
    f.setFont = [=](const Target &target, const QFont &font) { plotOf(target)->setGlobalFont(font); };
    f.size = [=](const Target &target) { return plotOf(target)->globalFontScale(); };
    f.setSize = [=](const Target &target, qreal s) { plotOf(target)->setGlobalFontScale(s); };
    f.color = [=](const Target &target) { return plotOf(target)->globalFontColor(); };
    f.setColor = [=](const Target &target, const QColor &c) { plotOf(target)->setGlobalFontColor(c); };
    plot.props << fontProps(f, QStringLiteral("the plot's labels (those that use the plot's font)"));
  }
  plot.props << appearanceProps(true, true);

  // Axis options, each for x and y (the dialog's axis tabs).
  auto axisOf = [=](const Target &target, bool x) { PlotItem *p = plotOf(target); return x ? p->xAxis() : p->yAxis(); };
  auto changed = [=](const Target &target) {
    PlotItem *p = plotOf(target);
    p->setPlotBordersDirty(true);
    p->update();
  };
  const QStringList interpretations{QStringLiteral("year"), QStringLiteral("ctime"), QStringLiteral("jd"),
                                    QStringLiteral("mjd"), QStringLiteral("rjd"), QStringLiteral("ait"),
                                    QStringLiteral("excel")};   // AxisInterpretationType order
  const QStringList displays{QStringLiteral("year"), QStringLiteral("yyyy_mm_dd_hh_mm_ss"),
                             QStringLiteral("dd_mm_yyyy_hh_mm_ss"), QStringLiteral("text_date"),
                             QStringLiteral("local_date"), QStringLiteral("jd"), QStringLiteral("mjd"),
                             QStringLiteral("rjd"), QStringLiteral("custom")};   // AxisDisplayType order
  const QStringList baseOffsets{QStringLiteral("auto"), QStringLiteral("on"), QStringLiteral("off")};
  const QStringList tickNames{QStringLiteral("coarse"), QStringLiteral("normal"), QStringLiteral("fine"),
                              QStringLiteral("very_fine")};
  const QList<MajorTickMode> tickModes{TicksCoarse, TicksNormal, TicksFine, TicksVeryFine};
  for (bool x : {true, false}) {
    const QString a = x ? QStringLiteral("x") : QStringLiteral("y");
    auto name = [a](const char *n) { return a + QLatin1Char('_') + QLatin1String(n); };
    plot.props << rw(name("reversed"), t(K::Bool),
      [=](const Target &target) { return axisOf(target, x)->axisReversed(); },
      [=](Context &, const Target &target, const Value &v) {
        axisOf(target, x)->setAxisReversed(v.b);
        changed(target);
      }, false, QStringLiteral("The axis runs from high to low (Reversed)."));
    plot.props << rw(name("time"), t(K::Bool),
      [=](const Target &target) { return axisOf(target, x)->axisInterpret(); },
      [=](Context &, const Target &target, const Value &v) {
        axisOf(target, x)->setAxisInterpret(v.b);
        changed(target);
      }, false, QStringLiteral("Show the numbers as times (Interpret as), using %1_time_interpretation and "
                               "%1_time_display.").arg(a));
    plot.props << rw(name("time_interpretation"), TypeDesc::enumOf(interpretations),
      [=](const Target &target) { return interpretations.value(int(axisOf(target, x)->axisInterpretation())); },
      [=](Context &, const Target &target, const Value &v) {
        axisOf(target, x)->setAxisInterpretation(AxisInterpretationType(interpretations.indexOf(v.s)));
        changed(target);
      }, QJsonValue(QJsonValue::Undefined),
      QStringLiteral("What the numbers are: year, ctime (seconds since 1970, UTC), jd, mjd, rjd (Julian dates), "
                     "ait (TAI seconds), excel (days since 1900)."));
    plot.props << rw(name("time_display"), TypeDesc::enumOf(displays),
      [=](const Target &target) { return displays.value(int(axisOf(target, x)->axisDisplay())); },
      [=](Context &, const Target &target, const Value &v) {
        axisOf(target, x)->setAxisDisplay(AxisDisplayType(displays.indexOf(v.s)));
        changed(target);
      }, QJsonValue(QJsonValue::Undefined),
      QStringLiteral("How times are shown; custom uses %1_time_format.").arg(a));
    plot.props << rw(name("time_format"), t(K::String),
      [=](const Target &target) { return axisOf(target, x)->axisDisplayFormatString(); },
      [=](Context &, const Target &target, const Value &v) {
        axisOf(target, x)->setAxisDisplayFormatString(v.s);
        changed(target);
      }, QJsonValue(QJsonValue::Undefined),
      QStringLiteral("Qt date/time format (e.g. \"hh:mm:ss\"), for %1_time_display custom.").arg(a));
    plot.props << rw(name("timezone"), t(K::String),
      [=](const Target &target) { return axisOf(target, x)->timezoneName(); },
      [=](Context &, const Target &target, const Value &v) {
        if (!KstTimeZone::recognised(v.s)) {
          fail(ErrorCode::InvalidParams, QStringLiteral("unknown time zone '%1'").arg(v.s),
               paramData(name("timezone")));
        }
        axisOf(target, x)->setTimezoneName(v.s);
        changed(target);
      }, QJsonValue(QJsonValue::Undefined),
      QStringLiteral("Time zone times are shown in: an IANA name (\"Europe/Paris\") or \"UTC\"."));
    plot.props << rw(name("base_offset"), TypeDesc::enumOf(baseOffsets),
      [=](const Target &target) {
        PlotAxis *ax = axisOf(target, x);
        return ax->axisAutoBaseOffset() ? baseOffsets.at(0) : baseOffsets.at(ax->axisBaseOffset() ? 1 : 2);
      },
      [=](Context &, const Target &target, const Value &v) {
        PlotAxis *ax = axisOf(target, x);
        ax->setAxisAutoBaseOffset(v.s == baseOffsets.at(0));
        ax->setAxisBaseOffset(v.s == baseOffsets.at(1));
        changed(target);
      }, QJsonValue(QJsonValue::Undefined),
      QStringLiteral("Base / offset mode of the tick labels: auto (when they would be too long), on, off."));
    plot.props << rw(name("label_rotation"), t(K::Int),
      [=](const Target &target) { return axisOf(target, x)->axisLabelRotation(); },
      [=](Context &, const Target &target, const Value &v) {
        axisOf(target, x)->setAxisLabelRotation(int(v.i));
        changed(target);
      }, QJsonValue(QJsonValue::Undefined), QStringLiteral("Rotation of the tick labels, degrees."));
    plot.props << rw(name("major_ticks"), TypeDesc::enumOf(tickNames),
      [=](const Target &target) {
        return tickNames.value(tickModes.indexOf(axisOf(target, x)->axisMajorTickMode()), QStringLiteral("normal"));
      },
      [=](Context &, const Target &target, const Value &v) {
        axisOf(target, x)->setAxisMajorTickMode(tickModes.at(tickNames.indexOf(v.s)));
        changed(target);
      }, QJsonValue(QJsonValue::Undefined), QStringLiteral("Spacing of the major ticks."));
    plot.props << rw(name("minor_ticks"), t(K::Int),
      [=](const Target &target) {
        PlotAxis *ax = axisOf(target, x);
        return ax->axisAutoMinorTicks() ? -1 : ax->axisMinorTickCount();
      },
      [=](Context &, const Target &target, const Value &v) {
        PlotAxis *ax = axisOf(target, x);
        if (v.i < -1) {
          fail(ErrorCode::InvalidParams, QStringLiteral("'%1' must be -1 (automatic) or more").arg(name("minor_ticks")),
               paramData(name("minor_ticks")));
        }
        ax->setAxisAutoMinorTicks(v.i < 0);
        if (v.i >= 0) {
          ax->setAxisMinorTickCount(int(v.i));
        }
        changed(target);
      }, -1, QStringLiteral("Minor ticks between major ones; -1 = automatic."));
    plot.props << rw(name("major_grid"), t(K::Bool),
      [=](const Target &target) { return axisOf(target, x)->drawAxisMajorGridLines(); },
      [=](Context &, const Target &target, const Value &v) {
        axisOf(target, x)->setDrawAxisMajorGridLines(v.b);
        changed(target);
      }, QJsonValue(QJsonValue::Undefined), QStringLiteral("Draw grid lines at the major ticks."));
    plot.props << rw(name("minor_grid"), t(K::Bool),
      [=](const Target &target) { return axisOf(target, x)->drawAxisMinorGridLines(); },
      [=](Context &, const Target &target, const Value &v) {
        axisOf(target, x)->setDrawAxisMinorGridLines(v.b);
        changed(target);
      }, QJsonValue(QJsonValue::Undefined), QStringLiteral("Draw grid lines at the minor ticks."));
    plot.props << rw(name("major_grid_color"), t(K::Color),
      [=](const Target &target) { return encodeColor(axisOf(target, x)->axisMajorGridLineColor()); },
      [=](Context &, const Target &target, const Value &v) {
        axisOf(target, x)->setAxisMajorGridLineColor(v.color);
        changed(target);
      }, QJsonValue(QJsonValue::Undefined), QStringLiteral("Colour of the major grid lines."));
    plot.props << rw(name("minor_grid_color"), t(K::Color),
      [=](const Target &target) { return encodeColor(axisOf(target, x)->axisMinorGridLineColor()); },
      [=](Context &, const Target &target, const Value &v) {
        axisOf(target, x)->setAxisMinorGridLineColor(v.color);
        changed(target);
      }, QJsonValue(QJsonValue::Undefined), QStringLiteral("Colour of the minor grid lines."));
  }
  auto hide = [=](const QString &side, std::function<bool(PlotItem *)> get, std::function<void(PlotItem *, bool)> set) {
    return rw(QStringLiteral("hide_") + side, t(K::Bool),
      [=](const Target &target) { return get(plotOf(target)); },
      [=](Context &, const Target &target, const Value &v) {
        set(plotOf(target), v.b);
        changed(target);
      }, false, QStringLiteral("Hide the margin and labels on the %1 (Hide Margins and Labels).").arg(side));
  };
  plot.props << hide(QStringLiteral("top"), [](PlotItem *p) { return p->manuallyHideTopAxisLabel(); },
                     [](PlotItem *p, bool b) { p->setManuallyHideTopAxisLabel(b); });
  plot.props << hide(QStringLiteral("bottom"), [](PlotItem *p) { return p->manuallyHideBottomAxisLabel(); },
                     [](PlotItem *p, bool b) { p->setManuallyHideBottomAxisLabel(b); });
  plot.props << hide(QStringLiteral("left"), [](PlotItem *p) { return p->manuallyHideLeftAxisLabel(); },
                     [](PlotItem *p, bool b) { p->setManuallyHideLeftAxisLabel(b); });
  plot.props << hide(QStringLiteral("right"), [](PlotItem *p) { return p->manuallyHideRightAxisLabel(); },
                     [](PlotItem *p, bool b) { p->setManuallyHideRightAxisLabel(b); });
  plot.props << ro(QStringLiteral("legend"), TypeDesc::handle(QStringLiteral("legend"), true),
    [=](const Target &target) -> QJsonValue {
      PlotItem *p = plotOf(target);
      return p->showLegend() ? QJsonValue(p->legend()->shortName()) : QJsonValue(QJsonValue::Null);
    }, QStringLiteral("Its legend, or null (create one with a legend object, or show_legend)."));
  plot.props << ro(QStringLiteral("shared_axis_box"), TypeDesc::handle(QStringLiteral("shared_axis_box"), true),
    [=](const Target &target) -> QJsonValue {
      PlotItem *p = plotOf(target);
      return p->isInSharedAxisBox() && p->sharedAxisBox() ? QJsonValue(p->sharedAxisBox()->shortName())
                                                         : QJsonValue(QJsonValue::Null);
    }, QStringLiteral("The shared-axis box holding it, or null."));

  for (bool xToY : {true, false}) {
    MethodInfo m;
    m.name = xToY ? QStringLiteral("normalize_x_to_y") : QStringLiteral("normalize_y_to_x");
    m.doc = xToY ? QStringLiteral("Zoom the x axis so that a unit on it is as long as on the y axis "
                                  "(Normalize X Axis to Y Axis).")
                 : QStringLiteral("Zoom the y axis so that a unit on it is as long as on the x axis "
                                  "(Normalize Y Axis to X Axis).");
    m.call = [=](Context &, const Target &target, const QHash<QString, Value> &) -> QJsonValue {
      xToY ? plotOf(target)->zoomNormalizeXtoY() : plotOf(target)->zoomNormalizeYtoX();
      return QJsonValue();
    };
    plot.methods << m;
  }

  MethodInfo add;
  add.name = QStringLiteral("add");
  add.doc = QStringLiteral("Show a curve or image in this plot.");
  add.args << ArgInfo{QStringLiteral("object"), TypeDesc::handle(QStringLiteral("relation")), true,
                      QJsonValue(QJsonValue::Undefined), QString()};
  add.call = [=](Context &, const Target &target, const QHash<QString, Value> &args) -> QJsonValue {
    PlotItem *p = plotOf(target);
    RelationPtr rel = as<Relation>(args.value(QStringLiteral("object")).target);
    if (!p->renderItem(PlotRenderItem::Cartesian)->relationList().contains(rel)) {
      p->renderItem(PlotRenderItem::Cartesian)->addRelation(rel);
      p->update();
    }
    return QJsonValue();
  };
  plot.methods << add;

  MethodInfo remove;
  remove.name = QStringLiteral("remove");
  remove.doc = QStringLiteral("Stop showing a curve or image in this plot (it is not deleted).");
  remove.args << ArgInfo{QStringLiteral("object"), TypeDesc::handle(QStringLiteral("relation")), true,
                         QJsonValue(QJsonValue::Undefined), QString()};
  remove.call = [=](Context &, const Target &target, const QHash<QString, Value> &args) -> QJsonValue {
    PlotItem *p = plotOf(target);
    RelationPtr rel = as<Relation>(args.value(QStringLiteral("object")).target);
    for (PlotRenderItem *ri : p->renderItems()) {
      if (ri->relationList().contains(rel)) {
        ri->removeRelation(rel);
      }
    }
    p->update();
    return QJsonValue();
  };
  plot.methods << remove;

  MethodInfo autoZoom;
  autoZoom.name = QStringLiteral("auto_zoom");
  autoZoom.doc = QStringLiteral("Zoom to show all the data (both axes become auto).");
  autoZoom.call = [=](Context &, const Target &target, const QHash<QString, Value> &) -> QJsonValue {
    plotOf(target)->zoomMaximum();
    return QJsonValue();
  };
  plot.methods << autoZoom;

  plot.create = [](Context &, const QHash<QString, Value> &props) {
    View *view = tabView(props);
    CreatePlotForCurve *cmd = new CreatePlotForCurve(view);
    cmd->createItem();
    PlotItem *p = static_cast<PlotItem *>(cmd->item());
    const bool placed = props.contains(QStringLiteral("pos")) || props.contains(QStringLiteral("size"));
    if (placed) {
      // Not in a layout: the item goes straight into the scene, as one
      // drawn with the mouse does.  pos and size are applied next.
      view->scene()->addItem(p);
      view->configurePlotFontDefaults(p);
      setTabSize(p, 0.5, 0.5);
      setTabCenter(p, 0.5, 0.5);
    } else {
      view->resetPlotFontSizes(p);
      view->configurePlotFontDefaults(p);
      view->appendToLayout(CurvePlacement::Auto, p, 0);
    }
    Target target;
    target.item = p;
    return target;
  };
  r.add(documented(plot));
  addViewItemTypes(r);
}

}  // namespace

/***************************************************************************/
/* images                                                                  */
/***************************************************************************/

// snake_case names of kst's palettes, e.g. "Spectrum (Cyclical)" ->
// "spectrum_cyclical".
QString paletteKey(const QString &name) {
  QString s = name.toLower();
  s.replace(QRegularExpression(QStringLiteral("[^a-z0-9]+")), QStringLiteral("_"));
  while (s.startsWith(QLatin1Char('_'))) s.remove(0, 1);
  while (s.endsWith(QLatin1Char('_'))) s.chop(1);
  if (s == QLatin1String("kst_grayscale")) {
    return QStringLiteral("grayscale");
  }
  return s;
}

const QStringList &paletteNames() {
  static const QStringList names = Palette::getPaletteList();
  return names;
}

QStringList paletteKeys() {
  QStringList keys;
  for (const QString &n : paletteNames()) {
    keys << paletteKey(n);
  }
  return keys;
}

// An image's whole configuration: Image only changes it as a whole.
struct ImageConfig {
  MatrixPtr matrix;
  double lower, upper;
  bool autoZ;
  QString palette;
  int numContours;
  QColor contourColor;
  int contourWeight;
  bool hasColor, hasContours;
};

// Image has no "neither" state; a request that asks for it is refused by
// the type's check, after all its props were applied.  Until then the
// request's later props see neither.
const char NeitherMapProperty[] = "kstIpcNeitherMap";

ImageConfig imageConfig(ImagePtr im) {
  ImageConfig c{im->matrix(), im->lowerThreshold(), im->upperThreshold(), im->autoThreshold(),
                im->paletteName(), im->numContourLines(), im->contourColor(), im->contourWeight(),
                im->hasColorMap(), im->hasContourMap()};
  if (im->property(NeitherMapProperty).toBool()) {
    c.hasColor = c.hasContours = false;
  }
  return c;
}

void applyImageConfig(ImagePtr im, const ImageConfig &c) {
  im->setProperty(NeitherMapProperty, !c.hasColor && !c.hasContours);
  if (!c.hasColor && !c.hasContours) {
    return;
  }
  if (c.hasColor && c.hasContours) {
    im->changeToColorAndContour(c.matrix, c.lower, c.upper, c.autoZ, c.palette, c.numContours,
                                c.contourColor, c.contourWeight);
  } else if (c.hasContours) {
    im->changeToContourOnly(c.matrix, c.numContours, c.contourColor, c.contourWeight);
    im->setLowerThreshold(c.lower);
    im->setUpperThreshold(c.upper);
    im->setAutoThreshold(c.autoZ);
    im->setPalette(c.palette);
  } else {
    // Keeps the contour settings for when contours are turned on again.
    im->changeToColorAndContour(c.matrix, c.lower, c.upper, c.autoZ, c.palette, c.numContours,
                                c.contourColor, c.contourWeight);
    im->changeToColorOnly(c.matrix, c.lower, c.upper, c.autoZ, c.palette);
  }
}

using ImageField = std::function<void(ImageConfig &, const Value &)>;

PropInfo imageProp(const QString &name, const TypeDesc &type, std::function<QJsonValue(const ImageConfig &)> get,
                   ImageField set, const QJsonValue &def, const QString &doc) {
  return rw(name, type,
    [get](const Target &target) { return get(imageConfig(as<Image>(target))); },
    [set](Context &, const Target &target, const Value &v) {
      ImagePtr im = as<Image>(target);
      ImageConfig c = imageConfig(im);
      set(c, v);
      applyImageConfig(im, c);
    }, def, doc);
}

void addImage(Registry &r) {
  TypeInfo image;
  image.name = QStringLiteral("image");
  image.inherits = QStringLiteral("relation");
  image.prefix = QStringLiteral("I");
  image.doc = QStringLiteral("A matrix shown as a colour map, contours, or both. Add it to a plot with plot.add.");
  image.matches = [](const Target &target) { return bool(as<Image>(target)); };
  image.props << required(imageProp(QStringLiteral("matrix"), TypeDesc::handle(QStringLiteral("matrix")),
    [](const ImageConfig &c) { return handleOf(c.matrix); },
    [](ImageConfig &c, const Value &v) { c.matrix = as<Matrix>(v.target); },
    QJsonValue(QJsonValue::Undefined), QStringLiteral("The matrix shown.")));
  image.props << imageProp(QStringLiteral("has_color_map"), t(K::Bool),
    [](const ImageConfig &c) { return c.hasColor; },
    [](ImageConfig &c, const Value &v) { c.hasColor = v.b; },
    true, QStringLiteral("Show the values as colours (with palette)."));
  const QStringList keys = paletteKeys();
  image.props << imageProp(QStringLiteral("palette"), TypeDesc::enumOf(keys),
    [](const ImageConfig &c) {
      const QString k = paletteKey(c.palette);
      return QJsonValue(k);
    },
    [](ImageConfig &c, const Value &v) { c.palette = paletteNames().value(paletteKeys().indexOf(v.s)); },
    keys.value(0), QStringLiteral("The colour palette."));
  image.props << imageProp(QStringLiteral("z_range"), t(K::Range),
    [](const ImageConfig &c) { return range(c.lower, c.upper); },
    [](ImageConfig &c, const Value &v) {
      if (!std::isfinite(v.x) || !std::isfinite(v.y)) {
        fail(ErrorCode::InvalidParams, QStringLiteral("'z_range' must be two finite numbers"),
             paramData(QStringLiteral("z_range")));
      }
      c.lower = v.x;
      c.upper = v.y;
      c.autoZ = false;
    }, QJsonValue(QJsonValue::Undefined),
    QStringLiteral("Values mapped to the ends of the palette. Setting it turns z_auto off."));
  image.props << imageProp(QStringLiteral("z_auto"), t(K::Bool),
    [](const ImageConfig &c) { return c.autoZ; },
    [](ImageConfig &c, const Value &v) { c.autoZ = v.b; },
    true, QStringLiteral("The colour scale follows the data's minimum and maximum at every update."));
  image.props << imageProp(QStringLiteral("has_contours"), t(K::Bool),
    [](const ImageConfig &c) { return c.hasContours; },
    [](ImageConfig &c, const Value &v) { c.hasContours = v.b; },
    false, QStringLiteral("Draw contour lines."));
  image.props << imageProp(QStringLiteral("num_contours"), t(K::Int),
    [](const ImageConfig &c) { return c.numContours; },
    [](ImageConfig &c, const Value &v) {
      requireAtLeast(v, 1, QStringLiteral("num_contours"));
      c.numContours = int(qMin<qint64>(v.i, 1000));
    }, 10, QStringLiteral("Number of contour levels, evenly spaced."));
  image.props << imageProp(QStringLiteral("contour_color"), t(K::Color),
    [](const ImageConfig &c) { return encodeColor(c.contourColor); },
    [](ImageConfig &c, const Value &v) { c.contourColor = v.color; },
    QStringLiteral("#ff0000"), QStringLiteral("Colour of the contour lines."));
  image.props << imageProp(QStringLiteral("contour_width"), t(K::Int),
    [](const ImageConfig &c) { return c.contourWeight; },
    [](ImageConfig &c, const Value &v) {
      requireAtLeast(v, -1, QStringLiteral("contour_width"));
      c.contourWeight = int(qMin<qint64>(v.i, 100));
    }, 0, QStringLiteral("Width of the contour lines; -1 makes it vary with the level."));

  MethodInfo smart;
  smart.name = QStringLiteral("z_range_spike_insensitive");
  smart.doc = QStringLiteral("Sets z_range once from the data, ignoring the given fraction of outliers at "
                             "each end (the dialog's Smart button). Turns z_auto off.");
  ArgInfo fraction;
  fraction.name = QStringLiteral("fraction");
  fraction.type = t(K::Float);
  fraction.def = 0.005;
  fraction.doc = QStringLiteral("Fraction of the pixels ignored at each end, 0 to 0.5.");
  smart.args << fraction;
  smart.call = [](Context &, const Target &target, const QHash<QString, Value> &args) {
    const double f = args.contains(QStringLiteral("fraction")) ? args.value(QStringLiteral("fraction")).d : 0.005;
    if (!(f > 0 && f < 0.5)) {
      fail(ErrorCode::InvalidParams, QStringLiteral("'fraction' must be between 0 and 0.5"),
           paramData(QStringLiteral("fraction")));
    }
    ImagePtr im = as<Image>(target);
    im->writeLock();
    im->setThresholdToSpikeInsensitive(f);
    im->registerChange();
    im->unlock();
    return QJsonValue();
  };
  image.methods << smart;

  image.create = [](Context &ctx, const QHash<QString, Value> &props) {
    ImagePtr im = ctx.store->createObject<Image>();
    MatrixPtr m = as<Matrix>(props.value(QStringLiteral("matrix")).target);
    im->writeLock();
    im->changeToColorAndContour(m, 0.0, 1.0, true, paletteNames().value(0), 10, QColor(Qt::red), 0);
    im->changeToColorOnly(m, 0.0, 1.0, true, paletteNames().value(0));
    im->registerChange();
    im->unlock();
    Target target;
    target.object = im;
    return target;
  };
  image.check = [](const Target &target) {
    ImagePtr im = as<Image>(target);
    const bool neither = im->property(NeitherMapProperty).toBool();
    im->setProperty(NeitherMapProperty, false);
    if (neither) {
      fail(ErrorCode::InvalidParams, QStringLiteral("an image needs has_color_map or has_contours"),
           paramData(QStringLiteral("has_color_map")));
    }
  };
  r.add(documented(image));
}

void registerTypes(Registry &registry) {
  addObject(registry);
  addDataSource(registry);
  addIpcSource(registry);
  addSourceOptions(registry);
  addVectors(registry);
  addScalarsAndStrings(registry);
  addMatrices(registry);
  addDataObjects(registry);
  registerPluginTypes(registry);
  addRelations(registry);
  addImage(registry);
  addViewItems(registry);
}

}
}

// vim: ts=2 sw=2 et
