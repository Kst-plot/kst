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

#ifndef KST_IPCSTREAMSOURCE_H
#define KST_IPCSTREAMSOURCE_H

#include "datasource.h"
#include "dataplugin.h"
#include "ipcstream.h"

#include "kstapp_export.h"

namespace Kst {
namespace Ipc {

// The "IPC:<name>" data source (ipc_protocol.md, section 11): reads a
// Stream like a data source reads a growing file.  Its frame count, layout
// and run are taken at each update, on the GUI thread, so every reader in
// one update cycle sees the same frames.
class KSTAPP_EXPORT StreamSource : public DataSource {
  Q_OBJECT
  public:
    static const QString Type;   // the reader name saved in .kst files

    StreamSource(ObjectStore *store, QSettings *cfg, const QString &filename, const QString &type);
    ~StreamSource() override;

    UpdateType internalDataSourceUpdate() override;
    QString fileType() const override { return Type; }
    bool isEmpty() const override { return _frames == 0; }
    void startUpdating(UpdateCheckType updateType, const QString &file = QString()) override;
    QString descriptionTip() const override;

    bool isImageStream(QString field) override;
    DataMatrix::DataInfo matrixDataInfo(const QString &field, qint64 frame) const override;
    qint64 matrixFrameCount(const QString &field) const override;

    StreamPtr stream() const { return _stream; }
    QString streamName() const { return _stream->name(); }
    qint64 frames() const { return _frames; }

    // For the data interfaces.
    const StreamLayout &layout() const { return _layout; }
    qint64 run() const { return _run; }

  private:
    void takeLayout();
    void syncSlavePrimitives();

    StreamPtr _stream;
    StreamLayout _layout;
    qint64 _run = 0;
    qint64 _frames = 0;
    quint64 _producer = 0;
};

class StreamSourcePlugin : public QObject, public DataSourcePluginInterface,
                           public NonFileDataSourcePluginInterface {
  Q_OBJECT
  Q_INTERFACES(Kst::DataSourcePluginInterface Kst::NonFileDataSourcePluginInterface)
  public:
    QString pluginName() const override;
    QString pluginDescription() const override;
    DataSource *create(ObjectStore *store, QSettings *cfg, const QString &filename, const QString &type,
                       const QDomElement &element) const override;
    QStringList matrixList(QSettings *, const QString &filename, const QString &, QString *typeSuggestion,
                           bool *complete) const override;
    QStringList scalarList(QSettings *, const QString &filename, const QString &, QString *typeSuggestion,
                           bool *complete) const override;
    QStringList stringList(QSettings *, const QString &filename, const QString &, QString *typeSuggestion,
                           bool *complete) const override;
    QStringList fieldList(QSettings *, const QString &filename, const QString &, QString *typeSuggestion,
                          bool *complete) const override;
    int understands(QSettings *, const QString &filename) const override;
    bool supportsTime(QSettings *, const QString &) const override { return true; }
    QStringList provides() const override { return {StreamSource::Type}; }
    DataSourceConfigWidget *configWidget(QSettings *, const QString &) const override { return nullptr; }
    bool isNonFileSource(const QString &identifier) const override;
};

}
}

#endif

// vim: ts=2 sw=2 et
