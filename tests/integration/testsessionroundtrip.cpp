// SPDX-License-Identifier: GPL-2.0-or-later
//
// Session round trip. Each session file in tests/data/sessions (see the README there) is loaded,
// saved, reloaded and saved again:
//  - loading logs no errors;
//  - the reload has the same objects (types, names, key properties) and view items as the
//    original, and is then a fixed point: the second save writes the same file as the first;
//  - each fixture has checks of its own, so a load that is consistently wrong is caught too.
//
// Sessions older than 2.0.9 change once, on their first save (decided 2026-12-05): their vectors
// have no iMin/iMax scalars, the saved file is current, and on reload the vectors get them, which
// shifts the short names of the scalars after them. For those the first comparison ignores scalar
// short names and the new iMin/iMax scalars.

#include <QFile>
#include <QGraphicsScene>
#include <QRegularExpression>
#include <QSettings>
#include <QTemporaryDir>
#include <QXmlStreamReader>
#include <QtTest>

#include <algorithm>
#include <cmath>

#include "application.h"
#include "basicplugin.h"
#include "curve.h"
#include "datamatrix.h"
#include "datasourcepluginmanager.h"
#include "datavector.h"
#include "debug.h"
#include "document.h"
#include "histogram.h"
#include "equation.h"
#include "image.h"
#include "labelitem.h"
#include "plotaxis.h"
#include "plotitem.h"
#include "mainwindow.h"
#include "objectstore.h"
#include "psd.h"
#include "scalar.h"
#include "string_kst.h"
#include "tabwidget.h"
#include "testimage.h"
#include "updatemanager.h"
#include "vector.h"
#include "view.h"
#include "viewitem.h"

#define STR_(x) #x
#define STR(x) STR_(x)

using namespace Kst;

namespace {

QString sessionFile(const QString &name) {
  return QString(STR(KST_SRC_DIR)) + "/tests/data/sessions/" + name;
}

MainWindow *window() { return kstApp->mainWindow(); }
Document *document() { return window()->document(); }
ObjectStore *store() { return document()->objectStore(); }

QStringList errors() {
  QStringList result;
  for (const Debug::LogMessage &m : Debug::self()->messages()) {
    if (m.level == Debug::Error) {
      result << m.msg;
    }
  }
  return result;
}

// Load a session as File > Open does (a new document, then open) and read its data. Fails on a
// malformed file or a logged error.
bool openSession(const QString &file, QString *why) {
  window()->newDoc(true);
  Debug::self()->clear();
  if (!document()->open(file)) {
    *why = file + ": " + document()->lastError();
    return false;
  }
  UpdateManager::self()->doUpdates(true);
  if (!errors().isEmpty()) {
    *why = file + ":\n" + errors().join("\n");
    return false;
  }
  return true;
}

// The version a session file claims, encoded as ObjectStore::sessionVersion.
unsigned fileVersion(const QString &file) {
  QFile f(file);
  if (!f.open(QIODevice::ReadOnly)) {
    return 0;
  }
  QXmlStreamReader xml(&f);
  return xml.readNextStartElement()
             ? ObjectStore::encodedSessionVersion(xml.attributes().value("version").toString())
             : 0;
}

// Everything that should survive a round trip, one line per object or view item, sorted.
QStringList snapshot() {
  QStringList lines;
  for (const ObjectPtr &o : store()->objectList()) {
    QString line = o->typeString() + " " + o->Name();
    if (VectorPtr v = kst_cast<Vector>(o)) {
      line += QString(" n=%1").arg(v->length());
    }
    if (DataVectorPtr dv = kst_cast<DataVector>(o)) {
      line += QString(" file=%1 field=%2 start=%3 count=%4 skip=%5")
                  .arg(QFileInfo(dv->filename()).fileName(), dv->field())
                  .arg(dv->reqStartFrame()).arg(dv->reqNumFrames()).arg(dv->skip());
    }
    if (MatrixPtr m = kst_cast<Matrix>(o)) {
      line += QString(" %1x%2").arg(m->xNumSteps()).arg(m->yNumSteps());
    }
    if (ScalarPtr s = kst_cast<Scalar>(o); s && s->orphan()) {
      line += QString(" value=%1").arg(s->value(), 0, 'g', 17);
    }
    if (StringPtr s = kst_cast<String>(o); s && s->orphan()) {
      line += " value=" + s->value();
    }
    if (CurvePtr c = kst_cast<Curve>(o)) {
      line += QString(" x=%1 y=%2 color=%3 linewidth=%4 lines=%5 points=%6")
                  .arg(c->xVector()->Name(), c->yVector()->Name(), c->color().name())
                  .arg(c->lineWidth()).arg(c->hasLines()).arg(c->hasPoints());
    }
    lines << line;
  }
  lines.sort();

  const QList<View *> views = window()->tabWidget()->views();
  for (int i = 0; i < views.size(); ++i) {
    lines << QString("tab %1 \"%2\"").arg(i).arg(window()->tabWidget()->tabText(i));
    QStringList items;
    for (QGraphicsItem *gi : views[i]->scene()->items()) {
      if (ViewItem *vi = dynamic_cast<ViewItem *>(gi)) {
        items << QString("  %1 %2").arg(vi->typeName(), vi->Name());
      }
    }
    items.sort();
    lines << items;
  }
  return lines;
}

// A snapshot without what changes when a pre-2.0.9 session is first saved (see the top).
QStringList withoutScalarShortNames(QStringList lines) {
  static const QRegularExpression scalarShortName(" \\(X\\d+\\)");
  lines.removeIf([](const QString &l) { return l.contains(":iMax (X") || l.contains(":iMin (X"); });
  for (QString &l : lines) {
    l.remove(scalarShortName);
  }
  return lines;
}

// Text outside attributes: Kst writes none except an editable vector's or matrix's <data>, so
// any other is a bug, such as attributes written after a child element (QXmlStreamWriter then
// writes them as text). Returns the first, or nothing.
QString strayText(const QString &file) {
  QFile f(file);
  if (!f.open(QIODevice::ReadOnly)) {
    return "cannot read " + file;
  }
  QXmlStreamReader xml(&f);
  QStringList open;
  while (!xml.atEnd()) {
    const QXmlStreamReader::TokenType token = xml.readNext();
    if (token == QXmlStreamReader::StartElement) {
      open << xml.name().toString();
    } else if (token == QXmlStreamReader::EndElement) {
      open.removeLast();
    } else if (token == QXmlStreamReader::Characters && !xml.isWhitespace() &&
               !(open.size() >= 2 && open.last() == "data" &&
                 (open.at(open.size() - 2) == "editablevector" ||
                  open.at(open.size() - 2) == "editablematrix"))) {
      return QString("line %1: %2").arg(xml.lineNumber()).arg(xml.text().left(80));
    }
  }
  return xml.hasError() ? xml.errorString() : QString();
}

QStringList readLines(const QString &file) {
  QFile f(file);
  return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).split('\n') : QStringList();
}

