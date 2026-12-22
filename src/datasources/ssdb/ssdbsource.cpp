// SSDB datasource (subscriber protocol). See ssdbsource.h and ssdb_rewrite_for_latent_links.md.
//
// - Data, cache and connection live in the telemetry client (ssdb_* C API). Reads, dirty ranges
//   and status are memory reads; nothing here touches the network except the field-list probes
//   used by dialogs and the data wizard's background preparation.
// - Frames: frame 0 is the Unix epoch; the frame rate is an exact number of millihertz.
// - INDEX (frame number) and TIME (Unix seconds at the frame boundary) are synthetic vectors.
// - Scalars FRAMES, CONNECTED, QUEUE_DELAY, LINK_RATE, THROUGHPUT, RTT; strings FILE, STATUS.
#include "ssdbsource.h"

#include "debug.h"
#include "objectstore.h"
#include "updatemanager.h"

extern "C" {
#include <flightapi.h>
}

#include <QDomElement>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QNetworkInformation>
#include <QPointer>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QSpinBox>
#include <QUrl>
#include <QXmlStreamWriter>
#ifdef KST_SSDB_HAVE_DBUS
#include <QDBusConnection>
#endif

#include <QDateTime>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>

#include <algorithm>
#include <chrono>
#include <climits>
#include <limits>

using namespace Kst;

static const QString ssdbTypeString = "SST Telemetry Database Reader (SSDB)";
static const QString indexFieldString = "INDEX";
static const QString timeFieldString = "TIME";
static const quint64 defaultMilliHz = 5000;
static const quint64 defaultBudgetMb = 256;

