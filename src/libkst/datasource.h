/***************************************************************************
                     datasource.h  -  abstract data source
                             -------------------
    begin                : Thu Oct 16 2003
    copyright            : (C) 2003 The University of Toronto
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

#ifndef DATASOURCE_H
#define DATASOURCE_H

#include "kstcore_export.h"
#include "object.h"
// #include "dateparser.h"
#include "objectlist.h"

#include "datascalar.h"
#include "datastring.h"
#include "datavector.h"
#include "datamatrix.h"
#include "vscalar.h"

#include <QRunnable>
#include <QDialog>
#include <QMap>
#include <QList>
#include <QPair>

class QSettings;
class QXmlStreamWriter;
class QXmlStreamAttributes;
class QFileSystemWatcher;

namespace Kst {

class DataSourceConfigWidget;
//class DataSourcePlugin;


struct KSTCORE_EXPORT IndexFieldProperties {
  QString name;
  bool is_frame;    // true if this field is a plain frame counter (rows/frames)
  bool is_ctime;    // true if this field represents Unix epoch time (ctime / formatted time)
  bool is_seconds;  // true if this field represents seconds (possibly with an epoch offset)

  bool isTime() const { return is_ctime || is_seconds; }
};


class KSTCORE_EXPORT DataSource : public Object
{
  Q_OBJECT

  public:
    DataSource(ObjectStore *store, QSettings *cfg, const QString& filename, const QString& type);
    virtual ~DataSource();

    /************************************************************/
    /* Same interface for all supported Primitives              */
    /************************************************************/

    template<class T>
    struct DataInterface
    {

      virtual ~DataInterface() {}
      // read data.  The buffer and range info are in ReadInfo
      virtual int read(const QString& name, typename T::ReadInfo&) = 0;
      virtual void prepareRead(int number_of_read_calls) {Q_UNUSED(number_of_read_calls)}
      virtual void readingDone() {}

      // named elements
      virtual QStringList list() const = 0;
      virtual bool isListComplete() const = 0;
      virtual bool isValid(const QString& name) const = 0;

      // T specific
      virtual const typename T::DataInfo dataInfo(const QString& name, double frame=0) const = 0;
      virtual void setDataInfo(const QString& name, const typename T::DataInfo&) = 0;

      // meta data
      virtual QMap<QString, double> metaScalars(const QString& name) = 0;
      virtual QMap<QString, QString> metaStrings(const QString& name) = 0;
    };


    DataInterface<DataScalar>& scalar() {Q_ASSERT(interf_scalar); return *interf_scalar; }
    DataInterface<DataString>& string() {Q_ASSERT(interf_string); return *interf_string; }
    DataInterface<DataVector>& vector() {Q_ASSERT(interf_vector); return *interf_vector; }
    DataInterface<DataMatrix>& matrix() {Q_ASSERT(interf_matrix); return *interf_matrix; }

    const DataInterface<DataScalar>& scalar() const {Q_ASSERT(interf_scalar); return *interf_scalar; }
    const DataInterface<DataString>& string() const {Q_ASSERT(interf_string); return *interf_string; }
    const DataInterface<DataVector>& vector() const {Q_ASSERT(interf_vector); return *interf_vector; }
    const DataInterface<DataMatrix>& matrix() const {Q_ASSERT(interf_matrix); return *interf_matrix; }

    // Preserve exact large frame indices for indexed matrix streams. The default
    // adapter keeps existing datasource interfaces source-compatible.
    virtual DataMatrix::DataInfo matrixDataInfo(const QString& field, qint64 frame) const {
      return matrix().dataInfo(field, double(frame));
    }

    // Stream length need not require selecting a sample or reading its dimensions.
    // Existing datasources retain their dataInfo-based implementation by default.
    virtual qint64 matrixFrameCount(const QString& field) const {
      return matrix().dataInfo(field).frameCount;
    }


    /************************************************************/
    /* Dynamic type system                                      */
    /************************************************************/
    virtual QString typeString() const;
    static const QString staticTypeString;
    static const QString staticTypeTag;


    /************************************************************/
    /* Methods for update system                                */
    /************************************************************/

    enum UpdateCheckType { Timer, File, None };
    virtual void setUpdateType(UpdateCheckType updateType);
    UpdateCheckType updateType() const;
    /** Start the update mechanism. Virtual so that a source whose "file mode" is not a file
        (e.g. a network stream that triggers updates itself) can select it without a file
        watcher. */
    virtual void startUpdating(UpdateCheckType updateType, const QString& file = QString());


    virtual UpdateType objectUpdate(qint64 newSerial);

    void internalUpdate() {return;} // unused - just here for linkage.
    
    qint64 minInputSerial() const {return 0;}
    qint64 maxInputSerialOfLastChange() const {return 0;}

   /** Updates number of samples.
      For ascii files, it also reads and writes to a temporary binary file.
      It must be implemented by the datasource. */
    virtual UpdateType internalDataSourceUpdate() = 0;

    /** Frames at the end of a field that must be reread after this update.
      Streaming sources can use this to repair samples that arrived late. */
    virtual int framesToRecheck(const QString &field) const { Q_UNUSED(field) return 0; }

    /************************************************************/
    /* Optional consumer API for streaming sources              */
    /* (dirty frame ranges, decimated reads, progress).          */
    /* Defaults keep the behaviour of existing datasources.      */
    /************************************************************/

    /** What a vector shows: lets a streaming source decide what to fetch and push. */
    struct KSTCORE_EXPORT VectorConsumer {
      enum Range { CountFromEnd, ReadToEnd, Fixed };
      QString field;
      Range range = Fixed;
      qint64 first = 0;   // first frame (ReadToEnd, Fixed)
      qint64 frames = 1;  // number of frames (CountFromEnd, Fixed)
      int skip = 0;       // frames per output; <= 1 for none
      bool mean = false;  // boxcar mean (with skip)
      bool operator==(const VectorConsumer &o) const {
        return field == o.field && range == o.range && first == o.first &&
               frames == o.frames && skip == o.skip && mean == o.mean;
      }
      bool operator!=(const VectorConsumer &o) const { return !(*this == o); }
    };

    /** Register a vector as a consumer of `c.field`. Returns a consumer id, or 0 if the source
        does not support consumers (then nothing else in this section is used for it). A new
        consumer starts at the current dirty serial; the vector does a full read. */
    virtual qint64 registerVectorConsumer(const VectorConsumer &c) { Q_UNUSED(c) return 0; }

    /** Register a matrix as a consumer of `field` showing `frame` (< 0: the last frame).
        Returns a consumer id, or 0 if unsupported. */
    virtual qint64 registerMatrixConsumer(const QString &field, qint64 frame) { Q_UNUSED(field) Q_UNUSED(frame) return 0; }

    /** Forget a consumer (vector or matrix). */
    virtual void unregisterConsumer(qint64 id) { Q_UNUSED(id) }

    /** The current dirty serial for consumer `id`: pass it to dirtyFrameRanges next time. */
    virtual quint64 dirtySerial(qint64 id) const { Q_UNUSED(id) return 0; }

    /** Frame ranges (first, last; inclusive) whose values changed for consumer `id` since serial
        `since`. Several consumers of one field each see every range. `*serial` receives the
        serial to pass next time. */
    virtual QList<QPair<qint64, qint64>> dirtyFrameRanges(qint64 id, quint64 since, quint64 *serial) {
      Q_UNUSED(id) if (serial) *serial = since; return {};
    }

    /** Decimated read: `n` outputs of consumer `id` (field `field`), output k for the block of
        `skip` frames starting at frame `firstFrame + k·skip`: the value at the block start, or
        with `mean` the block mean. Returns the number of outputs read, or -1 if unsupported (the
        caller then reads sample by sample). */
    virtual int readDecimated(qint64 id, const QString &field, double *out, qint64 firstFrame, int n, int skip, bool mean) {
      Q_UNUSED(id) Q_UNUSED(field) Q_UNUSED(out) Q_UNUSED(firstFrame) Q_UNUSED(n) Q_UNUSED(skip) Q_UNUSED(mean)
      return -1;
    }

    /** Loading progress, for a future progress display. */
    struct LoadProgress {
      qint64 pending = 0; // outstanding requests; 0 when nothing is loading
    };
    virtual LoadProgress loadProgress() const { return LoadProgress(); }

    /** some constructors create their datasource with their updates disabled
        because it may be expensive to parse the whole file.
        Call this function before actually using the data source (eg,
        in 'apply'. **/
    virtual void enableUpdates() {return;}
    /************************************************************/
    /* Methods for handling time in vectors.                    */
    /************************************************************/
    static bool supportsTime(const QString& plugin, const QString& type = QString());
    virtual QString timeFormat() const;

    /** Does it support time conversion of sample numbers, in general? */
    // virtual bool supportsTimeConversions() const;

    // virtual int sampleForTime(const QDateTime& time, bool *ok = 0L);

    // virtual int sampleForTime(double milliseconds, bool *ok = 0L);

    // virtual QDateTime timeForSample(int sample, bool *ok = 0L);

    // in (ms)
    // virtual double relativeTimeForSample(int sample, bool *ok = 0L);

    

    /************************************************************/
    /* Methods for using custom lookup vectors, like TIME.      */
    /* "Index" refers to custom lookup vector.                  */
    /* For all of these, a default implementation is provided   */
    /* in the base class.                                       */
    /************************************************************/
    /** returns the frame number corresponding to an index value from a frame */
    virtual qint64 indexToFrame(double index, const QString &field);
    virtual double frameToIndex(qint64 frame, const QString &field);
    virtual double readDespikedIndex(qint64 frame, const QString &field);
    virtual double framePerIndex(const QString &field);
    virtual const QList<IndexFieldProperties>& indexFieldProperties();


    /************************************************************/
    /* UI TODO leave here?                                      */
    /************************************************************/
    bool hasConfigWidget() const;
    DataSourceConfigWidget *configWidget();
    virtual void parseProperties(QXmlStreamAttributes &properties);

    bool reusable() const;
    void disableReuse();

    /************************************************************/
    /* Color for the "assign curve color per file" tool         */
    /************************************************************/
    QColor color() const;
    void setColor(const QColor& color);

    /************************************************************/
    /* File/data specific                                      */
    /************************************************************/
    virtual bool isValid() const; // generally you don't need to change this

    virtual QString fileName() const;
    QString alternateFilename() const;
    void setAlternateFilename(const QString &file);

    QMap<QString, QString> fileMetas() const;

    /** return true if <field> is an indexable list of matrices */
    virtual bool isImageStream(QString field) {Q_UNUSED(field) return false;}

    /** return true if <field> is an indexable list of strings */
    virtual bool isStringStream(QString field) {Q_UNUSED(field) return false;}

    /** Returns the file type or an error message in a static string
      The string is stored in a separate static variable, so changes
      to this are ignored.  It is updated each time the fn is called */
    virtual QString fileType() const;

    void saveSource(QXmlStreamWriter &s);

    /** Save file description info into stream s. */
    virtual void save(QXmlStreamWriter &s);

    const QString& sourceName() const { return _source; }

    /** Returns true if this file is empty */
    virtual bool isEmpty() const;

    /** Reset to initial state of the source, just as though no data had been
     *  read and the file had just been opened.
     */
    virtual void reset();

    virtual void deleteDependents();

    virtual QString descriptionTip() const;

    /** Creates a list of curves without user interaction
    */
    virtual ObjectList<Object> autoCurves(ObjectStore&) { return ObjectList<Object>(); }

    PrimitiveList slavePrimitives;


    static bool isNonFileUrl(const QString &path);
    static QString cleanPath(QString abs_path);

  public Q_SLOTS:
    virtual void checkUpdate();

  Q_SIGNALS:
    void sourceUpdated(ObjectPtr sourceObject);
    void progress(int percent, const QString& message);


  protected:

    /** Is the object valid? */
    bool _valid;

    bool _reusable;

    bool _writable;

    /** The filename.  Populated by the base class constructor.  */
    QString _filename;

    /** an alias for the file: for example if the file were replaced at load time */
    QString _alternateFilename;

    //friend class DataSourcePlugin;

    /** The source type name. */
    QString _source;

    QSettings *_cfg;

    UpdateCheckType _updateCheckType;
    void resetFileWatcher();

    virtual QString _automaticDescriptiveName() const;
    void _initializeShortName();

    void setInterface(DataInterface<DataScalar>*);
    void setInterface(DataInterface<DataString>*);
    void setInterface(DataInterface<DataVector>*);
    void setInterface(DataInterface<DataMatrix>*);

    QList<IndexFieldProperties> _indexFieldProps;
  private:
    DataSource();

    DataInterface<DataScalar>* interf_scalar;
    DataInterface<DataString>* interf_string;
    DataInterface<DataVector>* interf_vector;
    DataInterface<DataMatrix>* interf_matrix;

    QFileSystemWatcher *_watcher;

    QColor _color;

    // NOTE: You must bump the version key if you add new member variables
    //       or change or add virtual functions.
};