// The same text, and numbers equal to 12 significant digits. (Layout positions are recomputed
// from geometry on load, and may settle by a rounding step on the first reload.)
bool nearlySame(const QString &a, const QString &b) {
  static const QRegularExpression number("-?\\d+(\\.\\d+)?([eE][-+]?\\d+)?");
  if (QString(a).replace(number, "#") != QString(b).replace(number, "#")) {
    return false;
  }
  auto ia = number.globalMatch(a), ib = number.globalMatch(b);
  while (ia.hasNext() && ib.hasNext()) {
    const double x = ia.next().captured().toDouble(), y = ib.next().captured().toDouble();
    if (std::abs(x - y) > 1e-12 * std::max(std::abs(x), std::abs(y))) {
      return false;
    }
  }
  return true;
}

// Compares line lists, exactly or with nearlySame(); on a difference, says where.
bool sameLines(const QStringList &was, const QStringList &now, QString *what, bool nearly = false) {
  for (int i = 0; i < qMax(was.size(), now.size()); ++i) {
    const QString a = i < was.size() ? was[i] : "<none>";
    const QString b = i < now.size() ? now[i] : "<none>";
    if (a != b && !(nearly && nearlySame(a, b))) {
      *what = QString("line %1:\n  was: %2\n  now: %3").arg(i + 1).arg(a, b);
      return false;
    }
  }
  return true;
}

template <class T> int count() { return store()->getObjects<T>().size(); }

int plotCount() {
  int n = 0;
  for (View *v : window()->tabWidget()->views()) {
    for (QGraphicsItem *gi : v->scene()->items()) {
      if (ViewItem *vi = dynamic_cast<ViewItem *>(gi); vi && vi->typeName() == "Plot") {
        ++n;
      }
    }
  }
  return n;
}

