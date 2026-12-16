#ifndef SSDBSOURCE_H
#define SSDBSOURCE_H

// SSDB datasource: a thin adapter over the telemetry subscriber client (ss/cmd-tlm
// telemetry_c, ssdb_* API). The client owns the connection, cache and reconnection on its own
// threads; everything here runs on the GUI thread and only reads local memory.

#include <datasource.h>
#include <dataplugin.h>

#include <QElapsedTimer>
#include <QFile>
#include <QHash>
#include <QMap>
#include <QPair>
#include <QVector>

#include <cmath>
#include <memory>

struct ssdb_client;
struct ssdb_field_list;

class SsdbSource : public Kst::DataSource {
  Q_OBJECT

  public:
    struct Field {
      int structure = 0; // 0 scalar, 2 matrix
      int samplesPerFrame = 1;
      double rate = NAN;
      QString units;
      QString quantity;
    };

    SsdbSource(Kst::ObjectStore *store, QSettings *cfg, const QString &filename,
               const QString &type, const QDomElement &element);
    SsdbSource(Kst::ObjectStore *store, QSettings *cfg, const QString &filename,
               const QString &type, const QDomElement &element,
               const Kst::PreparedDataSourceOptions &, Kst::PreparedDataSourcePtr);
    ~SsdbSource() override;

    // DataSource
    void reset() override;
    UpdateType internalDataSourceUpdate() override;
    QString fileType() const override;
    QString typeString() const override;
    void save(QXmlStreamWriter &writer) override;
    void parseProperties(QXmlStreamAttributes &properties) override;
    bool isEmpty() const override;
    bool isImageStream(QString field) override { return isMatrixField(field); }
    Kst::DataMatrix::DataInfo matrixDataInfo(const QString &field, qint64 frame) const override;
    qint64 matrixFrameCount(const QString &field) const override;
    void startUpdating(UpdateCheckType updateType, const QString &file = QString()) override;
    void setUpdateType(UpdateCheckType updateType) override;

    // optional consumer API
    qint64 registerVectorConsumer(const VectorConsumer &c) override;
    qint64 registerMatrixConsumer(const QString &field, qint64 frame) override;
    void unregisterConsumer(qint64 id) override;
    quint64 dirtySerial(qint64 id) const override;
    QList<QPair<qint64, qint64>> dirtyFrameRanges(qint64 id, quint64 since, quint64 *serial) override;
    int readDecimated(qint64 id, const QString &field, double *out, qint64 firstFrame, int n,
                      int skip, bool mean) override;
    LoadProgress loadProgress() const override;

    // adapter
    QStringList vectorList() const;
    bool isVectorField(const QString &name) const;
    const Field *field(const QString &name) const;
    QStringList matrixNames() const;
    bool isMatrixField(const QString &name) const;
    double frameCount() const { return double(_frameCount); }
    quint64 frameRateMilliHz() const { return _mhz; }
    quint64 cacheBudgetMb() const { return _budgetMb; }
    QString address() const { return _address; }
    QString statusText() const { return _status; }
    double scalarValue(const QString &name) const;
    int readVector(double *data, const QString &field, const Kst::DataVector::ReadInfo &info);
    Kst::DataVector::DataInfo vectorInfo(const QString &field) const;
    int readMatrix(Kst::MatrixData *data, const QString &field, const Kst::DataMatrix::ReadInfo &info);
    Kst::DataMatrix::DataInfo matrixInfo(const QString &field, qint64 frame) const;
    /** Change the frame rate (resets the source) and cache budget (applies on restart). */
    void setConfig(quint64 frameRateMilliHz, quint64 cacheBudgetMb);
    void networkChanged();

    static QString endpoint(const QString &source);
    static bool splitEndpoint(const QString &endpoint, QString *host, quint16 *port);
    static QStringList scalarNames();
    static QStringList stringNames();

  public Q_SLOTS:
    void notified();
    void prepareForSleep(bool sleeping);

  private:
    // Kst sees the source's own consumer ids, each mapped to the client's id (cid). A frame-rate
    // change replaces the client and registers every consumer again, so Kst's ids stay valid.
    struct Consumer {
      QString field;
      quint64 cid = 0;     // the client's id; 0 if registration with the current client failed
      VectorConsumer spec; // vectors
      bool matrix = false;
      int skip = 0;
      bool mean = false;
      qint64 phase = 0;
      qint64 frame = -1; // matrices
      bool internal = false;
    };
    struct CachedMatrix {
      qint64 version = 0;
      int rows = 0;
      int cols = 0;
      QVector<double> values;
    };

    void configure(QSettings *cfg, const QDomElement &element, const Kst::PreparedDataSourceOptions *options);
    void startClient();
    void stopClient();
    quint64 clientRegister(const Consumer &k) const;
    quint64 cid(qint64 id) const;
    quint64 serial() const;
    void adoptFields(const ssdb_field_list *list);
    void loadCachedFields(QSettings *cfg);
    void saveCachedFields();
    qint64 matrixConsumer(const QString &field, qint64 frame) const;
    const CachedMatrix *matrix(qint64 id) const;
    qint64 rawReader(const QString &field, qint64 first, qint64 frames);

