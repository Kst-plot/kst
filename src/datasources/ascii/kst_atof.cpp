/***************************************************************************
 *                                                                         *
 *   Copyright : (C) 2010 The University of Toronto                        *
 *   email     : netterfield@astro.utoronto.ca                             *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

// patched BSD V7 code
// http://www.bsdlover.cn/study/UnixTree/V7/usr/src/libc/gen/atof.c.html

#include "kst_atof.h"
#include "math_kst.h"

#include <math.h>
#include <ctype.h>
#include <locale.h>

#include <QLocale>
#include <QTime>
#include <QDateTime>
#include <QDebug>
#include <QTimeZone>

#define LOGHUGE 39


//-------------------------------------------------------------------------------------------
bool LexicalCast::specialValue(const char* signedp, int sign, double* v)
{
  const unsigned char* p = (const unsigned char*)signedp;
  // compared one character at a time, so a terminator ends the comparison
  const unsigned char c0 = *p | 0x20; // lower case for letters
  if (c0 == 'n' && (p[1] | 0x20) == 'a' && (p[2] | 0x20) == 'n') {
    *v = NAN; // not _previousValue: in PreviousValue mode, later empty fields repeat a number
    return true;
  }
  if (c0 == 'i' && (p[1] | 0x20) == 'n' && (p[2] | 0x20) == 'f') {
    *v = sign < 0 ? -INFINITY : INFINITY;
    _previousValue = *v;
    return true;
  }
  return false;
}

//-------------------------------------------------------------------------------------------
#ifdef KST_USE_KST_ATOF
double LexicalCast::fromDouble(const char* signedp) const
{
  unsigned char* p = (unsigned char*)signedp;
  unsigned char c;
  double fl, flexp, exp5;
  double big = 72057594037927936.;  /*2^56*/
  int nd;
  int eexp, exp, neg, negexp, bexp;

  neg = 1;
  while((c = *p++) == ' ')
    ;
  if (c == '-')
    neg = -1;
  else if (c=='+')
    ;
  else
    --p;

  if (_nanMode != NullValue && c != '-' && c != '+' && c != _separator && !isDigit(c)) {
    double special;
    if (specialValue((const char*)p, neg, &special)) {
      return special;
    }
    return nanValue();
  }


  exp = 0;
  fl = 0;
  nd = 0;
  while ((c = *p++), isDigit(c)) {
    if (fl<big)
      fl = 10*fl + (c-'0');
    else
      exp++;
    nd++;
  }

  if (c == _separator) {
    while ((c = *p++), isDigit(c)) {
      if (fl<big) {
        fl = 10*fl + (c-'0');
        exp--;
      }
    nd++;
    }
  }

  if (nd == 0) [[unlikely]] {
    // no digits: an explicit "nan" or "inf"? (c, the first character that is not a digit, was
    // read at p - 1). Kept off the path of ordinary numbers: see specialValue().
    double special;
    if (specialValue((const char*)p - 1, neg, &special)) {
      return special;
    }
    return nanValue(); // unparsable ("-", ".", "-abc"): the empty value, not -0
  }

  negexp = 1;
  eexp = 0;
  if ((c == 'E') || (c == 'e')) {
    if ((c= *p++) == '+')
      ;
    else if (c=='-')
      negexp = -1;
    else
      --p;

    while ((c = *p++), isDigit(c)) {
      eexp = 10*eexp+(c-'0');
    }
    if (negexp<0)
      eexp = -eexp;
    exp = exp + eexp;
  }

  negexp = 1;
  if (exp<0) {
    negexp = -1;
    exp = -exp;
  }


  if((nd+exp*negexp) < -LOGHUGE){
    fl = 0;
    exp = 0;
  }
  flexp = 1;
  exp5 = 5;
  bexp = exp;
  for (;;) {
    if (exp&01)
      flexp *= exp5;
    exp >>= 1;
    if (exp==0)
      break;
    exp5 *= exp5;
  }
  if (negexp<0)
    fl /= flexp;
  else
    fl *= flexp;
  fl = ldexp(fl, negexp*bexp);
  if (neg<0)
    fl = -fl;
  _previousValue = fl;
  return(fl);
}
#endif


