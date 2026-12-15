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

#ifndef KST_IPCSTREAM_H
#define KST_IPCSTREAM_H

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QMutex>
#include <QObject>
#include <QString>
#include <QStringList>

#include <atomic>
#include <deque>
#include <memory>
#include <vector>

#include "kstapp_export.h"

// IPC data sources, "streams" (devel-docs/ipc_protocol.md, section 11).
//
// A Stream is an in-memory source a producer (a client) creates and fills;
// it lives in the process, not in a session, like a data file on disk.
// kst's "IPC:<name>" data source (StreamSource, ipcstreamsource.cpp) reads
// it.  Appends come from the IPC I/O thread, reads from the GUI thread:
// every Stream member function is thread-safe.

namespace Kst {
namespace Ipc {

// Element types (section 9.2).
enum class Dtype { F8, F4, I8, I4, I2, I1, U8, U4, U2, U1 };
KSTAPP_EXPORT bool parseDtype(const QString &name, Dtype *out);
KSTAPP_EXPORT QString dtypeName(Dtype d);
KSTAPP_EXPORT int elementSize(Dtype d);

struct KSTAPP_EXPORT StreamField {
  QString name;
  bool matrix = false;
  Dtype dtype = Dtype::F8;
  int spf = 1;                                   // vector fields
  double xMin = 0, yMin = 0, xStep = 1, yStep = 1;   // matrix fields
  QString quantity, units, xQuantity, xUnits, yQuantity, yUnits;
};

struct KSTAPP_EXPORT StreamLayout {
  QList<StreamField> fields;
  QMap<QString, double> scalars;
  QMap<QString, QString> strings;
  qint64 bufferFrames = -1;   // exactly one of these is >= 1
  qint64 bufferBytes = -1;
  int indexOf(const QString &field) const;
};

// The default buffer: 1 GiB, or a quarter of the RAM if that is smaller.
KSTAPP_EXPORT qint64 defaultBufferBytes();

// One append, decoded and checked: per field of the layout, in layout order.
struct KSTAPP_EXPORT StreamAppend {
  struct Matrix {
    int height = 0, width = 0;
    QByteArray bytes;   // height * width elements, row 0 at y_min
  };
  struct Field {
    QByteArray bytes;           // vector field: frames * spf elements
    QList<Matrix> matrices;     // matrix field: one per frame
  };
  qint64 frames = 0;
  std::vector<Field> fields;
};

class KSTAPP_EXPORT Stream {
  public:
    explicit Stream(const QString &name);
    ~Stream();
    QString name() const { return _name; }

    struct Info {
      bool initialized = false;
      quint64 producer = 0;   // connection id, 0 = none
      qint64 run = 0;
      qint64 frameCount = 0;
      qint64 firstFrame = 0;
      qint64 bufferFrames = -1, bufferBytes = -1;
      qint64 used = 0;        // bytes held
    };
    Info info() const;
    StreamLayout layout() const;
    qint64 run() const;

    // (Re)initializes: a new run with this layout, producer and no frames.
    void initialize(const StreamLayout &layout, quint64 producer);
    quint64 producer() const;
    void setProducer(quint64 producer);
    // stream.delete: frees the data; uninitialized, no producer, a new run.
    void clear();

    // Appends; returns the frame count after it.  The append must match the
    // layout of the current run (see decodeAppend).
    qint64 append(const StreamAppend &a);

    // Reads of the given run (a stale run reads nothing).  Frames at or
    // after `limit` (the reader's frame count) are not read.
    // Vector field: frames [start, start+n) (n < 0: the first sample of
    // frame start), as doubles, NaN for dropped frames.  Returns samples.
    int readVector(qint64 run, int field, double *out, qint64 start, qint64 n, qint64 limit) const;
    // Matrix field: size of frame f (0x0 if dropped or out of range).
    void matrixSize(qint64 run, int field, qint64 frame, qint64 limit, int *width, int *height) const;
    // Matrix field: pixels of frame f in kst's x-major order (z[x*h + y]),
    // the rectangle [x0, x0+nx) x [y0, y0+ny).  Returns pixels read, 0 if
    // dropped (the caller fills with NaN).
    int readMatrix(qint64 run, int field, qint64 frame, qint64 limit, int x0, int y0, int nx, int ny,
                   double *z) const;