namespace {

QString lastError() {
  const char *e = telemetry_get_last_error();
  return QString::fromUtf8(e ? e : "unknown error");
}

// The time of frame f, ns: ⌊f × 10¹² ÷ mHz⌋ (the shared grid rule, 128-bit arithmetic).
qint64 frameTimeNs(qint64 f, quint64 mhz) {
  const unsigned __int128 t = (unsigned __int128)(f < 0 ? 0 : f) * 1000000000000ULL / mhz;
  return t > (unsigned __int128)LLONG_MAX ? LLONG_MAX : qint64(t);
}

// Round a legacy floating-point frame rate (Hz) to millihertz; 0 if invalid.
quint64 milliHzFromHz(double hz) {
  const double m = std::round(hz * 1000.0);
  return std::isfinite(m) && m >= 1 && m <= 1e9 ? quint64(m) : 0;
}

int spfFor(double rate, quint64 mhz) {
  if (!std::isfinite(rate) || rate <= 0) return 1;
  const double spf = std::round(rate / (double(mhz) / 1000.0));
  return int(qBound(1.0, spf, 1000000.0));
}

// --- network-change and sleep/resume hooks (§10.1): reconnect at once

class NetworkWatcher : public QObject {
  public:
    static NetworkWatcher *instance() {
      static QPointer<NetworkWatcher> w;
      if (!w) w = new NetworkWatcher;
      return w;
    }
    void add(SsdbSource *s) { _sources.insert(s); }
    void remove(SsdbSource *s) { _sources.remove(s); }
    void changed() {
      for (SsdbSource *s : std::as_const(_sources)) s->networkChanged();
    }
  private:
    NetworkWatcher() {
      if (QNetworkInformation::loadDefaultBackend() && QNetworkInformation::instance()) {
        auto *ni = QNetworkInformation::instance();
        connect(ni, &QNetworkInformation::reachabilityChanged, this, [this] { changed(); });
        connect(ni, &QNetworkInformation::transportMediumChanged, this, [this] { changed(); });
      }
    }
    QSet<SsdbSource *> _sources;
};

extern "C" void ssdbNotify(void *user) {
  // network thread → GUI thread; queued, so it is dropped if the source is gone
  QMetaObject::invokeMethod(static_cast<SsdbSource *>(user), "notified", Qt::QueuedConnection);
}

// --- Kst data interfaces

class SsdbVector : public DataSource::DataInterface<DataVector> {
  public:
    explicit SsdbVector(SsdbSource &s) : _s(s) {}
    int read(const QString &name, DataVector::ReadInfo &info) override {
      return qMax(0, _s.readVector(info.data, name, info));
    }
    QStringList list() const override { return _s.vectorList(); }
    bool isListComplete() const override { return true; }
    bool isValid(const QString &name) const override { return _s.isVectorField(name); }
    const DataVector::DataInfo dataInfo(const QString &name, double = 0) const override {
      return _s.vectorInfo(name);
    }
    void setDataInfo(const QString &, const DataVector::DataInfo &) override {}
    QMap<QString, double> metaScalars(const QString &name) override {
      if (name == indexFieldString || name == timeFieldString) return {{"FRAMES", _s.frameCount()}};
      const SsdbSource::Field *f = _s.field(name);
      if (!f) return {};
      return {{"FRAMES", _s.frameCount()}, {"rate", f->rate},
              {"samplesPerFrame", double(f->samplesPerFrame)}};
    }
    QMap<QString, QString> metaStrings(const QString &name) override {
      if (name == timeFieldString) return {{"units", "s"}, {"quantity", "Time"}};
      const SsdbSource::Field *f = _s.field(name);
      if (!f) return {};
      return {{"units", f->units}, {"quantity", f->quantity}};
    }
  private:
    SsdbSource &_s;
};

class SsdbMatrix : public DataSource::DataInterface<DataMatrix> {
  public:
    explicit SsdbMatrix(SsdbSource &s) : _s(s) {}
    int read(const QString &name, DataMatrix::ReadInfo &info) override {
      return _s.readMatrix(info.data, name, info);
    }
    QStringList list() const override { return _s.matrixNames(); }
    bool isListComplete() const override { return true; }
    bool isValid(const QString &name) const override { return _s.isMatrixField(name); }
    const DataMatrix::DataInfo dataInfo(const QString &name, double frame = 0) const override {
      if (!std::isfinite(frame) || std::floor(frame) != frame || frame < -1 || frame >= 9.0e18)
        return DataMatrix::DataInfo();
      return _s.matrixInfo(name, qint64(frame));
    }
    void setDataInfo(const QString &, const DataMatrix::DataInfo &) override {}
    QMap<QString, double> metaScalars(const QString &name) override {
      return _s.isMatrixField(name) ? QMap<QString, double>{{"FRAMES", _s.frameCount()}}
                                    : QMap<QString, double>{};
    }
    QMap<QString, QString> metaStrings(const QString &name) override {
      const SsdbSource::Field *f = _s.field(name);
      if (!f || f->structure != 2) return {};
      QMap<QString, QString> v;
      if (!f->units.isEmpty()) v.insert("z_units", f->units);
      if (!f->quantity.isEmpty()) v.insert("z_quantity", f->quantity);
      return v;
    }
  private:
    SsdbSource &_s;
};

class SsdbScalar : public DataSource::DataInterface<DataScalar> {
  public:
    explicit SsdbScalar(SsdbSource &s) : _s(s) {}
    int read(const QString &name, DataScalar::ReadInfo &info) override {
      if (!SsdbSource::scalarNames().contains(name)) return 0;
      *info.value = _s.scalarValue(name);
      return 1;
    }
    QStringList list() const override { return SsdbSource::scalarNames(); }
    bool isListComplete() const override { return true; }
    bool isValid(const QString &name) const override { return SsdbSource::scalarNames().contains(name); }
    const DataScalar::DataInfo dataInfo(const QString &, double = 0) const override { return {}; }
    void setDataInfo(const QString &, const DataScalar::DataInfo &) override {}
    QMap<QString, double> metaScalars(const QString &) override { return {}; }
    QMap<QString, QString> metaStrings(const QString &) override { return {}; }
  private:
    SsdbSource &_s;
};

class SsdbString : public DataSource::DataInterface<DataString> {
  public:
    explicit SsdbString(SsdbSource &s) : _s(s) {}
    int read(const QString &name, DataString::ReadInfo &info) override {
      if (name == "FILE") *info.value = _s.address();
      else if (name == "STATUS") *info.value = _s.statusText();
      else return 0;
      return 1;
    }
    QStringList list() const override { return SsdbSource::stringNames(); }
    bool isListComplete() const override { return true; }
    bool isValid(const QString &name) const override { return SsdbSource::stringNames().contains(name); }
    const DataString::DataInfo dataInfo(const QString &, double = 0) const override { return {}; }
    void setDataInfo(const QString &, const DataString::DataInfo &) override {}
    QMap<QString, double> metaScalars(const QString &) override { return {}; }
    QMap<QString, QString> metaStrings(const QString &) override { return {}; }
  private:
    SsdbSource &_s;
};

// --- settings

struct Config {
  quint64 mhz = defaultMilliHz;
  quint64 budgetMb = defaultBudgetMb;
};

// Read a group's settings, accepting the legacy floating-point frame rate (rounded to mHz).
Config readConfig(QSettings &s, const QString &group) {
  Config c;
  s.beginGroup("SSDB");
  s.beginGroup(group);
  bool ok = false;
  const quint64 m = s.value("frameRateMilliHz").toULongLong(&ok);
  if (ok && m > 0) {
    c.mhz = m;
  } else if (s.contains("frameRateHz")) {
    const quint64 legacy = milliHzFromHz(s.value("frameRateHz").toDouble());
    if (legacy) c.mhz = legacy;
  }
  const quint64 b = s.value("cacheBudgetMb").toULongLong(&ok);
  if (ok && b > 0) c.budgetMb = b;
  s.endGroup();
  s.endGroup();
  return c;
}

// Save a group's settings (the dialog's OK, and scripts), dropping legacy keys.
void writeConfig(QSettings &s, const QString &group, quint64 mhz, quint64 budgetMb) {
  s.beginGroup("SSDB");
  s.beginGroup(group);
  s.setValue("frameRateMilliHz", mhz);
  s.setValue("cacheBudgetMb", budgetMb);
  s.remove("frameRateHz");
  s.remove("endDelayMs");
  s.remove("repairWindowMs");
  s.endGroup();
  s.endGroup();
}

class SsdbConfigWidget : public DataSourceConfigWidget {
  public:
    SsdbConfigWidget(QSettings &settings, const QString &address)
        : DataSourceConfigWidget(settings), _address(address) {
      auto *layout = new QFormLayout(this);
      _rate = new QDoubleSpinBox(this);
      _rate->setRange(0.001, 1000000.0);
      _rate->setDecimals(3);
      _rate->setValue(5.0);
      _rate->setSuffix(" Hz");
      layout->addRow(tr("Frame rate:"), _rate);
      _budget = new QSpinBox(this);
      _budget->setRange(16, 1 << 20);
      _budget->setValue(int(defaultBudgetMb));
      _budget->setSuffix(" MB");
      layout->addRow(tr("Cache budget:"), _budget);
      auto *note = new QLabel(tr("Changing the frame rate reloads the source. "
                                 "The cache budget applies on the next reload."), this);
      note->setWordWrap(true);
      layout->addRow(note);
    }
    void load() override {
      Config c = readConfig(settings(), _address);
      if (hasInstance()) {
        auto src = Kst::kst_cast<SsdbSource>(instance());
        c.mhz = src->frameRateMilliHz();
        c.budgetMb = src->cacheBudgetMb();
      }
      _rate->setValue(double(c.mhz) / 1000.0);
      _budget->setValue(int(qMin<quint64>(c.budgetMb, 1 << 20)));
    }
    void save() override {
      if (!isOkAcceptabe()) return;
      const quint64 mhz = milliHzFromHz(_rate->value());
      const quint64 budget = quint64(_budget->value());
      writeConfig(settings(), _address, mhz, budget);
      if (hasInstance()) {
        auto src = Kst::kst_cast<SsdbSource>(instance());
        src->setConfig(mhz, budget);
      }
    }
    bool isOkAcceptabe() const override { return milliHzFromHz(_rate->value()) > 0; }
  private:
    QString _address;
    QDoubleSpinBox *_rate;
    QSpinBox *_budget;
};

bool validType(const QString &type) { return type.isEmpty() || type == ssdbTypeString; }

bool available(const QString &name, const QString &type, QString *suggestion, bool *complete) {
  if (suggestion) *suggestion = ssdbTypeString;
  const bool ok = validType(type) && !SsdbSource::endpoint(name).isEmpty();
  if (complete) *complete = ok;
  return ok;
}

// Field names of one structure at an address (dialogs; blocks for at most 5 s).
QStringList probeFields(const QString &source, int structure, bool synthetic, bool *complete) {
  if (complete) *complete = false;
  QString host;
  quint16 port = 0;
  if (!SsdbSource::splitEndpoint(SsdbSource::endpoint(source), &host, &port)) return {};
  ssdb_field_list *list = nullptr;
  const QByteArray h = host.toUtf8();
  if (ssdb_probe(h.constData(), port, 5000, &list, nullptr) != SSDB_OK) {
    Kst::Debug::warning(QString("SSDB: %1: %2").arg(source, lastError()));
    return {};
  }
  QStringList names;
  for (size_t i = 0; i < list->len; ++i) {
    const ssdb_field &f = list->fields[i];
    const QString name = QString::fromUtf8(f.name);
    if (f.structure == structure && name != indexFieldString && name != timeFieldString) names << name;
  }
  ssdb_field_list_free(list);
  if (synthetic) {
    names.prepend(timeFieldString);
    names.prepend(indexFieldString);
  }
  if (complete) *complete = true;
  return names;
}

// Prepared (wizard) state: the field list from a probe made off the GUI thread.
struct SsdbPreparedState : PreparedDataSource {
  QMap<QString, SsdbSource::Field> fields;
};

} // namespace

