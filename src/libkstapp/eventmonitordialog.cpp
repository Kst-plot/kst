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

#include "eventmonitordialog.h"

#include "dialogpage.h"
#include "editmultiplewidget.h"

#include "datacollection.h"
#include "document.h"
#include "objectstore.h"
#include "expressioncheck.h"
#include "enodes.h"
#include "updateserver.h"

#include "eventmonitorentry.h"
#include "updatemanager.h"

namespace Kst {

EventMonitorTab::EventMonitorTab(QWidget *parent)
  : DataTab(parent), _logLevelDirty(false), _store(0L) {

  setupUi(this);
  setTabTitle(tr("Event Monitor"));

  // Bad expressions are refused here, with a message saying what is wrong
  // (devel-docs/messages_plan.md, 4.1).
  _eventCheck = new ExpressionCheck(_equation, _equationMessage,
                                    [this](const QString &text, QString *message) {
    return !_store || Equations::check(_store, text, message);
  });
  connect(UpdateServer::self(), &UpdateServer::objectListsChanged, this, [this]() {
    _eventCheck->refresh();
    emit optionsChanged();
  });

  connect(_equation, SIGNAL(textChanged(QString)), this, SLOT(selectionChanged()));
  connect(_equationOperator, SIGNAL(currentTextChanged(QString)), this, SLOT(equationOperatorUpdate(QString)));
  connect(_vectorSelector, SIGNAL(selectionChanged(QString)), this, SLOT(equationUpdate(QString)));
  connect(_scalarSelector, SIGNAL(selectionChanged(QString)), this, SLOT(equationUpdate(QString)));

  connect(_debugLog, SIGNAL(toggled(bool)), this, SIGNAL(modified()));
  connect(_emailNotify, SIGNAL(toggled(bool)), this, SIGNAL(modified()));
  connect(_ELOGNotify, SIGNAL(toggled(bool)), this, SIGNAL(modified()));
  connect(_executeScript, SIGNAL(toggled(bool)), this, SIGNAL(modified()));

  connect(_equation, SIGNAL(textChanged(QString)), this, SIGNAL(modified()));
  connect(_description, SIGNAL(textChanged(QString)), this, SIGNAL(modified()));
  connect(_emailRecipients, SIGNAL(textChanged(QString)), this, SIGNAL(modified()));
  connect(_script, SIGNAL(textChanged()), this, SIGNAL(modified()));

  connect(_debugLogNotice, SIGNAL(clicked()), this, SIGNAL(modified()));
  connect(_debugLogWarning, SIGNAL(clicked()), this, SIGNAL(modified()));
  connect(_debugLogError, SIGNAL(clicked()), this, SIGNAL(modified()));

  connect(_debugLogNotice, SIGNAL(clicked()), this, SLOT(logLevelChanged()));
  connect(_debugLogWarning, SIGNAL(clicked()), this, SLOT(logLevelChanged()));
  connect(_debugLogError, SIGNAL(clicked()), this, SLOT(logLevelChanged()));
}


EventMonitorTab::~EventMonitorTab() {
}


void EventMonitorTab::selectionChanged() {
  emit optionsChanged();
}

void EventMonitorTab::equationUpdate(const QString& string) {
  QString equation = _equation->text();
  equation += '[' + string + ']';
  _equation->setText(equation);
}

void EventMonitorTab::equationOperatorUpdate(const QString& string) {
  QString equation = _equation->text();
  equation += string;
  _equation->setText(equation);
}

void EventMonitorTab::logLevelChanged() {
  _logLevelDirty = true;
}


void EventMonitorTab::resetLogLevelDirty() {
  _logLevelDirty = false;
}


QString EventMonitorTab::script() const {
  return _script->toPlainText();
}


bool EventMonitorTab::scriptDirty() const {
  return !_script->toPlainText().isEmpty();
}


void EventMonitorTab::setScript(const QString script) {
  return _script->setText(script);
}


QString EventMonitorTab::kstEvent() const {
  return _equation->text();
}


bool EventMonitorTab::eventDirty() const {
  return !_equation->text().isEmpty();
}


bool EventMonitorTab::eventValid(bool emptyAllowed) const {
  return _eventCheck->isValid(emptyAllowed);
}


void EventMonitorTab::setEvent(const QString event) {
  return _equation->setText(event);
}


QString EventMonitorTab::description() const {
  return _description->text();
}


bool EventMonitorTab::descriptionDirty() const {
  return !_description->text().isEmpty();
}


void EventMonitorTab::setDescription(const QString description) {
  return _description->setText(description);
}


QString EventMonitorTab::emailRecipients() const {
  return _emailRecipients->text();
}


bool EventMonitorTab::emailRecipientsDirty() const {
  return !_emailRecipients->text().isEmpty();
}


void EventMonitorTab::setEmailRecipients(const QString emailRecipients) {
  return _emailRecipients->setText(emailRecipients);
}


Debug::LogLevel EventMonitorTab::logLevel() const {
  if (_debugLogNotice->isChecked()) {
    return Debug::Notice;
  } else if (_debugLogWarning->isChecked()) {
    return Debug::Warning;
  } else {
    return Debug::Error;
  }
}


bool EventMonitorTab::logLevelDirty() const {
  return _logLevelDirty;
}


void EventMonitorTab::setLogLevel(const Debug::LogLevel logLevel) {
  switch (logLevel) {
    case Debug::Notice:
      _debugLogNotice->setChecked(true);
      break;
    case Debug::Warning:
      _debugLogWarning->setChecked(true);
      break;
    case Debug::Error:
      _debugLogError->setChecked(true);
      break;
    default:
      break;
  }
  resetLogLevelDirty();
}


bool EventMonitorTab::logDebug() const {
  return _debugLog->isChecked();
}


bool EventMonitorTab::logDebugDirty() const {
  return _debugLog->checkState() != Qt::PartiallyChecked;
}


void EventMonitorTab::setLogDebug(const bool logDebug) {
  return _debugLog->setChecked(logDebug);
}


bool EventMonitorTab::logEMail() const {
  return _emailNotify->isChecked();
}


bool EventMonitorTab::logEMailDirty() const {
  return _emailNotify->checkState() != Qt::PartiallyChecked;
}


void EventMonitorTab::setLogEMail(const bool logEMail) {
  return _emailNotify->setChecked(logEMail);
}


bool EventMonitorTab::logELOG() const {
  return _ELOGNotify->isChecked();
}


bool EventMonitorTab::logELOGDirty() const {
  return _ELOGNotify->checkState() != Qt::PartiallyChecked;
}


void EventMonitorTab::setLogELOG(const bool logELOG) {
  return _ELOGNotify->setChecked(logELOG);
}


void EventMonitorTab::setObjectStore(ObjectStore *store) {
  _store = store;
  _vectorSelector->setObjectStore(store);
  _scalarSelector->setObjectStore(store);
}


void EventMonitorTab::clearTabValues() {
  _equation->clear();
  _emailRecipients->clear();
  _description->clear();
  _script->clear();
  _executeScript->setCheckState(Qt::PartiallyChecked);
  _ELOGNotify->setCheckState(Qt::PartiallyChecked);
  _emailNotify->setCheckState(Qt::PartiallyChecked);
  _debugLog->setCheckState(Qt::PartiallyChecked);
  resetLogLevelDirty();
}


EventMonitorDialog::EventMonitorDialog(ObjectPtr dataObject, QWidget *parent)
  : DataDialog(dataObject, parent) {

  if (editMode() == Edit)
    setWindowTitle(tr("Edit Event Monitor"));
  else
    setWindowTitle(tr("New Event Monitor"));

  _eventMonitorTab = new EventMonitorTab(this);
  addDataTab(_eventMonitorTab);

  if (editMode() == Edit) {
    configureTab(dataObject);
  }

  connect(_eventMonitorTab, SIGNAL(optionsChanged()), this, SLOT(updateButtons()));
  connect(this, SIGNAL(editMultipleMode()), this, SLOT(editMultipleMode()));
  connect(this, SIGNAL(editSingleMode()), this, SLOT(editSingleMode()));

  connect(_eventMonitorTab, SIGNAL(modified()), this, SLOT(modified()));
  updateButtons();
}


EventMonitorDialog::~EventMonitorDialog() {
}


// QString EventMonitorDialog::tagString() const {
//   return DataDialog::tagString();
// }


void EventMonitorDialog::editMultipleMode() {
  _eventMonitorTab->clearTabValues();
}


void EventMonitorDialog::editSingleMode() {
   configureTab(dataObject());
}


void EventMonitorDialog::configureTab(ObjectPtr object) {
  if (EventMonitorEntryPtr eventMonitorEntry = kst_cast<EventMonitorEntry>(object)) {
    _eventMonitorTab->setScript(eventMonitorEntry->scriptCode());
    _eventMonitorTab->setEvent(eventMonitorEntry->kstEvent());
    _eventMonitorTab->setDescription(eventMonitorEntry->description());
    _eventMonitorTab->setLogLevel(eventMonitorEntry->level());
    _eventMonitorTab->setLogDebug(eventMonitorEntry->logDebug());
    _eventMonitorTab->setLogEMail(eventMonitorEntry->logEMail());
    _eventMonitorTab->setLogELOG(eventMonitorEntry->logELOG());
    _eventMonitorTab->setEmailRecipients(eventMonitorEntry->eMailRecipients());
    if (_editMultipleWidget) {
      EventMonitorEntryList objects = _document->objectStore()->getObjects<EventMonitorEntry>();
      _editMultipleWidget->clearObjects();
      foreach(EventMonitorEntryPtr object, objects) {
        _editMultipleWidget->addObject(object->Name(), object->descriptionTip());
      }
    }
  }
}


void EventMonitorDialog::updateButtons() {
  _buttonBox->button(QDialogButtonBox::Ok)->setEnabled(dialogValid());
}


bool EventMonitorDialog::dialogValid() const {
  return _eventMonitorTab->eventValid(editMode() == EditMultiple);
}


ObjectPtr EventMonitorDialog::createNewDataObject() {
  Q_ASSERT(_document && _document->objectStore());
  EventMonitorEntryPtr eventMonitor = _document->objectStore()->createObject<EventMonitorEntry>();

  eventMonitor->setScriptCode(_eventMonitorTab->script());
  eventMonitor->setEvent(_eventMonitorTab->kstEvent());
  eventMonitor->setDescription(_eventMonitorTab->description());
  eventMonitor->setLevel(_eventMonitorTab->logLevel());
  eventMonitor->setLogDebug(_eventMonitorTab->logDebug());
  eventMonitor->setLogEMail(_eventMonitorTab->logEMail());
  eventMonitor->setLogELOG(_eventMonitorTab->logELOG());
  eventMonitor->setEMailRecipients(_eventMonitorTab->emailRecipients());

  eventMonitor->reparse();

  eventMonitor->writeLock();
  eventMonitor->registerChange();
  eventMonitor->unlock();

  return ObjectPtr(eventMonitor.data());
}


ObjectPtr EventMonitorDialog::editExistingDataObject() const {
  if (EventMonitorEntryPtr eventMonitor = kst_cast<EventMonitorEntry>(dataObject())) {
    if (editMode() == EditMultiple) {
      QStringList objects = _editMultipleWidget->selectedObjects();
      foreach (const QString &objectName, objects) {
        EventMonitorEntryPtr eventMonitor = kst_cast<EventMonitorEntry>(_document->objectStore()->retrieveObject(objectName));
        if (eventMonitor) {
          const QString script = _eventMonitorTab->scriptDirty() ? _eventMonitorTab->script() : eventMonitor->scriptCode();
          const QString event = _eventMonitorTab->eventDirty() ? _eventMonitorTab->kstEvent() : eventMonitor->kstEvent();
          const QString description = _eventMonitorTab->descriptionDirty() ? _eventMonitorTab->description() : eventMonitor->description();
          const QString emailRecipients = _eventMonitorTab->emailRecipientsDirty() ? _eventMonitorTab->emailRecipients() : eventMonitor->eMailRecipients();
          const Debug::LogLevel logLevel = _eventMonitorTab->logLevelDirty() ?  _eventMonitorTab->logLevel() : eventMonitor->level();
          const bool logDebug = _eventMonitorTab->logDebugDirty() ?  _eventMonitorTab->logDebug() : eventMonitor->logDebug();
          const bool logEMail = _eventMonitorTab->logEMailDirty() ?  _eventMonitorTab->logEMail() : eventMonitor->logEMail();
          const bool logELOG = _eventMonitorTab->logELOGDirty() ?  _eventMonitorTab->logELOG() : eventMonitor->logELOG();

          eventMonitor->writeLock();
          eventMonitor->setScriptCode(script);
          eventMonitor->setEvent(event);
          eventMonitor->setDescription(description);
          eventMonitor->setLevel(logLevel);
          eventMonitor->setLogDebug(logDebug);
          eventMonitor->setLogEMail(logEMail);
          eventMonitor->setLogELOG(logELOG);
          eventMonitor->setEMailRecipients(emailRecipients);

          eventMonitor->reparse();
          eventMonitor->registerChange();
          eventMonitor->unlock();
        }
      }
    } else {
      eventMonitor->writeLock();
      eventMonitor->setScriptCode(_eventMonitorTab->script());
      eventMonitor->setEvent(_eventMonitorTab->kstEvent());
      eventMonitor->setDescription(_eventMonitorTab->description());
      eventMonitor->setLevel(_eventMonitorTab->logLevel());
      eventMonitor->setLogDebug(_eventMonitorTab->logDebug());
      eventMonitor->setLogEMail(_eventMonitorTab->logEMail());
      eventMonitor->setLogELOG(_eventMonitorTab->logELOG());
      eventMonitor->setEMailRecipients(_eventMonitorTab->emailRecipients());

      eventMonitor->reparse();

      eventMonitor->registerChange();
      eventMonitor->unlock();
    }
  }
  return dataObject();}



void EventMonitorDialog::configureFromObject() {
  configureTab(dataObject());
}

}

// vim: ts=2 sw=2 et