    ssdb_client *_client = nullptr;
    QString _address;
    QString _host;
    quint16 _port = 0;
    quint64 _mhz = 5000;
    quint64 _budgetMb = 256;
    QMap<QString, Field> _fields;
    bool _fieldsFromServer = false;
    qint64 _frameCount = 0;
    quint64 _lastSerial = 0;
    quint64 _serialBase = 0; // added to the client's serial: kept increasing across client restarts
    qint64 _nextId = 1;
    int _updatePeriodMs = 0;
    QString _status;
    int _state = -1;
    double _link[5] = {0, 0, 0, 0, 0}; // CONNECTED, QUEUE_DELAY, LINK_RATE, THROUGHPUT, RTT
    QElapsedTimer _linkRefresh;

    // SSDB_TIMING=<file> (Phase 8, spec §12.3): one JSON line per Kst update with the time spent
    // in this source between two internalDataSourceUpdate() calls, frames per update, and the
    // delay from each newly exposed frame's grid time to its exposure.
    friend class SsdbTimingScope;
    void timingUpdateStart(qint64 wallNs);
    void timingFramesExposed(qint64 from, qint64 to, qint64 wallNs);
    std::unique_ptr<QFile> _timing;
    qint64 _tWall = 0;       // wall time of the update that opened the current record, ns
    qint64 _tNs = 0;         // time in this source since then, ns
    qint64 _tMaxNs = 0;      // the longest single call
    qint64 _tUpdNs = 0;      // of which internalDataSourceUpdate()
    int _tCalls = 0;
    qint64 _tDirty = 0;      // dirty ranges handed to Kst in that update
    int _tDepth = 0;
    enum { T_internalDataSourceUpdate, T_registerVectorConsumer, T_registerMatrixConsumer, T_unregisterConsumer,
           T_dirtyFrameRanges, T_readDecimated, T_readVector, T_readMatrix, T_N };
    struct TimingBy { int calls = 0; qint64 ns = 0; };
    TimingBy _tBy[T_N];
    qint64 _tNew = 0;        // frames exposed by that update
    double _tLatNewest = -1; // ms, newest and oldest of them
    double _tLatOldest = -1;
    QHash<qint64, Consumer> _consumers;
    QHash<QString, qint64> _rawReaders;
    mutable QHash<qint64, CachedMatrix> _matrixCache;
    mutable QHash<QPair<QString, qint64>, qint64> _matrixConsumers;
};

class SsdbSourcePlugin : public QObject, public Kst::DataSourcePluginInterface,
                         public Kst::NonFileDataSourcePluginInterface,
                         public Kst::PreparedDataSourcePluginInterface,
                         public Kst::ScriptOptionsDataSourcePluginInterface {
  Q_OBJECT
  Q_INTERFACES(Kst::DataSourcePluginInterface Kst::NonFileDataSourcePluginInterface Kst::PreparedDataSourcePluginInterface
               Kst::ScriptOptionsDataSourcePluginInterface)
  Q_PLUGIN_METADATA(IID KST_DATASOURCE_IID)
  public:
    ~SsdbSourcePlugin() override = default;
    QString pluginName() const override;
    QString pluginDescription() const override;
    bool hasConfigWidget() const override { return true; }
    Kst::DataSource *create(Kst::ObjectStore *, QSettings *, const QString &,
                            const QString &, const QDomElement &) const override;
    QStringList matrixList(QSettings *, const QString &, const QString &, QString *, bool *) const override;
    QStringList fieldList(QSettings *, const QString &, const QString &, QString *, bool *) const override;
    QStringList scalarList(QSettings *, const QString &, const QString &, QString *, bool *) const override;
    QStringList stringList(QSettings *, const QString &, const QString &, QString *, bool *) const override;
    int understands(QSettings *, const QString &) const override;
    bool isNonFileSource(const QString &) const override;
    bool supportsTime(QSettings *, const QString &) const override;
    QStringList provides() const override;
    Kst::DataSourceConfigWidget *configWidget(QSettings *, const QString &) const override;
    QVariantMap scriptOptions(Kst::DataSource *source) const override;
    QString setScriptOptions(QSettings *cfg, const QString &file, Kst::DataSource *source,
                             const QVariantMap &options) const override;
    Kst::PreparedDataSourceOptions prepareOptions(QSettings *, const QString &) const override;
    Kst::PreparedDataSourcePtr prepare(const Kst::PreparedDataSourceOptions &,
      const QString &, qint64, const std::atomic_bool &, QString &) const override;
    Kst::DataSource *createPrepared(Kst::ObjectStore *, QSettings *, const QString &,
      const Kst::PreparedDataSourceOptions &, Kst::PreparedDataSourcePtr) const override;
};

#endif
