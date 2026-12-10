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

// Data-object plugins as IPC types (devel-docs/ipc_protocol.md, section 8.2).
// One type per plugin kst has loaded, built from the plugin's own lists of
// inputs and outputs.  The names scripts see come from a table here, keyed
// by the plugin's C++ class (its displayed name may be translated); a
// plugin missing from the table still gets a type, with names derived
// mechanically from kst's.

#include "ipcregistry.h"
#include "ipcprotocol.h"

#include "basicplugin.h"
#include "dataobjectplugin.h"
#include "debug.h"
#include "namedobject.h"
#include "objectstore.h"
#include "scalar.h"
#include "string_kst.h"
#include "vector.h"

#include <QBuffer>
#include <QRegularExpression>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

#include <algorithm>
#include <iterator>
#include <cmath>

namespace Kst {
namespace Ipc {

namespace {

using K = TypeDesc;

// Marks the scalars and strings kst made for a value given instead of a
// handle, so that giving another value changes them instead of making more.
const char *const LiteralMark = "kstIpcLiteral";

/***************************************************************************/
/* The name table                                                          */
/***************************************************************************/

struct Setting {
  const char *key;    // kst's key, for setProperty() and saveProperties()
  const char *name;
  K::Kind kind;       // Bool, Int or Float
  double def;
  const char *doc;
};

struct Entry {
  const char *cls;    // the plugin's C++ class
  const char *type;
  // "kst name=ipc name[@default][|doc]" for inputs and outputs, ';'-separated.
  const char *io;
  QList<Setting> settings;
};

// Shared by the fits.
#define FIT_IO "X Vector=x;Y Vector=y;Fit=fit;Residuals=residuals;Parameters Vector=parameters;" \
               "Covariance=covariance;chi^2/nu=reduced_chi2;Lo Vector=lo;Hi Vector=hi;" \
               "Weights Vector=weights"

const QList<Entry> &table() {
  static const QList<Entry> entries{
    // fits
    {"FitLinearUnweightedPlugin", "linear_fit", FIT_IO ";Covariance=covariance|Output: the covariance of the intercept and gradient, as (c00, c01, c11).", {}},
    {"FitLinearWeightedPlugin", "linear_weighted_fit", FIT_IO ";Covariance=covariance|Output: the covariance of the intercept and gradient, as (c00, c01, c11).", {}},
    {"FitGradientUnweightedPlugin", "gradient_fit", FIT_IO ";Covariance=covariance|Output: the variance of the gradient, in the first element.", {}},
    {"FitGradientWeightedPlugin", "gradient_weighted_fit", FIT_IO ";Covariance=covariance|Output: the variance of the gradient, in the first element.", {}},
    {"FitPolynomialUnweightedPlugin", "polynomial_fit", FIT_IO ";Order Scalar=order@2|Order of the polynomial.", {}},
    {"FitPolynomialWeightedPlugin", "polynomial_weighted_fit", FIT_IO ";Order Scalar=order@2|Order of the polynomial.", {}},
    {"FitExponentialUnweightedPlugin", "exponential_fit", FIT_IO, {}},
    {"FitExponentialWeightedPlugin", "exponential_weighted_fit", FIT_IO, {}},
    {"FitGaussianUnweightedPlugin", "gaussian_fit",
     FIT_IO ";Offset=offset@0|The offset used when force_offset is set.",
     {{"ForceOffset", "force_offset", K::Bool, 0, "Fix the offset at offset instead of fitting it."}}},
    {"FitGaussianWeightedPlugin", "gaussian_weighted_fit",
     FIT_IO ";Offset=offset@0|The offset used when force_offset is set.",
     {{"ForceOffset", "force_offset", K::Bool, 0, "Fix the offset at offset instead of fitting it."}}},
    {"FitLorentzianUnweightedPlugin", "lorentzian_fit", FIT_IO, {}},
    {"FitLorentzianWeightedPlugin", "lorentzian_weighted_fit", FIT_IO, {}},
    {"FitSinusoidUnweightedPlugin", "sinusoid_fit",
     FIT_IO ";Period Scalar=period@1|Period of the fundamental, in units of x.;"
            "Harmonics Scalar=harmonics@0|Number of harmonics fitted besides the fundamental.", {}},
    {"FitSinusoidWeightedPlugin", "sinusoid_weighted_fit",
     FIT_IO ";Period Scalar=period@1|Period of the fundamental, in units of x.;"
            "Harmonics Scalar=harmonics@0|Number of harmonics fitted besides the fundamental.", {}},
    {"FitKneeFrequencyPlugin", "knee_frequency_fit",
     FIT_IO ";Max 1/f^a Freq Scalar=max_red_noise_frequency|Highest frequency of the 1/f^a part.;"
            "Min. White Noise Freq Scalar=min_white_noise_frequency|Lowest frequency of the white-noise part.;"
            "White Noise C Scalar=white_noise_c|Initial guess of the white-noise level.", {}},

    // filters
    {"ButterworthLowPassPlugin", "low_pass_filter",
     "Y Vector=vector;Y=output;Order Scalar=order@4|Order of the Butterworth filter.;"
     "Cutoff / Spacing Scalar=cutoff@0.1|Cutoff frequency as a fraction of the sample rate.", {}},
    {"ButterworthHighPassPlugin", "high_pass_filter",
     "Y Vector=vector;Y=output;Order Scalar=order@4|Order of the Butterworth filter.;"
     "Cutoff / Spacing Scalar=cutoff@0.02|Cutoff frequency as a fraction of the sample rate.", {}},
    {"ButterworthBandPassPlugin", "band_pass_filter",
     "Y Vector=vector;Y=output;Order Scalar=order@4|Order of the Butterworth filter.;"
     "Central Frequency / Sample Rate Scalar=central_frequency@0.052|Central frequency as a fraction of the sample rate.;"
     "Band width Scalar=bandwidth@0.096|Width of the band as a fraction of the sample rate.", {}},
    {"ButterworthBandStopPlugin", "band_stop_filter",
     "Y Vector=vector;Y=output;Order Scalar=order@4|Order of the Butterworth filter.;"
     "Central Frequency / Sample Rate Scalar=central_frequency@0.2|Central frequency as a fraction of the sample rate.;"
     "Band width Scalar=bandwidth@0.02|Width of the band as a fraction of the sample rate.", {}},
    {"BoxcarPlugin", "boxcar_low_pass_filter",
     "Y Vector=vector;Y=output;Samples Scalar=samples|Width of the boxcar, in samples.",
     {{"Stages", "stages", K::Int, 1, "Number of boxcar stages applied one after the other."},
      {"SampleRate", "sample_rate", K::Float, 1, "Sample rate; used only to show the cutoff frequency in the dialog."}}},
    {"BoxcarHPPlugin", "boxcar_high_pass_filter",
     "Y Vector=vector;Y=output;Samples Scalar=samples|Width of the boxcar, in samples.",
     {{"Stages", "stages", K::Int, 1, "Number of boxcar stages applied one after the other."},
      {"SampleRate", "sample_rate", K::Float, 1, "Sample rate; used only to show the cutoff frequency in the dialog."}}},
    {"MovingAveragePlugin", "moving_average",
     "Y Vector=vector;Y=output;Samples Scalar=samples|Number of samples averaged.",
     {{"Weighted", "weighted", K::Bool, 0, "Weight the samples triangularly instead of equally."}}},
    {"MovingMedianPlugin", "moving_median",
     "Y Vector=vector;Y=output;Samples Scalar=samples|Number of samples of which the median is taken.", {}},
    {"CumulativeAveragePlugin", "cumulative_average", "Vector In=vector;Avg(Y)=output", {}},
    {"CumulativeSumPlugin", "cumulative_sum",
     "Vector In=vector;sum(Y)dX=output;Scale Scalar=scale|dX: each sample is multiplied by it.", {}},
    {"DifferentiationPlugin", "differentiation",
     "Vector In=vector;dY/dX=output;Scale Scalar=scale@1|dX: the step between samples.", {}},
    {"ExponentialPlugin", "exponential_filter",
     "Vector In=vector;Avg(Y)=output;Alpha exponent=alpha|Smoothing factor, 0 to 1.", {}},
    {"FilterDespikePlugin", "despike_filter",
     "Y Vector=vector;Y=output;NSigma Scalar=n_sigma@5|Samples further than this many sigma from their neighbours are spikes.;"
     "Spacing Scalar=spacing@1|Distance, in samples, to the neighbours compared with.", {}},
    {"FilterFlagPlugin", "flag_filter",
     "Y Vector=vector;Y=output;Flag Vector=flag|The flags: the output is NaN where a flag is set.",
     {{"Mask", "mask", K::Int, 0xffff, "Bits of the flag that count."},
      {"ValidIsZero", "valid_is_zero", K::Bool, 1, "A sample is valid where the masked flag is 0 (otherwise where it is not 0)."}}},
    {"FilterUnwindPlugin", "unwind_filter",
     "Y Vector=vector;Y=output;Minimum Scalar=minimum@0|Lower end of the wrapped range.;"
     "Maximum Scalar=maximum@360|Upper end of the wrapped range.;"
     "Step Scalar=step@50|A jump larger than this percentage of the range is a wrap.", {}},
    {"FilterWindowPlugin", "window_filter",
     "Y Vector=vector;Y=output;Minimum Scalar=minimum@0|Samples below it become NaN.;"
     "Maximum Scalar=maximum@1|Samples above it become NaN.", {}},
    {"ShiftPlugin", "shift", "Vector In=vector;Shifted Vector=output;dX=dx@0|Shift, in samples.", {}},

    // other plugins
    {"CrossSpectrumPlugin", "cross_spectrum",
     "Vector In One=vector_one;Vector In Two=vector_two;"
     "Scalar In FFT=fft_length_exponent@10|The FFT length is 2 to this power.;"
     "Scalar In Sample Rate=sample_rate@100|Sample rate of the vectors.;"
     "Frequency=frequency;Real=real|Output: real part of the cross spectrum.;"
     "Imaginary=imaginary|Output: imaginary part of the cross spectrum.", {}},
    {"AutoCorrelationPlugin", "auto_correlation",
     "Vector In=vector;Step Value=lag|Output: the lag of each sample of correlation.;Auto-Correlated=correlation", {}},
    {"CrossCorrelationPlugin", "cross_correlation",
     "Vector One In=vector_one;Vector Two In=vector_two;Offset=lag|Output: the lag of each sample of correlation.;C=correlation", {}},
    {"ConvolvePlugin", "convolve", "Vector One In=vector_one;Vector Two In=vector_two;Vector Out=output", {}},
    {"DeconvolvePlugin", "deconvolve", "Vector One In=vector_one;Vector Two In=vector_two;Vector Out=output", {}},
    {"PeriodogramPlugin", "periodogram",
     "Vector In Time=time;Vector In Data=data;Oversampling factor=oversampling|Oversampling factor of the frequencies.;"
     "Average Nyquist outputVectorFrequency factor=nyquist_factor|Highest frequency, as a multiple of the average Nyquist frequency.;"
     "Frequency=frequency;Periodogram=periodogram", {}},
    {"EffectiveBandwidthPlugin", "effective_bandwidth",
     "Vector In X=x|Frequencies of the spectrum.;Vector In Y=y|The spectrum.;"
     "Min. White Noise Freq.=min_white_noise_frequency|Lowest frequency of the white-noise part.;"
     "Sampling Frequency (Hz)=sample_rate|Sample rate of the data, in Hz.;K=k|Gain of the instrument.;"
     "White Noise Limit=white_noise_limit;White Noise Sigma=white_noise_sigma;Effective Bandwidth=effective_bandwidth", {}},
    {"StatisticsPlugin", "statistics",
     "Vector In=vector;Mean=mean;Minimum=minimum;Maximum=maximum;Variance=variance;"
     "Standard deviation=standard_deviation;Median=median;Absolute deviation=absolute_deviation;"
     "Skewness=skewness;Kurtosis=kurtosis", {}},
    {"LineFitPlugin", "line_fit",
     "Vector In X=x;Vector In Y=y;X Interpolated=x_interpolated;Y Interpolated=y_interpolated;"
     "a=a|Output: the intercept.;b=b|Output: the slope.;chi^2=chi2", {}},
    {"LinearPlugin", "interpolation_linear",
     "Vector X In=x;Vector Y In=y;Vector X' In=x_new|The x values to interpolate at.;Y Interpolated=y_interpolated", {}},
    {"PolynomialPlugin", "interpolation_polynomial",
     "Vector X In=x;Vector Y In=y;Vector X' In=x_new|The x values to interpolate at.;Y Interpolated=y_interpolated", {}},
    {"AkimaPlugin", "interpolation_akima",
     "Vector X In=x;Vector Y In=y;Vector X' In=x_new|The x values to interpolate at.;Y Interpolated=y_interpolated", {}},
    {"AkimaPeriodicPlugin", "interpolation_akima_periodic",
     "Vector X In=x;Vector Y In=y;Vector X' In=x_new|The x values to interpolate at.;Y Interpolated=y_interpolated", {}},
    {"CubicSplinePlugin", "interpolation_cubic_spline",
     "Vector X In=x;Vector Y In=y;Vector X' In=x_new|The x values to interpolate at.;Y Interpolated=y_interpolated", {}},
    {"CubicSplinePeriodicPlugin", "interpolation_cubic_spline_periodic",
     "Vector X In=x;Vector Y In=y;Vector X' In=x_new|The x values to interpolate at.;Y Interpolated=y_interpolated", {}},
    {"BinPlugin", "bin", "Vector In=vector;Scalar In=bin_size@10|Number of samples averaged into each bin.;Bins=bins", {}},
    {"SyncBinPlugin", "sync_bin",
     "Vector In X=x;Vector In Y=y;Number of Bins=num_bins;X Min=x_min;X Max=x_max;"
     "X out=x_out|Output: the bin centres.;Y out=y_out|Output: the mean of y in each bin.;"
     "Y error=y_error|Output: the error of y_out.;N=count|Output: the number of samples in each bin.", {}},
    {"ChopPlugin", "chop",
     "Vector In=vector;Odd Vector=odd;Even Vector=even;Difference Vector=difference;Index Vector=index", {}},
    {"PhasePlugin", "phase",
     "Vector In Time=time;Vector In Data=data;Period=period|Period to fold with, in units of time.;"
     "Zero Phase=zero_phase|Time at which the phase is 0.;Phase=phase;Data Out=data_out|Output: data, ordered by phase.", {}},
    {"ActivityLevelPlugin", "activity_level",
     "Vector In=vector;Sampling=sampling@0.025|Sampling time, in seconds.;Window Width=window_width@3|Window width, in seconds.;"
     "Threshold=threshold@0.2|Noise threshold.;Activity=activity;Nb Reversals=reversals;"
     "Sliding Standard Deviation=standard_deviation;Denoised Input=denoised", {}},
    {"LockInPlugin", "lock_in",
     "Input Vector=vector;Reference Vector=reference;Normalized Reference Vector=normalized_reference;Lock-In Result=result", {}},
    {"NoiseAdditionPlugin", "noise_addition",
     "Vector In=vector;Scalar In=sigma|Standard deviation of the gaussian noise added.;Vector Out=output", {}},
    {"GenericFilterPlugin", "generic_filter",
     "Vector In=vector;Scalar In=sample_time@0|Sampling interval.;"
     "String In Numerator=numerator|Numerator of the transfer function: polynomial coefficients in s, separated by ';'.;"
     "String In Denominator=denominator|Denominator of the transfer function: polynomial coefficients in s, separated by ';'.;"
     "Filtered=output", {}},
  };
  return entries;
}

// Documentation by IPC name, for entries that give none.
const QHash<QString, QString> &commonDocs() {
  static const QHash<QString, QString> docs{
    {QStringLiteral("x"), QStringLiteral("The x vector.")},
    {QStringLiteral("y"), QStringLiteral("The y vector: the data.")},
    {QStringLiteral("weights"), QStringLiteral("The weight of each sample of y.")},
    {QStringLiteral("fit"), QStringLiteral("Output: the fitted function at each sample of x.")},
    {QStringLiteral("residuals"), QStringLiteral("Output: y - fit.")},
    {QStringLiteral("parameters"), QStringLiteral("Output: the fitted parameters, in the order of parameter_names.")},
    {QStringLiteral("covariance"), QStringLiteral("Output: the covariance matrix of the parameters, n x n flattened row by row.")},
    {QStringLiteral("reduced_chi2"), QStringLiteral("Output: chi squared per degree of freedom.")},
    {QStringLiteral("lo"), QStringLiteral("Output: the fit minus one standard deviation, at each sample of x.")},
    {QStringLiteral("hi"), QStringLiteral("Output: the fit plus one standard deviation, at each sample of x.")},
    {QStringLiteral("vector"), QStringLiteral("The input vector.")},
    {QStringLiteral("vector_one"), QStringLiteral("The first input vector.")},
    {QStringLiteral("vector_two"), QStringLiteral("The second input vector.")},
    {QStringLiteral("output"), QStringLiteral("Output: the result.")},
    {QStringLiteral("frequency"), QStringLiteral("Output: the frequencies.")},
  };
  return docs;
}

struct Io {
  QString name;
  QJsonValue def = QJsonValue(QJsonValue::Undefined);
  QString doc;
};

QHash<QString, Io> parseIo(const char *io) {
  QHash<QString, Io> r;
  for (const QString &item : QString::fromUtf8(io).split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
    const int eq = item.indexOf(QLatin1Char('='));
    QString rest = item.mid(eq + 1);
    Io v;
    const int bar = rest.indexOf(QLatin1Char('|'));
    if (bar >= 0) {
      v.doc = rest.mid(bar + 1);
      rest = rest.left(bar);
    }
    const int at = rest.indexOf(QLatin1Char('@'));
    if (at >= 0) {
      v.def = rest.mid(at + 1).toDouble();
      rest = rest.left(at);
    }
    v.name = rest;
    r.insert(item.left(eq), v);
  }
  return r;
}

QString snake(const QString &s) {
  QString r = s.toLower();
  r.replace(QRegularExpression(QStringLiteral("[^a-z0-9]+")), QStringLiteral("_"));
  r.remove(QRegularExpression(QStringLiteral("^_+|_+$")));
  if (r.isEmpty() || r.at(0).isDigit()) {
    r.prepend(QLatin1Char('_'));
  }
  return r;
}

QStringList &gaps() {
  static QStringList g;
  return g;
}

/***************************************************************************/
/* Helpers                                                                 */
/***************************************************************************/

template<class T> SharedPtr<T> as(const Target &target) {
  return kst_cast<T>(target.object);
}

QJsonValue handleOf(Object *o) {
  return o ? QJsonValue(o->shortName()) : QJsonValue(QJsonValue::Null);
}

// Per kst plugin name: IPC name -> kst name, so that the abstract fit and
// filter properties find each plugin's own input or output.
QHash<QString, QHash<QString, QString>> &kstNames() {
  static QHash<QString, QHash<QString, QString>> names;
  return names;
}

QString kstNameOf(BasicPluginPtr p, const QString &ipcName) {
  return kstNames().value(p->pluginName()).value(ipcName);
}

bool usedByOthers(ObjectStore *store, ObjectPtr o, ObjectPtr except) {
  for (ObjectPtr candidate : store->objectList()) {
    if (candidate != except && candidate != o && candidate->uses(o)) {
      return true;
    }
  }
  return false;
}

}   // namespace

void removeUnusedLiterals(ObjectStore *store) {
  QList<ObjectPtr> unused;
  for (ObjectPtr o : store->objectList()) {
    if (!o->property(LiteralMark).toBool()) {
      continue;
    }
    bool used = false;
    for (ObjectPtr candidate : store->objectList()) {
      if (candidate != o && candidate->uses(o)) {
        used = true;
        break;
      }
    }
    if (!used) {
      unused << o;
    }
  }
  for (ObjectPtr o : unused) {
    store->removeObject(o);
  }
}

namespace {

void setScalarInput(Context &ctx, BasicPluginPtr p, const QString &kst, const Value &v) {
  ScalarPtr current = p->inputScalars().value(kst);
  if (!v.literal) {
    p->setInputScalar(kst, as<Scalar>(v.target));
    removeUnusedLiterals(ctx.store);
    return;
  }
  if (current && current->property(LiteralMark).toBool() && !usedByOthers(ctx.store, ObjectPtr(current), ObjectPtr(p))) {
    current->writeLock();
    current->setValue(v.d);
    current->registerChange();
    current->unlock();
    return;
  }
  // As the dialog's scalar box does for a typed number.
  ScalarPtr s = ctx.store->createObject<Scalar>();
  s->setProperty(LiteralMark, true);
  s->writeLock();
  s->setValue(v.d);
  s->setOrphan(true);
  s->setEditable(false);
  s->setHidden(true);
  s->registerChange();
  s->unlock();
  p->setInputScalar(kst, s);
}

void setStringInput(Context &ctx, BasicPluginPtr p, const QString &kst, const Value &v) {
  StringPtr current = p->inputStrings().value(kst);
  if (!v.literal) {
    p->setInputString(kst, as<String>(v.target));
    removeUnusedLiterals(ctx.store);
    return;
  }
  if (current && current->property(LiteralMark).toBool() && !usedByOthers(ctx.store, ObjectPtr(current), ObjectPtr(p))) {
    current->writeLock();
    current->setValue(v.s);
    current->registerChange();
    current->unlock();
    return;
  }
  StringPtr s = ctx.store->createObject<String>();
  s->setProperty(LiteralMark, true);
  s->writeLock();
  s->setValue(v.s);
  s->setOrphan(true);
  s->setEditable(false);
  s->setHidden(true);
  s->registerChange();
  s->unlock();
  p->setInputString(kst, s);
}

// A plugin's settings as saveProperties() writes them.
QHash<QString, QString> savedSettings(BasicPluginPtr p) {
  QByteArray xml;
  {
    QBuffer buffer(&xml);
    buffer.open(QIODevice::WriteOnly);
    QXmlStreamWriter w(&buffer);
    w.writeStartElement(QStringLiteral("s"));
    p->saveProperties(w);
    w.writeEndElement();
  }
  QHash<QString, QString> r;
  QXmlStreamReader reader(xml);
  while (!reader.atEnd()) {
    if (reader.readNext() == QXmlStreamReader::StartElement) {
      for (const QXmlStreamAttribute &a : reader.attributes()) {
        r.insert(a.name().toString(), a.value().toString());
      }
      break;
    }
  }
  return r;
}

QJsonValue settingValue(BasicPluginPtr p, const Setting &s) {
  const QString text = savedSettings(p).value(QString::fromLatin1(s.key));
  switch (s.kind) {
    case K::Bool:
      return text == QLatin1String("1") || text.toLower() == QLatin1String("true");
    case K::Int: {
      bool ok = false;
      const qlonglong i = text.toLongLong(&ok, 0);
      return ok ? QJsonValue(double(i)) : QJsonValue(qint64(std::llround(text.toDouble())));
    }
    default:
      return encodeFloat(text.toDouble());
  }
}

void setSetting(BasicPluginPtr p, const Setting &s, const QJsonValue &json) {
  QString text;
  switch (s.kind) {
    case K::Bool:
      text = json.toBool() ? QStringLiteral("true") : QStringLiteral("false");
      break;
    case K::Int:
      text = QString::number(qint64(json.toDouble()));
      break;
    default: {
      double d = 0;
      decodeFloat(json, &d);
      text = QString::number(d, 'g', 17);
      break;
    }
  }
  p->setProperty(QString::fromLatin1(s.key), text);
}

// What a plugin type's properties are made from.
enum class Role { VectorIn, ScalarIn, StringIn, VectorOut, ScalarOut, StringOut };

PropInfo ioProp(Role role, const QString &name, const QString &kst, const QJsonValue &def, const QString &doc) {
  PropInfo p;
  p.name = name;
  p.kstName = kst;
  p.doc = doc;
  switch (role) {
    case Role::VectorIn:
      p.type = TypeDesc::handle(QStringLiteral("vector"));
      p.required = true;
      p.get = [kst](const Target &t) { return handleOf(as<BasicPlugin>(t)->inputVectors().value(kst)); };
      p.set = [kst](Context &, const Target &t, const Value &v) {
        as<BasicPlugin>(t)->setInputVector(kst, as<Vector>(v.target));
      };
      break;
    case Role::ScalarIn:
      p.type = TypeDesc::handle(QStringLiteral("scalar"));
      p.type.orValue = true;
      p.required = def.isUndefined();
      p.def = def;
      p.get = [kst](const Target &t) { return handleOf(as<BasicPlugin>(t)->inputScalars().value(kst)); };
      p.set = [kst](Context &ctx, const Target &t, const Value &v) { setScalarInput(ctx, as<BasicPlugin>(t), kst, v); };
      break;
    case Role::StringIn:
      p.type = TypeDesc::handle(QStringLiteral("string"));
      p.type.orValue = true;
      p.required = def.isUndefined();
      p.def = def;
      p.get = [kst](const Target &t) { return handleOf(as<BasicPlugin>(t)->inputStrings().value(kst)); };
      p.set = [kst](Context &ctx, const Target &t, const Value &v) { setStringInput(ctx, as<BasicPlugin>(t), kst, v); };
      break;
    case Role::VectorOut:
      p.type = TypeDesc::handle(QStringLiteral("vector"));
      p.readOnly = true;
      p.get = [kst](const Target &t) { return handleOf(as<BasicPlugin>(t)->outputVectors().value(kst)); };
      break;
    case Role::ScalarOut:
      p.type = TypeDesc::handle(QStringLiteral("scalar"));
      p.readOnly = true;
      p.get = [kst](const Target &t) { return handleOf(as<BasicPlugin>(t)->outputScalars().value(kst)); };
      break;
    case Role::StringOut:
      p.type = TypeDesc::handle(QStringLiteral("string"));
      p.readOnly = true;
      p.get = [kst](const Target &t) { return handleOf(as<BasicPlugin>(t)->outputStrings().value(kst)); };
      break;
  }
  return p;
}

// A property of an abstract type (fit, filter) whose kst name differs from
// plugin to plugin.
PropInfo abstractProp(const QString &name, bool input, const QString &doc) {
  PropInfo p;
  p.name = name;
  p.type = TypeDesc::handle(QStringLiteral("vector"));
  p.doc = doc;
  p.get = [name](const Target &t) {
    BasicPluginPtr bp = as<BasicPlugin>(t);
    const QString kst = kstNameOf(bp, name);
    return handleOf(bp->inputVectors().contains(kst) ? bp->inputVectors().value(kst) : bp->outputVectors().value(kst));
  };
  if (input) {
    p.required = true;
    p.set = [name](Context &, const Target &t, const Value &v) {
      BasicPluginPtr bp = as<BasicPlugin>(t);
      bp->setInputVector(kstNameOf(bp, name), as<Vector>(v.target));
    };
  } else {
    p.readOnly = true;
  }
  return p;
}

/***************************************************************************/
/* Types                                                                   */
/***************************************************************************/

void addAbstractTypes(Registry &r) {
  TypeInfo plugin;
  plugin.name = QStringLiteral("plugin");
  plugin.inherits = QStringLiteral("data_object");
  plugin.prefix = QStringLiteral("U");
  plugin.abstract = true;
  plugin.doc = QStringLiteral("A data-object plugin: a fit, a filter or another computation kst loads as a plugin. "
                              "Each plugin is a type of its own.");
  plugin.matches = [](const Target &t) { return bool(as<BasicPlugin>(t)); };
  PropInfo name;
  name.name = QStringLiteral("plugin");
  name.type = TypeDesc::make(K::String);
  name.readOnly = true;
  name.doc = QStringLiteral("kst's name of the plugin, as in the Plugins menu, e.g. \"Gaussian Fit\".");
  name.get = [](const Target &t) { return QJsonValue(as<BasicPlugin>(t)->pluginName()); };
  plugin.props << name;
  PropInfo inputs;
  inputs.name = QStringLiteral("inputs");
  inputs.type = TypeDesc::make(K::Object);
  inputs.readOnly = true;
  inputs.doc = QStringLiteral("kst's input name -> handle, for every input that is set.");
  inputs.get = [](const Target &t) {
    BasicPluginPtr p = as<BasicPlugin>(t);
    QJsonObject o;
    for (auto it = p->inputVectors().constBegin(); it != p->inputVectors().constEnd(); ++it) {
      o.insert(it.key(), handleOf(it.value()));
    }
    for (auto it = p->inputScalars().constBegin(); it != p->inputScalars().constEnd(); ++it) {
      o.insert(it.key(), handleOf(it.value()));
    }
    for (auto it = p->inputStrings().constBegin(); it != p->inputStrings().constEnd(); ++it) {
      o.insert(it.key(), handleOf(it.value()));
    }
    return o;
  };
  plugin.props << inputs;
  PropInfo error;
  error.name = QStringLiteral("error");
  error.type = TypeDesc::make(K::String);
  error.readOnly = true;
  error.doc = QStringLiteral("The plugin's error message from its last computation; \"\" if it succeeded "
                             "or has not run yet. On an error the outputs keep their previous values.");
  error.get = [](const Target &t) { return QJsonValue(as<BasicPlugin>(t)->errorMessage()); };
  plugin.props << error;
  r.add(plugin);

  TypeInfo fit;
  fit.name = QStringLiteral("fit");
  fit.inherits = QStringLiteral("plugin");
  fit.prefix = QStringLiteral("U");
  fit.abstract = true;
  fit.doc = QStringLiteral("A fit of a function to y(x). Besides the outputs listed, 'outputs' has one scalar "
                           "per fitted parameter, named as in parameter_names.");
  fit.matches = [](const Target &t) {
    BasicPluginPtr p = as<BasicPlugin>(t);
    return p && DataObject::pluginType(p->pluginName()) == DataObjectPluginInterface::Fit;
  };
  fit.props << abstractProp(QStringLiteral("x"), true, commonDocs().value(QStringLiteral("x")));
  fit.props << abstractProp(QStringLiteral("y"), true, commonDocs().value(QStringLiteral("y")));
  fit.props << abstractProp(QStringLiteral("fit"), false, commonDocs().value(QStringLiteral("fit")));
  fit.props << abstractProp(QStringLiteral("residuals"), false, commonDocs().value(QStringLiteral("residuals")));
  fit.props << abstractProp(QStringLiteral("parameters"), false, commonDocs().value(QStringLiteral("parameters")));
  PropInfo names;
  names.name = QStringLiteral("parameter_names");
  names.type = TypeDesc::listOf(TypeDesc::make(K::String));
  names.readOnly = true;
  names.doc = QStringLiteral("kst's names of the fitted parameters, in the order of the parameters vector, "
                             "e.g. [\"A\", \"\\\\sigma\", \"x_o\", \"C\"]. Empty until the fit has been computed.");
  names.get = [](const Target &t) { return QJsonValue(QJsonArray::fromStringList(as<BasicPlugin>(t)->parameterNames())); };
  fit.props << names;
  r.add(fit);

  TypeInfo filter;
  filter.name = QStringLiteral("filter");
  filter.inherits = QStringLiteral("plugin");
  filter.prefix = QStringLiteral("U");
  filter.abstract = true;
  filter.doc = QStringLiteral("A filter: an output vector computed sample by sample from an input vector.");
  filter.matches = [](const Target &t) {
    BasicPluginPtr p = as<BasicPlugin>(t);
    return p && DataObject::pluginType(p->pluginName()) == DataObjectPluginInterface::Filter;
  };
  filter.props << abstractProp(QStringLiteral("vector"), true, commonDocs().value(QStringLiteral("vector")));
  filter.props << abstractProp(QStringLiteral("output"), false, QStringLiteral("Output: the filtered vector."));
  r.add(filter);
}

// A plugin's lists of inputs and outputs live on its objects, not on its
// factory: make one in a scratch store (without outputs) and ask it.  Short
// name counters are put back, so that this costs the session no handles.
struct IoLists {
  QStringList vectorsIn, scalarsIn, stringsIn, vectorsOut, scalarsOut, stringsOut;
};

bool probe(DataObjectPluginInterface *iface, IoLists *lists) {
  int *const counters[] = {&_pluginnum, &max_pluginnum, &_vectornum, &max_vectornum, &_scalarnum,
                           &max_scalarnum, &_stringnum, &max_stringnum, &_matrixnum, &max_matrixnum};
  int saved[std::size(counters)];
  for (size_t i = 0; i < std::size(counters); ++i) {
    saved[i] = *counters[i];
  }
  bool ok = false;
  {
    ObjectStore scratch;
    DataObjectConfigWidget *widget = DataObject::pluginWidget(iface->pluginName());
    DataObject *created = iface->create(&scratch, widget, false);
    delete widget;
    if (BasicPluginPtr p = kst_cast<BasicPlugin>(created)) {
      lists->vectorsIn = p->inputVectorList();
      lists->scalarsIn = p->inputScalarList();
      lists->stringsIn = p->inputStringList();
      lists->vectorsOut = p->outputVectorList();
      lists->scalarsOut = p->outputScalarList();
      lists->stringsOut = p->outputStringList();
      ok = true;
    }
    scratch.clear();
  }
  for (size_t i = 0; i < std::size(counters); ++i) {
    *counters[i] = saved[i];
  }
  return ok;
}

void addPluginType(Registry &r, DataObjectPluginInterface *iface, const QString &cls) {
  const QString kstName = iface->pluginName();
  IoLists lists;
  if (!probe(iface, &lists)) {
    Debug::self()->log(QStringLiteral("IPC: plugin %1 left out (not a basic plugin)").arg(kstName), Debug::Warning);
    return;
  }
  const Entry *entry = nullptr;
  for (const Entry &e : table()) {
    if (cls == QLatin1String(e.cls)) {
      entry = &e;
    }
  }
  if (!entry) {
    gaps() << kstName;
  }
  const QHash<QString, Io> io = entry ? parseIo(entry->io) : QHash<QString, Io>();

  QString parent = QStringLiteral("plugin");
  if (iface->pluginType() == DataObjectPluginInterface::Fit) {
    parent = QStringLiteral("fit");
  } else if (iface->pluginType() == DataObjectPluginInterface::Filter) {
    parent = QStringLiteral("filter");
  }

  TypeInfo type;
  type.name = entry ? QString::fromLatin1(entry->type) : QStringLiteral("plugin_") + snake(kstName);
  if (r.type(type.name)) {
    Debug::self()->log(QStringLiteral("IPC: two plugins would be type %1; %2 left out").arg(type.name, kstName),
                       Debug::Warning);
    return;
  }
  type.inherits = parent;
  type.prefix = QStringLiteral("U");
  type.plugin = kstName;
  type.doc = iface->pluginDescription();
  type.matches = [kstName](const Target &t) {
    BasicPluginPtr p = as<BasicPlugin>(t);
    return p && p->pluginName() == kstName;
  };

  QHash<QString, QString> &names = kstNames()[kstName];
  QSet<QString> used;
  auto add = [&](Role role, const QString &kst) {
    Io v = io.value(kst);
    if (v.name.isEmpty()) {
      if (entry) {
        gaps() << QStringLiteral("%1: %2").arg(kstName, kst);
      }
      v.name = snake(kst);
      if (used.contains(v.name)) {
        v.name += QStringLiteral("_out");
      }
    }
    if (v.doc.isEmpty()) {
      v.doc = commonDocs().value(v.name);
    }
    if (v.doc.isEmpty()) {
      const bool output = (role == Role::VectorOut || role == Role::ScalarOut || role == Role::StringOut);
      v.doc = output ? QStringLiteral("Output.") : QStringLiteral("Input.");
    }
    used << v.name;
    names.insert(v.name, kst);
    type.props << ioProp(role, v.name, kst, v.def, v.doc);
  };
  for (const QString &n : lists.vectorsIn) add(Role::VectorIn, n);
  for (const QString &n : lists.scalarsIn) add(Role::ScalarIn, n);
  for (const QString &n : lists.stringsIn) add(Role::StringIn, n);

  const QList<Setting> settings = entry ? entry->settings : QList<Setting>();
  for (const Setting &s : settings) {
    PropInfo p;
    p.name = QString::fromLatin1(s.name);
    p.kstName = QString::fromLatin1(s.key);
    p.type = TypeDesc::make(s.kind);
    p.doc = QString::fromLatin1(s.doc);
    p.def = s.kind == K::Bool ? QJsonValue(s.def != 0) : QJsonValue(s.def);
    p.get = [s](const Target &t) { return settingValue(as<BasicPlugin>(t), s); };
    p.set = [s](Context &, const Target &t, const Value &v) { setSetting(as<BasicPlugin>(t), s, v.json); };
    used << p.name;
    type.props << p;
  }

  for (const QString &n : lists.vectorsOut) add(Role::VectorOut, n);
  for (const QString &n : lists.scalarsOut) add(Role::ScalarOut, n);
  for (const QString &n : lists.stringsOut) add(Role::StringOut, n);

  const QList<PropInfo> props = type.props;
  type.create = [kstName, props](Context &ctx, const QHash<QString, Value> &values) {
    DataObjectConfigWidget *widget = DataObject::pluginWidget(kstName);
    BasicPluginPtr p = kst_cast<BasicPlugin>(DataObject::createPlugin(kstName, ctx.store, widget, true));
    delete widget;
    if (!p) {
      QJsonObject d;
      d.insert(QStringLiteral("detail"), kstName);
      fail(ErrorCode::OperationFailed, QStringLiteral("object.create: kst could not create the plugin %1").arg(kstName), d);
    }
    Target target;
    target.object = p;
    // Inputs first (the plugin's automatic name uses them), then the
    // defaults of what was not given; applyProps applies the rest.
    p->writeLock();
    try {
      for (const PropInfo &prop : props) {
        if (!prop.set) {
          continue;
        }
        if (values.contains(prop.name)) {
          if (prop.type.kind == K::Handle) {
            prop.set(ctx, target, values.value(prop.name));
          }
        } else if (!prop.def.isUndefined()) {
          Value v;
          v.json = prop.def;
          if (prop.type.kind == K::Handle) {
            v.literal = true;
            v.d = prop.def.toDouble();
            v.s = prop.def.toString();
          }
          prop.set(ctx, target, v);
        }
      }
    } catch (...) {
      p->unlock();
      ctx.store->removeObject(p);
      throw;
    }
    p->registerChange();
    p->unlock();
    return target;
  };
  r.add(type);
}

}   // namespace

void registerPluginTypes(Registry &r) {
  addAbstractTypes(r);
  gaps().clear();
  QList<QObject *> plugins = dataObjectPlugins();
  // A stable order, independent of the order the plugins were found in.
  auto nameOf = [](QObject *o) {
    DataObjectPluginInterface *i = qobject_cast<DataObjectPluginInterface *>(o);
    return i ? i->pluginName() : QString();
  };
  std::sort(plugins.begin(), plugins.end(), [&](QObject *a, QObject *b) { return nameOf(a) < nameOf(b); });
  for (QObject *object : plugins) {
    if (DataObjectPluginInterface *iface = qobject_cast<DataObjectPluginInterface *>(object)) {
      addPluginType(r, iface, QString::fromLatin1(object->metaObject()->className()));
    }
  }
}

QStringList uncuratedPluginNames() {
  Registry::self();
  return gaps();
}

}
}

// vim: ts=2 sw=2 et