// ------------------------------------------------------------------ SsdbSource

// Normalize ssdb://host:port or host:port. Host names are resolved by the client, which tries
// every address (so localhost works over IPv6 and IPv4).
QString SsdbSource::endpoint(const QString &source) {
  QString host;
  int port = -1;
  if (source.startsWith("ssdb://", Qt::CaseInsensitive)) {
    QUrl url(source);
    if (!url.isValid() || url.scheme().compare("ssdb", Qt::CaseInsensitive) ||
        !url.userInfo().isEmpty() || !url.path().isEmpty() ||
        !url.query().isEmpty() || !url.fragment().isEmpty()) return {};
    host = url.host();
    port = url.port(-1);
  } else {
    static const QRegularExpression pattern("^((?:\\[[0-9a-fA-F:]+\\])|(?:[A-Za-z0-9.-]+)):([0-9]{1,5})$");
    auto match = pattern.match(source);
    if (!match.hasMatch()) return {};
    host = match.captured(1);
    port = match.captured(2).toInt();
  }
  if (host.isEmpty() || port < 1 || port > 65535) return {};
  if (host.contains(':') && !host.startsWith('[')) host = '[' + host + ']';
  return host + ':' + QString::number(port);
}

bool SsdbSource::splitEndpoint(const QString &endpoint, QString *host, quint16 *port) {
  const int colon = endpoint.lastIndexOf(':');
  if (colon <= 0) return false;
  bool ok = false;
  const int p = endpoint.mid(colon + 1).toInt(&ok);
  if (!ok || p < 1 || p > 65535) return false;
  QString h = endpoint.left(colon);
  if (h.startsWith('[') && h.endsWith(']')) h = h.mid(1, h.size() - 2);
  if (h.isEmpty()) return false;
  *host = h;
  *port = quint16(p);
  return true;
}

QStringList SsdbSource::scalarNames() {
  return {"FRAMES", "CONNECTED", "QUEUE_DELAY", "LINK_RATE", "THROUGHPUT", "RTT"};
}

QStringList SsdbSource::stringNames() { return {"FILE", "STATUS"}; }

// --- SSDB_TIMING (Phase 8): time spent in the source per Kst update

static qint64 wallNowNs() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::system_clock::now().time_since_epoch()).count();
}

static const char *const timingNames[] = {"update", "register_vector", "register_matrix", "unregister",
                                          "dirty", "read_decimated", "read_vector", "read_matrix"};

// Adds the time of one call into the source to the current update's record.
class SsdbTimingScope {
  public:
    // only the outermost call counts (readVector → rawReader → registerVectorConsumer nest)
    explicit SsdbTimingScope(SsdbSource *s, int which) : _s(s->_timing && s->_tDepth++ == 0 ? s : nullptr), _src(s), _which(which) {
      if (_s) _t.start();
    }
    ~SsdbTimingScope() {
      if (_src->_timing) --_src->_tDepth;
      if (!_s) return;
      const qint64 ns = _t.nsecsElapsed();
      _s->_tNs += ns;
      _s->_tMaxNs = qMax(_s->_tMaxNs, ns);
      ++_s->_tCalls;
      _s->_tBy[_which].calls++;
      _s->_tBy[_which].ns += ns;
    }
    qint64 elapsed() const { return _s ? _t.nsecsElapsed() : 0; }
  private:
    SsdbSource *_s;
    SsdbSource *_src;
    int _which;
    QElapsedTimer _t;
};

// Write the record of the update that just ended (everything since the previous
// internalDataSourceUpdate()), then open the next one.
void SsdbSource::timingUpdateStart(qint64 wallNs) {
  if (!_timing) return;
  if (_tWall) {
    QJsonObject o{{"src", _address}, {"t", double(_tWall) / 1e9}, {"fc", double(_frameCount)},
                  {"new", double(_tNew)}, {"ssdb_ms", double(_tNs) / 1e6},
                  {"upd_ms", double(_tUpdNs) / 1e6}, {"max_ms", double(_tMaxNs) / 1e6},
                  {"calls", _tCalls}, {"dirty_ranges", double(_tDirty)}, {"consumers", int(_consumers.size())}};
    QJsonObject by;
    for (int k = 0; k < T_N; ++k) {
      if (_tBy[k].calls) by[timingNames[k]] = QJsonArray{_tBy[k].calls, double(_tBy[k].ns) / 1e6};
    }
    o["by"] = by;
    if (_tNew > 0) {
      o["lat_newest_ms"] = _tLatNewest;
      o["lat_oldest_ms"] = _tLatOldest;
    }
    _timing->write(QJsonDocument(o).toJson(QJsonDocument::Compact) + "\n");
    _timing->flush();
  }
  _tWall = wallNs;
  _tNs = _tMaxNs = _tUpdNs = 0;
  _tCalls = 0;
  _tDirty = 0;
  for (auto &b : _tBy) b = {};
  _tNew = 0;
  _tLatNewest = _tLatOldest = -1;
}

// Frames [from, to) became visible: delay = exposure − the frame's grid time (as the probe, §12.3).
void SsdbSource::timingFramesExposed(qint64 from, qint64 to, qint64 wallNs) {
  if (!_timing || to <= from) return;
  _tNew += to - from;
  _tLatNewest = double(wallNs - frameTimeNs(to - 1, _mhz)) / 1e6;
  _tLatOldest = double(wallNs - frameTimeNs(from, _mhz)) / 1e6;
}

SsdbSource::SsdbSource(ObjectStore *store, QSettings *cfg, const QString &filename,
                       const QString &type, const QDomElement &element)
    : SsdbSource(store, cfg, filename, type, element, PreparedDataSourceOptions{}, {}) {}

