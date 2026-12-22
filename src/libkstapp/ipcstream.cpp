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

#include "ipcstream.h"

#include "interactive.h"
#include "ipcprotocol.h"
#include "updatemanager.h"

#include <QJsonArray>
#include <QMutexLocker>
#include <QRegularExpression>
#include <QSet>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

#include <unistd.h>

namespace Kst {
namespace Ipc {

/***************************************************************************/
/* dtypes                                                                  */
/***************************************************************************/

bool parseDtype(const QString &name, Dtype *out) {
  static const QHash<QString, Dtype> map{
    {QStringLiteral("f8"), Dtype::F8}, {QStringLiteral("f4"), Dtype::F4}, {QStringLiteral("i8"), Dtype::I8},
    {QStringLiteral("i4"), Dtype::I4}, {QStringLiteral("i2"), Dtype::I2}, {QStringLiteral("i1"), Dtype::I1},
    {QStringLiteral("u8"), Dtype::U8}, {QStringLiteral("u4"), Dtype::U4}, {QStringLiteral("u2"), Dtype::U2},
    {QStringLiteral("u1"), Dtype::U1}};
  auto it = map.constFind(name);
  if (it == map.constEnd()) {
    return false;
  }
  *out = it.value();
  return true;
}

QString dtypeName(Dtype d) {
  switch (d) {
    case Dtype::F8: return QStringLiteral("f8");
    case Dtype::F4: return QStringLiteral("f4");
    case Dtype::I8: return QStringLiteral("i8");
    case Dtype::I4: return QStringLiteral("i4");
    case Dtype::I2: return QStringLiteral("i2");
    case Dtype::I1: return QStringLiteral("i1");
    case Dtype::U8: return QStringLiteral("u8");
    case Dtype::U4: return QStringLiteral("u4");
    case Dtype::U2: return QStringLiteral("u2");
    case Dtype::U1: return QStringLiteral("u1");
  }
  return QString();
}

int elementSize(Dtype d) {
  switch (d) {
    case Dtype::F8: case Dtype::I8: case Dtype::U8: return 8;
    case Dtype::F4: case Dtype::I4: case Dtype::U4: return 4;
    case Dtype::I2: case Dtype::U2: return 2;
    case Dtype::I1: case Dtype::U1: return 1;
  }
  return 0;
}

template <typename T>
static void convertRun(const char *in, qint64 n, double *out) {
  for (qint64 i = 0; i < n; ++i) {
    T v;
    std::memcpy(&v, in + i * qint64(sizeof(T)), sizeof(T));
    out[i] = double(v);
  }
}

// Converts n little-endian elements to doubles.  (kst runs on little-endian
// machines only.)
static void toDoubles(Dtype d, const char *in, qint64 n, double *out) {
  switch (d) {
    case Dtype::F8: std::memcpy(out, in, size_t(n) * 8); break;
    case Dtype::F4: convertRun<float>(in, n, out); break;
    case Dtype::I8: convertRun<qint64>(in, n, out); break;
    case Dtype::I4: convertRun<qint32>(in, n, out); break;
    case Dtype::I2: convertRun<qint16>(in, n, out); break;
    case Dtype::I1: convertRun<qint8>(in, n, out); break;
    case Dtype::U8: convertRun<quint64>(in, n, out); break;
    case Dtype::U4: convertRun<quint32>(in, n, out); break;
    case Dtype::U2: convertRun<quint16>(in, n, out); break;
    case Dtype::U1: convertRun<quint8>(in, n, out); break;
  }
}

template <typename T>
static bool putInt(double v, char *out) {
  if (!std::isfinite(v) || v != std::floor(v) || v < double(std::numeric_limits<T>::min())
      || v > double(std::numeric_limits<T>::max())) {
    return false;
  }
  const T t = T(v);
  std::memcpy(out, &t, sizeof(T));
  return true;
}

// Stores a JSON number as one element; false if it does not fit.
static bool fromDouble(Dtype d, double v, char *out) {
  switch (d) {
    case Dtype::F8: std::memcpy(out, &v, 8); return true;
    case Dtype::F4: { const float f = float(v); std::memcpy(out, &f, 4); return true; }
    case Dtype::I8: return putInt<qint64>(v, out);
    case Dtype::I4: return putInt<qint32>(v, out);
    case Dtype::I2: return putInt<qint16>(v, out);
    case Dtype::I1: return putInt<qint8>(v, out);
    case Dtype::U8: return putInt<quint64>(v, out);
    case Dtype::U4: return putInt<quint32>(v, out);
    case Dtype::U2: return putInt<quint16>(v, out);
    case Dtype::U1: return putInt<quint8>(v, out);
  }
  return false;
}

int StreamLayout::indexOf(const QString &field) const {
  for (int i = 0; i < fields.size(); ++i) {
    if (fields.at(i).name == field) {
      return i;
    }
  }
  return -1;
}

qint64 defaultBufferBytes() {
  const qint64 gib = 1024ll * 1024 * 1024;
  const long pages = sysconf(_SC_PHYS_PAGES);
  const long pageSize = sysconf(_SC_PAGE_SIZE);
  if (pages > 0 && pageSize > 0) {
    return std::min(gib, qint64(pages) * pageSize / 4);
  }
  return gib;
}

/***************************************************************************/
/* Stream                                                                  */
/***************************************************************************/

Stream::Stream(const QString &name) : _name(name) {}
Stream::~Stream() = default;

Stream::Info Stream::info() const {
  QMutexLocker lock(&_mutex);
  Info i;
  i.initialized = _initialized;
  i.producer = _producer;
  i.run = _run;
  i.frameCount = _frameCount;
  i.firstFrame = _firstFrame;
  i.bufferFrames = _layout.bufferFrames;
  i.bufferBytes = _layout.bufferBytes;
  i.used = heldBytesLocked();
  return i;
}

StreamLayout Stream::layout() const {
  QMutexLocker lock(&_mutex);
  return _layout;
}

qint64 Stream::run() const {
  QMutexLocker lock(&_mutex);
  return _run;
}

quint64 Stream::producer() const {
  QMutexLocker lock(&_mutex);
  return _producer;
}

void Stream::setProducer(quint64 producer) {
  QMutexLocker lock(&_mutex);
  _producer = producer;
}

void Stream::initialize(const StreamLayout &layout, quint64 producer) {
  QMutexLocker lock(&_mutex);
  _initialized = true;
  _producer = producer;
  ++_run;
  _layout = layout;
  _frameCount = 0;
  _firstFrame = 0;
  _base = 0;
  _matrixBytes = 0;
  _vectors.assign(size_t(layout.fields.size()), VectorStore());
  _matrices.assign(size_t(layout.fields.size()), std::deque<MatrixFrame>());
  _vectorBytesPerFrame = 0;
  for (int i = 0; i < layout.fields.size(); ++i) {
    const StreamField &f = layout.fields.at(i);
    if (!f.matrix) {
      _vectors[size_t(i)].bytesPerFrame = f.spf * elementSize(f.dtype);
      _vectorBytesPerFrame += _vectors[size_t(i)].bytesPerFrame;
    }
  }
  // Chunks of about 256 KiB of all vector fields together.
  _chunkFrames = _vectorBytesPerFrame > 0 ? std::max<qint64>(1, (256 * 1024) / _vectorBytesPerFrame) : 1;
  if (_layout.bufferFrames > 0) {
    _chunkFrames = std::min(_chunkFrames, std::max<qint64>(1, _layout.bufferFrames));
  }
}

void Stream::clear() {
  QMutexLocker lock(&_mutex);
  _initialized = false;
  _producer = 0;
  ++_run;
  _layout = StreamLayout();
  _frameCount = _firstFrame = _base = 0;
  _matrixBytes = _vectorBytesPerFrame = 0;
  _chunkFrames = 1;
  _vectors.clear();
  _matrices.clear();
}

qint64 Stream::heldBytesLocked() const {
  return (_frameCount - _firstFrame) * _vectorBytesPerFrame + _matrixBytes;
}

void Stream::evictLocked() {
  qint64 newFirst = _firstFrame;
  bool hasMatrices = false;
  for (const StreamField &f : _layout.fields) {
    hasMatrices = hasMatrices || f.matrix;
  }
  auto dropFrontMatrices = [&]() {
    for (int i = 0; i < _layout.fields.size(); ++i) {
      if (_layout.fields.at(i).matrix && !_matrices[size_t(i)].empty()) {
        _matrixBytes -= _matrices[size_t(i)].front().bytes.size();
        _matrices[size_t(i)].pop_front();
      }
    }
  };
  if (_layout.bufferFrames > 0) {
    newFirst = std::max(newFirst, _frameCount - _layout.bufferFrames);
  } else if (!hasMatrices) {
    const qint64 maxFrames = std::max<qint64>(1, _layout.bufferBytes / std::max<qint64>(1, _vectorBytesPerFrame));
    newFirst = std::max(newFirst, _frameCount - maxFrames);
  } else {
    while (_frameCount - _firstFrame > 1 && heldBytesLocked() > _layout.bufferBytes) {
      dropFrontMatrices();
      ++_firstFrame;
    }
    newFirst = _firstFrame;
  }
  while (_firstFrame < newFirst) {
    dropFrontMatrices();
    ++_firstFrame;
  }
  while (_firstFrame - _base >= _chunkFrames) {
    for (VectorStore &v : _vectors) {
      if (!v.chunks.empty()) {
        v.chunks.pop_front();
      }
    }
    _base += _chunkFrames;
  }
}

qint64 Stream::append(const StreamAppend &a) {
  QMutexLocker lock(&_mutex);
  if (int(a.fields.size()) != _layout.fields.size()) {
    return -1;
  }
  qint64 done = 0;
  while (done < a.frames) {
    const qint64 offset = _frameCount - _base;
    const qint64 chunk = offset / _chunkFrames;
    const qint64 inChunk = offset % _chunkFrames;
    const qint64 take = std::min(a.frames - done, _chunkFrames - inChunk);
    for (int i = 0; i < _layout.fields.size(); ++i) {
      if (_layout.fields.at(i).matrix) {
        for (qint64 k = done; k < done + take; ++k) {
          const StreamAppend::Matrix &m = a.fields[size_t(i)].matrices.at(int(k));
          _matrices[size_t(i)].push_back(MatrixFrame{m.height, m.width, m.bytes});
          _matrixBytes += m.bytes.size();
        }
        continue;
      }
      VectorStore &v = _vectors[size_t(i)];
      while (qint64(v.chunks.size()) <= chunk) {
        v.chunks.emplace_back(int(_chunkFrames * v.bytesPerFrame), Qt::Uninitialized);
      }
      std::memcpy(v.chunks[size_t(chunk)].data() + inChunk * v.bytesPerFrame,
                  a.fields[size_t(i)].bytes.constData() + done * v.bytesPerFrame,
                  size_t(take * v.bytesPerFrame));
    }
    _frameCount += take;
    done += take;
    evictLocked();
  }
  return _frameCount;
}

int Stream::readVector(qint64 run, int field, double *out, qint64 start, qint64 n, qint64 limit) const {
  QMutexLocker lock(&_mutex);
  if (run != _run || field < 0 || field >= _layout.fields.size() || _layout.fields.at(field).matrix
      || start < 0) {
    return 0;
  }
  const StreamField &f = _layout.fields.at(field);
  const VectorStore &v = _vectors[size_t(field)];
  const int esize = elementSize(f.dtype);
  const qint64 end0 = std::min(limit, _frameCount);
  const bool single = n < 0;
  const qint64 end = single ? std::min(start + 1, end0) : std::min(start + n, end0);
  if (end <= start) {
    return 0;
  }
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const qint64 perFrame = single ? 1 : f.spf;
  qint64 written = 0;
  qint64 frame = start;
  // Dropped frames read as NaN.
  if (frame < _firstFrame) {
    const qint64 k = std::min(end, _firstFrame) - frame;
    std::fill_n(out, k * perFrame, nan);
    written += k * perFrame;
    frame += k;
  }
  while (frame < end) {
    const qint64 offset = frame - _base;
    const qint64 chunk = offset / _chunkFrames;
    const qint64 inChunk = offset % _chunkFrames;
    const qint64 k = std::min(end - frame, _chunkFrames - inChunk);
    const char *src = v.chunks[size_t(chunk)].constData() + inChunk * v.bytesPerFrame;
    if (single) {
      toDoubles(f.dtype, src, 1, out + written);
      written += 1;
    } else {
      toDoubles(f.dtype, src, k * f.spf, out + written);
      written += k * f.spf;
    }
    Q_UNUSED(esize)
    frame += k;
  }
  return int(written);
}

void Stream::matrixSize(qint64 run, int field, qint64 frame, qint64 limit, int *width, int *height) const {
  QMutexLocker lock(&_mutex);
  *width = *height = 0;
  if (run != _run || field < 0 || field >= _layout.fields.size() || !_layout.fields.at(field).matrix
      || frame < _firstFrame || frame >= std::min(limit, _frameCount)) {
    return;
  }
  const MatrixFrame &m = _matrices[size_t(field)].at(size_t(frame - _firstFrame));
  *width = m.width;
  *height = m.height;
}

int Stream::readMatrix(qint64 run, int field, qint64 frame, qint64 limit, int x0, int y0, int nx, int ny,
                       double *z) const {
  QMutexLocker lock(&_mutex);
  if (run != _run || field < 0 || field >= _layout.fields.size() || !_layout.fields.at(field).matrix
      || frame < _firstFrame || frame >= std::min(limit, _frameCount) || x0 < 0 || y0 < 0) {
    return 0;
  }
  const Dtype d = _layout.fields.at(field).dtype;
  const int esize = elementSize(d);
  const MatrixFrame &m = _matrices[size_t(field)].at(size_t(frame - _firstFrame));
  if (x0 >= m.width || y0 >= m.height) {
    return 0;
  }
  const int w = std::min(nx, m.width - x0);
  const int h = std::min(ny, m.height - y0);
  int copied = 0;
  // kst stores z x-major (z[x * h + y]); IPC matrices are row-major with row 0 at y_min.
  for (int x = 0; x < w; ++x) {
    for (int y = 0; y < h; ++y) {
      toDoubles(d, m.bytes.constData() + (qint64(y0 + y) * m.width + x0 + x) * esize, 1, z + copied++);
    }
  }
  return copied;
}

/***************************************************************************/
/* Names and parsing                                                       */
/***************************************************************************/

bool validStreamName(const QString &name) {
  static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9_.\\-]{1,64}$"));
  return re.match(name).hasMatch();
}

QString streamNameFromPath(const QString &path) {
  if (!path.startsWith(QLatin1String("IPC:"))) {
    return QString();
  }
  const QString name = path.mid(4);
  return validStreamName(name) ? name : QString();
}

QString streamPath(const QString &name) {
  return QStringLiteral("IPC:") + name;
}

static QJsonObject errData(const QString &method, const QString &param) {
  QJsonObject d;
  d.insert(QStringLiteral("method"), method);
  if (!param.isEmpty()) {
    d.insert(QStringLiteral("param"), param);
  }
  return d;
}

[[noreturn]] static void bad(const QString &method, const QString &param, const QString &why) {
  fail(ErrorCode::InvalidParams, QStringLiteral("%1: %2").arg(method, why), errData(method, param));
}

static void checkKeys(const QJsonObject &o, const QStringList &known, const QString &method, const QString &where) {
  for (auto it = o.constBegin(); it != o.constEnd(); ++it) {
    if (!it.key().startsWith(QLatin1Char('$')) && !known.contains(it.key())) {
      bad(method, it.key(), QStringLiteral("unknown %1 '%2' (known: %3)").arg(where, it.key(), known.join(QStringLiteral(", "))));
    }
  }
}

static bool isInt(const QJsonValue &v, qint64 min, qint64 *out) {
  if (!v.isDouble()) {
    return false;
  }
  const double d = v.toDouble();
  if (d != std::floor(d) || d < double(min) || d > 9.007199254740992e15) {
    return false;
  }
  *out = qint64(d);
  return true;
}

StreamLayout parseLayout(const QJsonObject &params, const QString &method) {
  checkKeys(params, {QStringLiteral("name"), QStringLiteral("fields"), QStringLiteral("buffer"),
                     QStringLiteral("scalars"), QStringLiteral("strings")},
            method, QStringLiteral("parameter"));
  StreamLayout layout;
  QSet<QString> names;
  auto addName = [&](const QString &name, const QString &param) {
    if (name.isEmpty()) {
      bad(method, param, QStringLiteral("names must not be empty"));
    }
    if (name == QLatin1String("INDEX")) {
      bad(method, param, QStringLiteral("'INDEX' is reserved: every IPC data source has it (the frame number)"));
    }
    if (names.contains(name)) {
      bad(method, param, QStringLiteral("'%1' is given twice (field, scalar and string names must be unique)").arg(name));
    }
    names.insert(name);
  };

  const QJsonValue fields = params.value(QStringLiteral("fields"));
  if (!fields.isArray() || fields.toArray().isEmpty()) {
    bad(method, QStringLiteral("fields"), QStringLiteral("'fields' must be a non-empty list"));
  }
  for (const QJsonValue &fv : fields.toArray()) {
    StreamField f;
    if (fv.isString()) {
      f.name = fv.toString();
    } else if (fv.isObject()) {
      const QJsonObject o = fv.toObject();
      f.matrix = o.value(QStringLiteral("matrix")).toBool(false);
      if (o.contains(QStringLiteral("matrix")) && !o.value(QStringLiteral("matrix")).isBool()) {
        bad(method, QStringLiteral("fields"), QStringLiteral("a field's 'matrix' must be true or false"));
      }
      QStringList known{QStringLiteral("name"), QStringLiteral("matrix"), QStringLiteral("dtype"),
                        QStringLiteral("quantity"), QStringLiteral("units")};
      if (f.matrix) {
        known << QStringLiteral("x_min") << QStringLiteral("y_min") << QStringLiteral("x_step")
              << QStringLiteral("y_step") << QStringLiteral("x_quantity") << QStringLiteral("x_units")
              << QStringLiteral("y_quantity") << QStringLiteral("y_units");
      } else {
        known << QStringLiteral("spf");
      }
      checkKeys(o, known, method, f.matrix ? QStringLiteral("matrix field key") : QStringLiteral("field key"));
      if (!o.value(QStringLiteral("name")).isString()) {
        bad(method, QStringLiteral("fields"), QStringLiteral("every field needs a 'name' (a string)"));
      }
      f.name = o.value(QStringLiteral("name")).toString();
      if (o.contains(QStringLiteral("dtype"))
          && !parseDtype(o.value(QStringLiteral("dtype")).toString(), &f.dtype)) {
        bad(method, QStringLiteral("fields"),
            QStringLiteral("field '%1': unknown dtype (use f8, f4, i8, i4, i2, i1, u8, u4, u2 or u1)").arg(f.name));
      }
      if (o.contains(QStringLiteral("spf"))) {
        qint64 spf;
        if (!isInt(o.value(QStringLiteral("spf")), 1, &spf) || spf > 1000000) {
          bad(method, QStringLiteral("fields"),
              QStringLiteral("field '%1': 'spf' must be an integer from 1 to 1000000").arg(f.name));
        }
        f.spf = int(spf);
      }
      auto str = [&](const char *key, QString *out) {
        const QString k = QString::fromLatin1(key);
        if (o.contains(k)) {
          if (!o.value(k).isString()) {
            bad(method, QStringLiteral("fields"), QStringLiteral("field '%1': '%2' must be a string").arg(f.name, k));
          }
          *out = o.value(k).toString();
        }
      };
      auto num = [&](const char *key, double *out) {
        const QString k = QString::fromLatin1(key);
        if (o.contains(k)) {
          if (!decodeFloat(o.value(k), out) || !std::isfinite(*out)) {
            bad(method, QStringLiteral("fields"), QStringLiteral("field '%1': '%2' must be a finite number").arg(f.name, k));
          }
        }
      };
      str("quantity", &f.quantity);
      str("units", &f.units);
      str("x_quantity", &f.xQuantity);
      str("x_units", &f.xUnits);
      str("y_quantity", &f.yQuantity);
      str("y_units", &f.yUnits);
      num("x_min", &f.xMin);
      num("y_min", &f.yMin);
      num("x_step", &f.xStep);
      num("y_step", &f.yStep);
    } else {
      bad(method, QStringLiteral("fields"), QStringLiteral("each field must be a name or an object"));
    }
    addName(f.name, QStringLiteral("fields"));
    layout.fields << f;
  }

  const QJsonValue scalars = params.value(QStringLiteral("scalars"));
  if (!scalars.isUndefined()) {
    if (!scalars.isObject()) {
      bad(method, QStringLiteral("scalars"), QStringLiteral("'scalars' must be an object: name -> number"));
    }
    const QJsonObject o = scalars.toObject();
    for (auto it = o.constBegin(); it != o.constEnd(); ++it) {
      double d;
      if (!decodeFloat(it.value(), &d)) {
        bad(method, QStringLiteral("scalars"), QStringLiteral("scalar '%1' must be a number").arg(it.key()));
      }
      addName(it.key(), QStringLiteral("scalars"));
      layout.scalars.insert(it.key(), d);
    }
  }
  const QJsonValue strings = params.value(QStringLiteral("strings"));
  if (!strings.isUndefined()) {
    if (!strings.isObject()) {
      bad(method, QStringLiteral("strings"), QStringLiteral("'strings' must be an object: name -> string"));
    }
    const QJsonObject o = strings.toObject();
    for (auto it = o.constBegin(); it != o.constEnd(); ++it) {
      if (!it.value().isString()) {
        bad(method, QStringLiteral("strings"), QStringLiteral("string '%1' must be a string").arg(it.key()));
      }
      addName(it.key(), QStringLiteral("strings"));
      layout.strings.insert(it.key(), it.value().toString());
    }
  }

  const QJsonValue buffer = params.value(QStringLiteral("buffer"));
  if (buffer.isUndefined() || buffer.isNull()) {
    layout.bufferBytes = defaultBufferBytes();
  } else {
    const QJsonObject b = buffer.toObject();
    if (!buffer.isObject() || b.size() != 1
        || !(b.contains(QStringLiteral("frames")) || b.contains(QStringLiteral("bytes")))) {
      bad(method, QStringLiteral("buffer"), QStringLiteral("'buffer' must be {\"frames\": n} or {\"bytes\": n}"));
    }
    qint64 n;
    if (!isInt(b.begin().value(), 1, &n)) {
      bad(method, QStringLiteral("buffer"), QStringLiteral("the buffer size must be a positive integer"));
    }
    if (b.contains(QStringLiteral("frames"))) {
      layout.bufferFrames = n;
    } else {
      layout.bufferBytes = n;
    }
  }
  return layout;
}

namespace {

// Decodes one array value (a blob reference or nested JSON lists) of a
// stream field into raw elements of the field's dtype.
struct ArrayIn {
  QList<qint64> shape;
  QByteArray bytes;
};

class AppendDecoder {
  public:
    AppendDecoder(const QList<QByteArray> &blobs, const QString &method) : _blobs(blobs), _method(method),
      _used(blobs.size(), false) {}

