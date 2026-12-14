/***************************************************************************
              namedobject.cpp: adds naming to kst object
                             -------------------
    begin                : May 29, 2008
    copyright            : (C) 2008 C. Barth Netterfield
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
#include "namedobject.h"

#include <QHash>
#include <QMap>
#include <QSet>

#include <QFontMetrics>
#include <QHash>
#include <QMap>
#include <QWidget>
#include <QDebug>

#include <iterator>

namespace Kst {

namespace {

// short name prefix and session file attribute for each short name type
struct ShortNameTypeInfo {
  NamedObject::ShortNameIndex type;
  const char *prefix;
  const char *attribute;
};

const ShortNameTypeInfo shortNameTypes[] = {
  {NamedObject::DATASOURCENUM, "DS", "initialDSNum"}, // before "D"
  {NamedObject::VECTORNUM, "V", "initialVNum"},
  {NamedObject::PLUGINNUM, "U", "initialPNum"},
  {NamedObject::CSDNUM, "G", "initialCSDNum"},
  {NamedObject::CURVENUM, "C", "initialCNum"},
  {NamedObject::EQUATIONNUM, "E", "initialENum"},
  {NamedObject::HISTOGRAMNUM, "H", "initialHNum"},
  {NamedObject::IMAGENUM, "I", "initialINum"},
  {NamedObject::PSDNUM, "S", "initialPSDNum"},
  {NamedObject::SCALARNUM, "X", "initialXNum"},
  {NamedObject::STRINGNUM, "T", "initialTNum"},
  {NamedObject::MATRIXNUM, "M", "initialMNum"},
  {NamedObject::PLOTNUM, "P", "initialPlotNum"},
  {NamedObject::LEGENDNUM, "L", "initialLNum"},
  {NamedObject::VIEWITEMNUM, "D", "initialDNum"},
  {NamedObject::EVENTMONITORNUM, "A", "initialANum"},
};

// The short name index ranges claimed by the session file being loaded.
// Each element of the file that saves short name indexes gets a serial
// number; the objects created while loading are mapped to the serial of the
// element that created them.  (Kept here rather than in NamedObject so its
// layout does not change.)
struct SessionLoad {
  bool active = false;
  int serial = -1;
  int unclaimed = 0; // depth of NamedObject::UnclaimedScope
  // type -> (serial -> first index the element claimed)
  QHash<int, QMap<int, int> > startsBySerial;
  // object -> the serial of the element that created it
  QHash<const NamedObject *, int> serialOf;
  // objects whose short name the file saved explicitly (see claimShortName)
  QSet<const NamedObject *> claimed;
};

SessionLoad sessionLoad;

// the largest short name number used, for each type
int *maxIndex(NamedObject::ShortNameIndex type) {
  switch (type) {
    case NamedObject::VECTORNUM: return &max_vectornum;
    case NamedObject::PLUGINNUM: return &max_pluginnum;
    case NamedObject::CSDNUM: return &max_csdnum;
    case NamedObject::CURVENUM: return &max_curvenum;
    case NamedObject::EQUATIONNUM: return &max_equationnum;
    case NamedObject::HISTOGRAMNUM: return &max_histogramnum;
    case NamedObject::IMAGENUM: return &max_imagenum;
    case NamedObject::PSDNUM: return &max_psdnum;
    case NamedObject::SCALARNUM: return &max_scalarnum;
    case NamedObject::STRINGNUM: return &max_stringnum;
    case NamedObject::MATRIXNUM: return &max_matrixnum;
    case NamedObject::PLOTNUM: return &max_plotnum;
    case NamedObject::LEGENDNUM: return &max_legendnum;
    case NamedObject::VIEWITEMNUM: return &max_viewitemnum;
    case NamedObject::DATASOURCENUM: return &max_datasourcenum;
    case NamedObject::EVENTMONITORNUM: return &max_eventmonitornum;
  }
  return 0;
}

}

NamedObject::NamedObject() : _manualDescriptiveName(QString()), _shortName(QString("FIXME - set _shortName"))
{

  _initial_vectornum = _vectornum; // vectors
  _initial_pluginnum = _pluginnum; // plugins
  _initial_csdnum = _csdnum; // csd
  _initial_curvenum = _curvecnum; // curves
  _initial_equationnum = _equationnum; // equations
  _initial_histogramnum = _histogramnum; // histograms
  _initial_imagenum = _imagenum; // images
  _initial_psdnum = _psdnum; // psd
  _initial_scalarnum = _scalarnum; // scalars
  _initial_stringnum = _stringnum; // text string
  _initial_matrixnum = _matrixnum; // text string
  _initial_plotnum = _plotnum; // plots
  _initial_legendnum = _legendnum; // legend
  _initial_viewitemnum = _viewitemnum; // view image
  _initial_datasourcenum = _datasourcenum; // datasource
  _initial_eventmonitornum = _eventmonitornum; // event monitor

  _sizeCache = new SizeCache;
  _sizeCache->fontSize = 0;
  _sizeCache->nameWidthPixels = 0;
  _sizeCache->name.clear();

  if (sessionLoad.active && sessionLoad.unclaimed == 0 && sessionLoad.serial >= 0) {
    sessionLoad.serialOf.insert(this, sessionLoad.serial);
  }
}

NamedObject::~NamedObject() {
  if (sessionLoad.active) {
    sessionLoad.serialOf.remove(this);
    sessionLoad.claimed.remove(this);
  }
  delete _sizeCache;
}


QString NamedObject::Name() const {
  return descriptiveName()+" ("+shortName()+')';
}

/** limit the length of the string to length.  However, do not shorten
  the name so much that the shortname is truncated. */

