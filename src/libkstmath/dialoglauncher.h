/***************************************************************************
                              dialoglauncher.h
                             -------------------
    begin                : Nov. 24, 2004
    copyright            : (C) 2004 The University of Toronto
    email                : netterfield@astro.utoronto.ca
 ***************************************************************************/

/***************************************************************************
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#ifndef DIALOGLAUNCHER_H
#define DIALOGLAUNCHER_H

#include <QObject>

#include <functional>

#include "object.h"
#include "vector.h"
#include "matrix.h"
#include "plotiteminterface.h"

#include "kstmath_export.h"

namespace Kst {

class KSTMATH_EXPORT DialogLauncher : public QObject {
  Q_OBJECT
  protected:
    static DialogLauncher *_self;
    static void cleanup();
    DialogLauncher();
    virtual ~DialogLauncher();

  public:
    static void replaceSelf(DialogLauncher *newInstance);
    static DialogLauncher *self();

    // Called with the object once the dialog has created it (or applied
    // changes to it).  Dialogs never run a nested event loop: a caller that
    // needs the new object (a selector's "New..." button) gets it here,
    // later, instead of waiting for the dialog.  The caller must guard
    // against having been deleted meanwhile (QPointer).
    typedef std::function<void(ObjectPtr)> AppliedFn;

    // The edit dialog of an object is only ever open once: these raise the
    // open one if there is one.
    virtual void showDataSourceDialog(ObjectPtr objectPtr = 0) = 0;
    //primitives.  field: preselected field for a new data vector.
    virtual void showVectorDialog(ObjectPtr objectPtr = 0, AppliedFn applied = AppliedFn(),
                                  const QString &field = QString()) = 0;

    virtual void showMatrixDialog(ObjectPtr objectPtr = 0, AppliedFn applied = AppliedFn()) = 0;

    virtual void showScalarDialog(ObjectPtr objectPtr = 0, AppliedFn applied = AppliedFn()) = 0;

    virtual void showStringDialog(ObjectPtr objectPtr = 0, AppliedFn applied = AppliedFn()) = 0;

  public Q_SLOTS:

    //standard objects
    virtual void showCurveDialog(ObjectPtr objectPtr = 0, VectorPtr vector = 0, PlotItemInterface *plotItem = 0) = 0;
    virtual void showMultiCurveDialog(QList<ObjectPtr> curves) = 0;

    virtual void showImageDialog(ObjectPtr objectPtr = 0, MatrixPtr matrix = 0) = 0;
    virtual void showMultiImageDialog(QList<ObjectPtr> images) = 0;

    //standard data objects
    virtual void showEquationDialog(ObjectPtr objectPtr = 0) = 0;

    virtual void showHistogramDialog(ObjectPtr objectPtr = 0, VectorPtr vector = 0) = 0;

    virtual void showPowerSpectrumDialog(ObjectPtr objectPtr = 0, VectorPtr vector = 0) = 0;

    virtual void showCSDDialog(ObjectPtr objectPtr = 0, VectorPtr vector = 0) = 0;

    virtual void showEventMonitorDialog(ObjectPtr objectPtr = 0) = 0;

    //plugins
    virtual void showBasicPluginDialog(QString pluginName, ObjectPtr objectPtr = 0, VectorPtr vectorX = 0, VectorPtr vectorY = 0, PlotItemInterface *plotItem = 0) = 0;

    //show appropriate dialog
    virtual void showObjectDialog(ObjectPtr objectPtr = 0) = 0;

    virtual void showMultiObjectDialog(QList<ObjectPtr> names) = 0;

};

}

#endif

// vim: ts=2 sw=2 et