class DataSourceList : public QList<DataSourcePtr> {
  public:
    DataSourceList() : QList<DataSourcePtr>() {}
    DataSourceList(const DataSourceList& x) : QList<DataSourcePtr>(x) {}
    virtual ~DataSourceList() {}

    virtual DataSourcePtr findName(const QString name) {
      for (DataSourceList::Iterator it = begin(); it != end(); ++it) {
        if ((*it)->Name() == name) {
          return *it;
        }
      }
      return 0;
    }

    virtual DataSourcePtr findFileName(const QString& x) {
      for (DataSourceList::Iterator it = begin(); it != end(); ++it) {
        if ((*it)->fileName() == x) {
          return *it;
        }
      }
      return 0;
    }

    // @since 1.1.0
    DataSourcePtr findReusableFileName(const QString& x) {
      for (DataSourceList::Iterator it = begin(); it != end(); ++it) {
        if ((*it)->reusable()) {
          if ((*it)->fileName() == x) {
            return *it;
          } else if ((*it)->alternateFilename() == x) {
            return *it;
          }
        }
      }
      return 0;
    }

    // @since 1.1.0
    QStringList fileNames() const {
      QStringList rc;
      for (DataSourceList::ConstIterator it = begin(); it != end(); ++it) {
        rc << (*it)->fileName();
      }
      return rc;
    }

};


