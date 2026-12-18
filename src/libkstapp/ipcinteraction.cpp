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

#include "ipcinteraction.h"

#include "ipcregistry.h"

#include "application.h"
#include "curve.h"
#include "document.h"
#include "image.h"
#include "mainwindow.h"
#include "matrix.h"
#include "plotaxis.h"
#include "plotitem.h"
#include "plotrenderitem.h"
#include "tabwidget.h"
#include "view.h"

#include <QAction>
#include <QCursor>
#include <QJsonArray>
#include <QMenu>
#include <QMenuBar>
#include <QToolBar>

#include <cmath>

namespace Kst {
namespace Ipc {

static Interaction *s_self = nullptr;

// How close a curve must pass to the cursor to be "under" it (12.1.1).
static const double NearPixels = 8.0;
// view.range_changed at most this often (12.2.2): a plot's projection
// changing starts a check this long after, which compares every plot with
// what was last sent (so autoscaling with new data is not a zoom).
static const int RangeCheckMs = 100;

Interaction::Interaction(SendEvent sendEvent, ClientName clientName, QObject *parent)
  : QObject(parent), _send(std::move(sendEvent)), _clientName(std::move(clientName)) {
  s_self = this;
  _rangeTimer.setInterval(RangeCheckMs);
  _rangeTimer.setSingleShot(true);
  connect(&_rangeTimer, &QTimer::timeout, this, &Interaction::checkRanges);
}

Interaction::~Interaction() {
  if (s_self == this) {
    s_self = nullptr;
  }
  PlotItem::setProjectionHook(nullptr);
  qDeleteAll(_barActions);
  _barActions.clear();
  delete _menu.data();
  delete _toolBar.data();
}

Interaction *Interaction::self() {
  return s_self;
}

const QStringList &Interaction::places() {
  static const QStringList p{QStringLiteral("plot"), QStringLiteral("curve"), QStringLiteral("image"),
                             QStringLiteral("toolbar"), QStringLiteral("menu")};
  return p;
}

static MainWindow *mainWindow() {
  return kstApp ? kstApp->mainWindow() : nullptr;
}

static qint64 generation() {
  MainWindow *mw = mainWindow();
  return mw ? mw->sessionGeneration() : 0;
}

static QString handleOf(PlotItem *plot) {
  Target t;
  t.item = plot;
  return t.handle();
}

static QString handleOf(const ObjectPtr &object) {
  Target t;
  t.object = object;
  return t.handle();
}

// The relations a plot shows (as kst's own menus list them).
static RelationList relationsOf(PlotItem *plot) {
  RelationList all;
  for (PlotRenderItem *ri : plot->renderItems()) {
    all << ri->relationList();
  }
  return all;
}

static CurveList curvesOf(PlotItem *plot) {
  CurveList curves;
  for (const RelationPtr &r : relationsOf(plot)) {
    if (CurvePtr c = kst_cast<Curve>(r)) {
      curves << c;
    }
  }
  return curves;
}

static QJsonValue number(double d) {
  if (std::isnan(d)) {
    return QStringLiteral("nan");
  }
  if (std::isinf(d)) {
    return d > 0 ? QStringLiteral("inf") : QStringLiteral("-inf");
  }
  return d;
}

static QJsonArray pair(double a, double b) {
  QJsonArray r;
  r.append(number(a));
  r.append(number(b));
  return r;
}

static int tabOfPlot(PlotItem *plot) {
  MainWindow *mw = mainWindow();
  if (!mw || !plot || !plot->view()) {
    return -1;
  }
  return mw->tabWidget()->views().indexOf(plot->view());
}

static QString menuText(const QString &text) {
  QString s = text;
  s.replace(QStringLiteral("&&"), QStringLiteral("\x01"));
  s.remove(QLatin1Char('&'));
  s.replace(QStringLiteral("\x01"), QStringLiteral("&"));
  return s;
}

/***************************************************************************/
/* What is under the cursor                                                */
/***************************************************************************/

// The curve nearest pos (plot item coordinates), if within NearPixels.
static CurvePtr curveNear(PlotItem *plot, const QPointF &pos) {
  if (!plot->plotRect().contains(pos)) {
    return CurvePtr();
  }
  const QPointF d = plot->mapToProjection(pos);
  const double dx = std::fabs(plot->mapToProjection(pos + QPointF(NearPixels, 0)).x() - d.x());
  CurvePtr best;
  double bestPixels = NearPixels;
  for (const CurvePtr &curve : curvesOf(plot)) {
    const double dist = curve->distanceToPoint(d.x(), dx, d.y());
    if (!(dist < 1e299)) {
      continue;
    }
    // dist is in y data units: turn it into pixels.
    double pixels = 1e300;
    for (double y : {d.y() + dist, d.y() - dist}) {
      const double py = plot->mapYToPlot(y);
      if (std::isfinite(py)) {
        pixels = qMin(pixels, std::fabs(py - pos.y()));
      }
    }
    if (pixels <= bestPixels) {
      bestPixels = pixels;
      best = curve;
    }
  }
  return best;
}

static QList<ImagePtr> imagesOf(PlotItem *plot) {
  QList<ImagePtr> images;
  for (const RelationPtr &r : relationsOf(plot)) {
    if (ImagePtr image = kst_cast<Image>(r)) {
      images << image;
    }
  }
  return images;
}

// The topmost image containing pos.
static ImagePtr imageAt(PlotItem *plot, const QPointF &pos) {
  if (!plot->plotRect().contains(pos)) {
    return ImagePtr();
  }
  const QPointF d = plot->mapToProjection(pos);
  const QList<ImagePtr> images = imagesOf(plot);
  for (int i = images.size() - 1; i >= 0; --i) {
    if (images.at(i)->distanceToPoint(d.x(), 0, d.y()) == 0) {
      return images.at(i);
    }
  }
  return ImagePtr();
}

static QJsonValue imageClick(const ImagePtr &image, const QPointF &d) {
  if (!image) {
    return QJsonValue::Null;
  }
  QJsonObject o;
  o.insert(QStringLiteral("handle"), handleOf(ObjectPtr(image)));
  MatrixPtr m = image->matrix();
  if (m && m->xStepSize() != 0 && m->yStepSize() != 0) {
    o.insert(QStringLiteral("matrix"), handleOf(ObjectPtr(m)));
    const int ix = int(std::floor((d.x() - m->minX()) / m->xStepSize()));
    const int iy = int(std::floor((d.y() - m->minY()) / m->yStepSize()));
    QJsonArray index;
    index.append(ix);
    index.append(iy);
    o.insert(QStringLiteral("index"), index);
    bool ok = false;
    const double v = m->valueRaw(ix, iy, &ok);
    o.insert(QStringLiteral("value"), ok ? number(v) : QJsonValue(QStringLiteral("nan")));
  } else {
    o.insert(QStringLiteral("matrix"), QJsonValue::Null);
    o.insert(QStringLiteral("index"), QJsonValue::Null);
    o.insert(QStringLiteral("value"), QJsonValue::Null);
  }
  return o;
}

/***************************************************************************/
/* Actions                                                                 */
/***************************************************************************/

void Interaction::addAction(quint64 connection, const Action &action) {
  QList<Action> &list = _actions[connection];
  for (Action &a : list) {
    if (a.id == action.id) {
      a = action;
      rebuildBars();
      return;
    }
  }
  list << action;
  rebuildBars();
}

bool Interaction::hasAction(quint64 connection, const QString &id) const {
  for (const Action &a : _actions.value(connection)) {
    if (a.id == id) {
      return true;
    }
  }
  return false;
}

Interaction::Action Interaction::action(quint64 connection, const QString &id) const {
  for (const Action &a : _actions.value(connection)) {
    if (a.id == id) {
      return a;
    }
  }
  return Action();
}

void Interaction::updateAction(quint64 connection, const Action &action) {
  addAction(connection, action);
}

void Interaction::removeAction(quint64 connection, const QString &id) {
  auto it = _actions.find(connection);
  if (it == _actions.end()) {
    return;
  }
  for (int i = 0; i < it->size(); ++i) {
    if (it->at(i).id == id) {
      it->removeAt(i);
      break;
    }
  }
  if (it->isEmpty()) {
    _actions.erase(it);
  }
  rebuildBars();
}

QList<Interaction::Action> Interaction::actions(quint64 connection) const {
  return _actions.value(connection);
}

QString Interaction::clientLabel(quint64 connection) const {
  const QString name = _clientName ? _clientName(connection) : QString();
  return name.isEmpty() ? tr("client %1").arg(connection) : name;
}

void Interaction::rebuildBars() {
  MainWindow *mw = mainWindow();
  if (!mw) {
    return;
  }
  qDeleteAll(_barActions);   // removes them from the toolbar and menu too
  _barActions.clear();

  bool toolbarUsed = false, menuUsed = false;
  for (auto it = _actions.constBegin(); it != _actions.constEnd(); ++it) {
    for (const Action &a : it.value()) {
      toolbarUsed = toolbarUsed || a.where == QLatin1String("toolbar");
      menuUsed = menuUsed || a.where == QLatin1String("menu");
    }
  }
  if (toolbarUsed && !_toolBar) {
    _toolBar = mw->addToolBar(tr("Scripts"));
    _toolBar->setObjectName(QStringLiteral("scriptsToolBar"));
  }
  if (menuUsed && !_menu) {
    _menu = new QMenu(tr("Scri&pts"), mw);
    _menu->setObjectName(QStringLiteral("scriptsMenu"));
    mw->menuBar()->insertMenu(mw->settingsMenu()->menuAction(), _menu);
  }
  if (_toolBar) {
    _toolBar->clear();
  }
  if (_menu) {
    _menu->clear();
  }

  for (const QString &where : {QStringLiteral("toolbar"), QStringLiteral("menu")}) {
    QWidget *bar = where == QLatin1String("toolbar") ? static_cast<QWidget *>(_toolBar.data())
                                                     : static_cast<QWidget *>(_menu.data());
    if (!bar) {
      continue;
    }
    bool first = true;
    for (auto it = _actions.constBegin(); it != _actions.constEnd(); ++it) {
      const quint64 connection = it.key();
      bool any = false;
      for (const Action &a : it.value()) {
        if (a.where != where) {
          continue;
        }
        if (!any && !first) {
          QAction *sep = new QAction(nullptr);
          sep->setSeparator(true);
          bar->addAction(sep);
          _barActions << sep;
        }
        any = true;
        QAction *qa = new QAction(a.icon, a.text, nullptr);
        qa->setCheckable(a.checkable);
        qa->setChecked(a.checked);
        qa->setEnabled(a.enabled);
        const QString tip = (a.tooltip.isEmpty() ? menuText(a.text) : a.tooltip)
                            + QStringLiteral(" (%1)").arg(clientLabel(connection));
        qa->setToolTip(tip);
        qa->setStatusTip(a.tooltip);
        qa->setProperty("kstIpcConnection", connection);
        qa->setProperty("kstIpcAction", a.id);
        const QString id = a.id;
        connect(qa, &QAction::triggered, this, [this, connection, id, qa](bool checked) {
          QJsonObject params;
          params.insert(QStringLiteral("generation"), double(generation()));
          MainWindow *mw = mainWindow();
          params.insert(QStringLiteral("tab"), mw ? mw->tabWidget()->currentIndex() : -1);
          PlotItem *plot = plotForBarAction();
          params.insert(QStringLiteral("plot"), plot ? QJsonValue(handleOf(plot)) : QJsonValue(QJsonValue::Null));
          if (qa->isCheckable()) {
            params.insert(QStringLiteral("$checked"), checked);
          }
          triggered(connection, id, params);
        });
        bar->addAction(qa);
        _barActions << qa;
      }
      first = first && !any;
    }
  }
  if (_toolBar) {
    _toolBar->setVisible(toolbarUsed);
  }
  if (_menu) {
    _menu->menuAction()->setVisible(menuUsed);
  }
}

PlotItem *Interaction::plotForBarAction() const {
  MainWindow *mw = mainWindow();
  if (!mw) {
    return nullptr;
  }
  View *view = mw->tabWidget()->currentView();
  if (!view) {
    return nullptr;
  }
  const QPoint vp = view->mapFromGlobal(QCursor::pos());
  if (view->rect().contains(vp)) {
    for (QGraphicsItem *gi : view->items(vp)) {
      if (PlotRenderItem *ri = dynamic_cast<PlotRenderItem *>(gi)) {
        return ri->plotItem();
      }
      if (PlotItem *pi = dynamic_cast<PlotItem *>(gi)) {
        return pi;
      }
    }
  }
  if (_lastPlot && _lastPlot->view() == view) {
    return _lastPlot;
  }
  return nullptr;
}

QJsonObject Interaction::plotEventBase(PlotItem *plot) const {
  QJsonObject o;
  o.insert(QStringLiteral("generation"), double(generation()));
  o.insert(QStringLiteral("tab"), tabOfPlot(plot));
  o.insert(QStringLiteral("plot"), handleOf(plot));
  return o;
}

QJsonObject Interaction::contextFor(PlotItem *plot, const QPointF &scenePos) const {
  QJsonObject o = plotEventBase(plot);
  const QRectF r = plot->projectionRect();
  o.insert(QStringLiteral("x_range"), pair(r.left(), r.right()));
  o.insert(QStringLiteral("y_range"), pair(r.top(), r.bottom()));
  const QPointF pos = plot->mapFromScene(scenePos);
  if (plot->plotRect().contains(pos)) {
    const QPointF d = plot->mapToProjection(pos);
    o.insert(QStringLiteral("point"), pair(d.x(), d.y()));
    CurvePtr curve = curveNear(plot, pos);
    o.insert(QStringLiteral("curve"), curve ? QJsonValue(handleOf(ObjectPtr(curve))) : QJsonValue(QJsonValue::Null));
    ImagePtr image = imageAt(plot, pos);
    o.insert(QStringLiteral("image"), image ? QJsonValue(handleOf(ObjectPtr(image))) : QJsonValue(QJsonValue::Null));
  } else {
    o.insert(QStringLiteral("point"), QJsonValue::Null);
    o.insert(QStringLiteral("curve"), QJsonValue::Null);
    o.insert(QStringLiteral("image"), QJsonValue::Null);
  }
  return o;
}

void Interaction::addToContextMenu(QMenu &menu, PlotItem *plot, const QPointF &scenePos) {
  if (_actions.isEmpty() || !plot) {
    return;
  }
  const QJsonObject context = contextFor(plot, scenePos);
  const CurveList curves = curvesOf(plot);
  const QList<ImagePtr> images = imagesOf(plot);

  for (auto it = _actions.constBegin(); it != _actions.constEnd(); ++it) {
    const quint64 connection = it.key();
    bool any = false;
    for (const Action &a : it.value()) {
      const bool onCurve = a.where == QLatin1String("curve");
      const bool onImage = a.where == QLatin1String("image");
      if (a.where != QLatin1String("plot") && !onCurve && !onImage) {
        continue;
      }
      if ((onCurve && curves.isEmpty()) || (onImage && images.isEmpty())) {
        continue;
      }
      any = true;
      const QString id = a.id;
      auto fire = [this, connection, id, context](const QString &key, const QString &handle) {
        QJsonObject params = context;
        if (!key.isEmpty()) {
          params.insert(key, handle);
        }
        triggered(connection, id, params);
      };
      const QString key = onCurve ? QStringLiteral("curve") : onImage ? QStringLiteral("image") : QString();
      const bool under = !key.isEmpty() && context.value(key).isString();
      const QString tip = a.tooltip;
      if (key.isEmpty() || under) {
        QAction *qa = menu.addAction(a.icon, a.text);
        qa->setCheckable(a.checkable);
        qa->setChecked(a.checked);
        qa->setEnabled(a.enabled);
        qa->setToolTip(tip.isEmpty() ? menuText(a.text) : tip);
        const QString handle = under ? context.value(key).toString() : QString();
        connect(qa, &QAction::triggered, this, [fire, key, handle]() { fire(key, handle); });
      } else {
        // Nothing under the cursor: choose from a submenu (12.1.1).
        QMenu *sub = menu.addMenu(a.icon, a.text);
        sub->setEnabled(a.enabled);
        sub->setToolTipsVisible(true);
        QList<ObjectPtr> objects;
        if (onCurve) {
          for (const CurvePtr &c : curves) {
            objects << ObjectPtr(c);
          }
        } else {
          for (const ImagePtr &i : images) {
            objects << ObjectPtr(i);
          }
        }
        for (const ObjectPtr &o : objects) {
          QAction *qa = sub->addAction(o->Name());
          const QString handle = handleOf(o);
          connect(qa, &QAction::triggered, this, [fire, key, handle]() { fire(key, handle); });
        }
      }
    }
    if (any) {
      menu.addSeparator();
    }
  }
  menu.setToolTipsVisible(true);
}

void Interaction::triggered(quint64 connection, const QString &id, QJsonObject params) {
  auto found = _actions.find(connection);
  if (found == _actions.end()) {
    return;   // the client has gone meanwhile
  }
  QList<Action> &list = *found;
  QJsonValue checked = QJsonValue::Null;
  for (Action &a : list) {
    if (a.id != id) {
      continue;
    }
    if (a.checkable) {
      if (params.contains(QStringLiteral("$checked"))) {
        a.checked = params.value(QStringLiteral("$checked")).toBool();
      } else {
        a.checked = !a.checked;
        // Keep the toolbar and menu entries in step.
        for (QAction *qa : std::as_const(_barActions)) {
          if (qa->property("kstIpcConnection").toULongLong() == connection
              && qa->property("kstIpcAction").toString() == id) {
            qa->setChecked(a.checked);
          }
        }
      }
      checked = a.checked;
    }
    break;
  }
  params.remove(QStringLiteral("$checked"));
  params.insert(QStringLiteral("id"), id);
  params.insert(QStringLiteral("checked"), checked);
  if (_send) {
    _send(connection, QStringLiteral("action.triggered"), params);
  }
}

bool Interaction::trigger(quint64 connection, const QString &id) {
  for (QAction *qa : std::as_const(_barActions)) {
    if (qa->property("kstIpcConnection").toULongLong() == connection
        && qa->property("kstIpcAction").toString() == id) {
      qa->trigger();
      return true;
    }
  }
  return false;
}

/***************************************************************************/
/* View events                                                             */
/***************************************************************************/

void Interaction::setWatch(quint64 connection, int clicks, int ranges) {
  if (clicks == 1) {
    _clickWatchers.insert(connection);
  } else if (clicks == 0) {
    _clickWatchers.remove(connection);
  }
  if (ranges == 1) {
    _rangeWatchers.insert(connection);
  } else if (ranges == 0) {
    _rangeWatchers.remove(connection);
  }
  startRangeTimer();
}

void Interaction::startRangeTimer() {
  if (_rangeWatchers.isEmpty()) {
    PlotItem::setProjectionHook(nullptr);
    _rangeTimer.stop();
    _plotStates.clear();
  } else if (_plotStates.isEmpty()) {
    checkRanges();   // takes the starting state; sends nothing
    QPointer<Interaction> self(this);
    PlotItem::setProjectionHook([self](PlotItem *) {
      if (self && !self->_rangeTimer.isActive()) {
        self->_rangeTimer.start();
      }
    });
  }
}

void Interaction::connectionClosed(quint64 connection) {
  _clickWatchers.remove(connection);
  _rangeWatchers.remove(connection);
  startRangeTimer();
  if (_actions.remove(connection)) {
    rebuildBars();
  }
}

void Interaction::plotClicked(PlotItem *plot, const QPointF &pos, Qt::KeyboardModifiers modifiers) {
  if (!plot) {
    return;
  }
  _lastPlot = plot;
  if (_clickWatchers.isEmpty() || !plot->plotRect().contains(pos)) {
    return;
  }
  QJsonObject params = plotEventBase(plot);
  const QPointF d = plot->mapToProjection(pos);
  params.insert(QStringLiteral("point"), pair(d.x(), d.y()));
  const QPointF px = pos - plot->plotRect().topLeft();
  QJsonArray pixel;
  pixel.append(qRound(px.x()));
  pixel.append(qRound(px.y()));
  params.insert(QStringLiteral("pixel"), pixel);
  QJsonArray mods;
  if (modifiers & Qt::ShiftModifier) mods.append(QStringLiteral("shift"));
  if (modifiers & Qt::ControlModifier) mods.append(QStringLiteral("ctrl"));
  if (modifiers & Qt::AltModifier) mods.append(QStringLiteral("alt"));
  if (modifiers & Qt::MetaModifier) mods.append(QStringLiteral("meta"));
  params.insert(QStringLiteral("modifiers"), mods);
  CurvePtr curve = curveNear(plot, pos);
  params.insert(QStringLiteral("curve"), curve ? QJsonValue(handleOf(ObjectPtr(curve))) : QJsonValue(QJsonValue::Null));
  params.insert(QStringLiteral("image"), imageClick(imageAt(plot, pos), d));
  for (quint64 c : std::as_const(_clickWatchers)) {
    _send(c, QStringLiteral("view.clicked"), params);
  }
}

static QString zoomModeName(int mode) {
  static const QStringList modes{QStringLiteral("auto"), QStringLiteral("auto_border"), QStringLiteral("fixed"),
                                 QStringLiteral("spike_insensitive"), QStringLiteral("mean_centered")};
  return modes.value(mode);
}

void Interaction::checkRanges() {
  MainWindow *mw = mainWindow();
  if (!mw) {
    return;
  }
  const bool first = _plotStates.isEmpty();
  const qint64 gen = generation();
  QHash<QString, PlotState> now;
  QJsonArray changed;
  for (const Target &t : Objects::all(mw->document()->objectStore())) {
    PlotItem *plot = qobject_cast<PlotItem *>(t.item.data());
    if (!plot) {
      continue;
    }
    PlotState s;
    s.xMode = int(plot->xAxis()->axisZoomMode());
    s.yMode = int(plot->yAxis()->axisZoomMode());
    s.xLog = plot->xAxis()->axisLog();
    s.yLog = plot->yAxis()->axisLog();
    const QRectF r = plot->projectionRect();
    s.x0 = r.left();
    s.x1 = r.right();
    s.y0 = r.top();
    s.y1 = r.bottom();
    // Keyed by generation and handle, so a plot of a new session is new.
    const QString key = QStringLiteral("%1/%2").arg(gen).arg(t.handle());
    now.insert(key, s);
    auto old = _plotStates.constFind(key);
    if (first || old == _plotStates.constEnd()) {
      continue;
    }
    const PlotState &o = *old;
    const int fixed = int(PlotAxis::FixedExpression);
    const bool xChanged = o.xMode != s.xMode || o.xLog != s.xLog
                          || (s.xMode == fixed && (o.x0 != s.x0 || o.x1 != s.x1));
    const bool yChanged = o.yMode != s.yMode || o.yLog != s.yLog
                          || (s.yMode == fixed && (o.y0 != s.y0 || o.y1 != s.y1));
    if (!xChanged && !yChanged) {
      continue;
    }
    _lastPlot = plot;
    QJsonObject e;
    e.insert(QStringLiteral("plot"), t.handle());
    e.insert(QStringLiteral("tab"), tabOfPlot(plot));
    e.insert(QStringLiteral("x_range"), pair(s.x0, s.x1));
    e.insert(QStringLiteral("y_range"), pair(s.y0, s.y1));
    e.insert(QStringLiteral("x_zoom_mode"), zoomModeName(s.xMode));
    e.insert(QStringLiteral("y_zoom_mode"), zoomModeName(s.yMode));
    changed.append(e);
  }
  if (now.isEmpty()) {
    now.insert(QStringLiteral("-"), PlotState());   // not "first" next time
  }
  _plotStates = now;
  if (changed.isEmpty()) {
    return;
  }
  QJsonObject params;
  params.insert(QStringLiteral("generation"), double(gen));
  params.insert(QStringLiteral("plots"), changed);
  for (quint64 c : std::as_const(_rangeWatchers)) {
    _send(c, QStringLiteral("view.range_changed"), params);
  }
}

}
}

// vim: ts=2 sw=2 et