    ArrayIn decode(const QJsonValue &v, Dtype dtype, const QString &field) {
      ArrayIn a;
      if (v.isObject() && v.toObject().contains(QStringLiteral("$blob"))) {
        const QJsonObject ref = v.toObject();
        qint64 index;
        if (!isInt(ref.value(QStringLiteral("$blob")), 0, &index) || index >= _blobs.size()) {
          fieldError(field, QStringLiteral("refers to a blob the frame does not have (it has %1)").arg(_blobs.size()));
        }
        if (_used[int(index)]) {
          fieldError(field, QStringLiteral("refers to blob %1, which is already used; each blob must be referred to exactly once").arg(index));
        }
        _used[int(index)] = true;
        Dtype d;
        const QString dname = ref.value(QStringLiteral("dtype")).toString();
        if (!parseDtype(dname, &d)) {
          fieldError(field, QStringLiteral("has an unknown dtype \"%1\"").arg(dname));
        }
        if (d != dtype) {
          fieldError(field, QStringLiteral("is %1, but the field was declared %2 (convert before sending)")
                              .arg(dname, dtypeName(dtype)));
        }
        qint64 count = 1;
        for (const QJsonValue &s : ref.value(QStringLiteral("shape")).toArray()) {
          qint64 dim;
          if (!isInt(s, 0, &dim)) {
            fieldError(field, QStringLiteral("has a bad shape"));
          }
          a.shape << dim;
          count *= dim;
        }
        if (a.shape.isEmpty()) {
          fieldError(field, QStringLiteral("needs a shape"));
        }
        a.bytes = _blobs.at(int(index));
        if (qint64(a.bytes.size()) != count * elementSize(dtype)) {
          fieldError(field, QStringLiteral("blob %1 has %2 bytes, but its shape and dtype need %3")
                              .arg(index).arg(a.bytes.size()).arg(count * elementSize(dtype)));
        }
        return a;
      }
      if (!v.isArray()) {
        fieldError(field, QStringLiteral("must be an array (a blob reference or a list of numbers)"));
      }
      // Plain JSON numbers, 1-d or 2-d.
      const int esize = elementSize(dtype);
      const QJsonArray outer = v.toArray();
      auto put = [&](const QJsonValue &e) {
        double d;
        char buf[8];
        if (!decodeFloat(e, &d) || !fromDouble(dtype, d, buf)) {
          fieldError(field, QStringLiteral("holds a value that is not a number of type %1").arg(dtypeName(dtype)));
        }
        a.bytes.append(buf, esize);
      };
      if (!outer.isEmpty() && outer.first().isArray()) {
        qint64 width = -1;
        for (const QJsonValue &row : outer) {
          const QJsonArray r = row.toArray();
          if (!row.isArray() || (width >= 0 && r.size() != width)) {
            fieldError(field, QStringLiteral("must be a list of equal-length lists of numbers"));
          }
          width = r.size();
          for (const QJsonValue &e : r) {
            put(e);
          }
        }
        a.shape << outer.size() << width;
      } else {
        for (const QJsonValue &e : outer) {
          put(e);
        }
        a.shape << outer.size();
      }
      return a;
    }

