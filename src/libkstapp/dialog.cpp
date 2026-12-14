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
#include "dialog.h"

#include <QDebug>

#include "dialogpage.h"
#include "dialogtab.h"
#include "updateserver.h"

#include <QAbstractButton>
#include <QAbstractSlider>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QComboBox>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHash>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMetaProperty>
#include <QPushButton>
#include <QScrollBar>
#include <QTimer>

namespace Kst {

namespace {
// Every dialog that registered an object with trackEdits().
QList<QPointer<Dialog>> &editors() {
  static QList<QPointer<Dialog>> list;
  return list;
}
}

Dialog::Dialog(QWidget *parent)
  : QDialog(parent), _allowApply(false) {

  setupUi(this);

  _saveAsDefault->hide();
  _applyToExisting->hide();

  extensionWidget()->hide();

  connect(_listWidget, SIGNAL(itemClicked(QListWidgetItem*)),
          this, SLOT(selectPageForItem(QListWidgetItem*)));

  connect(_buttonBox, SIGNAL(clicked(QAbstractButton*)),
          this, SLOT(buttonClicked(QAbstractButton*)));

  setAttribute(Qt::WA_DeleteOnClose);

  resize(minimumSizeHint());

}


Dialog::~Dialog() {
  if (_tracking) {
    watchInput(false);
    editors().removeAll(QPointer<Dialog>(this));
  }
}


void Dialog::addDialogPage(DialogPage *page, bool addMinSize) {
  connect(page, SIGNAL(modified()), this, SLOT(modified()));
  connect(this, SIGNAL(apply()), page, SIGNAL(apply()));
  QListWidgetItem *item = new QListWidgetItem(page->pageIcon(), page->pageTitle(), _listWidget);
  _listWidget->addItem(item);
  _stackedWidget->addWidget(page);
  _itemHash.insert(item, page);
  int itemWidth = _listWidget->visualItemRect(item).width() + 4;
  if (addMinSize && _listWidget->width() < itemWidth) {
    _listWidget->setMinimumSize(itemWidth, _listWidget->size().height());
  }
}


void Dialog::removeDialogPage(DialogPage *page) {
  disconnect(page, SIGNAL(modified()), this, SLOT(modified()));
  disconnect(this, SIGNAL(apply()), page, SIGNAL(apply()));
  QList<QListWidgetItem*> items = _listWidget->findItems(page->pageTitle(), Qt::MatchExactly);
  foreach (QListWidgetItem* item, items) {
    _itemHash.remove(item);
    _listWidget->takeItem(_listWidget->row(item));
    _stackedWidget->removeWidget(page);
  }
  resetListWidget();
}


void Dialog::resetListWidget() {
  int extraSize = _listWidget->width() - 100;
  _listWidget->setMaximumWidth(100);
  _listWidget->setMinimumWidth(100);
  if (extraSize > 0 ) {
     QList <int> splitterSize;
     splitterSize << 100;
     splitterSize << _splitter->sizes()[1] + extraSize;
     _splitter->setSizes(splitterSize);
  }
}


DialogPage* Dialog::getDialogPage(const QString& pageName) {
  QList<QListWidgetItem*> items = _listWidget->findItems(pageName, Qt::MatchExactly);
  if (!items.empty()) {
    return _itemHash.value(items[0]);
  }
  return 0;
}


void Dialog::selectDialogPage(DialogPage *page) {
  QList<QListWidgetItem*> items = _listWidget->findItems(page->pageTitle(), Qt::MatchExactly);
  foreach (QListWidgetItem* item, items) {
    _listWidget->setCurrentItem(item);
    selectPageForItem(item);
  }
}


void Dialog::setVisible(bool visible) {

  const bool wasVisible = isVisible();
  _listWidget->setVisible(_itemHash.count() > 1);
  _buttonBox->button(QDialogButtonBox::Apply)->setEnabled(false);

  QDialog::setVisible(visible);

  if (visible && !wasVisible && _tracking) {
    resetEditBase();
  }
}


QWidget *Dialog::leftCustomWidget() const {
  return _leftCustom;
}


QWidget *Dialog::rightCustomWidget() const {
  return _rightCustom;
}


QWidget *Dialog::topCustomWidget() const {
  return _topCustom;
}


QWidget *Dialog::bottomCustomWidget() const {
  return _bottomCustom;
}


QWidget *Dialog::extensionWidget() const {
  return _extensionWidget;
}


QDialogButtonBox *Dialog::buttonBox() const {
 return _buttonBox;
}


void Dialog::selectPageForItem(QListWidgetItem *item) {
  if (_itemHash.contains(item))
    _stackedWidget->setCurrentWidget(_itemHash.value(item));
}


void Dialog::buttonClicked(QAbstractButton *button) {
  QDialogButtonBox::StandardButton std = _buttonBox->standardButton(button);
  switch(std) {
  case QDialogButtonBox::Ok:
    if (!checkBeforeApply()) {
      break;
    }
    emit apply();
    resetEditBase();
    objectsChanged();
    emit ok();
    break;
  case QDialogButtonBox::Apply:
    if (!checkBeforeApply()) {
      break;
    }
    if (!_allowApply) {
      _buttonBox->button(QDialogButtonBox::Apply)->setEnabled(false);
    }
    emit apply();
    resetEditBase();
    objectsChanged();
    break;
  case QDialogButtonBox::Cancel:
    emit cancel();
    break;
  default:
    break;
  }
}


void Dialog::setAlwaysAllowApply(const bool allow) {
  _allowApply = allow;
  if (!allow) {
    _buttonBox->button(QDialogButtonBox::Apply)->setEnabled(false);
  }
}


void Dialog::modified() {
  _buttonBox->button(QDialogButtonBox::Apply)->setEnabled(true);
}


/***************************************************************************
 * Objects changed elsewhere while their edit dialog is open
 * (devel-docs/demodal_plan.md, step e).
 *
 * The dialog keeps the "base": the value of each of its input widgets at
 * the moment the user first touched the dialog (or at the last Apply, or the
 * last check).  A field whose widget no longer shows its base value was
 * edited here.  To find out what changed elsewhere the dialog reloads
 * itself from the object (reloadFromTarget(), the code that filled it when
 * it opened) and compares, field by field:
 *   - not edited here: keeps the object's new value (silent refresh);
 *   - edited here, not changed elsewhere: the edit is put back;
 *   - edited here and changed elsewhere to something else: the edit is put
 *     back, and a bar names the field and offers Reload / Keep my edits.
 * As untouched fields always show the object's values, Apply in effect
 * writes only the fields edited here.  This works on the widgets alone, so
 * every edit dialog gets it without code of its own beyond
 * reloadFromTarget() and targetGone().
 ***************************************************************************/

Dialog *Dialog::editorFor(QObject *target) {
  if (!target) {
    return nullptr;
  }
  for (const QPointer<Dialog> &d : editors()) {
    if (d && d->_target == target && !d->_gone) {
      return d;
    }
  }
  return nullptr;
}


bool Dialog::raiseEditorFor(QObject *target) {
  Dialog *d = editorFor(target);
  if (!d) {
    return false;
  }
  d->show();
  d->raise();
  d->activateWindow();
  return true;
}


DialogSignals *DialogSignals::self() {
  static DialogSignals *s = new DialogSignals(qApp);
  return s;
}


void Dialog::objectsChanged() {
  emit DialogSignals::self()->objectsChanged();
  editors().removeAll(QPointer<Dialog>());
  for (const QPointer<Dialog> &d : editors()) {
    if (d) {
      d->scheduleCheck();
    }
  }
}


void Dialog::trackEdits(QObject *target) {
  _target = target;
  if (!_tracking) {
    _tracking = true;
    editors().append(QPointer<Dialog>(this));
    // Asked for after edits by dialogs, scripts, the data manager, ...
    connect(UpdateServer::self(), &UpdateServer::objectListsChanged, this, [this]() { scheduleCheck(); });
  }
}


void Dialog::scheduleCheck() {
  if (!_tracking || _checkScheduled) {
    return;
  }
  _checkScheduled = true;
  // Coalesces bursts (a script setting many properties in a row).
  QTimer::singleShot(150, this, &Dialog::checkTarget);
}


void Dialog::checkTarget() {
  _checkScheduled = false;
  if (!_tracking || !isVisible() || _gone || !tracksTarget()) {
    return;
  }
  if (QApplication::activePopupWidget()) {
    // A combo box list or menu is open: try again once it is closed.
    scheduleCheck();
    return;
  }
  if (targetGone()) {
    showGoneBar();
    return;
  }
  const QList<QWidget *> conflicts = mergeFromTarget();
  if (!conflicts.isEmpty()) {
    showConflictBar(conflicts);
  }
}


bool Dialog::checkBeforeApply() {
  if (!_tracking || !tracksTarget()) {
    return true;
  }
  if (_gone || targetGone()) {
    showGoneBar();
    return false;
  }
  const QList<QWidget *> conflicts = mergeFromTarget();
  if (!conflicts.isEmpty()) {
    // Changed elsewhere since the last check: let the user decide first.
    showConflictBar(conflicts);
    return false;
  }
  return true;
}


void Dialog::resetEditBase() {
  if (!_tracking) {
    return;
  }
  _base = snapshot().value;
  _baseState = targetState();
  _theirs.clear();
  _conflicts.clear();
  if (_bar && !_gone) {
    _bar->hide();
  }
  _userTouched = false;
  watchInput(isVisible());
}


void Dialog::watchInput(bool on) {
  // Until the user's first input, the dialog's values are all the object's
  // (some fill in late, e.g. a data source's field list), so the base is
  // taken at that first input.  Watching the whole application only until
  // then keeps this cheap.
  if (on) {
    qApp->installEventFilter(this);
  } else {
    qApp->removeEventFilter(this);
  }
}


bool Dialog::eventFilter(QObject *watched, QEvent *event) {
  switch (event->type()) {
  case QEvent::KeyPress:
  case QEvent::MouseButtonPress:
  case QEvent::MouseButtonDblClick:
  case QEvent::Wheel:
  case QEvent::Drop:
    if (!_userTouched && watched->isWidgetType() && static_cast<QWidget *>(watched)->window() == this) {
      _base = snapshot().value;
      _userTouched = true;
      watchInput(false);
    }
    break;
  default:
    break;
  }
  return QDialog::eventFilter(watched, event);
}


void Dialog::changeEvent(QEvent *event) {
  QDialog::changeEvent(event);
  if (event->type() == QEvent::ActivationChange && isActiveWindow()) {
    // The user may have changed the object elsewhere and come back.
    scheduleCheck();
  }
}


// The value of an input widget: its USER property (QLineEdit text,
// QAbstractButton checked, QComboBox currentText, spin box value, ...),
// or a list widget's items.
void Dialog::collect(QWidget *w, Fields *fields) const {
  if (w == _bar || qobject_cast<QScrollBar *>(w)) {
    return;
  }
  if (QListWidget *list = qobject_cast<QListWidget *>(w)) {
    QVariantList items;
    for (int i = 0; i < list->count(); ++i) {
      items << QVariant(QStringList{list->item(i)->text(), list->item(i)->toolTip()});
    }
    fields->order << w;
    fields->value.insert(w, items);
    return;
  }
  if (QGroupBox *box = qobject_cast<QGroupBox *>(w)) {
    if (box->isCheckable()) {
      fields->order << w;
      fields->value.insert(w, box->isChecked());
    }
  } else {
    const QMetaProperty user = w->metaObject()->userProperty();
    if (user.isValid() && user.isWritable()) {
      QAbstractButton *button = qobject_cast<QAbstractButton *>(w);
      if (!button || button->isCheckable() || QByteArray(user.name()) != "checked") {
        fields->order << w;
        fields->value.insert(w, user.read(w));
      }
      return;   // a combo box's line edit, a spin box's, ...: part of it
    }
  }
  const QList<QWidget *> children = w->findChildren<QWidget *>(Qt::FindDirectChildrenOnly);
  for (QWidget *child : children) {
    collect(child, fields);
  }
}


Dialog::Fields Dialog::snapshot() const {
  Fields f;
  collect(_topCustom, &f);
  collect(_stackedWidget, &f);
  return f;
}


static void writeValue(QWidget *w, const QVariant &v) {
  if (QListWidget *list = qobject_cast<QListWidget *>(w)) {
    list->clear();
    for (const QVariant &item : v.toList()) {
      const QStringList parts = item.toStringList();
      QListWidgetItem *i = new QListWidgetItem(parts.value(0), list);
      i->setToolTip(parts.value(1));
    }
    return;
  }
  if (QGroupBox *box = qobject_cast<QGroupBox *>(w)) {
    if (box->isCheckable()) {
      box->setChecked(v.toBool());
      return;
    }
  }
  w->metaObject()->userProperty().write(w, v);
}


QList<QWidget *> Dialog::mergeFromTarget() {
  QList<QWidget *> conflicts;
  const QByteArray state = targetState();
  if (!state.isEmpty() && state == _baseState) {
    return conflicts;   // nothing changed elsewhere: leave the widgets alone
  }
  if (!_userTouched) {
    _base = snapshot().value;
  }
  const Fields mine = snapshot();

  // Keep the user's place in the line edit being typed in.
  QPointer<QLineEdit> edit = qobject_cast<QLineEdit *>(QApplication::focusWidget());
  if (edit && edit->window() != this) {
    edit = nullptr;
  }
  const int cursor = edit ? edit->cursorPosition() : 0;
  const int selStart = edit ? edit->selectionStart() : -1;
  const int selLength = edit ? edit->selectionLength() : 0;
  QPushButton *apply = _buttonBox->button(QDialogButtonBox::Apply);
  QPushButton *ok = _buttonBox->button(QDialogButtonBox::Ok);
  const bool applyOn = apply && apply->isEnabled();
  const bool okOn = ok && ok->isEnabled();

  reloadFromTarget();
  const Fields theirs = snapshot();

  bool edited = false;
  for (QWidget *w : theirs.order) {
    if (!mine.value.contains(w) || !_base.contains(w)) {
      continue;
    }
    const QVariant &m = mine.value.value(w);
    const QVariant &b = _base.value(w);
    const QVariant &t = theirs.value.value(w);
    if (m == b) {
      continue;   // not edited here: the object's value stays
    }
    edited = true;
    if (t != m) {
      writeValue(w, m);
      if (t != b) {
        conflicts << w;
        _theirs.insert(w, t);
      }
    }
  }
  _base = theirs.value;
  _baseState = state;

  if (edit && edit->hasFocus()) {
    if (selStart >= 0) {
      edit->setSelection(selStart, selLength);
    } else {
      edit->setCursorPosition(cursor);
    }
  }
  if (apply) {
    apply->setEnabled(applyOn || edited);
  }
  if (ok) {
    ok->setEnabled(okOn);
  }
  return conflicts;
}


QString Dialog::fieldName(QWidget *w) const {
  auto clean = [](QString s) {
    s.remove(QLatin1Char('&'));
    s = s.trimmed();
    if (s.endsWith(QLatin1Char(':'))) {
      s.chop(1);
    }
    return s;
  };
  QString name;
  const QList<QLabel *> labels = findChildren<QLabel *>();
  for (QWidget *p = w; p && p != this && name.isEmpty(); p = p->parentWidget()) {
    for (QLabel *l : labels) {
      if (l->buddy() == p && !l->text().isEmpty()) {
        name = clean(l->text());
        break;
      }
    }
  }
  if (name.isEmpty()) {
    if (QAbstractButton *b = qobject_cast<QAbstractButton *>(w)) {
      name = clean(b->text());
    } else if (QGroupBox *g = qobject_cast<QGroupBox *>(w)) {
      name = clean(g->title());
    }
  }
  if (name.isEmpty() && !w->toolTip().isEmpty()) {
    name = clean(w->toolTip());
  }
  if (name.isEmpty()) {
    name = w->objectName();
    while (name.startsWith(QLatin1Char('_'))) {
      name.remove(0, 1);
    }
  }
  // Which page: the same field name can be on several (x and y axis).
  QString where;
  for (QWidget *p = w->parentWidget(); p && p != this; p = p->parentWidget()) {
    if (DialogTab *tab = qobject_cast<DialogTab *>(p)) {
      where = clean(tab->tabTitle());
    }
    if (DialogPage *page = qobject_cast<DialogPage *>(p)) {
      const QString title = clean(page->pageTitle());
      if (!title.isEmpty() && title != where) {
        where = where.isEmpty() ? title : title + QStringLiteral(" / ") + where;
      }
      break;
    }
  }
  return where.isEmpty() ? name : where + QStringLiteral(": ") + name;
}


void Dialog::showConflictBar(const QList<QWidget *> &fields) {
  for (QWidget *w : fields) {
    if (!_conflicts.contains(QPointer<QWidget>(w))) {
      _conflicts << QPointer<QWidget>(w);
    }
  }
  if (!_bar) {
    _bar = new QFrame(this);
    _bar->setObjectName(QStringLiteral("_changedElsewhereBar"));
    static_cast<QFrame *>(_bar)->setFrameShape(QFrame::StyledPanel);
    _bar->setAutoFillBackground(true);
    QPalette pal = _bar->palette();
    pal.setColor(QPalette::Window, QColor(255, 236, 179));
    pal.setColor(QPalette::WindowText, Qt::black);
    _bar->setPalette(pal);
    QHBoxLayout *layout = new QHBoxLayout(_bar);
    _barText = new QLabel(_bar);
    _barText->setWordWrap(true);
    _barText->setObjectName(QStringLiteral("_changedElsewhereText"));
    _barReload = new QPushButton(tr("&Reload"), _bar);
    _barReload->setObjectName(QStringLiteral("_changedElsewhereReload"));
    _barKeep = new QPushButton(tr("&Keep my edits"), _bar);
    _barKeep->setObjectName(QStringLiteral("_changedElsewhereKeep"));
    layout->addWidget(_barText, 1);
    layout->addWidget(_barReload);
    layout->addWidget(_barKeep);
    connect(_barReload, &QPushButton::clicked, this, &Dialog::reloadConflicts);
    connect(_barKeep, &QPushButton::clicked, this, &Dialog::keepEdits);
    gridLayout->addWidget(_bar, 2, 0, 1, 4);
  }
  QStringList names;
  for (const QPointer<QWidget> &w : _conflicts) {
    if (w) {
      names << fieldName(w);
    }
  }
  names.removeDuplicates();
  _barText->setText(tr("Changed elsewhere (by a script or another window) since you edited it here: %1. "
                       "Apply will keep your values.")
                      .arg(names.join(QStringLiteral(", "))));
  _barReload->show();
  _barKeep->show();
  _bar->show();
}


void Dialog::showGoneBar() {
  _gone = true;
  showConflictBar(QList<QWidget *>());
  _barText->setText(tr("This object has been deleted (by a script or another window); "
                       "there is nothing left to apply changes to."));
  _barReload->hide();
  _barKeep->hide();
  _stackedWidget->setEnabled(false);
  _topCustom->setEnabled(false);
  if (QPushButton *b = _buttonBox->button(QDialogButtonBox::Ok)) {
    b->setEnabled(false);
  }
  if (QPushButton *b = _buttonBox->button(QDialogButtonBox::Apply)) {
    b->setEnabled(false);
  }
  watchInput(false);
}


void Dialog::reloadConflicts() {
  for (const QPointer<QWidget> &w : _conflicts) {
    if (w && _theirs.contains(w)) {
      writeValue(w, _theirs.value(w));
    }
  }
  _theirs.clear();
  _conflicts.clear();
  _bar->hide();
}


void Dialog::keepEdits() {
  _theirs.clear();
  _conflicts.clear();
  _bar->hide();
}

}

// vim: ts=2 sw=2 et
