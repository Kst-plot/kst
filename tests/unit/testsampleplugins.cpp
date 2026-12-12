/***************************************************************************
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

// The sample plugins are templates for new plugins. They are built (kst_add_plugin NO_INSTALL)
// but never installed or loaded by kst, so this checks they still load as plugins: right Qt
// plugin metadata, interface IID and symbols, as kst's plugin managers would load them.

#include <QtTest>
#include <QPluginLoader>

#include "dataobjectplugin.h"
#include "dataplugin.h"

class TestSamplePlugins : public QObject {
  Q_OBJECT

private Q_SLOTS:
  void dataObjectSample() {
    QPluginLoader loader(QStringLiteral(KST_SAMPLE_DATAOBJECT_PLUGIN));
    QObject *instance = loader.instance();
    QVERIFY2(instance, qPrintable(loader.errorString()));
    auto *plugin = qobject_cast<Kst::DataObjectPluginInterface *>(instance);
    QVERIFY(plugin);
    QCOMPARE(plugin->pluginName(), QStringLiteral("Sample DataObject Plugin"));
  }

  void dataSourceSample() {
    QPluginLoader loader(QStringLiteral(KST_SAMPLE_DATASOURCE_PLUGIN));
    QObject *instance = loader.instance();
    QVERIFY2(instance, qPrintable(loader.errorString()));
    auto *plugin = qobject_cast<Kst::DataSourcePluginInterface *>(instance);
    QVERIFY(plugin);
    QCOMPARE(plugin->pluginName(), QStringLiteral("Sample Datasource Reader"));
  }
};

QTEST_GUILESS_MAIN(TestSamplePlugins)
#include "testsampleplugins.moc"
