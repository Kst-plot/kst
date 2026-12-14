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

#include "dialoglaunchergui.h"

#include "application.h"
#include "curvedialog.h"
#include "equationdialog.h"
#include "histogramdialog.h"
#include "vectordialog.h"
#include "scalardialog.h"
#include "stringdialog.h"
#include "matrixdialog.h"
#include "powerspectrumdialog.h"
#include "csddialog.h"
#include "imagedialog.h"
#include "eventmonitordialog.h"
#include "basicplugindialog.h"
#include "filterfitdialog.h"
#include "datasourcedialog.h"

#include "curve.h"
#include "equation.h"
#include "vector.h"
#include "matrix.h"
#include "histogram.h"
#include "psd.h"
#include "eventmonitorentry.h"
#include "image.h"
#include "csd.h"
#include "basicplugin.h"

#include <QHash>
#include <QPointer>

namespace Kst {

DialogLauncherGui::DialogLauncherGui() {
}


DialogLauncherGui::~DialogLauncherGui() {
}


// Shows the edit dialog of objectPtr if one is open; true if so.
static bool raiseExisting(ObjectPtr objectPtr, DialogLauncher::AppliedFn applied = DialogLauncher::AppliedFn()) {
  if (!objectPtr) {
    return false;
  }
  if (DataDialog *open = qobject_cast<DataDialog *>(Dialog::editorFor(objectPtr.data()))) {
    if (applied) {
      open->setApplied(applied);
    }
    return Dialog::raiseEditorFor(objectPtr.data());
  }
  return false;
}


// The primitive dialogs are never modal: a caller that needs the result
// gets it through applied (devel-docs/demodal_plan.md, step f).
template <class D>
static void showPrimitiveDialog(ObjectPtr objectPtr, DialogLauncher::AppliedFn applied) {
  if (raiseExisting(objectPtr, applied)) {
    return;
  }
  D *dialog = new D(objectPtr, kstApp->mainWindow());
  dialog->setApplied(applied);
  dialog->show();
}


void DialogLauncherGui::showVectorDialog(ObjectPtr objectPtr, AppliedFn applied, const QString &field) {
  if (raiseExisting(objectPtr, applied)) {
    return;
  }
  VectorDialog *dialog = new VectorDialog(objectPtr, kstApp->mainWindow());
  if (!field.isEmpty()) {
    dialog->setField(field);
  }
  dialog->setApplied(applied);
  dialog->show();
}


void DialogLauncherGui::showMatrixDialog(ObjectPtr objectPtr, AppliedFn applied) {
  showPrimitiveDialog<MatrixDialog>(objectPtr, applied);
}


void DialogLauncherGui::showScalarDialog(ObjectPtr objectPtr, AppliedFn applied) {
  showPrimitiveDialog<ScalarDialog>(objectPtr, applied);
}


void DialogLauncherGui::showStringDialog(ObjectPtr objectPtr, AppliedFn applied) {
  showPrimitiveDialog<StringDialog>(objectPtr, applied);
}


void DialogLauncherGui::showDataSourceDialog(ObjectPtr datasource) {
  // Not a Kst::Dialog; one per data source all the same.
  static QHash<Object *, QPointer<DataSourceDialog>> open;
  QPointer<DataSourceDialog> existing = open.value(datasource.data());
  if (existing) {
    existing->show();
    existing->raise();
    existing->activateWindow();
    return;
  }
  DataSourceDialog *dialog = new DataSourceDialog(datasource, kstApp->mainWindow());
  open.insert(datasource.data(), dialog);
  dialog->show();
}


void DialogLauncherGui::showCurveDialog(ObjectPtr objectPtr, VectorPtr vector, PlotItemInterface *plotItem) {
  if (raiseExisting(objectPtr)) {
    return;
  }
  CurveDialog *dialog = new CurveDialog(objectPtr, kstApp->mainWindow());
  if (vector) {
    dialog->setVector(vector);
  }
  if (plotItem) {
    dialog->setPlotMode((PlotItem*)plotItem);
  }
  dialog->show();
}


void DialogLauncherGui::showMultiCurveDialog(QList<ObjectPtr> curves) {
  CurveDialog *dialog = new CurveDialog(curves.at(0), kstApp->mainWindow());
  dialog->show();
  dialog->editMultiple(curves);
}


void DialogLauncherGui::showImageDialog(ObjectPtr objectPtr, MatrixPtr matrix) {
  if (raiseExisting(objectPtr)) {
    return;
  }
  ImageDialog *dialog = new ImageDialog(objectPtr, kstApp->mainWindow());
  if (matrix) {
    dialog->setMatrix(matrix);
  }
  dialog->show();
}


void DialogLauncherGui::showMultiImageDialog(QList<ObjectPtr> images) {
  ImageDialog *dialog = new ImageDialog(images.at(0), kstApp->mainWindow());
  dialog->show();
  dialog->editMultiple(images);
}


void DialogLauncherGui::showEquationDialog(ObjectPtr objectPtr) {
  if (raiseExisting(objectPtr)) {
    return;
  }
  EquationDialog *dialog = new EquationDialog(objectPtr, kstApp->mainWindow());
  dialog->show();
}


void DialogLauncherGui::showHistogramDialog(ObjectPtr objectPtr, VectorPtr vector) {
  if (raiseExisting(objectPtr)) {
    return;
  }
  HistogramDialog *dialog = new HistogramDialog(objectPtr, kstApp->mainWindow());
  if (vector) {
    dialog->setVector(vector);
  }
  dialog->show();
}


void DialogLauncherGui::showPowerSpectrumDialog(ObjectPtr objectPtr, VectorPtr vector) {
  if (raiseExisting(objectPtr)) {
    return;
  }
  PowerSpectrumDialog *dialog = new PowerSpectrumDialog(objectPtr, kstApp->mainWindow());
  if (vector) {
    dialog->setVector(vector);
  }
  dialog->show();
}


void DialogLauncherGui::showCSDDialog(ObjectPtr objectPtr, VectorPtr vector) {
  if (raiseExisting(objectPtr)) {
    return;
  }
  CSDDialog *dialog = new CSDDialog(objectPtr, kstApp->mainWindow());
  if (vector) {
    dialog->setVector(vector);
  }
  dialog->show();
}


void DialogLauncherGui::showEventMonitorDialog(ObjectPtr objectPtr) {
  if (raiseExisting(objectPtr)) {
    return;
  }
  EventMonitorDialog *dialog = new EventMonitorDialog(objectPtr, kstApp->mainWindow());
  dialog->show();
}


void DialogLauncherGui::showBasicPluginDialog(QString pluginName, ObjectPtr objectPtr, VectorPtr vectorX, VectorPtr vectorY, PlotItemInterface *plotItem) {
  if (raiseExisting(objectPtr)) {
    return;
  }
  if (DataObject::pluginType(pluginName) == DataObjectPluginInterface::Generic) {
    BasicPluginDialog *dialog = new BasicPluginDialog(pluginName, objectPtr, kstApp->mainWindow());
    dialog->show();
  } else {
    FilterFitDialog *dialog = new FilterFitDialog(pluginName, objectPtr, kstApp->mainWindow());
    if (!objectPtr) {
      if (vectorX) {
        dialog->setVectorX(vectorX);
      }
      if (vectorY) {
        dialog->setVectorY(vectorY);
      }
      if (plotItem) {
        dialog->setPlotMode((PlotItem*)plotItem);
      }
    }
    dialog->show();
    // // FIXME: Total hack to make the window appear at a good place.
    // // This is not necessary for other dialogs, and I can't figure out why (!)
    // QRect r = kstApp->mainWindow()->rect();
    // int x = r.x() + 30;
    // int y = r.y() + 30;
    // dialog->move(x,y);
  }
}

void DialogLauncherGui::showMultiObjectDialog(QList<ObjectPtr> objects) {
  if (objects.count() > 0) {
    if (CurvePtr curve = kst_cast<Curve>(objects.at(0))) {
      DialogLauncher::self()->showMultiCurveDialog(objects);
    } else if (ImagePtr image = kst_cast<Image>(objects.at(0))) {
      DialogLauncher::self()->showMultiImageDialog(objects);
    }
  }
}

void DialogLauncherGui::showObjectDialog(ObjectPtr objectPtr) {
  if (CurvePtr curve = kst_cast<Curve>(objectPtr)) {
    DialogLauncher::self()->showCurveDialog(curve);
  } else if (EquationPtr equation = kst_cast<Equation>(objectPtr)) {
    DialogLauncher::self()->showEquationDialog(equation);
  } else if (HistogramPtr histogram = kst_cast<Histogram>(objectPtr)) {
    DialogLauncher::self()->showHistogramDialog(histogram);
  } else if (PSDPtr psd = kst_cast<PSD>(objectPtr)) {
    DialogLauncher::self()->showPowerSpectrumDialog(psd);
  } else if (EventMonitorEntryPtr eventMonitorEntry = kst_cast<EventMonitorEntry>(objectPtr)) {
    DialogLauncher::self()->showEventMonitorDialog(eventMonitorEntry);
  } else if (ImagePtr image = kst_cast<Image>(objectPtr)) {
    DialogLauncher::self()->showImageDialog(image);
  } else if (CSDPtr csd = kst_cast<CSD>(objectPtr)) {
    DialogLauncher::self()->showCSDDialog(csd);
  } else if (VectorPtr vector = kst_cast<Vector>(objectPtr)) {
    DialogLauncher::self()->showVectorDialog(vector);
  } else if (MatrixPtr matrix = kst_cast<Matrix>(objectPtr)) {
    DialogLauncher::self()->showMatrixDialog(matrix);
  } else if (BasicPluginPtr plugin = kst_cast<BasicPlugin>(objectPtr)) {
    DialogLauncher::self()->showBasicPluginDialog(plugin->pluginName(), plugin);
  }  else if (ScalarPtr scalar = kst_cast<Scalar>(objectPtr)) {
    DialogLauncher::self()->showScalarDialog(scalar);
  } else if (StringPtr string = kst_cast<String>(objectPtr)) {
    DialogLauncher::self()->showStringDialog(string);
  } else if (DataSourcePtr datasource = kst_cast<DataSource>(objectPtr)) {
    DialogLauncher::self()->showDataSourceDialog(objectPtr);
  }
}

}

// vim: ts=2 sw=2 et
