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

#ifndef DIALOG_H
#define DIALOG_H

#include <QDialog>
#include <QHash>
#include <QPointer>
#include <QVariant>

#include "kstcore_export.h"
#include "kstapp_export.h"

#include "ui_dialog.h"

class QLabel;
class QPushButton;

namespace Kst {

class DialogPage;

// Dialog::objectsChanged() as a signal, for others that want to know (the
// IPC server's notifications).
class KSTAPP_EXPORT DialogSignals : public QObject
{
  Q_OBJECT
  public:
    static DialogSignals *self();
  Q_SIGNALS:
    void objectsChanged();
  private:
    using QObject::QObject;
};

class Dialog : public QDialog, public Ui::Dialog
{
  Q_OBJECT
  public:
    friend class DialogSI;
    explicit Dialog(QWidget *parent = 0);
    virtual ~Dialog();

    // Edit dialogs and objects changed elsewhere (devel-docs/demodal_plan.md,
    // step e).  An edit dialog registers the object (a Kst::Object or a
    // ViewItem) it edits with trackEdits().  There is at most one such dialog
    // per object: editorFor() finds it, so that opening the editor again
    // raises the open one.
    static Dialog *editorFor(QObject *target);
    // Shows and raises the open editor of target; false if there is none.
    static bool raiseEditorFor(QObject *target);
    // Something may have changed or deleted objects from outside these
    // dialogs (a script, another dialog, the data manager, undo): every
    // open editor checks its object soon.  Cheap; call it freely.
    static void objectsChanged();

    void addDialogPage(DialogPage *page, bool addMinSize = true);
    void removeDialogPage(DialogPage *page);
    DialogPage* getDialogPage(const QString &pageName);
    void selectDialogPage(DialogPage *page);

    void setAlwaysAllowApply(const bool allow);

    // dialogs should implement the following if
    // they have validation threads that scripting
    // needs to wait for.

  Q_SIGNALS:
    void ok();
    void apply();
    void cancel();

  protected:
    void setVisible(bool visible);
    void changeEvent(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

    // Registers this dialog as the editor of target (see editorFor()).
    void trackEdits(QObject *target);
    QObject *trackedTarget() const { return _target; }
    // Whether the dialog now edits its one tracked object (not a new object,
    // not "edit multiple").
    virtual bool tracksTarget() const { return _target != nullptr; }
    // The object was deleted.
    virtual bool targetGone() const { return _target == nullptr; }
    // Puts the object's current settings into the dialog's widgets, as when
    // the dialog was opened.
    virtual void reloadFromTarget() {}
    // Something that changes whenever the object's settings change (empty:
    // unknown, so the dialog always reloads to compare).  Lets a check that
    // finds nothing changed leave the widgets alone.
    virtual QByteArray targetState() const { return QByteArray(); }
    // Field values the dialog now regards as the object's: called after the
    // dialog applied its values.
    void resetEditBase();

    QWidget *leftCustomWidget() const;
    QWidget *rightCustomWidget() const;
    QWidget *topCustomWidget() const;
    QWidget *bottomCustomWidget() const;
    QWidget *extensionWidget() const;
    QDialogButtonBox *buttonBox() const;

  private Q_SLOTS:
    void selectPageForItem(QListWidgetItem *item);
    void buttonClicked(QAbstractButton *button);
    void modified();
    void checkTarget();
    void reloadConflicts();
    void keepEdits();

  private:
    void resetListWidget();
    void scheduleCheck();
    // Returns false if Apply must not go ahead.
    bool checkBeforeApply();
    // Compares the object with the dialog; see dialog.cpp.  Returns the
    // fields edited here that were also changed elsewhere.
    QList<QWidget *> mergeFromTarget();
    struct Fields {
      QList<QWidget *> order;
      QHash<QWidget *, QVariant> value;
    };
    Fields snapshot() const;
    void collect(QWidget *w, Fields *fields) const;
    QString fieldName(QWidget *w) const;
    void showConflictBar(const QList<QWidget *> &fields);
    void showGoneBar();
    void watchInput(bool on);

    QPointer<QObject> _target;
    bool _tracking = false;
    bool _gone = false;
    bool _checkScheduled = false;
    bool _userTouched = false;   // input since the last time the base was set
    QHash<QWidget *, QVariant> _base;
    QByteArray _baseState;
    QHash<QWidget *, QVariant> _theirs;   // conflicting fields: the object's values
    QList<QPointer<QWidget>> _conflicts;
    QWidget *_bar = nullptr;
    QLabel *_barText = nullptr;
    QPushButton *_barReload = nullptr;
    QPushButton *_barKeep = nullptr;

    QHash<QListWidgetItem*, DialogPage*> _itemHash;
    bool _allowApply;
};

}

#endif

// vim: ts=2 sw=2 et