QString NamedObject::lengthLimitedName(int length) const {
  QString name = Name();
  if (name.length()<=length) {
    return name;
  }

  length -= shortName().length() + 3;

  if (length <= 5) { // not enough room for "a...z (V2)"
    return '(' + shortName() + ')';
  }

  int dnl = descriptiveName().length();

  int d =  dnl - length + 3;
  int s = (length-3)/2;

  return descriptiveName().replace(s, d, QString("...")) + " (" + shortName()+')';

}

QString NamedObject::sizeLimitedName(const QFont& font, const int& width) const {
  return (CleanedName());

    QFontMetrics fontMetrics=QFontMetrics(font);

    int mw = fontMetrics.maxWidth();
    if ((_sizeCache->fontSize == font.pointSize() ) &&
        (_sizeCache->name == Name()) &&
        (_sizeCache->nameWidthPixels < width - mw)) {
      return (_sizeCache->name);
    }

    _sizeCache->name = Name();
    _sizeCache->nameWidthPixels = fontMetrics.horizontalAdvance(_sizeCache->name);
    _sizeCache->fontSize = font.pointSize();

    if (_sizeCache->nameWidthPixels < width - mw) {
      return _sizeCache->name;
    }

    int combo_chars = width / fontMetrics.averageCharWidth() - 2;
    int nameLength = _sizeCache->name.length();

    QString name = lengthLimitedName(combo_chars);
    while ((combo_chars <= nameLength+1) &&
           (fontMetrics.horizontalAdvance(name) < width - mw)) {
      combo_chars++;
      name = lengthLimitedName(combo_chars);
    }
    while ((combo_chars>0) &&
           (fontMetrics.horizontalAdvance(name) > width  - mw)) {
      combo_chars--;
      name = lengthLimitedName(combo_chars);
    }
    return name;
}

QString NamedObject::sizeLimitedName(const QWidget *widget ) const {
  return (CleanedName());

  return sizeLimitedName(widget->font(),widget->width());
}

QString NamedObject::CleanedName() const {
  QString clean_name = Name();
  clean_name.replace("\\_","_");
  clean_name.replace("\\[","[");
  clean_name.replace("\\]","]");

  return clean_name;
}

