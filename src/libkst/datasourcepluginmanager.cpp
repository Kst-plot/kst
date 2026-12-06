/***************************************************************************
 *                                                                         *
 *   copyright : (C) 2010 The University of Toronto                        *
 *                   netterfield@astro.utoronto.ca                         *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#include "datasourcepluginmanager.h"


#include "datasource.h"

#include <assert.h>

#include <QApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLibraryInfo>
#include <QPluginLoader>
#include <QMutex>
#include <QRecursiveMutex>
#include <QSet>
#include <QTextDocument>
#include <QUrl>
#include <QXmlStreamWriter>
#include <QTimer>
#include <QFileSystemWatcher>

#include "datacollection.h"
#include "debug.h"
#include "objectstore.h"
#include "scalar.h"
#include "string.h"
#include "updatemanager.h"
#include "settings.h"
#include "dataplugin.h"

#define DATASOURCE_UPDATE_TIMER_LENGTH 1000

using namespace Kst;

// Protect shared plugin admission/cache state, never the network preparation.
static QRecursiveMutex managerMutex;

// Missing files already reported by loadSource().
static QMutex reportedMissingMutex;
static QSet<QString> reportedMissing;

QStringList Kst::pluginSearchPaths()
{
  QStringList pluginPaths;

  QDir rootDir = QApplication::applicationDirPath();
  rootDir.cdUp();
  QString path = rootDir.canonicalPath() + '/';
  pluginPaths << path + QLatin1String("plugins");
  pluginPaths << path + QLatin1String(KST_INSTALL_PLUGINS);
#if defined(__QNX__)
  pluginPaths << "app/native/plugins";
#endif

  // rootDir.cdUp();
  // path = rootDir.canonicalPath() + '/';
  // path += QLatin1String(KST_INSTALL_PLUGINS);
  // // Visal Studio paths
  // pluginPaths << path + QLatin1String("/Release");
  // pluginPaths << path + QLatin1String("/Debug");
  // pluginPaths << path + QLatin1String("/RelWithDebInfo");

  Debug::self()->log(DataSource::tr("\nPlugin Search Paths:"));
  foreach(const QString& p, pluginPaths) {
    Debug::self()->log(QString("-> %1").arg(p));
  }

  return pluginPaths;
}


QSettings& DataSourcePluginManager::settingsObject()
{
  static QSettings& settingsObject = createSettings("data");
  return settingsObject;
}

QMap<QString,QString> DataSourcePluginManager::url_map;


const QMap<QString,QString> DataSourcePluginManager::urlMap() {
  QMutexLocker locker(&managerMutex);
  return url_map;
}

void DataSourcePluginManager::init() {
  initPlugins();
}




struct FoundPlugin
{
  FoundPlugin(const SharedPtr<DataSourcePluginInterface>& plug, const QString& path) :
    plugin(plug),
    filePath(path)
   {}

  SharedPtr<DataSourcePluginInterface> plugin;
  // TODO add filepath to PluginInterface
  QString filePath;
};

typedef QList<FoundPlugin> PluginList;
static PluginList _pluginList;


void DataSourcePluginManager::cleanupForExit() {
  QMutexLocker locker(&managerMutex);
  _pluginList.clear();
  qDebug() << "cleaning up for exit in datasource";
//   for (QMap<QString,QString>::Iterator i = urlMap.begin(); i != urlMap.end(); ++i) {
//     KIO::NetAccess::removeTempFile(i.value());
//   }
  url_map.clear();
}


QString DataSourcePluginManager::obtainFile(const QString& source) {
  QMutexLocker locker(&managerMutex);
  if (source.isEmpty()) {
    return QString();
  }

  if (url_map.contains(source)) {
    return url_map[source];
  }

  // Normalize only explicit file URLs and existing relative paths. A missing
  // identifier belongs to datasource plugins; do not reinterpret it globally.
  const QUrl url(source);
  if (url.isValid() && url.scheme().compare("file", Qt::CaseInsensitive) == 0) {
    const QString localFile = url.toLocalFile();
    url_map[source] = localFile;
    return localFile;
  }
  const QFileInfo info(source);
  if (info.exists() && info.isRelative()) {
    const QString localFile = info.absoluteFilePath();
    url_map[source] = localFile;
    return localFile;
  }

  // Opaque identifiers, plain paths, and non-file URLs are returned unchanged.
  url_map[source] = source;
  return source;
}


// Scans for plugins and stores the information for them in "_pluginList"
static void scanPlugins() {
  PluginList tmpList;

  Debug::self()->log(DataSource::tr("Scanning for data-source plugins."));

  foreach (QObject *plugin, QPluginLoader::staticInstances()) {
    //try a cast
    if (DataSourcePluginInterface *ds = qobject_cast<DataSourcePluginInterface*>(plugin)) {
      tmpList.append(FoundPlugin(ds, ""));
    }
  }

  QStringList pluginPaths = pluginSearchPaths();
  foreach (const QString& pluginPath, pluginPaths) {
    QDir d(pluginPath);
    foreach (const QString &fileName, d.entryList(QDir::Files)) {
        if (!fileName.startsWith(QLatin1String("libdatasource")))
            continue;
#ifdef Q_OS_WIN
        if (!fileName.endsWith(QLatin1String(".dll")))
            continue;
#endif
        QPluginLoader loader(d.absoluteFilePath(fileName));
        QObject *plugin = loader.instance();
        if (plugin) {
          if (DataSourcePluginInterface *ds = qobject_cast<DataSourcePluginInterface*>(plugin)) {

            tmpList.append(FoundPlugin(ds, d.absoluteFilePath(fileName)));
            Debug::self()->log(DataSource::tr("Plugin loaded: %1").arg(fileName));
          }
        } else {
            Debug::self()->log(DataSource::tr("instance failed for %1 (%2)").arg(fileName).arg(loader.errorString()));
            qDebug() << "Plugin load failed for" << fileName << ":" << loader.errorString();
        }
    }
  }

  // This cleans up plugins that have been uninstalled and adds in new ones.
  // Since it is a shared pointer it can't dangle anywhere.
  _pluginList.clear();
  _pluginList = tmpList;
}

void DataSourcePluginManager::initPlugins() {
  QMutexLocker locker(&managerMutex);
  if (_pluginList.isEmpty()) {
      scanPlugins();
  }
}

static PluginList pluginSnapshot() {
  QMutexLocker locker(&managerMutex);
  DataSourcePluginManager::initPlugins();
  return _pluginList;
}

QStringList DataSourcePluginManager::pluginList() {
    // Ensure state.  When using kstapp MainWindow calls init.
  init();

  QStringList plugins;
  const PluginList info = pluginSnapshot();
  for (PluginList::ConstIterator it = info.constBegin(); it != info.constEnd(); ++it) {
    plugins += (*it).plugin->pluginName();
  }

  return plugins;
}


QString DataSourcePluginManager::pluginFileName(const QString& pluginName)
{
  const PluginList info = pluginSnapshot();
  for (PluginList::ConstIterator it = info.constBegin(); it != info.constEnd(); ++it) {
    if (it->plugin->pluginName() == pluginName) {
      return it->filePath;
    }
  }
  return "not available";
}


int DataSourcePluginManager::PluginSortContainer::operator<(const PluginSortContainer& x) const {
  return match > x.match; // yes, this is by design.  biggest go first
}
int DataSourcePluginManager::PluginSortContainer::operator==(const PluginSortContainer& x) const {
  return match == x.match;
}



QList<DataSourcePluginManager::PluginSortContainer> DataSourcePluginManager::bestPluginsForSource(const QString& filename, const QString& type) {

  QList<PluginSortContainer> bestPlugins;
  DataSourcePluginManager::init();

  PluginList info = pluginSnapshot();

  if (!type.isEmpty()) {
    for (PluginList::Iterator it = info.begin(); it != info.end(); ++it) {
      if (DataSourcePluginInterface *p = (*it).plugin.data()) {
        if (p->provides(type)) {
          PluginSortContainer psc;
          psc.match = 100;
          psc.plugin = p;
          bestPlugins.append(psc);
          return bestPlugins;
        }
      }
    }
  }

  for (PluginList::Iterator it = info.begin(); it != info.end(); ++it) {
    PluginSortContainer psc;
    if (DataSourcePluginInterface *p = (*it).plugin.data()) {
      if ((psc.match = p->understands(&settingsObject(), filename)) > 0) {
        psc.plugin = p;
        bestPlugins.append(psc);
      }
    }
  }

  std::sort(bestPlugins.begin(), bestPlugins.end());

  return bestPlugins;
}


bool DataSourcePluginManager::pluginRecognizesNonFileSource(const QString& identifier,
                                                             const QString& normalized,
                                                             const QString& type) {
  const QUrl inputUrl(identifier);
  if (inputUrl.scheme().compare("file", Qt::CaseInsensitive) == 0) return false;
  DataSourcePluginManager::init();

  PluginList info = pluginSnapshot();
  for (PluginList::Iterator it = info.begin(); it != info.end(); ++it) {
    DataSourcePluginInterface *plugin = it->plugin.data();
    if (!plugin || (!type.isEmpty() && !plugin->provides(type)) ||
        plugin->understands(&settingsObject(), normalized) <= 0) continue;
    QObject *pluginObject = dynamic_cast<QObject *>(plugin);
    auto *nonFilePlugin = qobject_cast<NonFileDataSourcePluginInterface *>(pluginObject);
    if (nonFilePlugin && nonFilePlugin->isNonFileSource(identifier)) return true;
  }
  return false;
}


DataSourcePtr DataSourcePluginManager::findPluginFor(ObjectStore *store, const QString& filename, const QString& type, const QDomElement& e) {

  QList<PluginSortContainer> bestPlugins = bestPluginsForSource(filename, type);

  // we don't actually iterate here, unless the first plugin fails.  (Not sure this helps at all.)
  for (QList<PluginSortContainer>::Iterator i = bestPlugins.begin(); i != bestPlugins.end(); ++i) {
    DataSourcePtr plugin = (*i).plugin->create(store, &settingsObject(), filename, QString(), e);
    if (addSourcePrimitives(store, plugin)) return plugin;
  }
  return 0L;
}

bool DataSourcePluginManager::addSourcePrimitives(ObjectStore *store, DataSourcePtr plugin) {
  // Failed constructors must not publish a source or any slave primitives.
  if (!plugin || !plugin->isValid()) return false;
  const QStringList strings = plugin->string().list();
  foreach(const QString& key, strings) {
    QString value;
    DataString::ReadInfo readInfo(&value);
    plugin->string().read(key, readInfo);
    StringPtr s = store->createObject<String>();
    s->setProvider(plugin);
    s->setSlaveName(key);
    s->setValue(value);
    plugin->slavePrimitives.append(s);
  }
  const QStringList scalars = plugin->scalar().list();
  foreach(const QString& key, scalars) {
    double value = 0;
    DataScalar::ReadInfo readInfo(&value);
    plugin->scalar().read(key, readInfo);
    ScalarPtr s = store->createObject<Scalar>();
    s->setProvider(plugin);
    s->setSlaveName(key);
    plugin->slavePrimitives.append(s);
    s->setValue(value);
  }
  return true;
}

SharedPtr<DataSourcePluginInterface> DataSourcePluginManager::preparationPlugin(const QString &filename) {
  // Do not reinterpret explicit local file URLs as remote identifiers.
  if (QUrl(filename).scheme().compare("file", Qt::CaseInsensitive) == 0) return nullptr;
  init();
  auto info = pluginSnapshot();
  for (auto &entry : info) {
    auto *object = dynamic_cast<QObject *>(entry.plugin.data());
    auto *prepared = qobject_cast<PreparedDataSourcePluginInterface *>(object);
    auto *nonFile = qobject_cast<NonFileDataSourcePluginInterface *>(object);
    if (prepared && nonFile && nonFile->isNonFileSource(filename)) return entry.plugin;
  }
  return nullptr;
}

DataSourcePtr DataSourcePluginManager::adoptPreparedSource(ObjectStore *store,
    const QString &filename, SharedPtr<DataSourcePluginInterface> plugin,
    const PreparedDataSourceOptions &options, PreparedDataSourcePtr prepared,
    bool updatesDisabled) {
  if (!store || !plugin || !prepared) return nullptr;
  auto reused = store->dataSourceList().findReusableFileName(filename);
  if (reused && reused->isValid()) return reused;
  auto *capability = qobject_cast<PreparedDataSourcePluginInterface *>(dynamic_cast<QObject *>(plugin.data()));
  if (!capability) return nullptr;
  DataSourcePtr source = capability->createPrepared(store, &settingsObject(), filename, options, std::move(prepared));
  if (!addSourcePrimitives(store, source)) return nullptr;
  store->addObject<DataSource>(source);
  if (!updatesDisabled) source->enableUpdates();
  return source;
}


DataSourcePtr DataSourcePluginManager::loadSource(ObjectStore *store, const QString& filename, const QString& type, QString *reason) {

#ifndef Q_OS_WIN32
  //if (filename == "stdin" || filename == "-") {
    // FIXME: what store do we put this in?
  //  return new StdinSource(0, settingsObject());
  //}
#endif
  QString fn = obtainFile(filename);
  if (fn.isEmpty()) {
    return 0;
  }

  if (!QFileInfo(fn).exists() && !pluginRecognizesNonFileSource(filename, fn, type)) {
    // Every vector, matrix, scalar and string read from a missing file tries
    // to load it again: report each missing file once, until it turns up.
    const QString msg = QObject::tr("File '%1' does not exist.").arg(fn);
    if (reason) {
      *reason = msg;
    }
    bool firstReport;
    {
      QMutexLocker lock(&reportedMissingMutex);
      firstReport = !reportedMissing.contains(fn);
      reportedMissing.insert(fn);
    }
    if (firstReport && !reason) {
      Debug::self()->log(msg, Debug::Warning);
    }
    return 0;
  }
  {
    QMutexLocker lock(&reportedMissingMutex);
    reportedMissing.remove(fn);
  }

  DataSourcePtr dataSource = findPluginFor(store, fn, type);
  if (dataSource) {
    store->addObject<DataSource>(dataSource);
  }

  return dataSource;
}


DataSourcePtr DataSourcePluginManager::findOrLoadSource(ObjectStore *store, const QString& filename, bool updatesDisabled) {
  Q_ASSERT(store);

  DataSourcePtr dataSource = store->dataSourceList().findReusableFileName(filename);

  if (dataSource && !dataSource->isValid()) dataSource = nullptr;

  if (!dataSource) {
    {
      // A source loaded on demand (eg by a primitive in a session file whose
      // <data> section lacks it) claims none of the file's short names.
      NamedObject::UnclaimedScope unclaimed;
      dataSource = DataSourcePluginManager::loadSource(store, filename);
    }
    if (!updatesDisabled) {
      if (dataSource) {
        dataSource->enableUpdates();
      }
    }
  }

  return dataSource;
}


bool DataSourcePluginManager::validSource(const QString& filename) {
#ifndef Q_OS_WIN32
//  if (filename == "stdin" || filename == "-") {
//    return true;
//  }
#endif
  QString fn = obtainFile(filename);
  if (fn.isEmpty()) {
    return false;
  }

  DataSourcePluginManager::init();
  const bool exists = QFileInfo(fn).exists();

  PluginList info = pluginSnapshot();

  for (PluginList::Iterator it = info.begin(); it != info.end(); ++it) {
    if (DataSourcePluginInterface *p = (*it).plugin.data()) {
      if ((p->understands(&settingsObject(), fn)) > 0) {
        if (exists) return true;
        QObject *pluginObject = dynamic_cast<QObject *>(p);
        auto *nonFilePlugin = qobject_cast<NonFileDataSourcePluginInterface *>(pluginObject);
        if (nonFilePlugin && nonFilePlugin->isNonFileSource(filename)) return true;
      }
    }
  }

  return false;
}


bool DataSourcePluginManager::isNonFileSource(const QString& filename, const QString& type) {
  const QString fn = obtainFile(filename);
  return !fn.isEmpty() && pluginRecognizesNonFileSource(filename, fn, type);
}



bool DataSourcePluginManager::pluginHasConfigWidget(const QString& plugin) {
  initPlugins();

  PluginList info = pluginSnapshot();

  for (PluginList::ConstIterator it = info.constBegin(); it != info.constEnd(); ++it) {
    if ((*it).plugin->pluginName() == plugin) {
      return (*it).plugin->hasConfigWidget();
    }
  }

  return false;
}


DataSourceConfigWidget* DataSourcePluginManager::configWidgetForPlugin(const QString& plugin) {
  initPlugins();

  PluginList info = pluginSnapshot();

  for (PluginList::Iterator it = info.begin(); it != info.end(); ++it) {
    if (DataSourcePluginInterface *p = (*it).plugin.data()) {
      if (p->pluginName() == plugin) {
        return p->configWidget(&settingsObject(), QString());
      }
    }
  }

  return 0L;
}


bool DataSourcePluginManager::sourceHasConfigWidget(const QString& filename, const QString& type) {
  if (filename == "stdin" || filename == "-") {
    return 0L;
  }

  QString fn = obtainFile(filename);
  if (fn.isEmpty()) {
    return 0L;
  }

  QList<PluginSortContainer> bestPlugins = bestPluginsForSource(fn, type);
  for (QList<PluginSortContainer>::Iterator i = bestPlugins.begin(); i != bestPlugins.end(); ++i) {
    return (*i).plugin->hasConfigWidget();
  }

  Debug::self()->log(DataSource::tr("Could not find a datasource for '%1'(%2), but we found one just prior.  Something is wrong with Kst.").arg(filename).arg(type), Debug::Error);
  return false;
}


DataSourceConfigWidget* DataSourcePluginManager::configWidgetForSource(const QString& filename, const QString& type) {
  if (filename == "stdin" || filename == "-") {
    return 0L;
  }

  QString fn = obtainFile(filename);
  if (fn.isEmpty()) {
    return 0L;
  }

  QList<PluginSortContainer> bestPlugins = bestPluginsForSource(fn, type);
  for (QList<PluginSortContainer>::Iterator i = bestPlugins.begin(); i != bestPlugins.end(); ++i) {
    DataSourceConfigWidget *w = (*i).plugin->configWidget(&settingsObject(), fn);
    // Don't iterate.
    return w;
  }

  Debug::self()->log(DataSource::tr("Could not find a datasource for '%1'(%2), but we found one just prior.  Something is wrong with Kst.").arg(filename).arg(type), Debug::Error);
  return 0L;
}




/*
QStringList DataSourcePluginManager::fieldListForSource(const QString& filename, const QString& type, QString *outType, bool *complete) {
  if (filename == "stdin" || filename == "-") {
    return QStringList();
  }

  QString fn = obtainFile(filename);
  if (fn.isEmpty()) {
    return QStringList();
  }

  QList<PluginSortContainer> bestPlugins = bestPluginsForSource(fn, type);
  QStringList rc;
  for (QList<PluginSortContainer>::Iterator i = bestPlugins.begin(); i != bestPlugins.end(); ++i) {
    QString typeSuggestion;
    rc = (*i).plugin->fieldList(settingsObject(), fn, QString(), &typeSuggestion, complete);
    if (!rc.isEmpty()) {
      if (outType) {
        if (typeSuggestion.isEmpty()) {
          *outType = (*i).plugin->provides()[0];
        } else {
          *outType = typeSuggestion;
        }
      }
      break;
    }
  }

  return rc;
}
*/