// The view items of a type, in all tabs (typeName: "Plot", "Box", "Arrow", "Label", ...).
template <class T = ViewItem> QList<T *> viewItems(const QString &typeName) {
  QList<T *> result;
  for (View *v : window()->tabWidget()->views()) {
    for (QGraphicsItem *gi : v->scene()->items()) {
      if (ViewItem *vi = dynamic_cast<ViewItem *>(gi); vi && vi->typeName() == typeName) {
        if (T *t = dynamic_cast<T *>(vi)) {
          result << t;
        }
      }
    }
  }
  return result;
}

// Sorted, so a test can compare widths without depending on item order.
QList<double> sorted(QList<double> values) {
  std::sort(values.begin(), values.end());
  return values;
}

DataVectorPtr dataVector(const QString &file, const QString &field) {
  for (const DataVectorPtr &v : store()->getObjects<DataVector>()) {
    if (QFileInfo(v->filename()).fileName() == file && v->field() == field) {
      return v;
    }
  }
  return DataVectorPtr();
}

bool needsPlugin(const QString &fixture, QString *plugin) {
  if (fixture.startsWith("matlab")) {
    *plugin = "Matlab Datasource Reader";
    return !DataSourcePluginManager::pluginList().contains(*plugin);
  }
  return false;
}

} // namespace

class TestSessionRoundTrip : public QObject {
  Q_OBJECT

private Q_SLOTS:
  // One row per file in tests/data/sessions.
  void roundTrip_data() {
    QTest::addColumn<QString>("fixture");
    QTest::newRow("example-2.0") << "example-2.0.kst";
    QTest::newRow("matlab-2.0") << "matlab-2.0.kst";
    QTest::newRow("v2.0.9") << "v2.0.9.kst";
    QTest::newRow("current-2.1.0") << "current-2.1.0.kst";
    QTest::newRow("lorentzian-amplitide") << "lorentzian-amplitide.kst";
  }

  void roundTrip() {
    QFETCH(QString, fixture);
    QString plugin;
    if (needsPlugin(fixture, &plugin)) {
      QSKIP(qPrintable(plugin + " plugin not built"));
    }
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QString why;

    const QString original = sessionFile(fixture);
    QVERIFY2(openSession(original, &why), qPrintable(why));
    const QStringList loaded = snapshot();

    const QString first = dir.filePath("first.kst");
    QVERIFY(document()->save(first));
    QCOMPARE(fileVersion(first), ObjectStore::CurrentSessionVersion);
    QVERIFY2(strayText(first).isEmpty(), qPrintable(strayText(first)));
    UpdateManager::self()->doUpdates(true); // a session keeps running after it is saved

    QVERIFY2(openSession(first, &why), qPrintable(why));
    const QStringList reloaded = snapshot();
    if (fileVersion(original) < ObjectStore::encodedSessionVersion("2.0.9")) {
      QVERIFY2(sameLines(withoutScalarShortNames(loaded), withoutScalarShortNames(reloaded), &why),
               qPrintable(why));
    } else {
      QVERIFY2(sameLines(loaded, reloaded, &why), qPrintable(why));
    }

    // from the first save on, nothing changes
    const QString second = dir.filePath("second.kst");
    QVERIFY(document()->save(second));
    QVERIFY2(sameLines(readLines(first), readLines(second), &why, true),
             qPrintable("the second save differs from the first at " + why));
    QVERIFY2(openSession(second, &why), qPrintable(why));
    QVERIFY2(sameLines(reloaded, snapshot(), &why), qPrintable(why));
  }

  // The Debian example (Kst 2.0): a 4 Hz sine and cosine, clean and noisy, with their spectra.
  void example20() {
    QString why;
    QVERIFY2(openSession(sessionFile("example-2.0.kst"), &why), qPrintable(why));
    QCOMPARE(store()->dataSourceList().size(), 2);
    QCOMPARE(count<DataVector>(), 6);
    QCOMPARE(count<PSD>(), 4);
    QCOMPARE(count<Curve>(), 8);
    QCOMPARE(window()->tabWidget()->views().size(), 1);
    QCOMPARE(plotCount(), 4);

    DataVectorPtr sine = dataVector("y.dat", "Column 1");
    DataVectorPtr cosine = dataVector("y.dat", "Column 2");
    QVERIFY(sine && cosine);
    QCOMPARE(sine->length(), 801);
    QCOMPARE(sine->value(0), 0.0);
    QCOMPARE(cosine->value(0), 1.0);
    QCOMPARE(sine->value(1), 3.1410759e-02);

    // 2.0 line widths were pixels: width 1 becomes 0.75 pt
    for (const CurvePtr &c : store()->getObjects<Curve>()) {
      QCOMPARE(c->lineWidth(), 0.75);
    }
  }