QString NamedObject::descriptiveName() const {
  if (_manualDescriptiveName.isEmpty()) {
      return _automaticDescriptiveName();
  } else {
    return _manualDescriptiveName;
  }
}


QString NamedObject::shortName() const {
  return _shortName;
}


void NamedObject::setDescriptiveName(QString new_name) {
  _manualDescriptiveName = new_name;
}

bool NamedObject::descriptiveNameIsManual() const {
  return !(_manualDescriptiveName.isEmpty());
}

// to keep the size of the saved xml files smaller, 'I' 
// should be set to only the types who are effected by the 
// creation of the Object.  (So, the type itself and any slave
// objects which are created)  eg: Vectors: VNUM|XNUM
// It doesn't hurt to add more (the default is all bits set)
// except that it increases the size of the .kst file, and
// slows loading (not much, but if you have hundreds of
// objects....)
void NamedObject::saveNameInfo(QXmlStreamWriter &s, unsigned I) {
  if (descriptiveNameIsManual()) {
    s.writeAttribute("descriptiveNameIsManual", "true");
    s.writeAttribute("descriptiveName", descriptiveName());
  }
  if (I & VECTORNUM)
    s.writeAttribute("initialVNum", QString::number(_initial_vectornum));
  if (I & SCALARNUM)
    s.writeAttribute("initialXNum", QString::number(_initial_scalarnum));
  if (I & PLUGINNUM)
    s.writeAttribute("initialPNum", QString::number(_initial_pluginnum));
  if (I & CSDNUM)
    s.writeAttribute("initialCSDNum", QString::number(_initial_csdnum));
  if (I & CURVENUM)
    s.writeAttribute("initialCNum", QString::number(_initial_curvenum));
  if (I & EQUATIONNUM)
    s.writeAttribute("initialENum", QString::number(_initial_equationnum));
  if (I & HISTOGRAMNUM)
    s.writeAttribute("initialHNum", QString::number(_initial_histogramnum));
  if (I & IMAGENUM)
    s.writeAttribute("initialINum", QString::number(_initial_imagenum));
  if (I & PSDNUM)
    s.writeAttribute("initialPSDNum", QString::number(_initial_psdnum));
  if (I & STRINGNUM)
    s.writeAttribute("initialTNum", QString::number(_initial_stringnum));
  if (I & MATRIXNUM)
    s.writeAttribute("initialMNum", QString::number(_initial_matrixnum));
  if (I & PLOTNUM)
    s.writeAttribute("initialPlotNum", QString::number(_initial_plotnum));
  if (I & LEGENDNUM)
    s.writeAttribute("initialLNum", QString::number(_initial_legendnum));
  if (I & VIEWITEMNUM)
    s.writeAttribute("initialDNum", QString::number(_initial_viewitemnum));
  if (I & DATASOURCENUM)
    s.writeAttribute("initialDSNum", QString::number(_initial_datasourcenum));
  if (I & EVENTMONITORNUM)
    s.writeAttribute("initialANum", QString::number(_initial_eventmonitornum));
}

