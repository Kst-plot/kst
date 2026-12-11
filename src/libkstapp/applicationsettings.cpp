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

#include "applicationsettings.h"

#include "updatemanager.h"
#include "defaultlabelpropertiestab.h"
#include "settings.h"

#include <QCoreApplication>

#include <QDebug>
#ifdef Q_WS_X11
#include <QX11Info>
#endif


namespace Kst {

// These settings used to live in a group called "general". Qt's INI format reserves that name:
// it saves the group as [%General] and reads it back as "General", so "general/..." was never
// found again and every setting in it (the minimum update period among them) silently reverted
// to its default. They now live in "application"; values saved the old way are still read.
// The reference view size and minimum font size were saved under "general" but read from
// "fonts"; both of those are read too.
static QString appKey(const char *key) {
  return QString("application/") + key;
}

static QVariant appValue(QSettings &settings, const char *key, const QVariant &def,
                         const char *oldGroup = 0) {
  QStringList keys;
  keys << appKey(key) << QString("General/") + key << QString("general/") + key;
  if (oldGroup) {
    keys << QString(oldGroup) + '/' + key;
  }
  Q_FOREACH(const QString &k, keys) {
    if (settings.contains(k)) {
      return settings.value(k);
    }
  }
  return def;
}


static ApplicationSettings *settings_self = 0;
void ApplicationSettings::cleanup() {
  delete settings_self;
  settings_self = 0;
}


ApplicationSettings *ApplicationSettings::self() {
  if (!settings_self) {
    settings_self = new ApplicationSettings;
    qAddPostRoutine(cleanup);
  }
  return settings_self;
}

void ApplicationSettings::clear() {
  _settings.clear();
  _readFromQSettings();
  emit modified();
}


ApplicationSettings::ApplicationSettings() :
  _settings(createSettings("application"))
{
  _readFromQSettings();
}


ApplicationSettings::~ApplicationSettings() {
}

void ApplicationSettings::_readFromQSettings() {
  _transparentDrag = appValue(_settings, "transparentdrag", false).toBool();
  _useRaster = appValue(_settings, "raster", false).toBool();

  _maxUpdate = appValue(_settings, "minimumupdateperiod", QVariant(200)).toInt();

  _showGrid = _settings.value("grid/showgrid", QVariant(false)).toBool();
  _snapToGrid = _settings.value("grid/snaptogrid", QVariant(false)).toBool();
  _gridHorSpacing = _settings.value("grid/horizontalspacing", 20.0).toDouble();
  _gridVerSpacing = _settings.value("grid/verticalspacing", 20.0).toDouble();
  _antialiasPlots = appValue(_settings, "antialiasplots", QVariant(true)).toBool();

  Qt::BrushStyle style = (Qt::BrushStyle)_settings.value("fill/style", "0").toInt();
  if (style < Qt::LinearGradientPattern) {
    _backgroundBrush.setColor(QColor(_settings.value("fill/color", "white").toString()));
    _backgroundBrush.setStyle(style);
  }

  QString stopList = _settings.value("fill/gradient", QString()).toString();
  if (!stopList.isEmpty()) {
    QStringList stopInfo = stopList.split(',', Qt::SkipEmptyParts);
    QLinearGradient gradient(0.0, 0.0, 0.0, 1.0);
    for (int i = 0; i < stopInfo.size(); i+=2) {
      gradient.setColorAt(stopInfo.at(i).toDouble(), QColor(stopInfo.at(i+1)));
    }
   _gradientStops = gradient.stops();
    _backgroundBrush = QBrush(gradient);
  }

  _refViewWidth = appValue(_settings, "referenceviewwidth", QVariant(A4Width), "fonts").toDouble();
  _refViewHeight = appValue(_settings, "referenceviewheight", QVariant(A4Height), "fonts").toDouble();
  _minFontSize = appValue(_settings, "minimumfontsize", QVariant(4.0), "fonts").toDouble();

  _layoutMargins.setHeight(_settings.value("layout/marginheight", QVariant(3.0)).toDouble());
  _layoutMargins.setWidth(_settings.value("layout/marginwidth", QVariant(3.0)).toDouble());
  _layoutSpacing.setHeight(_settings.value("layout/spacingheight", QVariant(0.0)).toDouble());
  _layoutSpacing.setWidth(_settings.value("layout/spacingwidth", QVariant(0.0)).toDouble());
  _layoutSnapTolerance = qBound(0.01, _settings.value("layout/snaptolerance", QVariant(0.04)).toDouble(), 0.15);
}

bool ApplicationSettings::transparentDrag() const {
  return _transparentDrag;
}

void ApplicationSettings::setTransparentDrag(bool transparent_drag) {
  _transparentDrag = transparent_drag;
  _settings.setValue(appKey("transparentdrag"),transparent_drag);
  emit modified();
}

bool ApplicationSettings::useRaster() const {
  return _useRaster;
}


void ApplicationSettings::setUseRaster(bool val) {
  _useRaster = val;
  _settings.setValue(appKey("raster"), _useRaster);
  emit modified();
}


int ApplicationSettings::referenceViewWidth() const {
  qreal dpiScale = 72.0;
#ifdef Q_WS_X11
    dpiScale = QX11Info::appDpiX();
#endif
  return int(_refViewWidth * dpiScale * 0.3937008);
}


qreal ApplicationSettings::referenceViewWidthCM() const {
  return _refViewWidth;
}


void ApplicationSettings::setReferenceViewWidthCM(const qreal width) {
  _refViewWidth = width;
  _settings.setValue(appKey("referenceviewwidth"), width);
  emit modified();
}


int ApplicationSettings::referenceViewHeight() const {
  qreal dpiScale = 72.0;
#ifdef Q_WS_X11
    dpiScale = QX11Info::appDpiY();
#endif
  return int(_refViewHeight * dpiScale * 0.3937008);
}


qreal ApplicationSettings::referenceViewHeightCM() const {
  return _refViewHeight;
}


void ApplicationSettings::setReferenceViewHeightCM(const qreal height) {
  _refViewHeight = height;
  _settings.setValue(appKey("referenceviewheight"), height);
  emit modified();
}

qreal ApplicationSettings::minimumFontSize() const {
  return _minFontSize;
}


void ApplicationSettings::setMinimumFontSize(qreal points) {
  _minFontSize = points;
  _settings.setValue(appKey("minimumfontsize"), points);
  emit modified();
}


int ApplicationSettings::minimumUpdatePeriod() const {
  return _maxUpdate;
}


void ApplicationSettings::setMinimumUpdatePeriod(const int period) {
  _maxUpdate = period;
  _settings.setValue(appKey("minimumupdateperiod"), period);

  UpdateManager::self()->setMinimumUpdatePeriod(period);
}


bool ApplicationSettings::showGrid() const {
  return _showGrid;
}


void ApplicationSettings::setShowGrid(bool showGrid) {
  _showGrid = showGrid;
  _settings.setValue("grid/showgrid", showGrid);
  emit modified();
}


bool ApplicationSettings::antialiasPlots() const {
  return _antialiasPlots;
}


void ApplicationSettings::setAntialiasPlots(bool antialias) {
  _antialiasPlots = antialias;
  _settings.setValue(appKey("antialiasplots"), antialias);
  emit modified();
}


bool ApplicationSettings::snapToGrid() const {
  return _snapToGrid;
}


void ApplicationSettings::setSnapToGrid(bool snapToGrid) {
  _snapToGrid = snapToGrid;
  _settings.setValue("grid/snaptogrid", snapToGrid);
  emit modified();
}


qreal ApplicationSettings::gridHorizontalSpacing() const {
  return _gridHorSpacing;
}


void ApplicationSettings::setGridHorizontalSpacing(qreal spacing) {
  _gridHorSpacing = spacing;
  _settings.setValue("grid/horizontalspacing", spacing);
  emit modified();
}


qreal ApplicationSettings::gridVerticalSpacing() const {
  return _gridVerSpacing;
}


void ApplicationSettings::setGridVerticalSpacing(qreal spacing) {
  _gridVerSpacing = spacing;
  _settings.setValue("grid/verticalspacing", spacing);
  emit modified();
}

QGradientStops ApplicationSettings::gradientStops() const {
  return _gradientStops;
}


QSizeF ApplicationSettings::layoutMargins() const {
  return _layoutMargins;
}


void ApplicationSettings::setLayoutMargins(QSizeF margins) {
  _layoutMargins = margins;
  _settings.setValue("layout/marginheight", margins.height());
  _settings.setValue("layout/marginwidth", margins.width());
  emit modified();
}


QSizeF ApplicationSettings::layoutSpacing() const {
  return _layoutSpacing;
}


void ApplicationSettings::setLayoutSpacing(QSizeF spacing) {
  _layoutSpacing = spacing;
  _settings.setValue("layout/spacingheight", spacing.height());
  _settings.setValue("layout/spacingwidth", spacing.width());
  emit modified();
}


double ApplicationSettings::layoutSnapTolerance() const {
  return _layoutSnapTolerance;
}


void ApplicationSettings::setLayoutSnapTolerance(double tolerance) {
  _layoutSnapTolerance = qBound(0.01, tolerance, 0.15);
  _settings.setValue("layout/snaptolerance", _layoutSnapTolerance);
  emit modified();
}

}


// vim: ts=2 sw=2 et
