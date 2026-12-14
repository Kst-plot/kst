// SPDX-License-Identifier: GPL-2.0-or-later
//
// A basic plugin whose algorithm fails logs the failure, with its reason, when it starts or
// changes, not on every update (devel-docs/messages_plan.md, 4.2): it used to log an error on
// every update, several times a second with streaming data, without the reason.

#include <QtTest>

#include "basicplugin.h"
#include "debug.h"
#include "editablevector.h"
#include "objectstore.h"

namespace {

class FailingPlugin : public Kst::BasicPlugin {
  public:
    bool fail = true;
    QString reason;

    bool algorithm() override {
      _errorString = reason;
      if (!fail) {
        outputVector("Y")->resize(1, false);
      }
      return !fail;
    }
    QStringList inputVectorList() const override { return {"X"}; }
    QStringList inputScalarList() const override { return {}; }
    QStringList inputStringList() const override { return {}; }
    QStringList outputVectorList() const override { return {"Y"}; }
    QStringList outputScalarList() const override { return {}; }
    QStringList outputStringList() const override { return {}; }
    void change(Kst::DataObjectConfigWidget *) override {}

  protected:
    explicit FailingPlugin(Kst::ObjectStore *store) : Kst::BasicPlugin(store) {}
    QString _automaticDescriptiveName() const override { return QStringLiteral("failing"); }
    friend class Kst::ObjectStore;
};

int errorsSince(int before, QString *last = nullptr) {
  int n = 0;
  const QList<Kst::Debug::LogMessage> m = Kst::Debug::self()->messages();
  for (int i = before; i < m.size(); ++i) {
    if (m[i].level == Kst::Debug::Error) {
      ++n;
      if (last) {
        *last = m[i].msg;
      }
    }
  }
  return n;
}

}

class TestBasicPluginLog : public QObject {
  Q_OBJECT

private Q_SLOTS:
  void failureLoggedOnce() {
    Kst::ObjectStore store;
    Kst::EditableVectorPtr x = store.createObject<Kst::EditableVector>();
    x->resize(4);
    Kst::SharedPtr<FailingPlugin> p = store.createObject<FailingPlugin>();
    p->setInputVector("X", x);
    p->setOutputVector("Y", "y");

    auto update = [&p]() {
      p->writeLock();
      p->internalUpdate();
      p->unlock();
    };

    const int before = Kst::Debug::self()->logLength();
    p->reason = "Input vector sizes do not match";
    for (int i = 0; i < 10; ++i) {
      update();
    }
    QString last;
    QCOMPARE(errorsSince(before, &last), 1);
    QVERIFY2(last.contains(p->Name()) && last.contains("Input vector sizes do not match"), qPrintable(last));

    // A different failure is logged once more.
    p->reason = "Input frequencies are invalid";
    update();
    update();
    QCOMPARE(errorsSince(before, &last), 2);
    QVERIFY(last.contains("Input frequencies are invalid"));

    // Working again: a notice; a later failure is logged again.
    p->fail = false;
    const int beforeOk = Kst::Debug::self()->logLength();
    update();
    QCOMPARE(Kst::Debug::self()->logLength(), beforeOk + 1);
    QCOMPARE(Kst::Debug::self()->messages().last().level, Kst::Debug::Notice);
    update();
    QCOMPARE(Kst::Debug::self()->logLength(), beforeOk + 1);
    p->fail = true;
    update();
    QCOMPARE(errorsSince(before), 3);
  }
};

QTEST_GUILESS_MAIN(TestBasicPluginLog)
#include "testbasicpluginlog.moc"