  private:
    void evictLocked();
    qint64 heldBytesLocked() const;

    const QString _name;
    mutable QMutex _mutex;
    bool _initialized = false;
    quint64 _producer = 0;
    qint64 _run = 0;
    StreamLayout _layout;
    qint64 _frameCount = 0;
    qint64 _firstFrame = 0;
    // Vector fields: chunks of _chunkFrames frames; the front chunk starts
    // at frame _base.  Matrix fields: one entry per frame from _firstFrame.
    qint64 _chunkFrames = 1;
    qint64 _base = 0;
    qint64 _vectorBytesPerFrame = 0;
    qint64 _matrixBytes = 0;
    struct VectorStore {
      int bytesPerFrame = 0;
      std::deque<QByteArray> chunks;
    };
    struct MatrixFrame {
      int height = 0, width = 0;
      QByteArray bytes;
    };
    std::vector<VectorStore> _vectors;               // per field (unused for matrices)
    std::vector<std::deque<MatrixFrame>> _matrices;  // per field (unused for vectors)
};

using StreamPtr = std::shared_ptr<Stream>;

// Stream names (section 11.1): 1-64 of A-Z a-z 0-9 _ . -
KSTAPP_EXPORT bool validStreamName(const QString &name);
// "IPC:<name>" -> name, or empty if it is not an IPC source path.
KSTAPP_EXPORT QString streamNameFromPath(const QString &path);
KSTAPP_EXPORT QString streamPath(const QString &name);

// Parses the params of stream.open (section 11.3); throws Error.
KSTAPP_EXPORT StreamLayout parseLayout(const QJsonObject &params, const QString &method);
// Decodes the data of a stream.append against a layout (section 11.4);
// throws Error.  Thread-safe (no kst objects): the I/O thread uses it.
KSTAPP_EXPORT StreamAppend decodeAppend(const QJsonObject &params, const QList<QByteArray> &blobs,
                                        const StreamLayout &layout, const QString &method);

// Every stream of the process.  Thread-safe.  Lives on the GUI thread.
class KSTAPP_EXPORT StreamRegistry : public QObject {
  Q_OBJECT
  public:
    static StreamRegistry *self();

    StreamPtr find(const QString &name) const;
    // The stream of that name, made (uninitialized) if there is none: a
    // session refers to it before any producer has made it (section 11.2).
    StreamPtr findOrCreate(const QString &name);
    QList<StreamPtr> all() const;
    void remove(const QString &name);

    // A connection closed: it is nobody's producer any more.  Returns the
    // streams it produced.
    QStringList dropProducer(quint64 connection);

    // Deletes, on the GUI thread, the streams with neither a producer nor
    // a data source referring to them (section 11.2).  Not inside a nested
    // event loop or a session load: it tries again later.
    void scheduleCollect();

    // From any thread: new frames have arrived; asks kst for an update on
    // the GUI thread (coalesced).
    void dataArrived();

    // The answer of stream.append (frame count), handled on the calling
    // thread (the I/O thread, section 11.4).  Throws Error.
    QJsonObject append(quint64 connection, const QJsonObject &params, const QList<QByteArray> &blobs);

  Q_SIGNALS:
    // A stream's state changed (producer, run): readers should update.
    void streamsChanged();

  private Q_SLOTS:
    void collect();
    void requestUpdate();

  private:
    StreamRegistry();
    mutable QMutex _mutex;
    QHash<QString, StreamPtr> _streams;
    std::atomic<bool> _updateRequested{false};
    bool _collectScheduled = false;
};

// Registers the "IPC:" data source with kst's data source plugin manager.
// Idempotent; call before any session is loaded.
KSTAPP_EXPORT void registerStreamSource();

}
}

#endif

// vim: ts=2 sw=2 et