//-------------------------------------------------------------------------------------------
LexicalCast::AutoReset::AutoReset(bool useDot, NaNMode mode)
{
  instance().setUseDotAsDecimalSeparator(useDot);
  instance()._nanMode = mode;
}

//-------------------------------------------------------------------------------------------
LexicalCast::AutoReset::~AutoReset()
{
  instance().resetLocal();
  instance()._isFormattedTime = false;
  instance()._timeFormat.clear();
  instance()._timeFormatLength = 0;
  instance()._nanMode = NullValue;
}

//-------------------------------------------------------------------------------------------
LexicalCast& LexicalCast::instance()
{
  static LexicalCast lexcInstance;
  return lexcInstance;
}

//-------------------------------------------------------------------------------------------
LexicalCast::LexicalCast() :
  _nanMode(NullValue),
  _timeFormatLength(0),
  _isFormattedTime(false),
  _timeWithDate(false)
{
}

KST_THREAD_LOCAL double LexicalCast::_previousValue = 0;

//-------------------------------------------------------------------------------------------
LexicalCast::~LexicalCast() 
{
  resetLocal();
}

//-------------------------------------------------------------------------------------------
void LexicalCast::resetLocal() 
{
  if (!_originalLocal.isEmpty()) {
    setlocale(LC_NUMERIC, _originalLocal.constData());
    _originalLocal.clear();
  }
}

//-------------------------------------------------------------------------------------------
void LexicalCast::setUseDotAsDecimalSeparator(bool useDot)
{
  useDot ? _separator = '.' : _separator = ',';

  if (_separator != localSeparator()) {
    _originalLocal = QByteArray((const char*) setlocale(LC_NUMERIC, 0));
    if (useDot) {
      setlocale(LC_NUMERIC, "C");
    } else {
      setlocale(LC_NUMERIC, "de");
    }
  } else {
    resetLocal();
  }
}

//-------------------------------------------------------------------------------------------
char LexicalCast::localSeparator() const
{
  return *setlocale(LC_NUMERIC, 0);
}

//-------------------------------------------------------------------------------------------
void LexicalCast::setTimeFormat(const QString& format)
{
  _timeFormat = format.trimmed(); // remove space at start/end
  _isFormattedTime = !format.isEmpty();
  _timeWithDate = format.contains("d") || format.contains("M") || format.contains("y");
  _timeFormatLength = _timeFormat.size();
} 

//-------------------------------------------------------------------------------------------
double LexicalCast::fromTime(const char* p) const
{
  if (!_isFormattedTime) // without a format any text "parsed" as 00:00:00, i.e. 0, whatever the NaN mode
    return nanValue();

  for (int i = 0; i < _timeFormatLength; i++) {
    if (*(p + i) == '\0')
      return nanValue();
  }

  const QString time = QString::fromLatin1(p, _timeFormatLength);
  double sec = nanValue();
  if (_timeWithDate) {
    QDateTime t = QDateTime::fromString(time, _timeFormat);
    if (!t.isValid()) {
      return nanValue();
    }
#if QT_VERSION >= QT_VERSION_CHECK(6,5,0)
    t.setTimeZone(QTimeZone::UTC);            
#else
    t.setTimeSpec(Qt::UTC);
#endif


    sec = t.toMSecsSinceEpoch() / 1000.0;
  } else {
    const QTime t = QTime::fromString(time, _timeFormat);
    if (t.isValid())
      sec = QTime(0, 0, 0).msecsTo(t) / 1000.0;
  }
  _previousValue = sec;
  return sec;
}



// vim: ts=2 sw=2 et
