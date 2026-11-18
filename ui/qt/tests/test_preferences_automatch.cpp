// SPDX-License-Identifier: GPL-3.0-or-later
#include <QtTest>

#include "automatch_preference.h"
#include "sonora/api/fake_automatch.h"

using namespace sonora;

namespace {
class StoreSender : public ui::AutomatchSender {
public:
    bool send(const std::string& bytes, std::string& error) override {
        return store.apply(bytes, error);
    }
    api::FakeAutomatchStore store;
};
}  // namespace

class AutomatchPreferenceTest : public QObject {
    Q_OBJECT
private slots:
    void range_enforced() {
        StoreSender s;
        ui::AutomatchPreference p(s);
        QCOMPARE(p.ms(), 250u);
        QVERIFY(!p.set_ms(9));
        QVERIFY(!p.set_ms(5001));
        QVERIFY(!p.last_error().empty());
        QCOMPARE(p.ms(), 250u);
        QCOMPARE(s.store.applied(), 0u);
        QVERIFY(p.set_ms(10));
        QVERIFY(p.set_ms(5000));
    }
    void sent_on_change_and_hello() {
        StoreSender s;
        ui::AutomatchPreference p(s);
        QVERIFY(p.set_ms(400));
        QCOMPARE(s.store.ms(), 400u);
        s.store = api::FakeAutomatchStore();  // engine restarted
        QVERIFY(p.hello());
        QCOMPARE(s.store.ms(), 400u);
    }
    void engine_refusal_reverts() {
        struct Refuse : ui::AutomatchSender {
            bool send(const std::string&, std::string& e) override {
                e = "no";
                return false;
            }
        } r;
        ui::AutomatchPreference p(r);
        QVERIFY(!p.set_ms(500));
        QCOMPARE(p.ms(), 250u);
        QCOMPARE(QString::fromStdString(p.last_error()), QString("no"));
    }
    void glide_uses_preference() {
        StoreSender s;
        ui::AutomatchPreference p(s);
        QCOMPARE(p.glide_ms(), 250u);
        p.set_ms(1200);
        QCOMPARE(p.glide_ms(), 1200u);
        p.set_ms(1);
        QCOMPARE(p.glide_ms(), 1200u);
    }
};

QTEST_APPLESS_MAIN(AutomatchPreferenceTest)
#include "test_preferences_automatch.moc"