SsdbSource::SsdbSource(ObjectStore *store, QSettings *cfg, const QString &filename,
                       const QString &type, const QDomElement &element,
                       const PreparedDataSourceOptions &options, PreparedDataSourcePtr prepared)
    : DataSource(store, cfg, filename, type), _address(endpoint(filename)) {
  setInterface(new SsdbVector(*this));
  setInterface(new SsdbMatrix(*this));
  setInterface(new SsdbScalar(*this));
  setInterface(new SsdbString(*this));
  _valid = false;
  if (!validType(type) || !splitEndpoint(_address, &_host, &_port)) return;
  configure(cfg, element, prepared ? &options : nullptr);
  if (auto state = std::dynamic_pointer_cast<SsdbPreparedState>(prepared)) {
    _fields = state->fields;
  } else {
    loadCachedFields(cfg);
  }
  if (const QByteArray path = qgetenv("SSDB_TIMING"); !path.isEmpty()) {
    _timing = std::make_unique<QFile>(QString::fromLocal8Bit(path));
    if (!_timing->open(QIODevice::WriteOnly | QIODevice::Append)) {
      Kst::Debug::warning(QString("SSDB: cannot open SSDB_TIMING file %1").arg(_timing->fileName()));
      _timing.reset();
    }
  }
  // Always valid: a source whose server is down is created disconnected and keeps retrying.
  _valid = true;
  startClient();
  NetworkWatcher::instance()->add(this);
#ifdef KST_SSDB_HAVE_DBUS
  // logind: after resume the socket from before sleep is not trusted
  QDBusConnection::systemBus().connect("org.freedesktop.login1", "/org/freedesktop/login1",
      "org.freedesktop.login1.Manager", "PrepareForSleep", this, SLOT(prepareForSleep(bool)));
#endif
  // updates are driven by the client's notifications (no file watcher)
  startUpdating(File);
  registerChange();
}

SsdbSource::~SsdbSource() {
  if (auto *w = NetworkWatcher::instance()) w->remove(this);
  stopClient();
}

void SsdbSource::configure(QSettings *cfg, const QDomElement &element,
                           const PreparedDataSourceOptions *options) {
  Config c;
  if (cfg) c = readConfig(*cfg, _address);
  if (options) {
    const quint64 m = options->settings.value("frameRateMilliHz").toULongLong();
    if (m) c.mhz = m;
    const quint64 b = options->settings.value("cacheBudgetMb").toULongLong();
    if (b) c.budgetMb = b;
  }
  _mhz = c.mhz;
  _budgetMb = c.budgetMb;
  if (!element.isNull()) {
    QXmlStreamAttributes attrs;
    for (const char *a : {"frameRateMilliHz", "frameRateHz", "cacheBudgetMb"}) {
      if (element.hasAttribute(a)) attrs.append(a, element.attribute(a));
    }
    parseProperties(attrs);
  }
}

// (Re)start the client. Consumers already registered (a frame-rate change) are registered again
// with the new client under the same Kst ids, and the serial Kst sees keeps increasing, so the
// vectors' consumer ids and serials stay valid.
void SsdbSource::startClient() {
  _serialBase = serial() + 1;
  stopClient();
  _frameCount = 0;
  _lastSerial = 0;
  _matrixCache.clear();
  for (Consumer &k : _consumers) k.cid = 0;
  _updatePeriodMs = UpdateManager::self()->minimumUpdatePeriod();
  const QByteArray host = _host.toUtf8();
  _client = ssdb_client_new(host.constData(), _port, "kst", _mhz, uint32_t(qMax(1, _updatePeriodMs)), _budgetMb);
  if (!_client) {
    Kst::Debug::warning(QString("SSDB: %1: %2").arg(_address, lastError()));
    _status = "error: " + lastError();
    return;
  }
  ssdb_set_notifier(_client, ssdbNotify, this);
  _status = "connecting";
  _state = -1;
  for (Consumer &k : _consumers) {
    k.cid = clientRegister(k);
    if (!k.cid) Kst::Debug::warning(QString("SSDB: registering %1: %2").arg(k.field, lastError()));
  }
  _linkRefresh.start();
}

quint64 SsdbSource::clientRegister(const Consumer &k) const {
  if (!_client) return 0;
  const QByteArray name = k.field.toUtf8();
  if (k.matrix) return ssdb_register_matrix(_client, name.constData(), k.frame);
  const Field *f = field(k.field);
  if (!f || f->structure != 0) return 0;
  const VectorConsumer &c = k.spec;
  ssdb_vector_spec spec;
  spec.field = name.constData();
  spec.spf = uint32_t(f->samplesPerFrame);
  spec.range = c.range == VectorConsumer::CountFromEnd ? SSDB_RANGE_COUNT_FROM_END
               : c.range == VectorConsumer::ReadToEnd  ? SSDB_RANGE_READ_TO_END
                                                       : SSDB_RANGE_FIXED;
  spec.first = uint64_t(qMax<qint64>(0, c.first));
  spec.frames = uint64_t(qMax<qint64>(1, c.frames));
  spec.skip = uint64_t(qMax(0, c.skip));
  spec.mean = c.mean ? 1 : 0;
  return ssdb_register_vector(_client, &spec);
}

quint64 SsdbSource::cid(qint64 id) const {
  auto it = _consumers.constFind(id);
  return it == _consumers.cend() ? 0 : it->cid;
}

quint64 SsdbSource::serial() const { return _serialBase + (_client ? ssdb_serial(_client) : 0); }

void SsdbSource::stopClient() {
  if (_client) {
    // after this returns no notification is in progress, and none follows
    ssdb_set_notifier(_client, nullptr, nullptr);
    ssdb_client_free(_client);
    _client = nullptr;
  }
}

void SsdbSource::networkChanged() {
  if (_client) ssdb_network_changed(_client);
}

void SsdbSource::prepareForSleep(bool sleeping) {
  if (!sleeping) networkChanged();
}

void SsdbSource::notified() {
  if (updateType() == File && !UpdateManager::self()->paused()) {
    UpdateManager::self()->doUpdates(false);
  }
}

void SsdbSource::startUpdating(UpdateCheckType type, const QString &file) {
  if (type == File) {
    // "file mode" is the client's notifications: no file watcher, no timer chain
    DataSource::setUpdateType(File);
    resetFileWatcher();
  } else {
    DataSource::startUpdating(type, file);
  }
}

void SsdbSource::setUpdateType(UpdateCheckType type) {
  const UpdateCheckType previous = updateType();
  DataSource::setUpdateType(type);
  // switching to timer mode from file mode: the timer chain has stopped, restart it
  if (type == Timer && previous != Timer) DataSource::startUpdating(Timer);
}

void SsdbSource::reset() {
  if (_client) ssdb_reset(_client);
  _fieldsFromServer = false;
  _matrixCache.clear();
  Object::reset();
}