void NamedObject::processShortNameIndexAttributes(QXmlStreamAttributes &attrs) {
  QStringView R;

  R = attrs.value("initialVNum");
  if (!R.isEmpty()) 
    _vectornum = R.toInt();

  R = attrs.value("initialXNum");
  if (!R.isEmpty()) {
      _scalarnum = R.toInt();
  }

  R = attrs.value("initialPNum");
  if (!R.isEmpty()) 
    _pluginnum = R.toInt();

  R = attrs.value("initialCSDNum");
  if (!R.isEmpty()) 
    _csdnum = R.toInt();

  R = attrs.value("initialCNum");
  if (!R.isEmpty()) 
    _curvecnum = R.toInt();

  R = attrs.value("initialENum");
  if (!R.isEmpty()) 
    _equationnum = R.toInt();

  R = attrs.value("initialHNum");
  if (!R.isEmpty()) 
    _histogramnum = R.toInt();

  R = attrs.value("initialINum");
  if (!R.isEmpty()) 
    _imagenum = R.toInt();

  R = attrs.value("initialPSDNum");
  if (!R.isEmpty()) 
    _psdnum = R.toInt();

  R = attrs.value("initialTNum");
  if (!R.isEmpty()) 
    _stringnum = R.toInt();

  R = attrs.value("initialMNum");
  if (!R.isEmpty()) 
    _matrixnum = R.toInt();

  R = attrs.value("initialPlotNum");
  if (!R.isEmpty())
    _plotnum = R.toInt();

  R = attrs.value("initialLNum");
  if (!R.isEmpty())
    _legendnum = R.toInt();

  R = attrs.value("initialDNum");
  if (!R.isEmpty())
    _viewitemnum = R.toInt();

  R = attrs.value("initialDSNum");
  if (!R.isEmpty())
    _datasourcenum = R.toInt();

  R = attrs.value("initialANum");
  if (!R.isEmpty())
    _eventmonitornum = R.toInt();

  if (sessionLoad.active) {
    ++sessionLoad.serial;
    for (const ShortNameTypeInfo &info : shortNameTypes) {
      R = attrs.value(info.attribute);
      if (!R.isEmpty()) {
        sessionLoad.startsBySerial[info.type].insert(sessionLoad.serial, R.toInt());
      }
    }
  }
}

void NamedObject::beginSessionLoad() {
  sessionLoad = SessionLoad();
  sessionLoad.active = true;
}

void NamedObject::endSessionLoad() {
  sessionLoad = SessionLoad();
}

bool NamedObject::isSessionLoadActive() {
  return sessionLoad.active;
}

NamedObject::UnclaimedScope::UnclaimedScope() {
  ++sessionLoad.unclaimed;
}

NamedObject::UnclaimedScope::~UnclaimedScope() {
  if (sessionLoad.unclaimed > 0) {
    --sessionLoad.unclaimed;
  }
}

NamedObject::ShortNameIndex NamedObject::shortNameType(const QString &shortName) {
  for (const ShortNameTypeInfo &info : shortNameTypes) {
    const QLatin1String prefix(info.prefix);
    if (shortName.startsWith(prefix) && shortName.size() > prefix.size() &&
        shortName.at(prefix.size()).isDigit()) {
      return info.type;
    }
  }
  return ShortNameIndex(0);
}

int NamedObject::shortNameNumber(const QString &shortName) {
  int i = 0;
  while (i < shortName.size() && !shortName.at(i).isDigit()) {
    ++i;
  }
  bool ok = false;
  const int n = shortName.mid(i).toInt(&ok);
  return ok ? n : -1;
}

bool NamedObject::shortNameInLoadedRange(bool *isOwnStart) const {
  const bool claimed = sessionLoad.claimed.contains(this);
  if (isOwnStart) {
    *isOwnStart = claimed;
  }
  if (claimed) {
    return true;
  }
  const int loadSerial = sessionLoad.serialOf.value(this, -1);
  const ShortNameIndex type = shortNameType(_shortName);
  const int n = shortNameNumber(_shortName);
  if (loadSerial < 0 || type == 0 || n < 0 ||
      !sessionLoad.startsBySerial.contains(type)) {
    return true;
  }
  const QMap<int, int> &starts = sessionLoad.startsBySerial[type];

  // the start claimed by the latest element at or before ours
  QMap<int, int>::const_iterator it = starts.upperBound(loadSerial);
  if (it == starts.constBegin()) {
    return true; // no element claimed a start for this type
  }
  --it;
  const int start = it.value();

  // the element's range ends where the next higher start claimed in the file begins
  int end = -1;
  for (int s : starts) {
    if (s > start && (end < 0 || s < end)) {
      end = s;
    }
  }

  if (isOwnStart) {
    *isOwnStart = (n == start);
  }
  return n >= start && (end < 0 || n < end);
}

