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

#include "ipcprotocol.h"

#include <QHash>
#include <QtEndian>

#include <cstring>

#include <cmath>
#include <limits>

namespace Kst {
namespace Ipc {

// Strict UTF-8 (RFC 3629): no overlong forms, no surrogates, nothing above
// U+10FFFF.
static bool isValidUtf8(const QByteArray &bytes) {
  const auto *p = reinterpret_cast<const unsigned char *>(bytes.constData());
  const qsizetype n = bytes.size();
  qsizetype i = 0;
  while (i < n) {
    const unsigned char c = p[i];
    if (c < 0x80) {
      ++i;
      continue;
    }
    int more;
    uint cp;
    uint min;
    if ((c & 0xe0) == 0xc0) {
      more = 1; cp = c & 0x1f; min = 0x80;
    } else if ((c & 0xf0) == 0xe0) {
      more = 2; cp = c & 0x0f; min = 0x800;
    } else if ((c & 0xf8) == 0xf0) {
      more = 3; cp = c & 0x07; min = 0x10000;
    } else {
      return false;
    }
    for (int k = 1; k <= more; ++k) {
      if (i + k >= n || (p[i + k] & 0xc0) != 0x80) {
        return false;
      }
      cp = (cp << 6) | (p[i + k] & 0x3f);
    }
    if (cp < min || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) {
      return false;
    }
    i += more + 1;
  }
  return true;
}

const char ProtocolVersion[] = "0.7";

QString errorName(ErrorCode code) {
  switch (code) {
    case ErrorCode::ParseError: return QStringLiteral("parse_error");
    case ErrorCode::InvalidRequest: return QStringLiteral("invalid_request");
    case ErrorCode::UnknownMethod: return QStringLiteral("unknown_method");
    case ErrorCode::InvalidParams: return QStringLiteral("invalid_params");
    case ErrorCode::Internal: return QStringLiteral("internal");
    case ErrorCode::VersionMismatch: return QStringLiteral("version_mismatch");
    case ErrorCode::HelloRequired: return QStringLiteral("hello_required");
    case ErrorCode::NoSuchObject: return QStringLiteral("no_such_object");
    case ErrorCode::NoSuchType: return QStringLiteral("no_such_type");
    case ErrorCode::OperationFailed: return QStringLiteral("operation_failed");
    case ErrorCode::DataSourceError: return QStringLiteral("data_source_error");
    case ErrorCode::InUse: return QStringLiteral("in_use");
    case ErrorCode::Blocked: return QStringLiteral("blocked");
    case ErrorCode::Cancelled: return QStringLiteral("cancelled");
    case ErrorCode::DependencyFailed: return QStringLiteral("dependency_failed");
  }
  return QStringLiteral("internal");
}

void fail(ErrorCode code, const QString &message, const QJsonObject &data) {
  throw Error{code, message, data};
}

QJsonObject resultResponse(const QJsonValue &id, const QJsonValue &result) {
  QJsonObject o;
  o.insert(QStringLiteral("jsonrpc"), QStringLiteral("2.0"));
  o.insert(QStringLiteral("id"), id);
  o.insert(QStringLiteral("result"), result);
  return o;
}

QJsonObject errorResponse(const QJsonValue &id, const Error &error) {
  QJsonObject data = error.data;
  data.insert(QStringLiteral("name"), errorName(error.code));
  QJsonObject e;
  e.insert(QStringLiteral("code"), int(error.code));
  e.insert(QStringLiteral("message"), error.message);
  e.insert(QStringLiteral("data"), data);
  QJsonObject o;
  o.insert(QStringLiteral("jsonrpc"), QStringLiteral("2.0"));
  o.insert(QStringLiteral("id"), id);
  o.insert(QStringLiteral("error"), e);
  return o;
}

QJsonObject eventMessage(const QString &method, const QJsonObject &params) {
  QJsonObject o;
  o.insert(QStringLiteral("jsonrpc"), QStringLiteral("2.0"));
  o.insert(QStringLiteral("method"), method);
  o.insert(QStringLiteral("params"), params);
  return o;
}

static qint64 padded(qint64 n) {
  return (n + 7) & ~qint64(7);
}

qint64 blobAreaSize(const QList<QByteArray> &blobs) {
  qint64 n = 0;
  for (const QByteArray &b : blobs) {
    n += 8 + padded(b.size());
  }
  return n;
}

QByteArray encodeFrame(const QByteArray &json, const QList<QByteArray> &blobs) {
  const qint64 area = blobAreaSize(blobs);
  QByteArray frame;
  frame.reserve(8 + json.size() + area);
  frame.resize(8);
  qToLittleEndian<quint32>(quint32(json.size() + 4 + area), frame.data());
  qToLittleEndian<quint32>(quint32(json.size()), frame.data() + 4);
  frame.append(json);
  for (const QByteArray &b : blobs) {
    char n[8];
    qToLittleEndian<quint64>(quint64(b.size()), n);
    frame.append(n, 8);
    frame.append(b);
    frame.append(QByteArray(padded(b.size()) - b.size(), '\0'));
  }
  return frame;
}

bool decodeBlobs(const QByteArray &area, QList<QByteArray> *blobs, QString *error) {
  blobs->clear();
  const qint64 size = area.size();
  qint64 pos = 0;
  while (pos < size) {
    if (blobs->size() >= MaxBlobs) {
      *error = QStringLiteral("more than %1 blobs in a frame").arg(MaxBlobs);
      return false;
    }
    if (size - pos < 8) {
      *error = QStringLiteral("trailing bytes after the last blob");
      return false;
    }
    const quint64 n = qFromLittleEndian<quint64>(area.constData() + pos);
    pos += 8;
    if (n > quint64(size - pos) || padded(qint64(n)) > size - pos) {
      *error = QStringLiteral("blob %1 runs past the end of the frame").arg(blobs->size());
      return false;
    }
    const qint64 len = qint64(n);
    for (qint64 k = pos + len; k < pos + padded(len); ++k) {
      if (area.at(k) != '\0') {
        *error = QStringLiteral("blob %1 has non-zero padding").arg(blobs->size());
        return false;
      }
    }
    blobs->append(area.mid(pos, len));
    pos += padded(len);
  }
  return true;
}

FrameReader::Status FrameReader::next(QByteArray *json, QList<QByteArray> *blobs, QString *error) {
  if (_buffer.size() < 8) {
    // The length alone can already be too large.
    if (_buffer.size() >= 4 && qFromLittleEndian<quint32>(_buffer.constData()) > _maxFrame) {
      *error = QStringLiteral("frame length exceeds max_frame_length");
      return Bad;
    }
    return NeedMore;
  }
  const qint64 length = qFromLittleEndian<quint32>(_buffer.constData());
  const qint64 jsonLength = qFromLittleEndian<quint32>(_buffer.constData() + 4);
  if (length > _maxFrame) {
    *error = QStringLiteral("frame length exceeds max_frame_length");
    return Bad;
  }
  if (jsonLength > length - 4) {
    *error = QStringLiteral("json_length is larger than the frame");
    return Bad;
  }
  if (jsonLength > _maxJson) {
    *error = QStringLiteral("json_length exceeds max_json_length");
    return Bad;
  }
  if (_buffer.size() < 4 + length) {
    return NeedMore;
  }
  *json = _buffer.mid(8, jsonLength);
  QList<QByteArray> decoded;
  bool blobsOk = true;
  if (length - 4 - jsonLength > 0) {
    blobsOk = decodeBlobs(_buffer.mid(8 + jsonLength, length - 4 - jsonLength), &decoded, error);
  }
  _buffer.remove(0, 4 + length);
  if (!blobsOk) {
    return Bad;
  }
  if (blobs) {
    *blobs = decoded;
  }

  if (!isValidUtf8(*json)) {
    *error = QStringLiteral("frame is not valid UTF-8");
    return Bad;
  }
  return Frame;
}

int dtypeSize(const QString &dtype) {
  static const QHash<QString, int> sizes{
    {QStringLiteral("f8"), 8}, {QStringLiteral("f4"), 4},
    {QStringLiteral("i8"), 8}, {QStringLiteral("i4"), 4}, {QStringLiteral("i2"), 2}, {QStringLiteral("i1"), 1},
    {QStringLiteral("u8"), 8}, {QStringLiteral("u4"), 4}, {QStringLiteral("u2"), 2}, {QStringLiteral("u1"), 1}};
  return sizes.value(dtype, 0);
}

template <typename T>
static void convertElements(const char *p, qint64 n, double *out) {
  for (qint64 i = 0; i < n; ++i) {
    out[i] = double(qFromLittleEndian<T>(p + i * qint64(sizeof(T))));
  }
}

QVector<double> decodeArray(const QByteArray &bytes, const QString &dtype) {
  const int size = dtypeSize(dtype);
  if (size == 0) {
    return QVector<double>();
  }
  const qint64 n = bytes.size() / size;
  if (n == 0) {
    return QVector<double>();
  }
  QVector<double> out(n);
  const char *p = bytes.constData();
  double *o = out.data();
  if (dtype == QLatin1String("f8")) {
#if Q_BYTE_ORDER == Q_LITTLE_ENDIAN
    memcpy(o, p, size_t(n) * 8);
#else
    for (qint64 i = 0; i < n; ++i) {
      const quint64 bits = qFromLittleEndian<quint64>(p + 8 * i);
      memcpy(o + i, &bits, 8);
    }
#endif
  } else if (dtype == QLatin1String("f4")) {
    for (qint64 i = 0; i < n; ++i) {
      const quint32 bits = qFromLittleEndian<quint32>(p + 4 * i);
      float f;
      memcpy(&f, &bits, 4);
      o[i] = f;
    }
  } else if (dtype == QLatin1String("i8")) {
    convertElements<qint64>(p, n, o);
  } else if (dtype == QLatin1String("i4")) {
    convertElements<qint32>(p, n, o);
  } else if (dtype == QLatin1String("i2")) {
    convertElements<qint16>(p, n, o);
  } else if (dtype == QLatin1String("i1")) {
    convertElements<qint8>(p, n, o);
  } else if (dtype == QLatin1String("u8")) {
    convertElements<quint64>(p, n, o);
  } else if (dtype == QLatin1String("u4")) {
    convertElements<quint32>(p, n, o);
  } else if (dtype == QLatin1String("u2")) {
    convertElements<quint16>(p, n, o);
  } else if (dtype == QLatin1String("u1")) {
    convertElements<quint8>(p, n, o);
  }
  return out;
}

QByteArray encodeDoubles(const double *values, qint64 n) {
  QByteArray out(n * 8, Qt::Uninitialized);
#if Q_BYTE_ORDER == Q_LITTLE_ENDIAN
  if (n > 0) {   // an empty vector may have no data pointer, and memcpy must not get null
    memcpy(out.data(), values, size_t(n) * 8);
  }
#else
  for (qint64 i = 0; i < n; ++i) {
    quint64 bits;
    memcpy(&bits, values + i, 8);
    qToLittleEndian<quint64>(bits, out.data() + 8 * i);
  }
#endif
  return out;
}

QJsonValue encodeFloat(double value) {
  if (std::isnan(value)) {
    return QStringLiteral("nan");
  }
  if (std::isinf(value)) {
    return value > 0 ? QStringLiteral("inf") : QStringLiteral("-inf");
  }
  return value;
}

bool decodeFloat(const QJsonValue &value, double *out) {
  if (value.isDouble()) {
    *out = value.toDouble();
    return true;
  }
  if (value.isString()) {
    const QString s = value.toString().toLower();
    if (s == QLatin1String("nan")) {
      *out = std::numeric_limits<double>::quiet_NaN();
      return true;
    }
    if (s == QLatin1String("inf")) {
      *out = std::numeric_limits<double>::infinity();
      return true;
    }
    if (s == QLatin1String("-inf")) {
      *out = -std::numeric_limits<double>::infinity();
      return true;
    }
  }
  return false;
}

QString encodeColor(const QColor &color) {
  if (color.alpha() == 255) {
    return color.name(QColor::HexRgb);
  }
  return color.name(QColor::HexArgb);
}

bool decodeColor(const QJsonValue &value, QColor *out) {
  if (!value.isString()) {
    return false;
  }
  QColor c = QColor::fromString(value.toString());
  if (!c.isValid()) {
    return false;
  }
  *out = c;
  return true;
}

static bool parseVersion(const QString &v, int *major, int *minor) {
  const QStringList parts = v.split(QLatin1Char('.'));
  if (parts.size() != 2) {
    return false;
  }
  bool ok1, ok2;
  *major = parts[0].toInt(&ok1);
  *minor = parts[1].toInt(&ok2);
  return ok1 && ok2 && *major >= 0 && *minor >= 0;
}

QString negotiateVersion(const QStringList &clientVersions) {
  int smajor, sminor;
  parseVersion(QString::fromLatin1(ProtocolVersion), &smajor, &sminor);
  int bestMinor = -1;
  for (const QString &v : clientVersions) {
    int major, minor;
    if (!parseVersion(v, &major, &minor) || major != smajor) {
      continue;
    }
    // In 0.x every minor version is its own, incompatible protocol; from
    // 1.x on, a server speaks every older minor of its major.
    const bool ok = (smajor == 0) ? (minor == sminor) : (minor <= sminor);
    if (ok && minor > bestMinor) {
      bestMinor = minor;
    }
  }
  if (bestMinor < 0) {
    return QString();
  }
  return QStringLiteral("%1.%2").arg(smajor).arg(bestMinor);
}

}
}

// vim: ts=2 sw=2 et