void SsdbSource::setConfig(quint64 mhz, quint64 budgetMb) {
  if (!mhz) return;
  const bool rateChanged = mhz != _mhz;
  _mhz = mhz;
  _budgetMb = qMax<quint64>(1, budgetMb);
  if (rateChanged) {
    // the frame grid changed: samples per frame follow the new rate, the client starts again
    // (consumers re-registered), and dependents re-read
    for (Field &f : _fields) f.samplesPerFrame = f.structure == 0 ? spfFor(f.rate, _mhz) : 1;
    _fieldsFromServer = false;
    startClient();
    if (store()) store()->resetDataSourceDependents(fileName());
  }
  registerChange();
}

DataSource::UpdateType SsdbSource::internalDataSourceUpdate() {
  if (!_client) return NoChange;
  const qint64 wall = _timing ? wallNowNs() : 0;
  timingUpdateStart(wall);
  SsdbTimingScope timing(this, SsdbSource::T_internalDataSourceUpdate);
  struct UpdTime {
    SsdbSource *s;
    const SsdbTimingScope &t;
    ~UpdTime() { if (s->_timing) s->_tUpdNs += t.elapsed(); }
  } updTime{this, timing};
  // allow the next notification: anything that changes during this update triggers another
  ssdb_acknowledge(_client);
  bool changed = false;
  const int period = UpdateManager::self()->minimumUpdatePeriod();
  if (period != _updatePeriodMs) {
    _updatePeriodMs = period;
    ssdb_set_update_period(_client, uint32_t(qMax(1, period)));
  }
  if (!_fieldsFromServer) {
    ssdb_field_list *list = nullptr;
    if (ssdb_get_field_list(_client, &list) == SSDB_OK) {
      adoptFields(list);
      ssdb_field_list_free(list);
      _fieldsFromServer = true;
      saveCachedFields();
      changed = true;
    }
  }
  const qint64 fc = qint64(ssdb_frame_count(_client));
  if (fc != _frameCount) {
    if (_timing && _frameCount > 0) timingFramesExposed(_frameCount, fc, wallNowNs());
    _frameCount = fc;
    changed = true;
  }
  const quint64 s = serial();
  if (s != _lastSerial) {
    _lastSerial = s;
    changed = true;
  }
  ssdb_status_info st;
  if (ssdb_get_status(_client, &st) == SSDB_OK) {
    QByteArray buf(512, 0);
    const size_t n = ssdb_status_text(_client, buf.data(), size_t(buf.size()));
    if (n >= size_t(buf.size())) {
      buf.resize(int(n) + 1);
      ssdb_status_text(_client, buf.data(), size_t(buf.size()));
    }
    const QString text = QString::fromUtf8(buf.constData());
    if (text != _status || st.state != _state) {
      _status = text;
      _state = st.state;
      _link[0] = st.state == SSDB_STATE_CONNECTED ? 1.0 : 0.0;
      changed = true;
    }
    // link scalars change with nearly every packet: refresh them about once a second
    if (_linkRefresh.elapsed() >= 1000) {
      _linkRefresh.restart();
      _link[1] = st.queue_delay;
      _link[2] = st.link_rate;
      _link[3] = st.throughput;
      _link[4] = st.rtt;
      changed = true;
    }
  }
  return changed ? Updated : NoChange;
}

void SsdbSource::adoptFields(const ssdb_field_list *list) {
  QMap<QString, Field> fields;
  for (size_t i = 0; i < list->len; ++i) {
    const ssdb_field &f = list->fields[i];
    const QString name = QString::fromUtf8(f.name);
    if (name == indexFieldString || name == timeFieldString) continue;
    Field field;
    field.structure = f.structure;
    field.rate = f.has_rate ? f.rate : NAN;
    field.samplesPerFrame = f.structure == 0 ? spfFor(field.rate, _mhz) : 1;
    field.units = f.units ? QString::fromUtf8(f.units) : QString();
    field.quantity = f.quantity ? QString::fromUtf8(f.quantity) : QString();
    fields.insert(name, field);
  }
  _fields.swap(fields);
}

// The field list is cached in the settings, so a session opened while the server is down
// still knows its fields and their samples per frame.
void SsdbSource::loadCachedFields(QSettings *cfg) {
  if (!cfg) return;
  cfg->beginGroup("SSDB");
  cfg->beginGroup(_address);
  const QStringList entries = cfg->value("fields").toStringList();
  cfg->endGroup();
  cfg->endGroup();
  for (const QString &e : entries) {
    const QStringList p = e.split('\t');
    if (p.size() < 5) continue;
    Field f;
    f.structure = p[1].toInt();
    f.rate = p[2].isEmpty() ? NAN : p[2].toDouble();
    f.samplesPerFrame = f.structure == 0 ? spfFor(f.rate, _mhz) : 1;
    f.units = p[3];
    f.quantity = p[4];
    _fields.insert(p[0], f);
  }
}

void SsdbSource::saveCachedFields() {
  if (!_cfg) return;
  QStringList entries;
  for (auto it = _fields.cbegin(); it != _fields.cend(); ++it) {
    const Field &f = it.value();
    entries << QStringList{it.key(), QString::number(f.structure),
                           std::isfinite(f.rate) ? QString::number(f.rate, 'g', 17) : QString(),
                           f.units, f.quantity}.join('\t');
  }
  _cfg->beginGroup("SSDB");
  _cfg->beginGroup(_address);
  _cfg->setValue("fields", entries);
  _cfg->endGroup();
  _cfg->endGroup();
}

QString SsdbSource::fileType() const { return ssdbTypeString; }
QString SsdbSource::typeString() const { return ssdbTypeString; }

void SsdbSource::save(QXmlStreamWriter &writer) {
  writer.writeAttribute("frameRateMilliHz", QString::number(_mhz));
  writer.writeAttribute("cacheBudgetMb", QString::number(_budgetMb));
}

// Session attributes; a legacy frameRateHz is rounded to mHz, end-delay and repair-window
// attributes are ignored.
void SsdbSource::parseProperties(QXmlStreamAttributes &properties) {
  bool ok = false;
  const quint64 m = properties.value("frameRateMilliHz").toString().toULongLong(&ok);
  quint64 mhz = ok && m ? m : 0;
  if (!mhz && properties.hasAttribute("frameRateHz")) {
    mhz = milliHzFromHz(properties.value("frameRateHz").toString().toDouble());
  }
  const quint64 b = properties.value("cacheBudgetMb").toString().toULongLong(&ok);
  if (_client) {
    setConfig(mhz ? mhz : _mhz, ok && b ? b : _budgetMb);
  } else {
    if (mhz) _mhz = mhz;
    if (ok && b) _budgetMb = b;
  }
}

bool SsdbSource::isEmpty() const { return _frameCount == 0; }

QStringList SsdbSource::vectorList() const {
  QStringList names;
  for (auto it = _fields.cbegin(); it != _fields.cend(); ++it)
    if (it->structure == 0) names << it.key();
  names.prepend(timeFieldString);
  names.prepend(indexFieldString);
  return names;
}