# if 0
QStringList DataSourcePluginManager::matrixListForSource(const QString& filename, const QString& type, QString *outType, bool *complete) {
  if (filename == "stdin" || filename == "-") {
    return QStringList();
  }

  QString fn = obtainFile(filename);
  if (fn.isEmpty()) {
    return QStringList();
  }

  QList<PluginSortContainer> bestPlugins = bestPluginsForSource(fn, type);
  QStringList rc;
  for (QList<PluginSortContainer>::Iterator i = bestPlugins.begin(); i != bestPlugins.end(); ++i) {
    QString typeSuggestion;
    rc = (*i).plugin->matrixList(settingsObject(), fn, QString(), &typeSuggestion, complete);
    if (!rc.isEmpty()) {
      if (outType) {
        if (typeSuggestion.isEmpty()) {
          *outType = (*i).plugin->provides()[0];
        } else {
          *outType = typeSuggestion;
        }
      }
      break;
    }
  }

  return rc;
}
#endif


QStringList DataSourcePluginManager::scalarListForSource(const QString& filename, const QString& type, QString *outType, bool *complete) {
  if (filename == "stdin" || filename == "-") {
    return QStringList();
  }

  QString fn = obtainFile(filename);
  if (fn.isEmpty()) {
    return QStringList();
  }

  QList<PluginSortContainer> bestPlugins = bestPluginsForSource(fn, type);
  QStringList rc;
  for (QList<PluginSortContainer>::Iterator i = bestPlugins.begin(); i != bestPlugins.end(); ++i) {
    QString typeSuggestion;
    rc = (*i).plugin->scalarList(&settingsObject(), fn, QString(), &typeSuggestion, complete);
    if (!rc.isEmpty()) {
      if (outType) {
        if (typeSuggestion.isEmpty()) {
          *outType = (*i).plugin->provides()[0];
        } else {
          *outType = typeSuggestion;
        }
      }
      break;
    }
  }

  return rc;
}


QStringList DataSourcePluginManager::stringListForSource(const QString& filename, const QString& type, QString *outType, bool *complete) {
  if (filename == "stdin" || filename == "-") {
    return QStringList();
  }

  QString fn = obtainFile(filename);
  if (fn.isEmpty()) {
    return QStringList();
  }

  QList<PluginSortContainer> bestPlugins = bestPluginsForSource(fn, type);
  QStringList rc;
  for (QList<PluginSortContainer>::Iterator i = bestPlugins.begin(); i != bestPlugins.end(); ++i) {
    QString typeSuggestion;
    rc = (*i).plugin->stringList(&settingsObject(), fn, QString(), &typeSuggestion, complete);
    if (!rc.isEmpty()) {
      if (outType) {
        if (typeSuggestion.isEmpty()) {
          *outType = (*i).plugin->provides()[0];
        } else {
          *outType = typeSuggestion;
        }
      }
      break;
    }
  }

  return rc;
}

