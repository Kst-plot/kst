/***************************************************************************
 *                                                                         *
 *   Copyright : (C) 2003 The University of Toronto                        *
 *   email     : netterfield@astro.utoronto.ca                             *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#include "asciiplugin.h"
#include "asciiconfigwidget.h"
#include "asciisourceconfig.h"
#include "kst_atof.h"

#include <QFile>
#include <QFileInfo>
#include <QButtonGroup>
#include <QPlainTextEdit>
#include <QMessageBox>
#include <QDateTime>
#include "asciisource.h"
#include "objectstore.h"
QString AsciiPlugin::pluginName() const { return tr("ASCII File Reader"); }
QString AsciiPlugin::pluginDescription() const { return tr("ASCII File Reader"); }

const int max_line_length = 1000000;


Kst::DataSource *AsciiPlugin::create(Kst::ObjectStore *store, QSettings *cfg,
                                            const QString &filename,
                                            const QString &type,
                                            const QDomElement &element) const {

  return new AsciiSource(store, cfg, filename, type, element);
}


QStringList AsciiPlugin::matrixList(QSettings *cfg,
                                             const QString& filename,
                                             const QString& type,
                                             QString *typeSuggestion,
                                             bool *complete) const {

  if (typeSuggestion) {
    *typeSuggestion = AsciiSource::asciiTypeKey();
  }
  if ((!type.isEmpty() && !provides().contains(type)) ||
      0 == understands(cfg, filename)) {
    if (complete) {
      *complete = false;
    }
    return QStringList();
  }
  return QStringList();
}


QStringList AsciiPlugin::fieldList(QSettings *cfg,
                                            const QString& filename,
                                            const QString& type,
                                            QString *typeSuggestion,
                                            bool *complete) const {

  if ((!type.isEmpty() && !provides().contains(type)) ||
      0 == understands(cfg, filename)) {
    if (complete) {
      *complete = false;
    }
    return QStringList();
  }

  if (typeSuggestion) {
    *typeSuggestion = AsciiSource::asciiTypeKey();
  }

  AsciiSourceConfig config;
  config.readGroup(*cfg, filename);
  QStringList rc = AsciiSource::fieldListFor(filename, config);

  if (complete) {
    *complete = rc.count() > 1;
  }

  return rc;

}


QStringList AsciiPlugin::scalarList(QSettings *cfg,
                                    const QString& filename,
                                    const QString& type,
                                    QString *typeSuggestion,
                                    bool *complete) const {

  if ((!type.isEmpty() && !provides().contains(type)) ||
      0 == understands(cfg, filename)) {
    if (complete) {
      *complete = false;
    }
    return QStringList();
  }

  if (typeSuggestion) {
    *typeSuggestion = AsciiSource::asciiTypeKey();
  }

  AsciiSourceConfig config;
  config.readGroup(*cfg, filename);
  QStringList rc = AsciiSource::scalarListFor(filename, config);

  if (complete) {
    *complete = rc.count() > 1;
  }

  return rc;

}


QStringList AsciiPlugin::stringList(QSettings *cfg,
                                    const QString& filename,
                                    const QString& type,
                                    QString *typeSuggestion,
                                    bool *complete) const {

  if ((!type.isEmpty() && !provides().contains(type)) ||
      0 == understands(cfg, filename)) {
    if (complete) {
      *complete = false;
    }
    return QStringList();
  }

  if (typeSuggestion) {
    *typeSuggestion = AsciiSource::asciiTypeKey();
  }

  AsciiSourceConfig config;
  config.readGroup(*cfg, filename);
  QStringList rc = AsciiSource::stringListFor(filename, config);

  if (complete) {
    *complete = rc.count() > 1;
  }

  return rc;

}


int AsciiPlugin::understands(QSettings *cfg, const QString& filename) const {
  AsciiSourceConfig config;
  config.readGroup(*cfg, filename);

  if (!QFileInfo(filename).isFile()) {
    return 0;
  }

  // Apparently "Always accept files matching" is ... odd..
  // If _fileNamePattern, which is saved only associated with <filename>
  // matches <filename> then assume <filename> is ascii and do no further
  // checks.  Why one would want this is unclear to me.
  // TODO: fix this!
  if (!config._fileNamePattern.value().isEmpty()) {
    const auto filenamePattern = QRegularExpression::fromWildcard(config._fileNamePattern.value());
    if (filenamePattern.match(filename).hasMatch()) {
      return 100;
    }
  }

  QFile f(filename);
  if (f.open(QIODevice::ReadOnly)) {    

    QRegularExpression commentRE;
    QRegularExpression dataRE;
    if (config._columnType == AsciiSourceConfig::Custom && !config._columnDelimiter.value().isEmpty()) {
      commentRE.setPattern(QString("^[%1]*[%2].*").arg(QRegularExpression::escape(config._columnDelimiter)).arg(config._delimiters));
      dataRE.setPattern(QString("^[%1]*(([Nn][Aa][Nn]|(\\-\\+)?[Ii][Nn][Ff]|[0-9\\+\\-\\.eE]+)[\\s]*)+").arg(QRegularExpression::escape(config._columnDelimiter)));
    } else {
      commentRE.setPattern(QString("^\\s*[%1].*").arg(config._delimiters));
      dataRE.setPattern(QString("^[\\s]*(([Nn][Aa][Nn]|(\\-\\+)?[Ii][Nn][Ff]|[0-9\\+\\-\\.eE]+)[\\s]*)+"));
    }

    int skip = config._dataLine;
    bool done = false;
    while (!done) {
      const QByteArray line = f.readLine(max_line_length);
      const int rc = line.size();
      if (skip > 0) {
        --skip;
        if (rc <= 0) {
          done = true;
        }
        continue;
      }
      if (rc <= 0) {
        done = true;
      } else if (rc == 1) {
        // empty line; do nothing
      } else if (commentRE.match(line).hasMatch()) {
        // comment; do nothing
      } else if (dataRE.match(line).hasMatch()) {
        // a number - this may be an ascii file - assume that it is
        // This line checks for an indirect file and gives that a chance too.
        // Indirect files look like ascii files.
        return 75;
        //return QFile::exists(line.trimmed()) ? 49 : 75;
      } else {
        return 20;
      }
    }
  } else {
    return 0;
  }

  return 1; // still might be ascii - ex: header with no data yet.
}


bool AsciiPlugin::supportsTime(QSettings *cfg, const QString& filename) const {
  //FIXME
  Q_UNUSED(cfg)
  Q_UNUSED(filename)
  return true;
}


QStringList AsciiPlugin::provides() const {
  return QStringList() <<AsciiSource::asciiTypeKey();
}


// ---- Options for scripts (devel-docs/ipc_protocol.md, section 13.5)

namespace {

const QStringList columnTypes{"whitespace", "fixed", "custom"};
const QStringList nanValues{"zero", "nan", "previous"};
// AsciiSourceConfig::Interpretation, from NoInterpretation (1).
const QStringList interpretations{"none", "ctime", "seconds", "formatted_time", "fixed_rate"};
// Kst::DataSource::UpdateCheckType: Timer, File, None.
const QStringList updateTypes{"timer", "file", "none"};

// readGroup() escapes the comment delimiters for a regular expression
// (QRegularExpression::escape puts a backslash before each character that
// is not a letter, digit or _); scripts see and give them plain.
QString plainDelimiters(const QString &escaped) {
  QString plain;
  for (int i = 0; i < escaped.size(); ++i) {
    if (escaped[i] == QLatin1Char('\\') && i + 1 < escaped.size()) {
      ++i;
    }
    plain += escaped[i];
  }
  return plain;
}

QString timeOffset(const AsciiSourceConfig &c) {
  if (c._offsetDateTime.value()) return QStringLiteral("date_time");
  if (c._offsetRelative.value()) return QStringLiteral("relative");
  return QStringLiteral("file_date");
}

QVariantMap optionsOf(const AsciiSourceConfig &c) {
  QVariantMap o;
  o["comment_delimiters"] = plainDelimiters(c._delimiters);
  o["data_line"] = c._dataLine.value() + 1;
  o["read_field_names"] = c._readFields.value();
  o["field_names_line"] = c._fieldsLine.value() + 1;
  o["read_units"] = c._readUnits.value();
  o["units_line"] = c._unitsLine.value() + 1;
  o["column_type"] = columnTypes.value(c._columnType.value(), columnTypes[0]);
  o["column_delimiter"] = c._columnDelimiter.value();
  o["column_width"] = c._columnWidth.value();
  o["column_width_is_const"] = c._columnWidthIsConst.value();
  o["decimal_separator"] = c._useDot.value() ? QStringLiteral("dot") : QStringLiteral("comma");
  o["nan_value"] = nanValues.value(c._nanValue.value(), nanValues[0]);
  o["index_field"] = c._indexVector.value();
  o["index_interpretation"] = interpretations.value(c._indexInterpretation.value() - 1, interpretations[0]);
  o["time_format"] = c._timeAsciiFormatString.value();
  o["data_rate"] = c._dataRate.value();
  o["time_offset"] = timeOffset(c);
  QDateTime offset = c._dateTimeOffset.value();
  o["date_time_offset"] = offset.toUTC().toString(Qt::ISODate);
  o["relative_offset"] = c._relativeOffset.value();
  o["update_type"] = updateTypes.value(c._updateType.value(), updateTypes[1]);
  o["limit_file_buffer"] = c._limitFileBuffer.value();
  o["file_buffer_mb"] = int(c._limitFileBufferSize.value() / 1024 / 1024);
  o["use_threads"] = bool(c._useThreads.value());
  return o;
}

// Applies options to c; returns an error message, or "".
QString applyOptions(AsciiSourceConfig &c, const QVariantMap &o) {
  auto enumIndex = [&](const char *key, const QStringList &names, int *out) -> QString {
    const int i = names.indexOf(o.value(key).toString());
    if (i < 0) {
      return QString("%1 is one of %2").arg(key, names.join(", "));
    }
    *out = i;
    return QString();
  };
  for (auto it = o.begin(); it != o.end(); ++it) {
    const QString key = it.key();
    const QVariant v = it.value();
    int i = 0;
    QString error;
    if (key == "comment_delimiters") c._delimiters = v.toString();
    else if (key == "data_line") c._dataLine = v.toInt() - 1;
    else if (key == "read_field_names") c._readFields = v.toBool();
    else if (key == "field_names_line") c._fieldsLine = v.toInt() - 1;
    else if (key == "read_units") c._readUnits = v.toBool();
    else if (key == "units_line") c._unitsLine = v.toInt() - 1;
    else if (key == "column_type") {
      if ((error = enumIndex("column_type", columnTypes, &i)).isEmpty()) c._columnType = i;
    } else if (key == "column_delimiter") c._columnDelimiter = v.toString();
    else if (key == "column_width") c._columnWidth = v.toInt();
    else if (key == "column_width_is_const") c._columnWidthIsConst = v.toBool();
    else if (key == "decimal_separator") {
      if ((error = enumIndex("decimal_separator", {"dot", "comma"}, &i)).isEmpty()) c._useDot = (i == 0);
    } else if (key == "nan_value") {
      if ((error = enumIndex("nan_value", nanValues, &i)).isEmpty()) c._nanValue = i;
    } else if (key == "index_field") c._indexVector = v.toString();
    else if (key == "index_interpretation") {
      if ((error = enumIndex("index_interpretation", interpretations, &i)).isEmpty()) c._indexInterpretation = i + 1;
    } else if (key == "time_format") c._timeAsciiFormatString = v.toString();
    else if (key == "data_rate") c._dataRate = v.toDouble();
    else if (key == "time_offset") {
      if ((error = enumIndex("time_offset", {"date_time", "file_date", "relative"}, &i)).isEmpty()) {
        c._offsetDateTime = (i == 0);
        c._offsetFileDate = (i == 1);
        c._offsetRelative = (i == 2);
      }
    } else if (key == "date_time_offset") {
      QDateTime t = QDateTime::fromString(v.toString(), Qt::ISODate);
      if (!t.isValid()) {
        error = QString("date_time_offset is an ISO 8601 date and time, not '%1'").arg(v.toString());
      } else {
        c._dateTimeOffset = t.toUTC();
      }
    } else if (key == "relative_offset") c._relativeOffset = v.toDouble();
    else if (key == "update_type") {
      if ((error = enumIndex("update_type", updateTypes, &i)).isEmpty()) c._updateType = i;
    } else if (key == "limit_file_buffer") c._limitFileBuffer = v.toBool();
    else if (key == "file_buffer_mb") c._limitFileBufferSize = qint64(v.toInt()) * 1024 * 1024;
    else if (key == "use_threads") c._useThreads = v.toBool() ? 1 : 0;
    else error = QString("an ASCII source has no option '%1'").arg(key);
    if (!error.isEmpty()) {
      return error;
    }
  }
  for (const char *key : {"data_line", "field_names_line", "units_line", "column_width"}) {
    if (o.contains(key) && o.value(key).toInt() < 1) {
      return QString("%1 is at least 1").arg(key);
    }
  }
  if (o.contains("file_buffer_mb") && o.value("file_buffer_mb").toInt() < 1) {
    return QString("file_buffer_mb is at least 1");
  }
  // As AsciiConfigWidget::isOkAcceptabe.
  if (c._readFields && c._fieldsLine == c._dataLine) {
    return QString("line %1 cannot hold both field names and data").arg(c._dataLine + 1);
  }
  if (c._readUnits && c._unitsLine == c._dataLine) {
    return QString("line %1 cannot hold both units and data").arg(c._dataLine + 1);
  }
  if (c._readFields && c._readUnits && c._unitsLine == c._fieldsLine) {
    return QString("line %1 cannot hold both field names and units").arg(c._unitsLine + 1);
  }
  return QString();
}

} // namespace

QVariantMap AsciiPlugin::scriptOptions(Kst::DataSource *source) const {
  AsciiSource *src = qobject_cast<AsciiSource *>(source);
  return src ? optionsOf(src->_config) : QVariantMap();
}

// As AsciiConfigWidget::save (the dialog's OK).
QString AsciiPlugin::setScriptOptions(QSettings *cfg, const QString &file, Kst::DataSource *source,
                                      const QVariantMap &options) const {
  AsciiSource *src = qobject_cast<AsciiSource *>(source);
  AsciiSourceConfig config = src ? src->_config : AsciiSourceConfig().readGroup(*cfg, file);
  // Saved plain (see plainDelimiters), so that saving does not escape them again.
  config._delimiters = plainDelimiters(config._delimiters);
  const AsciiSourceConfig old = config;
  const QString error = applyOptions(config, options);
  if (!error.isEmpty()) {
    return error;
  }
  if (config == old && (!src || AsciiSourceConfig().readGroup(*cfg, file) == src->_config)) {
    return QString();
  }
  config.saveGroup(*cfg, file);
  if (src && src->reusable()) {
    const AsciiSourceConfig before = src->_config;
    src->_config.readGroup(*cfg, file);
    if (src->_config.isUpdateNecessary(before)) {
      src->reset();
      src->updateLists();
      src->store()->resetDataSourceDependents(src->fileName());
    }
  }
  return QString();
}


Kst::DataSourceConfigWidget *AsciiPlugin::configWidget(QSettings *cfg, const QString& filename) const {
  Q_UNUSED(filename)
  AsciiConfigWidget *config = new AsciiConfigWidget(*cfg);
  config->load();
  config->setFilename(filename);
  return config;
}

// vim: ts=2 sw=2 et