bool SsdbSource::isVectorField(const QString &name) const {
  if (name == indexFieldString || name == timeFieldString) return true;
  auto it = _fields.constFind(name);
  return it != _fields.cend() && it->structure == 0;
}

const SsdbSource::Field *SsdbSource::field(const QString &name) const {
  auto it = _fields.constFind(name);
  return it == _fields.cend() ? nullptr : &it.value();
}

QStringList SsdbSource::matrixNames() const {
  QStringList names;
  for (auto it = _fields.cbegin(); it != _fields.cend(); ++it)
    if (it->structure == 2) names << it.key();
  return names;
}

bool SsdbSource::isMatrixField(const QString &name) const {
  auto it = _fields.constFind(name);
  return it != _fields.cend() && it->structure == 2;
}

double SsdbSource::scalarValue(const QString &name) const {
  if (name == "FRAMES") return frameCount();
  const int i = QStringList{"CONNECTED", "QUEUE_DELAY", "LINK_RATE", "THROUGHPUT", "RTT"}.indexOf(name);
  return i >= 0 ? _link[i] : NAN;
}

DataVector::DataInfo SsdbSource::vectorInfo(const QString &name) const {
  if (name == indexFieldString || name == timeFieldString) return DataVector::DataInfo(double(_frameCount), 1);
  const Field *f = field(name);
  return f && f->structure == 0 ? DataVector::DataInfo(double(_frameCount), f->samplesPerFrame)
                                : DataVector::DataInfo();
}

// --- consumers

qint64 SsdbSource::registerVectorConsumer(const VectorConsumer &c) {
  SsdbTimingScope timing(this, SsdbSource::T_registerVectorConsumer);
  const Field *f = field(c.field);
  if (!_client || !f || f->structure != 0) return 0; // INDEX/TIME and unknown fields: plain reads
  Consumer k;
  k.field = c.field;
  k.spec = c;
  k.cid = clientRegister(k);
  if (!k.cid) {
    Kst::Debug::warning(QString("SSDB: registering %1: %2").arg(c.field, lastError()));
    return 0;
  }
  k.skip = c.skip > 1 ? c.skip : 0;
  k.mean = c.mean;
  k.phase = (k.skip && c.range != VectorConsumer::CountFromEnd) ? qMax<qint64>(0, c.first) % k.skip : 0;
  const qint64 id = _nextId++;
  _consumers.insert(id, k);
  if (!k.skip && !_rawReaders.contains(c.field)) _rawReaders.insert(c.field, id);
  return id;
}

qint64 SsdbSource::registerMatrixConsumer(const QString &name, qint64 frame) {
  SsdbTimingScope timing(this, SsdbSource::T_registerMatrixConsumer);
  if (!_client || !isMatrixField(name)) return 0;
  Consumer k;
  k.field = name;
  k.matrix = true;
  k.frame = frame < 0 ? -1 : frame;
  k.cid = clientRegister(k);
  if (!k.cid) return 0;
  const qint64 id = _nextId++;
  _consumers.insert(id, k);
  _matrixConsumers.insert(qMakePair(name, k.frame), id);
  return id;
}

void SsdbSource::unregisterConsumer(qint64 id) {
  SsdbTimingScope timing(this, SsdbSource::T_unregisterConsumer);
  auto it = _consumers.find(id);
  if (it == _consumers.end()) return;
  const Consumer k = it.value();
  _consumers.erase(it);
  if (_client && k.cid) ssdb_unregister(_client, k.cid);
  _matrixCache.remove(id);
  if (k.matrix) {
    _matrixConsumers.remove(qMakePair(k.field, k.frame));
  } else if (_rawReaders.value(k.field) == id) {
    _rawReaders.remove(k.field);
    for (auto c = _consumers.cbegin(); c != _consumers.cend(); ++c) {
      if (!c->matrix && !c->skip && c->field == k.field) {
        _rawReaders.insert(k.field, c.key());
        break;
      }
    }
  }
}

quint64 SsdbSource::dirtySerial(qint64) const { return serial(); }

QList<QPair<qint64, qint64>> SsdbSource::dirtyFrameRanges(qint64 id, quint64 since, quint64 *serialOut) {
  SsdbTimingScope timing(this, SsdbSource::T_dirtyFrameRanges);
  QList<QPair<qint64, qint64>> out;
  if (serialOut) *serialOut = since;
  const quint64 c = cid(id);
  if (!_client || !c) return out;
  ssdb_frame_range ranges[64];
  size_t n = 0;
  // a serial from before the client restarted: everything the new client has is newer
  const uint64_t clientSince = since > _serialBase ? since - _serialBase : 0;
  uint64_t s = clientSince;
  if (ssdb_dirty_ranges(_client, c, clientSince, ranges, 64, &n, &s) != SSDB_OK) return out;
  for (size_t i = 0; i < n; ++i) out << qMakePair(qint64(ranges[i].first), qint64(ranges[i].last));
  if (_timing) _tDirty += qint64(n);
  if (serialOut) *serialOut = _serialBase + s;
  return out;
}

int SsdbSource::readDecimated(qint64 id, const QString &, double *out, qint64 firstFrame, int n,
                              int skip, bool mean) {
  SsdbTimingScope timing(this, SsdbSource::T_readDecimated);
  auto it = _consumers.constFind(id);
  if (!_client || it == _consumers.cend() || !it->skip || it->skip != skip || it->mean != mean) return -1;
  if (n <= 0) return 0;
  if (firstFrame < it->phase) return -1;
  // output k is the block starting at frame phase + k·skip
  const qint64 block = (firstFrame - it->phase) / skip;
  if (!it->cid || ssdb_read_vector(_client, it->cid, uint64_t(block), out, size_t(n)) != SSDB_OK) return -1;
  return n;
}

DataSource::LoadProgress SsdbSource::loadProgress() const {
  LoadProgress p;
  ssdb_status_info st;
  if (_client && ssdb_get_status(_client, &st) == SSDB_OK) p.pending = qint64(st.pending_requests);
  return p;
}

// A raw consumer to read `field` through: a registered vector's, or an internal one created on
// demand for readers that are not vectors (it covers the requested range).
qint64 SsdbSource::rawReader(const QString &name, qint64 first, qint64 frames) {
  const qint64 id = _rawReaders.value(name);
  if (id) return id;
  VectorConsumer c;
  c.field = name;
  c.range = VectorConsumer::Fixed;
  c.first = first;
  c.frames = frames;
  const qint64 nid = registerVectorConsumer(c);
  if (nid) _consumers[nid].internal = true;
  return nid;
}

