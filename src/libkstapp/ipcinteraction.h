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

#ifndef KST_IPCINTERACTION_H
#define KST_IPCINTERACTION_H

#include <QHash>
#include <QIcon>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QTimer>

#include <functional>

#include "kstapp_export.h"

class QAction;
#include <QMenu>
#include <QToolBar>

namespace Kst {

class PlotItem;

namespace Ipc {

// Interaction (devel-docs/ipc_protocol.md section 12): the actions clients
// add to kst's menus and toolbar, clicks in plots, and zooms.  Lives on the
// GUI thread; the IPC server owns the one instance.  The GUI calls in
// through self(), which is null when kst has no scripting server.
class KSTAPP_EXPORT Interaction : public QObject {
  Q_OBJECT
  public:
    // sendEvent(connection, method, params) delivers an event (12.5).
    using SendEvent = std::function<void(quint64, const QString &, const QJsonObject &)>;
    using ClientName = std::function<QString(quint64)>;

    Interaction(SendEvent sendEvent, ClientName clientName, QObject *parent = nullptr);
    ~Interaction() override;
    static Interaction *self();

    struct Action {
      QString id;
      QString text;
      QString where;     // plot, curve, image, toolbar, menu
      QString tooltip;
      bool checkable = false;
      bool checked = false;
      bool enabled = true;
      QString iconName;  // a theme icon's name
      bool iconImage = false;
      QIcon icon;
    };
    static const QStringList &places();

    // action.* (12.1); the server has validated the parameters.
    void addAction(quint64 connection, const Action &action);
    // Returns false if the connection has no such action.
    bool hasAction(quint64 connection, const QString &id) const;
    Action action(quint64 connection, const QString &id) const;
    void updateAction(quint64 connection, const Action &action);
    void removeAction(quint64 connection, const QString &id);
    QList<Action> actions(quint64 connection) const;

    // session.watch {clicks, ranges} (12.2); -1 leaves a flag as it is.
    void setWatch(quint64 connection, int clicks, int ranges);
    void connectionClosed(quint64 connection);

    // GUI hooks.
    // Adds the client actions to a plot's context menu, opened at scenePos.
    void addToContextMenu(QMenu &menu, PlotItem *plot, const QPointF &scenePos);
    // A left click without a drag in a plot's data area; pos in the plot
    // item's coordinates.
    void plotClicked(PlotItem *plot, const QPointF &pos, Qt::KeyboardModifiers modifiers);

    // For tests: the objects that show the toolbar and menu actions.
    QToolBar *toolBar() const { return _toolBar; }
    QMenu *menu() const { return _menu; }
    // For tests: what a context menu on plot at scenePos would carry
    // (the action.triggered params without id and checked).
    QJsonObject contextFor(PlotItem *plot, const QPointF &scenePos) const;
    // For tests: triggers a toolbar or menu action as the user would.
    bool trigger(quint64 connection, const QString &id);

  private Q_SLOTS:
    void checkRanges();

  private:
    void rebuildBars();
    void triggered(quint64 connection, const QString &id, QJsonObject params);
    QJsonObject plotEventBase(PlotItem *plot) const;
    PlotItem *plotForBarAction() const;
    void startRangeTimer();
    QString clientLabel(quint64 connection) const;

    SendEvent _send;
    ClientName _clientName;
    // Actions by connection, each connection's in the order added.
    QMap<quint64, QList<Action>> _actions;
    QPointer<QToolBar> _toolBar;
    QPointer<QMenu> _menu;
    QList<QAction *> _barActions;   // owned; rebuilt with the bars

    QSet<quint64> _clickWatchers;
    QSet<quint64> _rangeWatchers;
    QTimer _rangeTimer;
    struct PlotState {
      int xMode = -1, yMode = -1;
      bool xLog = false, yLog = false;
      double x0 = 0, x1 = 0, y0 = 0, y1 = 0;
    };
    QHash<QString, PlotState> _plotStates;   // by "generation/handle"
    QPointer<PlotItem> _lastPlot;
};

}
}

#endif

// vim: ts=2 sw=2 et
