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

#ifndef KST_IPCPROTOCOL_H
#define KST_IPCPROTOCOL_H

#include <QByteArray>
#include <QColor>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QStringList>

#include "kstapp_export.h"

// Pieces of the IPC protocol (devel-docs/ipc_protocol.md) that do not depend
// on threads or on kst objects: protocol version, error codes, framing and
// value encoding.

namespace Kst {
namespace Ipc {

KSTAPP_EXPORT extern const char ProtocolVersion[];   // "0.1"

// Framing limits (section 2).
constexpr qint64 MaxJsonLength = 64ll * 1024 * 1024;
constexpr qint64 MaxFrameLength = 1024ll * 1024 * 1024;
// Output buffered for one connection before kst drops it (section 6.5).
constexpr qint64 MaxOutputBuffer = 256ll * 1024 * 1024;

enum class ErrorCode {
  ParseError = -32700,
  InvalidRequest = -32600,
  UnknownMethod = -32601,
  InvalidParams = -32602,
  Internal = -32603,
  VersionMismatch = 1,
  HelloRequired = 2,
  NoSuchObject = 3,
  NoSuchType = 4,
  OperationFailed = 5,
  DataSourceError = 6,
  InUse = 7,
  Blocked = 8,
  Cancelled = 9,
  DependencyFailed = 10
};

KSTAPP_EXPORT QString errorName(ErrorCode code);

// A protocol error.  The IPC code throws it and catches it at the request
// boundary, where it becomes an error response; it never passes through
// kst code.
struct KSTAPP_EXPORT Error {
  ErrorCode code;
  QString message;
  QJsonObject data;   // "name" is added when the response is built
};

[[noreturn]] KSTAPP_EXPORT void fail(ErrorCode code, const QString &message,
                                     const QJsonObject &data = QJsonObject());

KSTAPP_EXPORT QJsonObject resultResponse(const QJsonValue &id, const QJsonValue &result);
KSTAPP_EXPORT QJsonObject errorResponse(const QJsonValue &id, const Error &error);
KSTAPP_EXPORT QJsonObject eventMessage(const QString &method, const QJsonObject &params);

// Frames (section 2): length:u32le json_length:u32le json blobs.
KSTAPP_EXPORT QByteArray encodeFrame(const QByteArray &json);

class KSTAPP_EXPORT FrameReader {
  public:
    enum Status { NeedMore, Frame, Bad };
    explicit FrameReader(qint64 maxJson = MaxJsonLength, qint64 maxFrame = MaxFrameLength)
      : _maxJson(maxJson), _maxFrame(maxFrame) {}
    void append(const QByteArray &bytes) { _buffer.append(bytes); }
    // Takes the next complete frame off the buffer.  After Bad, the
    // connection must be closed; error says why.
    Status next(QByteArray *json, QString *error);
    qint64 buffered() const { return _buffer.size(); }
  private:
    QByteArray _buffer;
    qint64 _maxJson;
    qint64 _maxFrame;
};

// Values (section 4).
KSTAPP_EXPORT QJsonValue encodeFloat(double value);
KSTAPP_EXPORT bool decodeFloat(const QJsonValue &value, double *out);
KSTAPP_EXPORT QString encodeColor(const QColor &color);
KSTAPP_EXPORT bool decodeColor(const QJsonValue &value, QColor *out);

// Protocol versions: picks the version to speak from the client's list.
// Returns an empty string if none is compatible.
KSTAPP_EXPORT QString negotiateVersion(const QStringList &clientVersions);

}
}

#endif

// vim: ts=2 sw=2 et