int SsdbSource::readVector(double *data, const QString &name, const DataVector::ReadInfo &info) {
  SsdbTimingScope timing(this, SsdbSource::T_readVector);
  if (!data || !std::isfinite(info.startingFrame) || info.startingFrame < 0) return -1;
  const bool one = info.singleSample || info.numberOfFrames < 0;
  if (!one && (!std::isfinite(info.numberOfFrames) || info.numberOfFrames <= 0)) return -1;
  if (info.startingFrame >= double(_frameCount)) return 0;
  const qint64 first = qint64(info.startingFrame);
  const double frames = one ? 1 : qMin(std::trunc(info.numberOfFrames), double(_frameCount - first));
  if (frames <= 0 || frames > INT_MAX) return 0;
  const int count = int(frames);

  if (name == indexFieldString || name == timeFieldString) {
    for (int i = 0; i < count; ++i) {
      data[i] = name == indexFieldString ? double(first + i) : double(frameTimeNs(first + i, _mhz)) / 1.0e9;
    }
    return count;
  }
  const Field *f = field(name);
  if (!_client || !f || f->structure != 0) return -1;
  const qint64 spf = f->samplesPerFrame;
  const double values = one ? 1.0 : frames * double(spf);
  if (values > INT_MAX) return -1;
  const quint64 c = cid(rawReader(name, first, qint64(frames)));
  if (!c) return -1;
  if (ssdb_read_vector(_client, c, uint64_t(first * spf), data, size_t(values)) != SSDB_OK) return -1;
  return int(values);
}

// --- matrices: one matrix per Kst matrix, the latest at or before its frame boundary (§5.5)

qint64 SsdbSource::matrixConsumer(const QString &name, qint64 frame) const {
  if (frame < 0 || (_frameCount > 0 && frame == _frameCount - 1)) {
    if (qint64 id = _matrixConsumers.value(qMakePair(name, qint64(-1)))) return id;
  }
  if (frame >= 0) {
    if (qint64 id = _matrixConsumers.value(qMakePair(name, frame))) return id;
  }
  // not a registered matrix: register on demand (e.g. a dialog preview)
  return const_cast<SsdbSource *>(this)->registerMatrixConsumer(name, frame);
}

const SsdbSource::CachedMatrix *SsdbSource::matrix(qint64 id) const {
  const quint64 c = cid(id);
  if (!_client || !c) return nullptr;
  const qint64 version = ssdb_matrix_version(_client, c);
  auto it = _matrixCache.find(id);
  if (it != _matrixCache.end() && it->version == version) return &it.value();
  CachedMatrix m;
  m.version = version;
  ssdb_matrix *raw = nullptr;
  if (version != LLONG_MIN && ssdb_read_matrix(_client, c, &raw) == SSDB_OK && raw) {
    const quint64 total = quint64(raw->rows) * raw->cols;
    if (raw->rows <= uint32_t(INT_MAX) && raw->cols <= uint32_t(INT_MAX) && total <= quint64(INT_MAX)) {
      m.rows = int(raw->rows);
      m.cols = int(raw->cols);
      m.values.resize(int(total));
      std::copy_n(raw->data, total, m.values.data());
    }
    ssdb_matrix_free(raw);
  }
  return &(_matrixCache[id] = m);
}

DataMatrix::DataInfo SsdbSource::matrixInfo(const QString &name, qint64 frame) const {
  DataMatrix::DataInfo info;
  if (!isMatrixField(name) || _frameCount <= 0 || frame >= _frameCount) return info;
  info.frameCount = _frameCount;
  const CachedMatrix *m = matrix(matrixConsumer(name, frame));
  // 0×0 when no matrix at or before the frame is known
  info.xSize = m ? m->cols : 0;
  info.ySize = m ? m->rows : 0;
  return info;
}

DataMatrix::DataInfo SsdbSource::matrixDataInfo(const QString &name, qint64 frame) const {
  return matrixInfo(name, frame);
}

qint64 SsdbSource::matrixFrameCount(const QString &name) const {
  return isMatrixField(name) ? _frameCount : 0;
}

int SsdbSource::readMatrix(MatrixData *data, const QString &name, const DataMatrix::ReadInfo &info) {
  SsdbTimingScope timing(this, SsdbSource::T_readMatrix);
  if (info.skip > 0) return -9999; // DataMatrix falls back to per-pixel reads
  const qint64 requested = qint64(info.xNumSteps) * info.yNumSteps;
  const auto clearRequested = [&]() {
    if (data && data->z && requested > 0 && requested <= INT_MAX)
      std::fill_n(data->z, int(requested), std::numeric_limits<double>::quiet_NaN());
    if (data) {
      data->xMin = info.xStart;
      data->yMin = info.yStart;
      data->xStepSize = 1;
      data->yStepSize = 1;
    }
  };
  if (!data || !data->z || info.frame < 0 || info.xStart < 0 || info.yStart < 0 ||
      info.xNumSteps <= 0 || info.yNumSteps <= 0 || !isMatrixField(name) || info.frame >= _frameCount) {
    clearRequested();
    return 0;
  }
  const CachedMatrix *m = matrix(matrixConsumer(name, info.frame));
  if (!m || m->rows == 0 || m->cols == 0 || info.xStart >= m->cols || info.yStart >= m->rows) {
    clearRequested();
    return 0;
  }
  const int width = qMin(info.xNumSteps, m->cols - info.xStart);
  const int height = qMin(info.yNumSteps, m->rows - info.yStart);
  int copied = 0;
  // Kst stores z as x * ySize + y; SSDB matrices are row-major.
  for (int x = 0; x < width; ++x)
    for (int y = 0; y < height; ++y)
      data->z[copied++] = m->values[(info.yStart + y) * m->cols + info.xStart + x];
  data->xMin = info.xStart;
  data->yMin = info.yStart;
  data->xStepSize = 1;
  data->yStepSize = 1;
  return copied;
}

// ------------------------------------------------------------------ plugin

QString SsdbSourcePlugin::pluginName() const { return tr("SSDB Reader"); }

QString SsdbSourcePlugin::pluginDescription() const {
  return tr("SSDB scalar time-series and indexed matrices, streamed live with history loaded "
            "in the background");
}

DataSource *SsdbSourcePlugin::create(ObjectStore *store, QSettings *cfg, const QString &name,
                                     const QString &type, const QDomElement &element) const {
  return new SsdbSource(store, cfg, name, type, element);
}

QStringList SsdbSourcePlugin::matrixList(QSettings *, const QString &name, const QString &type,
                                         QString *suggestion, bool *complete) const {
  return available(name, type, suggestion, complete) ? probeFields(name, 2, false, complete) : QStringList();
}

