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

#ifndef APPLICATIONSETTINGS_H
#define APPLICATIONSETTINGS_H

#include <QObject>
#include <QBrush>
#include <QFont>

class QSettings;

namespace Kst {

class ApplicationSettingsDialog;

class ApplicationSettings : public QObject
{
  Q_OBJECT
  public:
    static ApplicationSettings *self();

    void clear();

    bool transparentDrag() const;
    void setTransparentDrag(bool transparent_drag);

    bool useRaster() const;
    void setUseRaster(bool useRaster);

    int referenceViewWidth() const;
    int referenceViewHeight() const;

    qreal referenceViewWidthCM() const;
    void setReferenceViewWidthCM(const qreal width);

    qreal referenceViewHeightCM() const;
    void setReferenceViewHeightCM(const qreal height);

    qreal minimumFontSize() const;
    void setMinimumFontSize(const qreal points);

    int minimumUpdatePeriod() const;
    void setMinimumUpdatePeriod(const int period);

    bool showGrid() const;
    void setShowGrid(bool showGrid);

    bool snapToGrid() const;
    void setSnapToGrid(bool snapToGrid);

    qreal gridHorizontalSpacing() const;
    void setGridHorizontalSpacing(qreal spacing);

    qreal gridVerticalSpacing() const;
    void setGridVerticalSpacing(qreal spacing);

    QGradientStops gradientStops() const;

    QSizeF layoutMargins() const;
    void setLayoutMargins(QSizeF margins);

    QSizeF layoutSpacing() const;
    void setLayoutSpacing(QSizeF spacing);

    double layoutSnapTolerance() const;
    void setLayoutSnapTolerance(double tolerance);

    bool antialiasPlots() const;
    void setAntialiasPlots(bool antialias);

  Q_SIGNALS:
    void modified();

  private:
    ApplicationSettings();
    ~ApplicationSettings();
    void _readFromQSettings();
    static void cleanup();

  private:
    QSettings& _settings;
    bool _transparentDrag;
    bool _useRaster;
    qreal _refViewWidth;
    qreal _refViewHeight;
    qreal _minFontSize;
    int _maxUpdate;
    bool _showGrid;
    bool _snapToGrid;
    qreal _gridHorSpacing;
    qreal _gridVerSpacing;
    QBrush _backgroundBrush;
    QGradientStops _gradientStops;
    QSizeF _layoutMargins;
    QSizeF _layoutSpacing;
    double _layoutSnapTolerance;
    bool _antialiasPlots;

    friend class ApplicationSettingsDialog;
};

}

#endif

// vim: ts=2 sw=2 et