  // A Matlab file (Kst 2.0): vectors, scalars and strings from the data source.
  void matlab20() {
    QString plugin;
    if (needsPlugin("matlab", &plugin)) {
      QSKIP(qPrintable(plugin + " plugin not built"));
    }
    QString why;
    QVERIFY2(openSession(sessionFile("matlab-2.0.kst"), &why), qPrintable(why));
    QCOMPARE(store()->dataSourceList().size(), 1);
    QCOMPARE(count<DataVector>(), 4);
    QCOMPARE(count<Curve>(), 3);
    QCOMPARE(plotCount(), 1);
    DataVectorPtr v1 = dataVector("matlab_basic_types.mat", "vector1");
    QVERIFY(v1);
    QVERIFY(v1->length() > 0);
  }

  // Saved by Kst 3.2.0 (2.0.9 format), made to cover what changed for 2.1.0 and object types the
  // other sessions lack: an equation, a filter plugin, a generated vector, a spectrogram, a label,
  // a box, an arrow, a shared axis box, plot markers, a log axis.
  void v209() {
    QString why;
    QVERIFY2(openSession(sessionFile("v2.0.9.kst"), &why), qPrintable(why));
    QCOMPARE(store()->sessionVersion, ObjectStore::encodedSessionVersion("2.0.9"));
    QCOMPARE(count<DataVector>(), 5);
    QCOMPARE(count<Kst::Equation>(), 2);
    QCOMPARE(count<Curve>(), 8);
    QCOMPARE(count<Image>(), 2);
    QCOMPARE(window()->tabWidget()->views().size(), 2);
    QCOMPARE(plotCount(), 6);

    // 2.0.9 widths were pixels: they become points (x 0.75, at least 0.75)
    QList<double> curveWidths;
    for (const CurvePtr &c : store()->getObjects<Curve>()) {
      curveWidths << c->lineWidth();
    }
    // saved 5, 2, 1, 0, 0, 0, 3, 1
    QCOMPARE(sorted(curveWidths), QList<double>({0.75, 0.75, 0.75, 0.75, 0.75, 1.5, 2.25, 3.75}));
    QCOMPARE(viewItems("Box").size(), 1);
    QCOMPARE(viewItems("Box").first()->pen().widthF(), 2.25); // saved 3
    QCOMPARE(viewItems("Arrow").first()->pen().widthF(), 2.25); // saved 3
    QList<double> plotPens, majorGrid, markerWidths;
    for (PlotItem *p : viewItems<PlotItem>("Plot")) {
      plotPens << p->pen().widthF();
      majorGrid << p->xAxis()->axisMajorGridLineWidth() << p->yAxis()->axisMajorGridLineWidth();
      markerWidths << p->xAxis()->axisPlotMarkers().lineWidth();
      // the 3.2.0 dialog saved uninitialised curve marker modes; they load as RisingEdge
      QVERIFY(p->xAxis()->axisPlotMarkers().curveMarkerMode() <= PlotMarkers::BothEdges);
      QVERIFY(p->yAxis()->axisPlotMarkers().curveMarkerMode() <= PlotMarkers::BothEdges);
    }
    QCOMPARE(sorted(plotPens), QList<double>({0.75, 0.75, 0.75, 0.75, 1.5, 1.5})); // 0.75 x4, 2 x2
    QVERIFY(majorGrid.contains(1.5) && majorGrid.contains(3.0)); // saved 2 and 4
    QVERIFY(markerWidths.contains(4.5)); // saved 6

    // References by short name find the object the session meant, though both files have a
    // "Column 2:Max" and a "Column 1:Max".
    DataVectorPtr yColumn2 = dataVector("y.dat", "Column 2");
    DataVectorPtr ynColumn1 = dataVector("yn.dat", "Column 1");
    QVERIFY(yColumn2 && ynColumn1);
    bool found = false;
    for (const EquationPtr &e : store()->getObjects<Kst::Equation>()) {
      if (e->equation().contains(":Max")) {
        QCOMPARE(e->equation(),
                 QString("[%1]+[%2]").arg(yColumn2->Name(), yColumn2->scalars()["max"]->Name()));
        found = true;
      }
    }
    QVERIFY(found);
    const QList<LabelItem *> labels = viewItems<LabelItem>("Label");
    QCOMPARE(labels.size(), 1);
    QCOMPARE(labels.first()->labelText(), QString("[%1] at [%2]")
                                              .arg(ynColumn1->scalars()["max"]->Name(),
                                                   ynColumn1->scalars()["imax"]->Name()));
  }

