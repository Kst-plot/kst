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

#include "ipcstreamsource.h"

#include "datasourcepluginmanager.h"
#include "datavector.h"
#include "objectstore.h"
#include "scalar.h"
#include "string_kst.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace Kst {
namespace Ipc {

const QString StreamSource::Type = QStringLiteral("IPC Stream");

static const QString IndexField = QStringLiteral("INDEX");

namespace {

class StreamVector : public DataSource::DataInterface<DataVector> {
  public:
    explicit StreamVector(StreamSource &s) : _s(s) {}
    int read(const QString &name, DataVector::ReadInfo &info) override {
      const qint64 start = qint64(info.startingFrame);
      const bool single = info.singleSample || info.numberOfFrames < 0;
      const qint64 n = single ? -1 : qint64(info.numberOfFrames);
      if (name == IndexField) {
        const qint64 end = std::min(single ? start + 1 : start + n, _s.frames());
        qint64 k = 0;
        for (qint64 f = start; f < end; ++f) {
          info.data[k++] = double(f);
        }
        return int(k);
      }
      return _s.stream()->readVector(_s.run(), vectorIndex(name), info.data, start, n, _s.frames());
    }
    QStringList list() const override {
      QStringList l{IndexField};
      for (const StreamField &f : _s.layout().fields) {
        if (!f.matrix) {
          l << f.name;
        }
      }
      return l;
    }
    bool isListComplete() const override { return true; }
    bool isValid(const QString &name) const override { return name == IndexField || vectorIndex(name) >= 0; }
    const DataVector::DataInfo dataInfo(const QString &name, double = 0) const override {
      if (name == IndexField) {
        return DataVector::DataInfo(double(_s.frames()), 1);
      }
      const int i = vectorIndex(name);
      if (i < 0) {
        return DataVector::DataInfo();
      }
      return DataVector::DataInfo(double(_s.frames()), _s.layout().fields.at(i).spf);
    }
    void setDataInfo(const QString &, const DataVector::DataInfo &) override {}
    QMap<QString, double> metaScalars(const QString &) override { return {}; }
    QMap<QString, QString> metaStrings(const QString &name) override {
      const int i = vectorIndex(name);
      if (i < 0) {
        return {};
      }
      const StreamField &f = _s.layout().fields.at(i);
      QMap<QString, QString> m;
      if (!f.quantity.isEmpty()) {
        m.insert(QStringLiteral("quantity"), f.quantity);
      }
      if (!f.units.isEmpty()) {
        m.insert(QStringLiteral("units"), f.units);
      }
      return m;
    }
  private:
    int vectorIndex(const QString &name) const {
      const int i = _s.layout().indexOf(name);
      return (i >= 0 && !_s.layout().fields.at(i).matrix) ? i : -1;
    }
    StreamSource &_s;
};

class StreamMatrix : public DataSource::DataInterface<DataMatrix> {
  public:
    explicit StreamMatrix(StreamSource &s) : _s(s) {}
    int read(const QString &name, DataMatrix::ReadInfo &info) override {
      if (info.skip > 0) {
        return -9999;   // DataMatrix falls back to reading pixel by pixel
      }
      const int i = matrixIndex(name);
      const qint64 requested = qint64(info.xNumSteps) * info.yNumSteps;
      MatrixData *data = info.data;
      if (!data || !data->z) {
        return 0;
      }
      if (i >= 0) {
        const StreamField &f = _s.layout().fields.at(i);
        data->xMin = f.xMin + info.xStart * f.xStep;
        data->yMin = f.yMin + info.yStart * f.yStep;
        data->xStepSize = f.xStep;
        data->yStepSize = f.yStep;
      } else {
        data->xMin = info.xStart;
        data->yMin = info.yStart;
        data->xStepSize = data->yStepSize = 1;
      }
      int n = 0;
      if (i >= 0 && info.xNumSteps > 0 && info.yNumSteps > 0) {
        n = _s.stream()->readMatrix(_s.run(), i, info.frame, _s.frames(), info.xStart, info.yStart,
                                    info.xNumSteps, info.yNumSteps, data->z);
      }
      if (n == 0 && requested > 0 && requested <= std::numeric_limits<int>::max()) {
        // a dropped frame (or none): NaN
        std::fill_n(data->z, int(requested), std::numeric_limits<double>::quiet_NaN());
      }
      return n;
    }
    QStringList list() const override {
      QStringList l;
      for (const StreamField &f : _s.layout().fields) {
        if (f.matrix) {
          l << f.name;
        }
      }
      return l;
    }
    bool isListComplete() const override { return true; }
    bool isValid(const QString &name) const override { return matrixIndex(name) >= 0; }
    const DataMatrix::DataInfo dataInfo(const QString &name, double frame = 0) const override {
      if (!std::isfinite(frame) || frame < -1 || frame >= 9.0e18) {
        return DataMatrix::DataInfo();
      }
      return _s.matrixDataInfo(name, qint64(frame));
    }
    void setDataInfo(const QString &, const DataMatrix::DataInfo &) override {}
    QMap<QString, double> metaScalars(const QString &) override { return {}; }
    QMap<QString, QString> metaStrings(const QString &name) override {
      const int i = matrixIndex(name);
      if (i < 0) {
        return {};
      }
      const StreamField &f = _s.layout().fields.at(i);
      QMap<QString, QString> m;
      auto put = [&](const char *key, const QString &v) {
        if (!v.isEmpty()) {
          m.insert(QString::fromLatin1(key), v);
        }
      };
      put("z_quantity", f.quantity);
      put("z_units", f.units);
      put("x_quantity", f.xQuantity);
      put("x_units", f.xUnits);
      put("y_quantity", f.yQuantity);
      put("y_units", f.yUnits);
      return m;
    }
  private:
    int matrixIndex(const QString &name) const {
      const int i = _s.layout().indexOf(name);
      return (i >= 0 && _s.layout().fields.at(i).matrix) ? i : -1;
    }
    StreamSource &_s;
};

class StreamScalar : public DataSource::DataInterface<DataScalar> {
  public:
    explicit StreamScalar(StreamSource &s) : _s(s) {}
    int read(const QString &name, DataScalar::ReadInfo &info) override {
      if (!_s.layout().scalars.contains(name)) {
        return 0;
      }
      *info.value = _s.layout().scalars.value(name);
      return 1;
    }
    QStringList list() const override { return _s.layout().scalars.keys(); }
    bool isListComplete() const override { return true; }
    bool isValid(const QString &name) const override { return _s.layout().scalars.contains(name); }
    const DataScalar::DataInfo dataInfo(const QString &, double = 0) const override { return {}; }
    void setDataInfo(const QString &, const DataScalar::DataInfo &) override {}
    QMap<QString, double> metaScalars(const QString &) override { return {}; }
    QMap<QString, QString> metaStrings(const QString &) override { return {}; }
  private:
    StreamSource &_s;
};

class StreamString : public DataSource::DataInterface<DataString> {
  public:
    explicit StreamString(StreamSource &s) : _s(s) {}
    int read(const QString &name, DataString::ReadInfo &info) override {
      if (!_s.layout().strings.contains(name)) {
        return 0;
      }
      *info.value = _s.layout().strings.value(name);
      return 1;
    }
    QStringList list() const override { return _s.layout().strings.keys(); }
    bool isListComplete() const override { return true; }
    bool isValid(const QString &name) const override { return _s.layout().strings.contains(name); }
    const DataString::DataInfo dataInfo(const QString &, double = 0) const override { return {}; }
    void setDataInfo(const QString &, const DataString::DataInfo &) override {}
    QMap<QString, double> metaScalars(const QString &) override { return {}; }
    QMap<QString, QString> metaStrings(const QString &) override { return {}; }
  private:
    StreamSource &_s;
};

}

StreamSource::StreamSource(ObjectStore *store, QSettings *cfg, const QString &filename, const QString &type)
    : DataSource(store, cfg, filename, type) {
  setInterface(new StreamVector(*this));
  setInterface(new StreamMatrix(*this));
  setInterface(new StreamScalar(*this));
  setInterface(new StreamString(*this));
  const QString name = streamNameFromPath(filename);
  _valid = !name.isEmpty();
  _stream = StreamRegistry::self()->findOrCreate(_valid ? name : QStringLiteral("invalid"));
  takeLayout();
  const Stream::Info i = _stream->info();
  _frames = i.frameCount;
  _producer = i.producer;
  // "File" mode is the stream's own notifications: no file watcher.
  startUpdating(File);
}

StreamSource::~StreamSource() {
  _stream.reset();
  StreamRegistry::self()->scheduleCollect();
}

void StreamSource::startUpdating(UpdateCheckType updateType, const QString &file) {
  if (updateType == File) {
    setUpdateType(File);
    resetFileWatcher();
  } else {
    DataSource::startUpdating(updateType, file);
  }
}

void StreamSource::takeLayout() {
  _run = _stream->run();
  _layout = _stream->layout();
  _indexFieldProps.clear();   // recomputed from the new field list
}

void StreamSource::syncSlavePrimitives() {
  if (!store()) {
    return;
  }
  QSet<QString> haveScalars, haveStrings;
  for (const PrimitivePtr &p : std::as_const(slavePrimitives)) {
    if (ScalarPtr s = kst_cast<Scalar>(p)) {
      haveScalars.insert(s->slaveName());
      s->setValue(_layout.scalars.value(s->slaveName(), std::numeric_limits<double>::quiet_NaN()));
    } else if (StringPtr s = kst_cast<String>(p)) {
      haveStrings.insert(s->slaveName());
      s->setValue(_layout.strings.value(s->slaveName()));
    }
  }
  DataSourcePtr self(this);
  for (auto it = _layout.scalars.constBegin(); it != _layout.scalars.constEnd(); ++it) {
    if (!haveScalars.contains(it.key())) {
      ScalarPtr s = store()->createObject<Scalar>();
      s->setProvider(self);
      s->setSlaveName(it.key());
      s->setValue(it.value());
      slavePrimitives.append(s);
    }
  }
  for (auto it = _layout.strings.constBegin(); it != _layout.strings.constEnd(); ++it) {
    if (!haveStrings.contains(it.key())) {
      StringPtr s = store()->createObject<String>();
      s->setProvider(self);
      s->setSlaveName(it.key());
      s->setValue(it.value());
      slavePrimitives.append(s);
    }
  }
}

Object::UpdateType StreamSource::internalDataSourceUpdate() {
  const Stream::Info i = _stream->info();
  UpdateType r = NoChange;
  if (i.run != _run) {
    const bool hadRun = _run != 0;
    takeLayout();
    syncSlavePrimitives();
    _frames = i.frameCount;
    if (hadRun && store()) {
      // A new run: like a file that was truncated and rewritten.  Its
      // vectors start over (what the data manager's Reload does), also
      // when samples per frame changed.
      for (DataVectorPtr v : store()->getObjects<DataVector>()) {
        if (v->dataSource().data() == this) {
          v->writeLock();
          v->reset();
          v->unlock();
        }
      }
    }
    r = Updated;
  } else if (i.frameCount != _frames) {
    _frames = i.frameCount;
    r = Updated;
  }
  if (i.producer != _producer) {
    _producer = i.producer;
    r = Updated;
  }
  return r;
}

QString StreamSource::descriptionTip() const {
  const Stream::Info i = _stream->info();
  QString tip = tr("IPC data source %1\n").arg(_stream->name());
  if (!i.initialized) {
    return tip + tr("No producer has opened it yet.");
  }
  tip += i.producer ? tr("Producer connected\n") : tr("No producer connected\n");
  tip += tr("Frames %1 to %2 (run %3)").arg(i.firstFrame).arg(i.frameCount).arg(i.run);
  return tip;
}

bool StreamSource::isImageStream(QString field) {
  const int i = _layout.indexOf(field);
  return i >= 0 && _layout.fields.at(i).matrix;
}

DataMatrix::DataInfo StreamSource::matrixDataInfo(const QString &field, qint64 frame) const {
  DataMatrix::DataInfo info;
  const int i = _layout.indexOf(field);
  if (i < 0 || !_layout.fields.at(i).matrix) {
    return info;
  }
  info.frameCount = _frames;
  if (frame < 0) {
    frame = _frames - 1;
  }
  int w = 0, h = 0;
  _stream->matrixSize(_run, i, frame, _frames, &w, &h);
  if (w == 0 || h == 0) {
    w = h = (frame >= 0 && frame < _frames) ? 1 : 0;   // a dropped frame: one NaN pixel
  }
  info.xSize = w;
  info.ySize = h;
  return info;
}

qint64 StreamSource::matrixFrameCount(const QString &field) const {
  const int i = _layout.indexOf(field);
  return (i >= 0 && _layout.fields.at(i).matrix) ? _frames : 0;
}

/***************************************************************************/
/* Plugin                                                                  */
/***************************************************************************/

QString StreamSourcePlugin::pluginName() const { return tr("IPC Stream Reader"); }

QString StreamSourcePlugin::pluginDescription() const {
  return tr("In-memory data streamed into kst by a client over its scripting interface (IPC:<name>)");
}

DataSource *StreamSourcePlugin::create(ObjectStore *store, QSettings *cfg, const QString &filename,
                                       const QString &type, const QDomElement &) const {
  return new StreamSource(store, cfg, filename, type);
}

static StreamLayout layoutFor(const QString &filename) {
  StreamPtr s = StreamRegistry::self()->find(streamNameFromPath(filename));
  return s ? s->layout() : StreamLayout();
}

QStringList StreamSourcePlugin::matrixList(QSettings *, const QString &filename, const QString &,
                                           QString *typeSuggestion, bool *complete) const {
  if (typeSuggestion) *typeSuggestion = StreamSource::Type;
  if (complete) *complete = true;
  QStringList l;
  for (const StreamField &f : layoutFor(filename).fields) {
    if (f.matrix) l << f.name;
  }
  return l;
}

QStringList StreamSourcePlugin::fieldList(QSettings *, const QString &filename, const QString &,
                                          QString *typeSuggestion, bool *complete) const {
  if (typeSuggestion) *typeSuggestion = StreamSource::Type;
  if (complete) *complete = true;
  QStringList l{IndexField};
  for (const StreamField &f : layoutFor(filename).fields) {
    if (!f.matrix) l << f.name;
  }
  return l;
}

QStringList StreamSourcePlugin::scalarList(QSettings *, const QString &filename, const QString &,
                                           QString *typeSuggestion, bool *complete) const {
  if (typeSuggestion) *typeSuggestion = StreamSource::Type;
  if (complete) *complete = true;
  return layoutFor(filename).scalars.keys();
}

QStringList StreamSourcePlugin::stringList(QSettings *, const QString &filename, const QString &,
                                           QString *typeSuggestion, bool *complete) const {
  if (typeSuggestion) *typeSuggestion = StreamSource::Type;
  if (complete) *complete = true;
  return layoutFor(filename).strings.keys();
}

int StreamSourcePlugin::understands(QSettings *, const QString &filename) const {
  return streamNameFromPath(filename).isEmpty() ? 0 : 100;
}

bool StreamSourcePlugin::isNonFileSource(const QString &identifier) const {
  return !streamNameFromPath(identifier).isEmpty();
}

void registerStreamSource() {
  static bool done = false;
  if (!done) {
    done = true;
    DataSourcePluginManager::registerBuiltinPlugin(new StreamSourcePlugin);
  }
}

}
}

// vim: ts=2 sw=2 et