void NamedObject::renewShortName() {
  _initializeShortName();
  const int n = shortNameNumber(_shortName);
  switch (shortNameType(_shortName)) {
    case VECTORNUM: _initial_vectornum = n; break;
    case PLUGINNUM: _initial_pluginnum = n; break;
    case CSDNUM: _initial_csdnum = n; break;
    case CURVENUM: _initial_curvenum = n; break;
    case EQUATIONNUM: _initial_equationnum = n; break;
    case HISTOGRAMNUM: _initial_histogramnum = n; break;
    case IMAGENUM: _initial_imagenum = n; break;
    case PSDNUM: _initial_psdnum = n; break;
    case SCALARNUM: _initial_scalarnum = n; break;
    case STRINGNUM: _initial_stringnum = n; break;
    case MATRIXNUM: _initial_matrixnum = n; break;
    case PLOTNUM: _initial_plotnum = n; break;
    case LEGENDNUM: _initial_legendnum = n; break;
    case VIEWITEMNUM: _initial_viewitemnum = n; break;
    case DATASOURCENUM: _initial_datasourcenum = n; break;
    case EVENTMONITORNUM: _initial_eventmonitornum = n; break;
  }
  sessionLoad.serialOf.remove(this);
  sessionLoad.claimed.remove(this);
  _sizeCache->name.clear();
}

void NamedObject::claimShortName(const QString &shortName) {
  const ShortNameIndex type = shortNameType(shortName);
  const int n = shortNameNumber(shortName);
  if (type == 0 || n < 1 || type != shortNameType(_shortName)) {
    return;
  }
  _shortName = shortName;
  int *max = maxIndex(type);
  if (max && n > *max) {
    *max = n;
  }
  if (sessionLoad.active) {
    sessionLoad.claimed.insert(this);
  }
  _sizeCache->name.clear();
}


// Reset all name indexes.  Should only be used by ObjectStore when clearing the store entirely.
void NamedObject::resetNameIndex() {
  _vectornum = 1; // vectors
  _pluginnum = 1; // plugins
  _csdnum = 1; // csd
  _curvecnum = 1; // curves
  _equationnum = 1; // equations
  _histogramnum = 1; // histograms
  _imagenum = 1; // images
  _psdnum = 1; // psd
  _scalarnum = 1; // scalars
  _stringnum = 1; // text string
  _matrixnum = 1; // matrix
  _plotnum = 1; // plots
  _legendnum = 1; // legends
  _viewitemnum = 1; // other view objects
  _datasourcenum = 1; // datasource
  _eventmonitornum = 1; // event monitor

  max_vectornum = 0; // vectors
  max_pluginnum = 0; // plugins
  max_csdnum = 0; // csd
  max_curvenum = 0; // curves
  max_equationnum = 0; // equations
  max_histogramnum = 0; // histograms
  max_imagenum = 0; // images
  max_psdnum = 0; // psd
  max_scalarnum = 0; // scalars
  max_stringnum = 0; // text string
  max_matrixnum = 0; // matrix
  max_plotnum = 0;
  max_legendnum = 0;
  max_viewitemnum = 0;
  max_datasourcenum = 0;
  max_eventmonitornum = 0;
}

// for sorting a list in order of creation (ie, short name number)
bool shortNameLessThan(NamedObject *o1, NamedObject *o2) {
  QString n1 = o1->shortName();
  QString n2 = o2->shortName();

  n1.remove(0,1);
  n2.remove(0,1);
  return (n1.toInt() < n2.toInt());
}

