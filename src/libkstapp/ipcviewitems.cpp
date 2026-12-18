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

// View items in the IPC registry (devel-docs/ipc_protocol.md, sections 8,
// 13.1 - 13.3): the abstract view_item and the items besides plots.
// Geometry is always in fractions of the tab, whatever an item's parent;
// a plot as parent means its plot area (render item), as when an item is
// dropped on a plot with the mouse.

#include "ipcviewitems.h"
#include "ipctypeutil.h"

#include "arrowitem.h"
#include "boxitem.h"
#include "circleitem.h"
#include "ellipseitem.h"
#include "labelitem.h"
#include "legenditem.h"
#include "lineitem.h"
#include "pictureitem.h"
#include "plotitem.h"
#include "plotrenderitem.h"
#include "relation.h"
#include "sharedaxisboxitem.h"
#include "svgitem.h"

#include <QBuffer>
#include <QFile>
#include <QImage>
#include <QPainter>
#include <QSvgRenderer>

#include <cmath>

namespace Kst {
namespace Ipc {

using namespace TypeUtil;

/***************************************************************************/
/* geometry                                                                */
/***************************************************************************/

namespace {

QRectF tabRect(ViewItem *item) {
  return QRectF(item->view()->rect());
}

QPointF sceneCenter(ViewItem *item) {
  return item->mapToScene(item->rect().center());
}

QPointF fromTab(ViewItem *item, double x, double y) {
  const QRectF tab = tabRect(item);
  return QPointF(tab.x() + x * tab.width(), tab.y() + y * tab.height());
}

QPointF toTab(ViewItem *item, const QPointF &scene) {
  const QRectF tab = tabRect(item);
  return QPointF((scene.x() - tab.x()) / tab.width(), (scene.y() - tab.y()) / tab.height());
}

// Moves the item (not its shape) so that its centre is at a scene point.
void moveCenterTo(ViewItem *item, const QPointF &scene) {
  const QPointF now = sceneCenter(item);
  QGraphicsItem *parent = item->parentItem();
  const QPointF delta = parent ? parent->mapFromScene(scene) - parent->mapFromScene(now) : scene - now;
  item->setPos(item->pos() + delta);
}

// The plot an item is in (its parent is the plot's render item), if any.
PlotItem *plotParent(ViewItem *item) {
  PlotRenderItem *ri = dynamic_cast<PlotRenderItem *>(item->parentViewItem());
  return ri ? ri->plotItem() : nullptr;
}

// A label's size follows its text and font; kst works it out when it paints
// the label.  Paint it once off screen, so that size and pos are right at
// once.
void settleLabel(LabelItem *label) {
  QImage image(1, 1, QImage::Format_ARGB32_Premultiplied);
  QPainter painter(&image);
  label->paint(&painter);
}

void settle(ViewItem *item) {
  if (LabelItem *label = qobject_cast<LabelItem *>(item)) {
    settleLabel(label);
  }
}

}  // namespace

QPointF tabCenter(ViewItem *item) {
  return toTab(item, sceneCenter(item));
}

QSizeF tabSize(ViewItem *item) {
  const QRectF tab = tabRect(item);
  return QSizeF(item->rect().width() / tab.width(), item->rect().height() / tab.height());
}

void setTabCenter(ViewItem *item, double x, double y) {
  moveCenterTo(item, fromTab(item, x, y));
  item->updateRelativeSize(true);
  if (PlotItem *plot = qobject_cast<PlotItem *>(item)) {
    emit plot->updatePlotRect();
  }
}

void setTabSize(ViewItem *item, double w, double h) {
  const QPointF c = sceneCenter(item);
  const QRectF tab = tabRect(item);
  const double width = w * tab.width(), height = h * tab.height();
  item->setViewRect(-width / 2, -height / 2, width, height);
  moveCenterTo(item, c);
  item->updateRelativeSize(true);
  if (PlotItem *plot = qobject_cast<PlotItem *>(item)) {
    emit plot->updatePlotRect();
  }
}

/***************************************************************************/
/* deleting                                                                */
/***************************************************************************/

namespace {

bool listed(ViewItem *item) {
  return item && !qobject_cast<PlotRenderItem *>(item) && item->isVisible();
}

void listedDescendants(QGraphicsItem *item, QStringList *out) {
  for (QGraphicsItem *child : item->childItems()) {
    ViewItem *vi = dynamic_cast<ViewItem *>(child);
    if (listed(vi)) {
      *out << vi->shortName();
    }
    listedDescendants(child, out);
  }
}

}  // namespace

QStringList deleteViewItem(const Target &target) {
  ViewItem *item = target.item;
  QStringList gone;
  if (SharedAxisBoxItem *box = qobject_cast<SharedAxisBoxItem *>(item)) {
    // Breaking it: its plots stay, directly on the box's parent.
    gone << box->shortName();
    box->breakShare();
    box->hide();
    return gone;
  }
  gone << item->shortName();
  listedDescendants(item, &gone);
  SharedAxisBoxItem *box = nullptr;
  if (PlotItem *plot = qobject_cast<PlotItem *>(item)) {
    box = plot->sharedAxisBox();
  }
  item->remove();   // hides it, and so its children (the GUI's Delete)
  if (box && box->isVisible()) {
    bool any = false;
    for (PlotItem *p : box->getSharedPlots()) {
      any = any || p->isVisible();
    }
    if (!any) {
      gone << box->shortName();
      box->remove();
    }
  }
  return gone;
}

/***************************************************************************/
/* appearance and fonts                                                    */
/***************************************************************************/

namespace {

const QStringList &fillStyles() {
  // Qt::BrushStyle 0 to 14, in order.
  static const QStringList s{QStringLiteral("none"), QStringLiteral("solid"), QStringLiteral("dense_1"),
                             QStringLiteral("dense_2"), QStringLiteral("dense_3"), QStringLiteral("dense_4"),
                             QStringLiteral("dense_5"), QStringLiteral("dense_6"), QStringLiteral("dense_7"),
                             QStringLiteral("horizontal"), QStringLiteral("vertical"), QStringLiteral("cross"),
                             QStringLiteral("b_diagonal"), QStringLiteral("f_diagonal"),
                             QStringLiteral("diagonal_cross")};
  return s;
}

const QStringList &strokeStyles() {
  // Qt::PenStyle 0 to 5, in order.
  static const QStringList s{QStringLiteral("none"), QStringLiteral("solid"), QStringLiteral("dash"),
                             QStringLiteral("dot"), QStringLiteral("dash_dot"), QStringLiteral("dash_dot_dot")};
  return s;
}

const QStringList joinNames{QStringLiteral("miter"), QStringLiteral("bevel"), QStringLiteral("round")};
const QList<Qt::PenJoinStyle> joinValues{Qt::MiterJoin, Qt::BevelJoin, Qt::RoundJoin};
const QStringList capNames{QStringLiteral("flat"), QStringLiteral("square"), QStringLiteral("round")};
const QList<Qt::PenCapStyle> capValues{Qt::FlatCap, Qt::SquareCap, Qt::RoundCap};

using PenEdit = std::function<void(QPen &, const Value &)>;

PropInfo penProp(const QString &name, const TypeDesc &type, std::function<QJsonValue(const QPen &)> get,
                 PenEdit edit, const QString &doc) {
  return rw(name, type,
    [=](const Target &target) { return get(target.item->storedPen()); },
    [=](Context &, const Target &target, const Value &v) {
      QPen pen = target.item->storedPen();
      edit(pen, v);
      target.item->setItemPen(pen);
      target.item->update();
    }, QJsonValue(QJsonValue::Undefined), doc);
}

}  // namespace

QList<PropInfo> appearanceProps(bool fill, bool stroke) {
  QList<PropInfo> props;
  if (fill) {
    props << rw(QStringLiteral("fill_color"), t(K::Color),
      [](const Target &target) { return encodeColor(target.item->brush().color()); },
      [](Context &, const Target &target, const Value &v) {
        QBrush b = target.item->brush();
        b.setColor(v.color);
        target.item->setItemBrush(b);
        target.item->update();
      }, QJsonValue(QJsonValue::Undefined), QStringLiteral("Fill colour. Default: kst's default for this kind of item."));
    props << rw(QStringLiteral("fill_style"), TypeDesc::enumOf(fillStyles()),
      [](const Target &target) {
        return fillStyles().value(int(target.item->brush().style()), QStringLiteral("solid"));
      },
      [](Context &, const Target &target, const Value &v) {
        QBrush b = target.item->brush();
        b.setStyle(Qt::BrushStyle(fillStyles().indexOf(v.s)));
        target.item->setItemBrush(b);
        target.item->update();
      }, QJsonValue(QJsonValue::Undefined),
      QStringLiteral("Fill pattern: none, solid, or one of Qt's patterns. Default: kst's default for this kind of item."));
  }
  if (stroke) {
    props << penProp(QStringLiteral("stroke_width"), t(K::Float),
      [](const QPen &p) { return encodeFloat(p.widthF()); },
      [](QPen &p, const Value &v) {
        if (!(v.d >= 0)) {
          fail(ErrorCode::InvalidParams, QStringLiteral("'stroke_width' must be 0 or more"),
               paramData(QStringLiteral("stroke_width")));
        }
        p.setWidthF(v.d);
      },
      QStringLiteral("Width of the outline (or of the line), in the dialog's units."));
    props << penProp(QStringLiteral("stroke_color"), t(K::Color),
      [](const QPen &p) { return encodeColor(p.brush().color()); },
      [](QPen &p, const Value &v) {
        QBrush b = p.brush();
        b.setColor(v.color);
        if (b.style() == Qt::NoBrush) {
          b.setStyle(Qt::SolidPattern);
        }
        p.setBrush(b);
      },
      QStringLiteral("Colour of the outline (or of the line)."));
    props << penProp(QStringLiteral("stroke_style"), TypeDesc::enumOf(strokeStyles()),
      [](const QPen &p) { return strokeStyles().value(int(p.style()), QStringLiteral("solid")); },
      [](QPen &p, const Value &v) { p.setStyle(Qt::PenStyle(strokeStyles().indexOf(v.s))); },
      QStringLiteral("Outline (or line) style; none draws no outline."));
    props << penProp(QStringLiteral("stroke_join"), TypeDesc::enumOf(joinNames),
      [](const QPen &p) { return joinNames.value(joinValues.indexOf(p.joinStyle()), QStringLiteral("miter")); },
      [](QPen &p, const Value &v) { p.setJoinStyle(joinValues.at(joinNames.indexOf(v.s))); },
      QStringLiteral("How outline corners are joined."));
    props << penProp(QStringLiteral("stroke_cap"), TypeDesc::enumOf(capNames),
      [](const QPen &p) { return capNames.value(capValues.indexOf(p.capStyle()), QStringLiteral("flat")); },
      [](QPen &p, const Value &v) { p.setCapStyle(capValues.at(capNames.indexOf(v.s))); },
      QStringLiteral("How line ends are drawn."));
  }
  return props;
}

QList<PropInfo> fontProps(const FontAccess &a, const QString &what) {
  QList<PropInfo> props;
  auto editFont = [a](const Target &target, std::function<void(QFont &)> edit) {
    QFont f = a.font(target);
    edit(f);
    a.setFont(target, f);
    if (target.item) {
      settle(target.item);
      target.item->update();
    }
  };
  props << rw(QStringLiteral("font_family"), t(K::String),
    [a](const Target &target) { return a.font(target).family(); },
    [editFont](Context &, const Target &target, const Value &v) {
      editFont(target, [&](QFont &f) { f.setFamily(v.s.isEmpty() ? QFont().family() : v.s); });
    }, QJsonValue(QJsonValue::Undefined),
    QStringLiteral("Font family of %1; \"\" = kst's default font.").arg(what));
  props << rw(QStringLiteral("font_size"), t(K::Float),
    [a](const Target &target) { return encodeFloat(a.size(target)); },
    [a](Context &, const Target &target, const Value &v) {
      if (!(v.d > 0)) {
        fail(ErrorCode::InvalidParams, QStringLiteral("'font_size' must be more than 0"),
             paramData(QStringLiteral("font_size")));
      }
      a.setSize(target, v.d);
      if (target.item) {
        settle(target.item);
        target.item->update();
      }
    }, QJsonValue(QJsonValue::Undefined),
    QStringLiteral("Font size of %1, in points as in the dialog (kst scales fonts with the window size).").arg(what));
  props << rw(QStringLiteral("font_color"), t(K::Color),
    [a](const Target &target) { return encodeColor(a.color(target)); },
    [a](Context &, const Target &target, const Value &v) {
      a.setColor(target, v.color);
      if (target.item) {
        target.item->update();
      }
    }, QJsonValue(QJsonValue::Undefined), QStringLiteral("Text colour of %1.").arg(what));
  props << rw(QStringLiteral("bold"), t(K::Bool),
    [a](const Target &target) { return a.font(target).bold(); },
    [editFont](Context &, const Target &target, const Value &v) {
      editFont(target, [&](QFont &f) { f.setBold(v.b); });
    }, QJsonValue(QJsonValue::Undefined), QStringLiteral("Bold text."));
  props << rw(QStringLiteral("italic"), t(K::Bool),
    [a](const Target &target) { return a.font(target).italic(); },
    [editFont](Context &, const Target &target, const Value &v) {
      editFont(target, [&](QFont &f) { f.setItalic(v.b); });
    }, QJsonValue(QJsonValue::Undefined), QStringLiteral("Italic text."));
  return props;
}

/***************************************************************************/
/* view_item                                                               */
/***************************************************************************/

namespace {

QString typeNameOf(ViewItem *item) {
  Target target;
  target.item = item;
  const TypeInfo *ti = Registry::self().typeOf(target);
  return ti ? ti->name : QStringLiteral("item");
}

[[noreturn]] void invalid(const QString &param, const QString &message) {
  fail(ErrorCode::InvalidParams, message, paramData(param));
}

// Items whose size follows from something else.
bool sizeFollows(ViewItem *item) {
  return qobject_cast<LabelItem *>(item) || qobject_cast<LegendItem *>(item) || qobject_cast<CircleItem *>(item)
         || qobject_cast<LineItem *>(item);
}

// Items whose parent kst decides.
bool parentFixed(ViewItem *item) {
  if (qobject_cast<LegendItem *>(item)) {
    return true;
  }
  PlotItem *plot = qobject_cast<PlotItem *>(item);
  return plot && plot->isInSharedAxisBox();
}

// Puts item into newParent (null: directly on the tab), keeping its place
// on the tab, as the GUI does when an item is dropped.
void reparent(ViewItem *item, ViewItem *newParent) {
  if (item->parentItem() == newParent) {
    return;
  }
  const QPointF origin = item->mapToScene(QPointF(0, 0));
  if (item->parentItem()) {   // bring the old parent's transform with us
    item->setTransform(item->parentItem()->transform(), true);
  }
  if (newParent) {            // cancel out the new parent's
    item->setTransform(newParent->transform().inverted(), true);
  }
  item->setParentViewItem(newParent);
  item->setPos(item->mapToParent(item->mapFromScene(origin)) + item->pos() - item->mapToParent(QPointF(0, 0)));
  if (!plotParent(item)) {
    item->setLockPosToData(false);
  }
  item->updateRelativeSize(true);
}

// The point kst pins to the data when an item is locked to it: a label's
// bottom-left corner (bottom-right without fix_left), else the centre.
QPointF sceneAnchor(ViewItem *item) {
  if (LabelItem *label = qobject_cast<LabelItem *>(item)) {
    return item->mapToScene(label->fixLeft() ? item->rect().bottomLeft() : item->rect().bottomRight());
  }
  return sceneCenter(item);
}

QJsonValue dataPos(ViewItem *item) {
  PlotItem *plot = plotParent(item);
  if (!plot) {
    return QJsonValue(QJsonValue::Null);
  }
  const QPointF d = plot->mapToProjection(item->parentItem()->mapFromScene(sceneAnchor(item)));
  return range(d.x(), d.y());
}

}  // namespace

void addViewItemBase(Registry &r) {
  TypeInfo vi;
  vi.name = QStringLiteral("view_item");
  vi.inherits = QStringLiteral("object");
  vi.prefix = QStringLiteral("D");
  vi.abstract = true;
  vi.doc = QStringLiteral("Anything drawn on a tab: plots, labels, legends, boxes, ...");
  vi.matches = [](const Target &target) { return !target.item.isNull(); };
  vi.validate = [](const Target &, const QHash<QString, Value> &values) {
    if (values.contains(QStringLiteral("pos")) && values.contains(QStringLiteral("data_pos"))) {
      invalid(QStringLiteral("data_pos"), QStringLiteral("'pos' and 'data_pos' cannot be given together"));
    }
  };
  vi.props << createOnly(QStringLiteral("tab"), t(K::Int),
                         [](const Target &target) { return tabOf(target.item); }, false,
                         QJsonValue(QJsonValue::Undefined),
                         QStringLiteral("The tab (index) it is on. Default at creation: the current tab."));
  vi.props << rw(QStringLiteral("parent"), TypeDesc::handle(QStringLiteral("view_item"), true),
    [](const Target &target) -> QJsonValue {
      ViewItem *p = target.item->parentViewItem();
      if (PlotRenderItem *ri = dynamic_cast<PlotRenderItem *>(p)) {
        p = ri->plotItem();
      }
      return p ? QJsonValue(p->shortName()) : QJsonValue(QJsonValue::Null);
    },
    [](Context &, const Target &target, const Value &v) {
      ViewItem *item = target.item;
      ViewItem *newParent = v.isNull ? nullptr : v.target.item.data();
      ViewItem *current = item->parentViewItem();
      if (PlotRenderItem *ri = dynamic_cast<PlotRenderItem *>(current)) {
        current = ri->plotItem();
      }
      if (current == newParent) {
        return;
      }
      if (parentFixed(item)) {
        invalid(QStringLiteral("parent"),
                QStringLiteral("the parent of a %1 cannot be changed").arg(typeNameOf(item)));
      }
      if (newParent) {
        if (newParent->view() != item->view()) {
          invalid(QStringLiteral("parent"), QStringLiteral("%1 is on another tab").arg(newParent->shortName()));
        }
        if (newParent == item || item->isAncestorOf(newParent)) {
          invalid(QStringLiteral("parent"),
                  QStringLiteral("%1 cannot go inside itself or one of its children").arg(item->shortName()));
        }
        if (qobject_cast<SharedAxisBoxItem *>(newParent) || qobject_cast<LegendItem *>(newParent)
            || !newParent->acceptsChildItems()) {
          invalid(QStringLiteral("parent"),
                  QStringLiteral("a %1 cannot hold other items").arg(typeNameOf(newParent)));
        }
        if (PlotItem *plot = qobject_cast<PlotItem *>(newParent)) {
          newParent = plot->renderItem(PlotRenderItem::Cartesian);
        }
      }
      reparent(item, newParent);
    }, QJsonValue(QJsonValue::Null),
    QStringLiteral("The item it is inside (it moves and is deleted with it), or null: directly on the tab. "
                   "Setting it keeps the item's place on the tab. Inside a plot, lock_to_data and data_pos "
                   "are available."));
  vi.props << rw(QStringLiteral("pos"), t(K::Point),
    [](const Target &target) {
      const QPointF c = tabCenter(target.item);
      return range(c.x(), c.y());
    },
    [](Context &, const Target &target, const Value &v) {
      setTabCenter(target.item, v.x, v.y);
    }, QJsonValue(QJsonValue::Undefined),
    QStringLiteral("Centre, as fractions of the tab: [0, 0] top left, [1, 1] bottom right (also inside "
                   "another item)."));
  vi.props << rw(QStringLiteral("size"), t(K::Size),
    [](const Target &target) {
      const QSizeF s = tabSize(target.item);
      return range(s.width(), s.height());
    },
    [](Context &, const Target &target, const Value &v) {
      if (sizeFollows(target.item)) {
        invalid(QStringLiteral("size"), QStringLiteral("the size of a %1 cannot be set").arg(typeNameOf(target.item)));
      }
      setTabSize(target.item, v.x, v.y);
    }, QJsonValue(QJsonValue::Undefined),
    QStringLiteral("Width and height, as fractions of the tab (before rotation). Read-only for labels and "
                   "legends (it follows the text), circles (diameter), lines and arrows (start, end)."));
  vi.props << rw(QStringLiteral("rotation"), t(K::Float),
    [](const Target &target) { return encodeFloat(target.item->rotationAngle()); },
    [](Context &, const Target &target, const Value &v) {
      ViewItem *item = target.item;
      if (qobject_cast<LineItem *>(item)) {
        invalid(QStringLiteral("rotation"),
                QStringLiteral("the rotation of a %1 follows from start and end").arg(typeNameOf(item)));
      }
      const QPointF c = sceneCenter(item);
      QTransform transform;
      transform.rotate(v.d);
      item->setTransform(transform);
      moveCenterTo(item, c);
      item->updateRelativeSize(true);
    }, 0.0, QStringLiteral("Degrees, clockwise, about the item's centre."));
  vi.props << rw(QStringLiteral("fixed_aspect"), t(K::Bool),
    [](const Target &target) { return target.item->lockAspectRatio(); },
    [](Context &, const Target &target, const Value &v) {
      if (target.item->lockAspectRatioFixed() && !v.b) {
        invalid(QStringLiteral("fixed_aspect"),
                QStringLiteral("a %1 always keeps its aspect ratio").arg(typeNameOf(target.item)));
      }
      target.item->setLockAspectRatio(v.b);
    }, QJsonValue(QJsonValue::Undefined),
    QStringLiteral("Keep the width/height ratio when the item is resized with the mouse."));
  vi.props << rw(QStringLiteral("lock_to_data"), t(K::Bool),
    [](const Target &target) { return target.item->lockPosToData() && plotParent(target.item) != nullptr; },
    [](Context &, const Target &target, const Value &v) {
      ViewItem *item = target.item;
      if (v.b && !plotParent(item)) {
        invalid(QStringLiteral("lock_to_data"),
                QStringLiteral("%1 is not inside a plot (set parent to a plot)").arg(item->shortName()));
      }
      item->setLockPosToData(v.b);
      item->updateRelativeSize(true);
    }, false,
    QStringLiteral("Inside a plot only: stay at the same data coordinates when the plot zooms (the GUI's "
                   "Lock Position to Data)."));
  vi.props << rw(QStringLiteral("data_pos"), t(K::Point),
    [](const Target &target) { return dataPos(target.item); },
    [](Context &, const Target &target, const Value &v) {
      ViewItem *item = target.item;
      PlotItem *plot = plotParent(item);
      if (!plot) {
        invalid(QStringLiteral("data_pos"),
                QStringLiteral("%1 is not inside a plot (set parent to a plot)").arg(item->shortName()));
      }
      const QPointF local = plot->mapToPlot(QPointF(v.x, v.y));
      if (!std::isfinite(local.x()) || !std::isfinite(local.y())) {
        invalid(QStringLiteral("data_pos"), QStringLiteral("the point cannot be shown on this plot's axes"));
      }
      const QPointF wanted = item->parentItem()->mapToScene(local);
      moveCenterTo(item, sceneCenter(item) + wanted - sceneAnchor(item));
      item->setLockPosToData(true);
      item->updateRelativeSize(true);
    }, QJsonValue(QJsonValue::Undefined),
    QStringLiteral("Inside a plot only: where the item is pinned, in the plot's data coordinates (null "
                   "elsewhere): its centre; a label's bottom-left corner (bottom-right without fix_left). "
                   "Setting it moves the item there and turns lock_to_data on."));
  r.add(vi);
}

/***************************************************************************/
/* the types                                                               */
/***************************************************************************/

namespace {

template<class T> T *itemAs(const Target &target) {
  return qobject_cast<T *>(target.item.data());
}

template<class T> std::function<bool(const Target &)> isA() {
  return [](const Target &target) { return itemAs<T>(target) != nullptr; };
}

// A new item, on its tab, centred, size w x h (fractions of the tab).
Target placed(ViewItem *item, View *view, double w, double h) {
  view->scene()->addItem(item);
  item->setLockPosToData(false);   // 13.1.1: default false, whatever the dialog's default
  if (w > 0 && h > 0) {
    setTabSize(item, w, h);
  }
  setTabCenter(item, 0.5, 0.5);
  Target target;
  target.item = item;
  return target;
}

FontAccess labelFont() {
  FontAccess a;
  a.font = [](const Target &target) { return itemAs<LabelItem>(target)->labelFont(); };
  a.setFont = [](const Target &target, const QFont &f) { itemAs<LabelItem>(target)->setLabelFont(f); };
  a.size = [](const Target &target) { return itemAs<LabelItem>(target)->labelScale(); };
  a.setSize = [](const Target &target, qreal s) { itemAs<LabelItem>(target)->setLabelScale(s); };
  a.color = [](const Target &target) { return itemAs<LabelItem>(target)->labelColor(); };
  a.setColor = [](const Target &target, const QColor &c) { itemAs<LabelItem>(target)->setLabelColor(c); };
  return a;
}

FontAccess legendFont() {
  FontAccess a;
  a.font = [](const Target &target) { return itemAs<LegendItem>(target)->font(); };
  a.setFont = [](const Target &target, const QFont &f) { itemAs<LegendItem>(target)->setLegendFont(f); };
  a.size = [](const Target &target) { return itemAs<LegendItem>(target)->fontScale(); };
  a.setSize = [](const Target &target, qreal s) { itemAs<LegendItem>(target)->setFontScale(s); };
  a.color = [](const Target &target) { return itemAs<LegendItem>(target)->legendColor(); };
  a.setColor = [](const Target &target, const QColor &c) { itemAs<LegendItem>(target)->setLegendColor(c); };
  return a;
}

void addLabel(Registry &r) {
  TypeInfo type;
  type.name = QStringLiteral("label");
  type.inherits = QStringLiteral("view_item");
  type.prefix = QStringLiteral("D");
  type.doc = QStringLiteral("Text on a tab, in kst's label syntax. Its size follows the text and the font.");
  type.matches = isA<LabelItem>();
  type.props << appearanceProps(true, true);
  type.props << required(rw(QStringLiteral("text"), t(K::String),
    [](const Target &target) { return itemAs<LabelItem>(target)->labelText(); },
    [](Context &, const Target &target, const Value &v) {
      LabelItem *label = itemAs<LabelItem>(target);
      label->setLabelText(v.s);
      settleLabel(label);
      label->update();
    }, QJsonValue(QJsonValue::Undefined),
    QStringLiteral("The text, as typed in the label dialog: x^2, \\alpha, \\textbf{...}, and references "
                   "such as [V1:Max] to scalars, strings and vector statistics, which update with the data.")));
  type.props << fontProps(labelFont(), QStringLiteral("the text"));
  type.props << rw(QStringLiteral("fix_left"), t(K::Bool),
    [](const Target &target) { return itemAs<LabelItem>(target)->fixLeft(); },
    [](Context &, const Target &target, const Value &v) { itemAs<LabelItem>(target)->setFixLeft(v.b); },
    QJsonValue(QJsonValue::Undefined),
    QStringLiteral("When the text changes, keep the left edge in place (otherwise the right edge)."));
  type.create = [](Context &, const QHash<QString, Value> &props) {
    View *view = tabView(props);
    LabelItem *label = new LabelItem(view, props.value(QStringLiteral("text")).s);
    // The font first, so that the label is centred at its final size.
    Target target;
    target.item = label;
    const FontAccess a = labelFont();
    QFont f = a.font(target);
    if (props.contains(QStringLiteral("font_family"))) {
      const QString family = props.value(QStringLiteral("font_family")).s;
      f.setFamily(family.isEmpty() ? QFont().family() : family);
    }
    if (props.contains(QStringLiteral("bold"))) {
      f.setBold(props.value(QStringLiteral("bold")).b);
    }
    if (props.contains(QStringLiteral("italic"))) {
      f.setItalic(props.value(QStringLiteral("italic")).b);
    }
    a.setFont(target, f);
    if (props.contains(QStringLiteral("font_size")) && props.value(QStringLiteral("font_size")).d > 0) {
      a.setSize(target, props.value(QStringLiteral("font_size")).d);
    }
    view->scene()->addItem(label);
    settleLabel(label);
    return placed(label, view, 0, 0);
  };
  r.add(type);
}

void addLegend(Registry &r) {
  TypeInfo type;
  type.name = QStringLiteral("legend");
  type.inherits = QStringLiteral("view_item");
  type.prefix = QStringLiteral("L");
  type.doc = QStringLiteral("A plot's legend; a plot has at most one (creating it on a plot that has one returns "
                            "that one). Deleting it hides it.");
  type.matches = isA<LegendItem>();
  type.noReplace = true;
  type.props << createOnly(QStringLiteral("plot"), TypeDesc::handle(QStringLiteral("plot")),
    [](const Target &target) {
      ViewItem *p = target.item->parentViewItem();
      if (PlotRenderItem *ri = dynamic_cast<PlotRenderItem *>(p)) {
        return QJsonValue(ri->plotItem()->shortName());
      }
      return QJsonValue(QJsonValue::Null);
    }, true, QJsonValue(QJsonValue::Undefined), QStringLiteral("The plot whose legend it is."));
  type.props << appearanceProps(true, true);
  type.props << rw(QStringLiteral("title"), t(K::String),
    [](const Target &target) { return itemAs<LegendItem>(target)->title(); },
    [](Context &, const Target &target, const Value &v) { itemAs<LegendItem>(target)->setTitle(v.s); },
    QString(), QStringLiteral("A title above the entries; \"\" = none."));
  type.props << rw(QStringLiteral("vertical"), t(K::Bool),
    [](const Target &target) { return itemAs<LegendItem>(target)->verticalDisplay(); },
    [](Context &, const Target &target, const Value &v) { itemAs<LegendItem>(target)->setVerticalDisplay(v.b); },
    true, QStringLiteral("Entries one under another (otherwise side by side)."));
  type.props << rw(QStringLiteral("auto_contents"), t(K::Bool),
    [](const Target &target) { return itemAs<LegendItem>(target)->autoContents(); },
    [](Context &, const Target &target, const Value &v) { itemAs<LegendItem>(target)->setAutoContents(v.b); },
    true, QStringLiteral("List every curve and image in the plot. Setting relations turns it off."));
  type.props << rw(QStringLiteral("relations"), TypeDesc::listOf(TypeDesc::handle(QStringLiteral("relation"))),
    [](const Target &target) {
      LegendItem *legend = itemAs<LegendItem>(target);
      QJsonArray a;
      RelationList list = legend->relations();
      if (legend->autoContents()) {
        PlotRenderItem *ri = dynamic_cast<PlotRenderItem *>(legend->parentViewItem());
        list = ri ? ri->plotItem()->renderItem(PlotRenderItem::Cartesian)->relationList() : RelationList();
      }
      for (RelationPtr rel : list) {
        a.append(rel->shortName());
      }
      return a;
    },
    [](Context &, const Target &target, const Value &v) {
      RelationList list;
      for (const Value &e : v.list) {
        list << kst_cast<Relation>(e.target.object);
      }
      LegendItem *legend = itemAs<LegendItem>(target);
      legend->setRelations(list);
      legend->setAutoContents(false);
    }, QJsonValue(QJsonValue::Undefined),
    QStringLiteral("The curves and images listed, in order (with auto_contents, the plot's)."));
  type.props << fontProps(legendFont(), QStringLiteral("the entries"));
  type.create = [](Context &, const QHash<QString, Value> &props) {
    PlotItem *plot = qobject_cast<PlotItem *>(props.value(QStringLiteral("plot")).target.item.data());
    plot->setShowLegend(true, true);
    plot->update();
    Target target;
    target.item = plot->legend();
    return target;
  };
  r.add(type);
}

template<class T> void addShape(Registry &r, const QString &name, const QString &doc) {
  TypeInfo type;
  type.name = name;
  type.inherits = QStringLiteral("view_item");
  type.prefix = QStringLiteral("D");
  type.doc = doc;
  type.matches = isA<T>();
  type.props << appearanceProps(true, true);
  type.create = [](Context &, const QHash<QString, Value> &props) {
    View *view = tabView(props);
    return placed(new T(view), view, 0.2, 0.2);
  };
  r.add(type);
}

void addCircle(Registry &r) {
  TypeInfo type;
  type.name = QStringLiteral("circle");
  type.inherits = QStringLiteral("view_item");
  type.prefix = QStringLiteral("D");
  type.doc = QStringLiteral("A circle (round on screen whatever the tab's shape). Default: diameter 0.1, "
                            "centred on the tab.");
  type.matches = isA<CircleItem>();
  type.props << appearanceProps(true, true);
  type.props << rw(QStringLiteral("diameter"), t(K::Float),
    [](const Target &target) { return encodeFloat(tabSize(target.item).width()); },
    [](Context &, const Target &target, const Value &v) {
      if (!(v.d > 0)) {
        invalid(QStringLiteral("diameter"), QStringLiteral("'diameter' must be more than 0"));
      }
      const QRectF tab = tabRect(target.item);
      setTabSize(target.item, v.d, v.d * tab.width() / tab.height());
    }, 0.1, QStringLiteral("As a fraction of the tab's width."));
  type.create = [](Context &, const QHash<QString, Value> &props) {
    View *view = tabView(props);
    const QRectF tab = QRectF(view->rect());
    return placed(new CircleItem(view), view, 0.1, 0.1 * tab.width() / tab.height());
  };
  r.add(type);
}

// start and end of a line, in the tab's fractions.
QJsonValue lineEnd(const Target &target, bool start) {
  LineItem *line = itemAs<LineItem>(target);
  const QLineF l = line->line();
  const QPointF p = toTab(line, line->mapToScene(start ? l.p1() : l.p2()));
  return range(p.x(), p.y());
}

void setLineEnds(LineItem *line, const QPointF &startScene, const QPointF &endScene) {
  QGraphicsItem *parent = line->parentItem();
  const QPointF p1 = parent ? parent->mapFromScene(startScene) : startScene;
  const QPointF p2 = parent ? parent->mapFromScene(endScene) : endScene;
  const QPointF d = p2 - p1;
  const qreal w = std::sqrt(d.x() * d.x() + d.y() * d.y());
  const qreal h = line->height() > 0 ? line->height() : line->sizeOfGrip().height();
  QTransform transform;
  transform.rotateRadians(std::atan2(d.y(), d.x()));
  line->setTransform(transform);
  line->setPos(p1);
  line->setViewRect(0, -h / 2, w, h);
  line->updateRelativeSize(true);
}

PropInfo lineEndProp(bool start) {
  return required(rw(start ? QStringLiteral("start") : QStringLiteral("end"), t(K::Point),
    [start](const Target &target) { return lineEnd(target, start); },
    [start](Context &, const Target &target, const Value &v) {
      LineItem *line = itemAs<LineItem>(target);
      const QLineF l = line->line();
      QPointF a = line->mapToScene(l.p1()), b = line->mapToScene(l.p2());
      (start ? a : b) = fromTab(line, v.x, v.y);
      setLineEnds(line, a, b);
    }, QJsonValue(QJsonValue::Undefined),
    start ? QStringLiteral("One end, as fractions of the tab.") : QStringLiteral("The other end, as fractions of the tab.")));
}

void validateLine(const Target &, const QHash<QString, Value> &values) {
  if (values.contains(QStringLiteral("pos"))
      && (values.contains(QStringLiteral("start")) || values.contains(QStringLiteral("end")))) {
    invalid(QStringLiteral("pos"), QStringLiteral("'pos' cannot be given with 'start' or 'end'"));
  }
}

void addLines(Registry &r) {
  TypeInfo line;
  line.name = QStringLiteral("line");
  line.inherits = QStringLiteral("view_item");
  line.prefix = QStringLiteral("D");
  line.doc = QStringLiteral("A straight line from start to end, drawn with the stroke_* properties. pos moves "
                            "it whole.");
  line.matches = [](const Target &target) { return itemAs<LineItem>(target) && !itemAs<ArrowItem>(target); };
  line.validate = validateLine;
  line.props << appearanceProps(false, true);
  line.props << lineEndProp(true);
  line.props << lineEndProp(false);
  line.create = [](Context &, const QHash<QString, Value> &props) {
    View *view = tabView(props);
    LineItem *item = new LineItem(view);
    Target target = placed(item, view, 0, 0);
    const Value s = props.value(QStringLiteral("start")), e = props.value(QStringLiteral("end"));
    setLineEnds(item, fromTab(item, s.x, s.y), fromTab(item, e.x, e.y));
    return target;
  };
  r.add(line);

  TypeInfo arrow;
  arrow.name = QStringLiteral("arrow");
  arrow.inherits = QStringLiteral("line");
  arrow.prefix = QStringLiteral("D");
  arrow.doc = QStringLiteral("A line with arrow heads.");
  arrow.matches = isA<ArrowItem>();
  arrow.props << rw(QStringLiteral("start_head"), t(K::Bool),
    [](const Target &target) { return itemAs<ArrowItem>(target)->startArrowHead(); },
    [](Context &, const Target &target, const Value &v) { itemAs<ArrowItem>(target)->setStartArrowHead(v.b); },
    false, QStringLiteral("A head at start."));
  arrow.props << rw(QStringLiteral("end_head"), t(K::Bool),
    [](const Target &target) { return itemAs<ArrowItem>(target)->endArrowHead(); },
    [](Context &, const Target &target, const Value &v) { itemAs<ArrowItem>(target)->setEndArrowHead(v.b); },
    true, QStringLiteral("A head at end."));
  auto headSize = [](bool start) {
    return rw(start ? QStringLiteral("start_head_size") : QStringLiteral("end_head_size"), t(K::Float),
      [start](const Target &target) {
        ArrowItem *a = itemAs<ArrowItem>(target);
        return encodeFloat(start ? a->startArrowScale() : a->endArrowScale());
      },
      [start](Context &, const Target &target, const Value &v) {
        if (!(v.d > 0)) {
          invalid(start ? QStringLiteral("start_head_size") : QStringLiteral("end_head_size"),
                  QStringLiteral("a head size must be more than 0"));
        }
        ArrowItem *a = itemAs<ArrowItem>(target);
        start ? a->setStartArrowScale(v.d) : a->setEndArrowScale(v.d);
      }, 12.0, QStringLiteral("Size of the head, in the dialog's units."));
  };
  arrow.props << headSize(true);
  arrow.props << headSize(false);
  arrow.create = [](Context &, const QHash<QString, Value> &props) {
    View *view = tabView(props);
    ArrowItem *item = new ArrowItem(view);
    // 13.2.4's defaults, whatever the dialog's.
    item->setStartArrowHead(false);
    item->setEndArrowHead(true);
    item->setStartArrowScale(12.0);
    item->setEndArrowScale(12.0);
    Target target = placed(item, view, 0, 0);
    const Value s = props.value(QStringLiteral("start")), e = props.value(QStringLiteral("end"));
    setLineEnds(item, fromTab(item, s.x, s.y), fromTab(item, e.x, e.y));
    return target;
  };
  r.add(arrow);
}

QByteArray imageBytes(const Value &v, const QString &param) {
  if (!v.s.isEmpty()) {
    QFile f(v.s);
    if (!f.open(QIODevice::ReadOnly)) {
      QJsonObject d = paramData(param);
      d.insert(QStringLiteral("path"), v.s);
      fail(ErrorCode::InvalidParams, QStringLiteral("cannot read %1: %2").arg(v.s, f.errorString()), d);
    }
    return f.readAll();
  }
  return v.bytes;
}

QImage readImage(const Value &v) {
  const QImage image = QImage::fromData(imageBytes(v, QStringLiteral("image")));
  if (image.isNull()) {
    invalid(QStringLiteral("image"), QStringLiteral("kst cannot read this image"));
  }
  return image;
}

QByteArray readSvg(const Value &v) {
  const QByteArray data = imageBytes(v, QStringLiteral("image"));
  QSvgRenderer renderer;
  if (!renderer.load(data) || !renderer.isValid()) {
    invalid(QStringLiteral("image"), QStringLiteral("kst cannot read this SVG image"));
  }
  return data;
}

// Width w (fraction of the tab), height from the aspect ratio.
void sizeToAspect(ViewItem *item, double w, const QSizeF &natural) {
  if (natural.width() <= 0 || natural.height() <= 0) {
    return;
  }
  const QRectF tab = tabRect(item);
  setTabSize(item, w, w * tab.width() * natural.height() / natural.width() / tab.height());
}

void addPictures(Registry &r) {
  TypeInfo picture;
  picture.name = QStringLiteral("picture");
  picture.inherits = QStringLiteral("view_item");
  picture.prefix = QStringLiteral("D");
  picture.doc = QStringLiteral("A bitmap picture (PNG, JPEG, ...), stored in the session. Default: 0.2 of the tab "
                               "wide, centred.");
  picture.matches = isA<PictureItem>();
  picture.props << bulk(required(rw(QStringLiteral("image"), t(K::Image), Getter(),
    [](Context &, const Target &target, const Value &v) {
      PictureItem *item = itemAs<PictureItem>(target);
      const QImage image = readImage(v);
      item->setImage(image);
      if (item->lockAspectRatio()) {
        sizeToAspect(item, tabSize(item).width(), image.size());
      }
      item->update();
    }, QJsonValue(QJsonValue::Undefined),
    QStringLiteral("The image: a path on kst's machine, or the file's bytes. Reading it gives PNG bytes."))),
    [](Context &ctx, const Target &target) -> QJsonValue {
      QByteArray png;
      QBuffer buffer(&png);
      buffer.open(QIODevice::WriteOnly);
      itemAs<PictureItem>(target)->image().save(&buffer, "PNG");
      return Objects::attach(ctx, png, QStringLiteral("u1"), {qint64(png.size())});
    });
  picture.create = [](Context &, const QHash<QString, Value> &props) {
    View *view = tabView(props);
    const QImage image = readImage(props.value(QStringLiteral("image")));
    PictureItem *item = new PictureItem(view, image);
    Target target = placed(item, view, 0.2, 0.2);
    sizeToAspect(item, 0.2, image.size());
    setTabCenter(item, 0.5, 0.5);
    return target;
  };
  r.add(picture);

  TypeInfo svg;
  svg.name = QStringLiteral("svg");
  svg.inherits = QStringLiteral("view_item");
  svg.prefix = QStringLiteral("D");
  svg.doc = QStringLiteral("An SVG picture, stored in the session. Default: 0.2 of the tab wide, centred.");
  svg.matches = isA<SvgItem>();
  svg.props << bulk(required(rw(QStringLiteral("image"), t(K::Image), Getter(),
    [](Context &, const Target &target, const Value &v) {
      SvgItem *item = itemAs<SvgItem>(target);
      const QByteArray data = readSvg(v);
      item->setSvgData(data);
      if (item->lockAspectRatio()) {
        QSvgRenderer renderer(data);
        sizeToAspect(item, tabSize(item).width(), renderer.defaultSize());
      }
      item->update();
    }, QJsonValue(QJsonValue::Undefined),
    QStringLiteral("The SVG: a path on kst's machine, or the file's bytes. Reading it gives the SVG."))),
    [](Context &ctx, const Target &target) -> QJsonValue {
      const QByteArray data = itemAs<SvgItem>(target)->svgData();
      return Objects::attach(ctx, data, QStringLiteral("u1"), {qint64(data.size())});
    });
  svg.create = [](Context &, const QHash<QString, Value> &props) {
    View *view = tabView(props);
    const QByteArray data = readSvg(props.value(QStringLiteral("image")));
    SvgItem *item = new SvgItem(view);
    item->setSvgData(data);
    Target target = placed(item, view, 0.2, 0.2);
    QSvgRenderer renderer(data);
    sizeToAspect(item, 0.2, renderer.defaultSize());
    setTabCenter(item, 0.5, 0.5);
    return target;
  };
  r.add(svg);
}

void addSharedAxisBox(Registry &r) {
  TypeInfo type;
  type.name = QStringLiteral("shared_axis_box");
  type.inherits = QStringLiteral("view_item");
  type.prefix = QStringLiteral("D");
  type.doc = QStringLiteral("Plots stacked so that they share their axes and zoom together (Create Shared Axis "
                            "Box). It takes the rectangle around its plots. Deleting it breaks it: the plots stay.");
  type.matches = isA<SharedAxisBoxItem>();
  type.validate = [](const Target &target, const QHash<QString, Value> &values) {
    if (target.isNull()) {
      for (const QString &p : {QStringLiteral("tab"), QStringLiteral("pos"), QStringLiteral("size")}) {
        if (values.contains(p)) {
          invalid(p, QStringLiteral("a shared_axis_box takes the place of its plots; '%1' cannot be given").arg(p));
        }
      }
    }
    SharedAxisBoxItem *box = target.isNull() ? nullptr : itemAs<SharedAxisBoxItem>(target);
    const bool x = values.contains(QStringLiteral("share_x")) ? values.value(QStringLiteral("share_x")).b
                                                              : (box ? box->isXAxisShared() : true);
    const bool y = values.contains(QStringLiteral("share_y")) ? values.value(QStringLiteral("share_y")).b
                                                              : (box ? box->isYAxisShared() : true);
    if (!x && !y) {
      invalid(QStringLiteral("share_x"),
              QStringLiteral("share_x and share_y cannot both be false (delete the box to break it)"));
    }
  };
  type.props << createOnly(QStringLiteral("plots"), TypeDesc::listOf(TypeDesc::handle(QStringLiteral("plot"))),
    [](const Target &target) {
      QJsonArray a;
      for (PlotItem *p : itemAs<SharedAxisBoxItem>(target)->getSharedPlots()) {
        a.append(p->shortName());
      }
      return a;
    }, true, QJsonValue(QJsonValue::Undefined),
    QStringLiteral("The plots it holds: at least one, all on the same tab and with the same parent, none in "
                   "another shared-axis box."));
  auto share = [](bool x) {
    return rw(x ? QStringLiteral("share_x") : QStringLiteral("share_y"), t(K::Bool),
      [x](const Target &target) {
        SharedAxisBoxItem *box = itemAs<SharedAxisBoxItem>(target);
        return x ? box->isXAxisShared() : box->isYAxisShared();
      },
      [x](Context &, const Target &target, const Value &v) {
        SharedAxisBoxItem *box = itemAs<SharedAxisBoxItem>(target);
        if ((x ? box->isXAxisShared() : box->isYAxisShared()) == v.b) {
          return;
        }
        x ? box->shareXAxis() : box->shareYAxis();   // toggles, as the plot menu does
      }, QJsonValue(QJsonValue::Undefined),
      x ? QStringLiteral("The plots share their x axis. Not given at creation: as the plots' ranges suggest.")
        : QStringLiteral("The plots share their y axis. Not given at creation: as the plots' ranges suggest."));
  };
  type.props << share(true);
  type.props << share(false);
  type.create = [](Context &, const QHash<QString, Value> &props) {
    const QList<Value> list = props.value(QStringLiteral("plots")).list;
    if (list.isEmpty()) {
      invalid(QStringLiteral("plots"), QStringLiteral("a shared_axis_box needs at least one plot"));
    }
    QList<PlotItem *> plots;
    for (const Value &v : list) {
      PlotItem *p = qobject_cast<PlotItem *>(v.target.item.data());
      if (plots.contains(p)) {
        invalid(QStringLiteral("plots"), QStringLiteral("%1 is listed twice").arg(p->shortName()));
      }
      if (p->isInSharedAxisBox()) {
        invalid(QStringLiteral("plots"), QStringLiteral("%1 is already in a shared-axis box").arg(p->shortName()));
      }
      if (!plots.isEmpty() && p->view() != plots.first()->view()) {
        invalid(QStringLiteral("plots"), QStringLiteral("the plots must be on the same tab"));
      }
      if (!plots.isEmpty() && p->parentItem() != plots.first()->parentItem()) {
        invalid(QStringLiteral("plots"), QStringLiteral("the plots must have the same parent"));
      }
      plots << p;
    }
    View *view = plots.first()->view();
    SharedAxisBoxItem *box = new SharedAxisBoxItem(view);
    view->scene()->addItem(box);
    if (ViewItem *parent = plots.first()->parentViewItem()) {
      box->setParentViewItem(parent);
    }
    box->setZValue(plots.first()->zValue());
    // share_x or share_y given: only the shared axes are matched, so an axis not shared keeps
    // each plot's own zoom (plots with no data yet all show the same range, which would
    // otherwise look like a shared one and be fixed).
    const bool x = props.contains(QStringLiteral("share_x")), y = props.contains(QStringLiteral("share_y"));
    box->acceptPlots(plots, !x && !y);
    if (x || y) {
      box->setSharing(!x || props.value(QStringLiteral("share_x")).b, !y || props.value(QStringLiteral("share_y")).b);
      box->matchSharedRanges();
    }
    box->updateRelativeSize();
    view->setPlotBordersDirty(true);
    Target target;
    target.item = box;
    return target;
  };
  r.add(type);
}

}  // namespace

void addViewItemTypes(Registry &r) {
  addLabel(r);
  addLegend(r);
  addShape<BoxItem>(r, QStringLiteral("box"),
                    QStringLiteral("A rectangle. Default: 0.2 by 0.2 of the tab, centred."));
  addShape<EllipseItem>(r, QStringLiteral("ellipse"),
                        QStringLiteral("An ellipse. Default: 0.2 by 0.2 of the tab, centred."));
  addCircle(r);
  addLines(r);
  addPictures(r);
  addSharedAxisBox(r);
}

}
}

// vim: ts=2 sw=2 et
