/***************************************************************************
 *                                                                         *
 *   Copyright : (C) 2012 Peter Kümmel                                     *
 *   email     : syntheticpp@gmx.net                                       *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#include "kst_atof.h"
#include "math_kst.h"

#include <QtTest>
#include <QTime>
#include <QTimeZone>

#include <cmath>
#include <limits>


class kst_atofTest: public QObject
{
    Q_OBJECT
    
public:
    
    kst_atofTest()
    {
    }
   
    void setFormat(const QString& fmt)
    {
      LexicalCast::instance().setUseDotAsDecimalSeparator(true);
      LexicalCast::instance().setTimeFormat(fmt);
    }


    double msecsTo(const QString& time, const QString& fmt)
    {
      const QTime t = QTime::fromString(time, fmt);
      return QTime(0, 0, 0).msecsTo(t) / 1000.0;
    }


    double msecsToDate(const QString& time, const QString& fmt)
    {
      QDateTime t = QDateTime::fromString(time, fmt);
      if (t.isValid()) {
        t.setTimeZone(QTimeZone::utc());
        return t.toMSecsSinceEpoch() / 1000.0;
      }
      return 0;
    }


private slots:

  void time()
  {
      // unparsable times give the "empty value" (added in 2013; the test predates it): use NaN
      LexicalCast::AutoReset reset(true, LexicalCast::NaNValue);
      double ref = msecsTo("12:00:00", "hh:mm:ss");
      
      setFormat("hh:mm:ss");
      QVERIFY(LexicalCast::instance().toDouble("12:00:00") == ref);

      QVERIFY(LexicalCast::instance().toDouble("12:00:00 ") == ref);
      QVERIFY(KST_ISNAN(LexicalCast::instance().toDouble("  12:00:00")));

      QVERIFY(LexicalCast::instance().toDouble("12:00:00xxx") == ref);

      QVERIFY(KST_ISNAN(LexicalCast::instance().toDouble("12:00:0")));
      QVERIFY(KST_ISNAN(LexicalCast::instance().toDouble(" 12:00:00")));
      QVERIFY(KST_ISNAN(LexicalCast::instance().toDouble(" 12:00:00.200")));

      setFormat("hh:mm:ss.zzz");
      QVERIFY(LexicalCast::instance().toDouble("12:00:00.123") == ref + 0.123);
      QVERIFY(LexicalCast::instance().toDouble("12:00:00.123 ") == ref + 0.123);

      setFormat("hh  :  mm  :  ss");
      QVERIFY(LexicalCast::instance().toDouble("12  :  00  :  00") == ref);
      QVERIFY(LexicalCast::instance().toDouble("12  :  00  :  00  ") == ref);
  }


  void dateAndTime()
  {
      LexicalCast::AutoReset reset(true, LexicalCast::NaNValue);
      double ref = msecsToDate("11.11.2011 12:00:00", "dd.MM.yyyy hh:mm:ss");
      
      setFormat("dd.MM.yyyy hh:mm:ss");
      QVERIFY(LexicalCast::instance().toDouble("11.11.2011 12:00:00") == ref);
      QVERIFY(LexicalCast::instance().toDouble("11.11.2011 12:00:00  ") == ref);
      QVERIFY(KST_ISNAN(LexicalCast::instance().toDouble("11.11.2011 12:00:0")));
      QVERIFY(KST_ISNAN(LexicalCast::instance().toDouble("11.11.2011  12:00:00")));

      setFormat("dd.MM.yyyy  hh:mm:ss");
      QVERIFY(LexicalCast::instance().toDouble("11.11.2011  12:00:00") == ref);
      setFormat("dd.MM.yyyy  XYZ   hh:mm:ss");
      QVERIFY(LexicalCast::instance().toDouble("11.11.2011  XYZ   12:00:00") == ref);
  }



  // Explicit nan/inf, any case, signed or not, keep their meaning whatever the NaN mode, which
  // applies to empty and unparsable fields only.
  void specialValues_data()
  {
      QTest::addColumn<int>("mode");
      QTest::newRow("empty is zero") << int(LexicalCast::NullValue);
      QTest::newRow("empty is NaN") << int(LexicalCast::NaNValue);
  }

  void specialValues()
  {
      QFETCH(int, mode);
      LexicalCast::AutoReset reset(true, LexicalCast::NaNMode(mode));
      const LexicalCast& lexc = LexicalCast::instance();
      const double inf = std::numeric_limits<double>::infinity();

      for (const char* s : {"nan", "NaN", "NAN", "-nan", "+nan", "nan ", "nan\t1"}) {
        QVERIFY2(std::isnan(lexc.toDouble(s)), s);
      }
      for (const char* s : {"inf", "Inf", "+inf", "infinity", "INFINITY", "1e400", "inf "}) {
        QVERIFY2(lexc.toDouble(s) == inf, s);
      }
      for (const char* s : {"-inf", "-Infinity", "-1e400"}) {
        QVERIFY2(lexc.toDouble(s) == -inf, s);
      }
      QCOMPARE(lexc.toDouble("2.5"), 2.5);
      QCOMPARE(lexc.toDouble("-0.125e1"), -1.25);

      // unparsable: the empty value
      for (const char* s : {"abc", "-", "+", ".", "-.", "-abc", "na", "in", ""}) {
        const double v = lexc.toDouble(s);
        if (mode == LexicalCast::NaNValue) {
          QVERIFY2(std::isnan(v), s);
        } else {
          QVERIFY2(v == 0.0 && !std::signbit(v), s); // 0, not -0
        }
      }
      // ... and so is text read as a time when there is no time format
      if (mode == LexicalCast::NaNValue) {
        QVERIFY(std::isnan(lexc.fromTime("abc")));
      } else {
        QCOMPARE(lexc.fromTime("abc"), 0.0);
      }
  }

  // "Previous" repeats the last number or explicit infinity, never an explicit NaN.
  void previousValue()
  {
      LexicalCast::AutoReset reset(true, LexicalCast::PreviousValue);
      const LexicalCast& lexc = LexicalCast::instance();
      const double inf = std::numeric_limits<double>::infinity();

      QCOMPARE(lexc.toDouble("5"), 5.0);
      QVERIFY(std::isnan(lexc.toDouble("nan")));
      QCOMPARE(lexc.toDouble("abc"), 5.0);
      QCOMPARE(lexc.toDouble("-"), 5.0);
      QCOMPARE(lexc.fromTime("abc"), 5.0); // no time format
      QVERIFY(lexc.toDouble("-inf") == -inf);
      QVERIFY(lexc.toDouble("abc") == -inf);
  }

  // AutoReset leaves no time format behind for the next reader.
  void autoResetClearsTimeFormat()
  {
      {
        LexicalCast::AutoReset reset(true, LexicalCast::NaNValue);
        setFormat("hh:mm:ss");
      }
      QCOMPARE(LexicalCast::instance().toDouble("12"), 12.0);
  }
};



QTEST_MAIN(kst_atofTest)



#include "testasciiatof.moc"
