/***************************************************************************
 *                                                                         *
 *   copyright : (C) 2007 The University of Toronto                        *
 *                   netterfield@astro.utoronto.ca                         *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#ifndef KST_DATA_SOURCE_PLUGIN_MANAGER_H
#define KST_DATA_SOURCE_PLUGIN_MANAGER_H


#include "dataplugin.h"
#include "sharedptr.h"
#include "datasource.h"

#include <QSettings>
#include <QMap>


namespace Kst {

class ObjectStore;



class KSTCORE_EXPORT DataSourcePluginManager
{
  public:

    static const QMap<QString, QString> urlMap();

    static void init();
    static void cleanupForExit();
    static void initPlugins();
    /** Adds a data source plugin compiled into the application (e.g. the
        IPC stream source, which is fed by the application itself).  Takes
        ownership.  Call before sources are loaded. */
    static void registerBuiltinPlugin(DataSourcePluginInterface *plugin);

    /** Returns a list of plugins found on the system. */
    static QStringList pluginList();

    static QString pluginFileName(const QString& pluginName);

    // When the file does not exist, the reason goes to *reason if it is
    // given, for the caller to report; otherwise it is logged, once per file.
    static SharedPtr<DataSource> loadSource(ObjectStore *store, const QString& filename, const QString& type = QString(), QString *reason = nullptr);
    //static SharedPtr<DataSource> loadSource(ObjectStore *store, QDomElement& e, bool updatesDisabled = false);
    static SharedPtr<DataSource> findOrLoadSource(ObjectStore *store, const QString& filename, bool updatesDisabled = false);
    static bool validSource(const QString& filename);
    static bool isNonFileSource(const QString& filename, const QString& type = QString());

    // Select an optional preparation capability without doing network I/O.
    static SharedPtr<DataSourcePluginInterface> preparationPlugin(const QString& filename);
    static DataSourcePtr adoptPreparedSource(ObjectStore *, const QString &,
      SharedPtr<DataSourcePluginInterface>, const PreparedDataSourceOptions &,
      PreparedDataSourcePtr, bool updatesDisabled = false);

    static bool sourceHasConfigWidget(const QString& filename, const QString& type = QString());
    static DataSourceConfigWidget *configWidgetForSource(const QString& filename, const QString& type = QString());

    /** The plugin that provides this source type (DataSource::fileType()), or null. */
    static SharedPtr<DataSourcePluginInterface> pluginProviding(const QString& type);

    static bool pluginHasConfigWidget(const QString& plugin);
    static DataSourceConfigWidget *configWidgetForPlugin(const QString& plugin);

    //static QStringList matrixListForSource(const QString& filename, const QString& type = QString(), QString *outType = 0L, bool *complete = 0L);
    static QStringList scalarListForSource(const QString& filename, const QString& type = QString(), QString *outType = 0L, bool *complete = 0L);
    static QStringList stringListForSource(const QString& filename, const QString& type = QString(), QString *outType = 0L, bool *complete = 0L);
    static QSettings& settingsObject();


  private:
    static QMap<QString,QString> url_map;
    static QString obtainFile(const QString& source);
    static bool pluginRecognizesNonFileSource(const QString& identifier, const QString& normalized,
                          const QString& type);

    struct PluginSortContainer {
      SharedPtr<DataSourcePluginInterface> plugin;
      int match;
      int operator<(const PluginSortContainer& x) const;
      int operator==(const PluginSortContainer& x) const;
    };
    static QList<PluginSortContainer> bestPluginsForSource(const QString& filename, const QString& type);
    static DataSourcePtr findPluginFor(ObjectStore *store, const QString& filename, const QString& type, const QDomElement& e = QDomElement());
    static bool addSourcePrimitives(ObjectStore *, DataSourcePtr);
};

}


#endif