QStringList SsdbSourcePlugin::fieldList(QSettings *, const QString &name, const QString &type,
                                        QString *suggestion, bool *complete) const {
  return available(name, type, suggestion, complete) ? probeFields(name, 0, true, complete) : QStringList();
}

QStringList SsdbSourcePlugin::scalarList(QSettings *, const QString &name, const QString &type,
                                         QString *suggestion, bool *complete) const {
  return available(name, type, suggestion, complete) ? SsdbSource::scalarNames() : QStringList();
}

QStringList SsdbSourcePlugin::stringList(QSettings *, const QString &name, const QString &type,
                                         QString *suggestion, bool *complete) const {
  return available(name, type, suggestion, complete) ? SsdbSource::stringNames() : QStringList();
}

int SsdbSourcePlugin::understands(QSettings *, const QString &name) const {
  return SsdbSource::endpoint(name).isEmpty() ? 0 : 95;
}

bool SsdbSourcePlugin::isNonFileSource(const QString &name) const {
  return !SsdbSource::endpoint(name).isEmpty();
}

bool SsdbSourcePlugin::supportsTime(QSettings *, const QString &) const { return true; }

QStringList SsdbSourcePlugin::provides() const { return {ssdbTypeString}; }

DataSourceConfigWidget *SsdbSourcePlugin::configWidget(QSettings *cfg, const QString &name) const {
  return cfg ? new SsdbConfigWidget(*cfg, SsdbSource::endpoint(name)) : nullptr;
}

// Options for scripts (devel-docs/ipc_protocol.md, section 13.5).
QVariantMap SsdbSourcePlugin::scriptOptions(DataSource *source) const {
  auto *src = qobject_cast<SsdbSource *>(source);
  if (!src) return {};
  QVariantMap o;
  o["frame_rate"] = double(src->frameRateMilliHz()) / 1000.0;
  o["cache_budget_mb"] = double(src->cacheBudgetMb());
  return o;
}

// As SsdbConfigWidget::save (the dialog's OK): a frame rate change reloads the source; the cache
// budget applies at the next reload.
QString SsdbSourcePlugin::setScriptOptions(QSettings *cfg, const QString &file, DataSource *source,
                                           const QVariantMap &options) const {
  auto *src = qobject_cast<SsdbSource *>(source);
  const QString address = SsdbSource::endpoint(file);
  Config c = cfg ? readConfig(*cfg, address) : Config();
  if (src) {
    c.mhz = src->frameRateMilliHz();
    c.budgetMb = src->cacheBudgetMb();
  }
  for (auto it = options.begin(); it != options.end(); ++it) {
    if (it.key() == "frame_rate") {
      const double hz = it.value().toDouble();
      const quint64 mhz = hz > 0 && hz <= 1e6 ? milliHzFromHz(hz) : 0;
      if (!mhz) return QString("frame_rate is from 0.001 to 1000000 Hz, not %1").arg(hz);
      c.mhz = mhz;
    } else if (it.key() == "cache_budget_mb") {
      const qint64 mb = it.value().toLongLong();
      if (mb < 16 || mb > (1 << 20)) return QString("cache_budget_mb is from 16 to 1048576, not %1").arg(mb);
      c.budgetMb = quint64(mb);
    } else {
      return QString("an ssdb source has no option '%1'").arg(it.key());
    }
  }
  if (cfg) writeConfig(*cfg, address, c.mhz, c.budgetMb);
  if (src) src->setConfig(c.mhz, c.budgetMb);
  return QString();
}

PreparedDataSourceOptions SsdbSourcePlugin::prepareOptions(QSettings *cfg, const QString &name) const {
  PreparedDataSourceOptions options;
  options.endpoint = SsdbSource::endpoint(name);
  // Distinct QSettings instances are reentrant; sharing a grouped one with workers is not.
  Config c;
  if (cfg) {
    QSettings saved(cfg->fileName(), cfg->format());
    c = readConfig(saved, options.endpoint);
  }
  options.settings = {{"frameRateMilliHz", QVariant::fromValue(c.mhz)},
                      {"cacheBudgetMb", QVariant::fromValue(c.budgetMb)}};
  return options;
}

// Runs on a worker thread with the budget left of the wizard's 5 s: probe the field list
// (resolve, connect, handshake, list), without the old-server check.
PreparedDataSourcePtr SsdbSourcePlugin::prepare(const PreparedDataSourceOptions &,
    const QString &numeric, qint64 remainingMs, const std::atomic_bool &cancelled,
    QString &error) const {
  if (cancelled || remainingMs <= 0) {
    error = "timeout";
    return {};
  }
  QString host;
  quint16 port = 0;
  if (!SsdbSource::splitEndpoint(numeric, &host, &port)) {
    error = "bad address " + numeric;
    return {};
  }
  ssdb_field_list *list = nullptr;
  const QByteArray h = host.toUtf8();
  const int rc = ssdb_probe(h.constData(), port, uint32_t(qMin<qint64>(remainingMs, UINT_MAX)), &list, nullptr);
  if (rc != SSDB_OK) {
    error = rc == SSDB_PROBE_TIMEOUT ? QString("timeout") : lastError();
    return {};
  }
  auto state = std::make_shared<SsdbPreparedState>();
  for (size_t i = 0; i < list->len; ++i) {
    const ssdb_field &f = list->fields[i];
    const QString name = QString::fromUtf8(f.name);
    if (name == indexFieldString || name == timeFieldString) continue;
    SsdbSource::Field field;
    field.structure = f.structure;
    field.rate = f.has_rate ? f.rate : NAN;
    field.units = f.units ? QString::fromUtf8(f.units) : QString();
    field.quantity = f.quantity ? QString::fromUtf8(f.quantity) : QString();
    state->fields.insert(name, field);
  }
  ssdb_field_list_free(list);
  if (cancelled) {
    error = "cancelled";
    return {};
  }
  return state;
}

DataSource *SsdbSourcePlugin::createPrepared(ObjectStore *store, QSettings *cfg, const QString &name,
    const PreparedDataSourceOptions &options, PreparedDataSourcePtr prepared) const {
  auto state = std::dynamic_pointer_cast<SsdbPreparedState>(prepared);
  if (!state) return nullptr;
  const quint64 mhz = options.settings.value("frameRateMilliHz").toULongLong();
  for (auto &f : state->fields) {
    f.samplesPerFrame = f.structure == 0 ? spfFor(f.rate, mhz ? mhz : defaultMilliHz) : 1;
  }
  return new SsdbSource(store, cfg, name, QString(), QDomElement(), options, std::move(prepared));
}