void resetNameIndexes() {
   _vectornum = 1; // vectors
   _pluginnum = 1; // plugins
   _csdnum = 1; // csd
   _curvecnum = 1; // curves
   _equationnum = 1; // equations
   _histogramnum = 1; // histograms
   _imagenum = 1; // images
   _psdnum = 1; // psd
   _scalarnum = 1; // scalars
   _stringnum = 1; // text string
   _matrixnum = 1; // matrix
   _plotnum = 1; // plots
   _legendnum = 1; // legend
   _viewitemnum = 1; // view item
   _datasourcenum = 1; // datasource
   _eventmonitornum = 1; // event monitor

   max_vectornum = 0; // vectors
   max_pluginnum = 0; // plugins
   max_csdnum = 0; // csd
   max_curvenum = 0; // curves
   max_equationnum = 0; // equations
   max_histogramnum = 0; // histograms
   max_imagenum = 0; // images
   max_psdnum = 0; // psd
   max_scalarnum = 0; // scalars
   max_stringnum = 0; // text string
   max_matrixnum = 0; // matrix
   max_plotnum = 0; // plots
   max_legendnum = 0; // legends
   max_viewitemnum = 0; // view item
   max_datasourcenum = 0; // datasource
   max_eventmonitornum = 0; // event monitor

}

// every name index, for NameIndexSnapshot
static int *const allNameIndexes[] = {
    &_vectornum,
    &_pluginnum,
    &_csdnum,
    &_curvecnum,
    &_equationnum,
    &_histogramnum,
    &_imagenum,
    &_psdnum,
    &_scalarnum,
    &_stringnum,
    &_matrixnum,
    &_plotnum,
    &_legendnum,
    &_viewitemnum,
    &_datasourcenum,
    &_eventmonitornum,
    &max_vectornum,
    &max_pluginnum,
    &max_csdnum,
    &max_curvenum,
    &max_equationnum,
    &max_histogramnum,
    &max_imagenum,
    &max_psdnum,
    &max_scalarnum,
    &max_stringnum,
    &max_matrixnum,
    &max_plotnum,
    &max_legendnum,
    &max_viewitemnum,
    &max_datasourcenum,
    &max_eventmonitornum
};

NameIndexSnapshot::NameIndexSnapshot() {
  static_assert(std::size(allNameIndexes) == sizeof(_saved) / sizeof(_saved[0]), "one slot per name index");
  for (size_t i = 0; i < std::size(allNameIndexes); ++i) {
    _saved[i] = *allNameIndexes[i];
  }
}

NameIndexSnapshot::~NameIndexSnapshot() {
  for (size_t i = 0; i < std::size(allNameIndexes); ++i) {
    *allNameIndexes[i] = _saved[i];
  }
}

void advanceNameIndexesPastMax() {
  _vectornum = qMax(_vectornum, max_vectornum + 1);
  _pluginnum = qMax(_pluginnum, max_pluginnum + 1);
  _csdnum = qMax(_csdnum, max_csdnum + 1);
  _curvecnum = qMax(_curvecnum, max_curvenum + 1);
  _equationnum = qMax(_equationnum, max_equationnum + 1);
  _histogramnum = qMax(_histogramnum, max_histogramnum + 1);
  _imagenum = qMax(_imagenum, max_imagenum + 1);
  _psdnum = qMax(_psdnum, max_psdnum + 1);
  _scalarnum = qMax(_scalarnum, max_scalarnum + 1);
  _stringnum = qMax(_stringnum, max_stringnum + 1);
  _matrixnum = qMax(_matrixnum, max_matrixnum + 1);
  _plotnum = qMax(_plotnum, max_plotnum + 1);
  _legendnum = qMax(_legendnum, max_legendnum + 1);
  _viewitemnum = qMax(_viewitemnum, max_viewitemnum + 1);
  _datasourcenum = qMax(_datasourcenum, max_datasourcenum + 1);
  _eventmonitornum = qMax(_eventmonitornum, max_eventmonitornum + 1);
}

//void NamedObject::_initializeShortName() {
//}

// QString NamedObject::descriptionTip() const {
//   return Name();
// }

}