  // Written by current Kst (tests/data/sessions/README.md): three tabs with curves, error bars,
  // points, a spectrum, a histogram and an image.
  void current() {
    QString why;
    QVERIFY2(openSession(sessionFile("current-2.1.0.kst"), &why), qPrintable(why));
    QCOMPARE(store()->sessionVersion, ObjectStore::CurrentSessionVersion);
    QCOMPARE(store()->dataSourceList().size(), 3);
    QCOMPARE(count<PSD>(), 1);
    QCOMPARE(count<Histogram>(), 1);
    QCOMPARE(count<Image>(), 1);
    QCOMPARE(count<Curve>(), 5);
    QCOMPARE(window()->tabWidget()->views().size(), 3);
    QCOMPARE(window()->tabWidget()->tabText(0), QString("Curves"));
    QCOMPARE(window()->tabWidget()->tabText(2), QString("Image"));

    // current line widths are kept as saved
    for (const CurvePtr &c : store()->getObjects<Curve>()) {
      QVERIFY(c->lineWidth() > 0);
    }
    const ObjectList<DataMatrix> matrices = store()->getObjects<DataMatrix>();
    QCOMPARE(matrices.size(), 1);
    DataMatrixPtr m = matrices.first();
    QCOMPARE(m->xNumSteps(), TestImage::size);
    QCOMPARE(m->yNumSteps(), TestImage::size);
    for (int y = 0; y < TestImage::size; ++y) {
      for (int x = 0; x < TestImage::size; ++x) {
        QCOMPARE(m->value(x, y), TestImage::matrixValue(x, y));
      }
    }
    QVERIFY(dataVector("yn.dat", "Column 2"));
  }

  // Saved by Kst 3.2.90, which misspelt the unweighted Lorentzian fit's amplitude "Amplitide".
  // It loads as "Amplitude", references to it still work, and it saves under the new name.
  void lorentzianAmplitide() {
    QString why;
    QVERIFY2(openSession(sessionFile("lorentzian-amplitide.kst"), &why), qPrintable(why));
    const ObjectList<BasicPlugin> plugins = store()->getObjects<BasicPlugin>();
    QCOMPARE(plugins.size(), 1);
    BasicPluginPtr fit = plugins.first();
    QCOMPARE(fit->parameterNames(), QStringList({"Amplitude", "x_o", "Half Width", "Offset"}));
    QVERIFY(fit->outputScalars().contains("Amplitude"));
    QVERIFY(!fit->outputScalars().contains("Amplitide"));
    for (const ScalarPtr &s : store()->getObjects<Scalar>()) {
      QVERIFY2(!s->Name().contains("Amplitide"), qPrintable(s->Name()));
    }
    ScalarPtr amplitude = fit->outputScalars()["Amplitude"];
    QVERIFY(std::isfinite(amplitude->value()) && amplitude->value() != 0.0);

    const ObjectList<Kst::Equation> equations = store()->getObjects<Kst::Equation>();
    QCOMPARE(equations.size(), 1);
    QCOMPARE(equations.first()->equation(), QString("[%1]*0+x").arg(amplitude->Name()));

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString saved = dir.filePath("saved.kst");
    QVERIFY(document()->save(saved));
    const QString text = readLines(saved).join('\n');
    QVERIFY(text.contains("<outputscalar type=\"Amplitude\" tag=\"Amplitude\"/>"));
    QVERIFY(!text.contains("Amplitide"));
  }
};

int main(int argc, char **argv) {
  QTemporaryDir settings;
  // Kst's settings and the plugins' go to a temporary directory, never the user's own.
  qputenv("XDG_CONFIG_HOME", settings.path().toLocal8Bit());
  QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, settings.path());
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
  Kst::Application application(argc, argv);
  Q_INIT_RESOURCE(icons);
  application.initMainWindow();
  TestSessionRoundTrip test;
  return QTest::qExec(&test, argc, argv);
}

#include "testsessionroundtrip.moc"