    void checkAllUsed() const {
      for (int i = 0; i < _used.size(); ++i) {
        if (!_used.at(i)) {
          fail(ErrorCode::InvalidParams,
               QStringLiteral("%1: blob %2 is not referred to; each blob must be referred to exactly once").arg(_method).arg(i),
               errData(_method, QStringLiteral("data")));
        }
      }
    }

    [[noreturn]] void fieldError(const QString &field, const QString &why) const {
      bad(_method, QStringLiteral("data"), QStringLiteral("field '%1' %2").arg(field, why));
    }

  private:
    const QList<QByteArray> &_blobs;
    QString _method;
    QVector<bool> _used;
};

}

StreamAppend decodeAppend(const QJsonObject &params, const QList<QByteArray> &blobs, const StreamLayout &layout,
                          const QString &method) {
  checkKeys(params, {QStringLiteral("name"), QStringLiteral("frames"), QStringLiteral("data")}, method,
            QStringLiteral("parameter"));
  StreamAppend a;
  if (!isInt(params.value(QStringLiteral("frames")), 1, &a.frames)) {
    bad(method, QStringLiteral("frames"), QStringLiteral("'frames' must be an integer >= 1"));
  }
  const QJsonValue dataValue = params.value(QStringLiteral("data"));
  if (!dataValue.isObject()) {
    bad(method, QStringLiteral("data"), QStringLiteral("'data' must be an object: field name -> array"));
  }
  const QJsonObject data = dataValue.toObject();
  for (auto it = data.constBegin(); it != data.constEnd(); ++it) {
    if (layout.indexOf(it.key()) < 0) {
      bad(method, QStringLiteral("data"), QStringLiteral("the source has no field '%1'").arg(it.key()));
    }
  }
  AppendDecoder decoder(blobs, method);
  a.fields.resize(size_t(layout.fields.size()));
  for (int i = 0; i < layout.fields.size(); ++i) {
    const StreamField &f = layout.fields.at(i);
    if (!data.contains(f.name)) {
      bad(method, QStringLiteral("data"),
          QStringLiteral("field '%1' is missing: every append carries every field").arg(f.name));
    }
    const QJsonValue v = data.value(f.name);
    StreamAppend::Field &out = a.fields[size_t(i)];
    if (!f.matrix) {
      ArrayIn arr = decoder.decode(v, f.dtype, f.name);
      if (arr.shape.size() != 1 || arr.shape.first() != a.frames * f.spf) {
        decoder.fieldError(f.name, QStringLiteral("must have shape [%1] (frames x spf = %2 x %3)")
                                     .arg(a.frames * f.spf).arg(a.frames).arg(f.spf));
      }
      out.bytes = arr.bytes;
      continue;
    }
    const int esize = elementSize(f.dtype);
    auto addMatrix = [&](qint64 h, qint64 w, const QByteArray &bytes) {
      if (h < 1 || w < 1 || h * w > std::numeric_limits<int>::max()) {
        decoder.fieldError(f.name, QStringLiteral("has a matrix of size %1 x %2; matrices need at least one pixel").arg(h).arg(w));
      }
      out.matrices << StreamAppend::Matrix{int(h), int(w), bytes};
    };
    // Either one [frames, h, w] array, or a list of frames 2-d arrays.
    const bool listOfMatrices = v.isArray() && !v.toArray().isEmpty()
      && (v.toArray().first().isObject() || (v.toArray().first().isArray()
                                             && !v.toArray().first().toArray().isEmpty()
                                             && v.toArray().first().toArray().first().isArray()));
    if (listOfMatrices) {
      const QJsonArray list = v.toArray();
      if (list.size() != a.frames) {
        decoder.fieldError(f.name, QStringLiteral("must hold %1 matrices (one per frame), got %2").arg(a.frames).arg(list.size()));
      }
      for (const QJsonValue &m : list) {
        ArrayIn arr = decoder.decode(m, f.dtype, f.name);
        if (arr.shape.size() != 2) {
          decoder.fieldError(f.name, QStringLiteral("must hold 2-d matrices [height, width]"));
        }
        addMatrix(arr.shape.at(0), arr.shape.at(1), arr.bytes);
      }
    } else {
      ArrayIn arr = decoder.decode(v, f.dtype, f.name);
      if (arr.shape.size() != 3 || arr.shape.first() != a.frames) {
        decoder.fieldError(f.name, QStringLiteral("must be one array of shape [%1, height, width] or a list of %1 2-d arrays")
                                     .arg(a.frames));
      }
      const qint64 h = arr.shape.at(1), w = arr.shape.at(2);
      const qint64 bytesEach = h * w * esize;
      for (qint64 k = 0; k < a.frames; ++k) {
        addMatrix(h, w, arr.bytes.mid(int(k * bytesEach), int(bytesEach)));
      }
    }
  }
  decoder.checkAllUsed();
  return a;
}

/***************************************************************************/
/* Registry                                                                */
/***************************************************************************/

StreamRegistry *StreamRegistry::self() {
  static StreamRegistry *registry = new StreamRegistry;
  return registry;
}

StreamRegistry::StreamRegistry() = default;

StreamPtr StreamRegistry::find(const QString &name) const {
  QMutexLocker lock(&_mutex);
  return _streams.value(name);
}

StreamPtr StreamRegistry::findOrCreate(const QString &name) {
  QMutexLocker lock(&_mutex);
  StreamPtr &s = _streams[name];
  if (!s) {
    s = std::make_shared<Stream>(name);
  }
  return s;
}

QList<StreamPtr> StreamRegistry::all() const {
  QMutexLocker lock(&_mutex);
  QList<StreamPtr> list = _streams.values();
  std::sort(list.begin(), list.end(), [](const StreamPtr &a, const StreamPtr &b) { return a->name() < b->name(); });
  return list;
}

void StreamRegistry::remove(const QString &name) {
  QMutexLocker lock(&_mutex);
  _streams.remove(name);
}

QStringList StreamRegistry::dropProducer(quint64 connection) {
  QStringList dropped;
  {
    QMutexLocker lock(&_mutex);
    for (const StreamPtr &s : std::as_const(_streams)) {
      if (s->producer() == connection) {
        s->setProducer(0);
        dropped << s->name();
      }
    }
  }
  if (!dropped.isEmpty()) {
    scheduleCollect();
    emit streamsChanged();
    dataArrived();   // readers see the producer go at the next update
  }
  return dropped;
}

void StreamRegistry::scheduleCollect() {
  if (!_collectScheduled) {
    _collectScheduled = true;
    QTimer::singleShot(0, this, &StreamRegistry::collect);
  }
}

void StreamRegistry::collect() {
  _collectScheduled = false;
  if (inNestedEventLoop()) {
    // e.g. a session load waiting for an answer: its data sources may not
    // exist yet.
    _collectScheduled = true;
    QTimer::singleShot(100, this, &StreamRegistry::collect);
    return;
  }
  QMutexLocker lock(&_mutex);
  for (auto it = _streams.begin(); it != _streams.end();) {
    // Only the registry holds it: no data source refers to it.
    if (it.value()->producer() == 0 && it.value().use_count() == 1) {
      it = _streams.erase(it);
    } else {
      ++it;
    }
  }
}

void StreamRegistry::dataArrived() {
  if (!_updateRequested.exchange(true)) {
    QMetaObject::invokeMethod(this, "requestUpdate", Qt::QueuedConnection);
  }
}

void StreamRegistry::requestUpdate() {
  _updateRequested.store(false);
  if (!UpdateManager::self()->paused()) {
    UpdateManager::self()->doUpdates(false);
  }
}

QJsonObject StreamRegistry::append(quint64 connection, const QJsonObject &params, const QList<QByteArray> &blobs) {
  const QString method = QStringLiteral("stream.append");
  const QJsonValue nameValue = params.value(QStringLiteral("name"));
  if (!nameValue.isString()) {
    bad(method, QStringLiteral("name"), QStringLiteral("'name' must be a string"));
  }
  const QString name = nameValue.toString();
  StreamPtr s = find(name);
  if (!s || s->producer() != connection) {
    QJsonObject d = errData(method, QStringLiteral("name"));
    d.insert(QStringLiteral("hint"), QStringLiteral("stream.open it first; only its producer appends"));
    fail(ErrorCode::InvalidParams,
         QStringLiteral("%1: this connection is not the producer of '%2'%3").arg(method, name,
           s && s->producer() ? QStringLiteral(" (another connection is)") : QString()),
         d);
  }
  // The layout and its run, then the append into that run.  A
  // re-initialization in between can only come from this connection,
  // whose requests run in order, so they cannot differ.
  const StreamLayout layout = s->layout();
  const StreamAppend a = decodeAppend(params, blobs, layout, method);
  const qint64 count = s->append(a);
  if (count < 0) {
    fail(ErrorCode::Internal, QStringLiteral("%1: the source changed during the append").arg(method));
  }
  dataArrived();
  QJsonObject r;
  r.insert(QStringLiteral("frame_count"), double(count));
  return r;
}

}
}

// vim: ts=2 sw=2 et