// @since 1.1.0
class KSTCORE_EXPORT DataSourceConfigWidget : public QWidget
{
  Q_OBJECT

  public:
    explicit DataSourceConfigWidget(QSettings&); // will be reparented later
    virtual ~DataSourceConfigWidget();

    QSettings& settings() const;

    // If _instance is nonzero, then your settings are to be saved for this
    // particular instance of the source, as opposed to globally.
    void setInstance(DataSourcePtr inst);
    DataSourcePtr instance() const;
    bool hasInstance() const;

    // Check if the widget could be closed,
    // and the user has not entered invalid parameters.
    virtual bool isOkAcceptabe() const;

    virtual void setDialogParent(QDialog* parent) { setParent(parent); }

  public slots:
    virtual void load() = 0;
    virtual void save() = 0;
    virtual void cancel() {return;}

  private:
    DataSourcePtr _instance;
    QSettings& _cfg;
    friend class DataSource;
};


class KSTCORE_EXPORT ValidateDataSourceThread : public QObject, public QRunnable
{
  Q_OBJECT

  public:
    ValidateDataSourceThread(const QString& file, const int requestID);
    void run();

  Q_SIGNALS:
    void dataSourceValid(QString filename, int requestID);
    void dataSourceInvalid(int requestID);

  private:
    //ObjectStore *_store;
    QString _file;
    int _requestID;
};


}
#endif
// vim: ts=2 sw=2 et
