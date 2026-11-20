// SPDX-License-Identifier: GPL-3.0-or-later
//
// Preferences bound to engine_settings (ADR-0204): the controls follow the
// Report; a refused value shows the engine's reason and keeps the old one;
// nothing is sent before the engine has reported, or to an engine with no
// settings path; and ControlAdapter carries the set out and every Report in.
#include <cstdio>
#include <vector>

#include <QCoreApplication>
#include <QSignalSpy>

#include "control_adapter.h"
#include "preferences.h"
#include "sonora/api/fake_engine.h"
#include "sonora/api/fake_engine_settings.h"

using namespace sonora;
using namespace sonora::ui;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

// FakeEngine for everything else; the settings answered by the contract's
// fake store, the Report waiting for the next poll as on a socket.
class SettingsEngine final : public api::EngineControl {
public:
    bool connect(std::string& error) override { return engine_.connect(error); }
    const api::Hello& hello() const override { return engine_.hello(); }
    uint64_t send(const api::CommandRequest& r) override { return engine_.send(r); }
    uint64_t send(const api::ParameterChange& c) override { return engine_.send(c); }
    uint64_t send(const api::PluginParameterChange& c) override { return engine_.send(c); }
    uint64_t submit(const api::ModelRequest& r) override { return engine_.submit(r); }
    api::StateView& state() override { return engine_.state(); }
    uint64_t send_settings(const api::EngineSettingsSet& request) override {
        api::EngineSettingsSet s = request;
        s.seq = ++seq_;
        waiting_.push_back(store_.set(s));
        return s.seq;
    }
    void poll(api::Inbox& inbox) override {
        engine_.poll(inbox);
        for (const auto& r : waiting_) inbox.settings.push_back(r);
        waiting_.clear();
    }
    void announce() { waiting_.push_back(store_.report()); }
    const api::FakeEngineSettings& store() const { return store_; }

private:
    api::testing::FakeEngine engine_;
    api::FakeEngineSettings store_;
    std::vector<api::EngineSettingsReport> waiting_;
    uint64_t seq_ = 1000;
};

void controls_follow_the_report() {
    EngineSettingsControls m;
    api::FakeEngineSettings fake;
    int sent = 0;
    m.set_sender([&](const api::EngineSettingsSet& s) {
        ++sent;
        m.on_report(fake.set(s));
        return uint64_t{1};
    });

    // Before the first Report the other four values are unknown: a set would
    // overwrite them with this build's defaults, so nothing goes out.
    CHECK(!m.reported());
    CHECK(!m.set("automatch", "400"));
    CHECK(sent == 0 && !m.refusal().isEmpty());

    QSignalSpy changed(&m, &EngineSettingsControls::changed);
    m.on_report(fake.report());
    CHECK(m.reported() && m.refusal().isEmpty() && changed.count() == 1);
    CHECK(m.automatch() == "250 ms" && m.autosave() == "60 s" && m.backups() == "20");
    CHECK(m.device() == "system default" && m.buffer() == "default");

    CHECK(m.set("automatch", "400"));
    CHECK(m.settings().automatch_ms == 400 && m.refusal().isEmpty());
    // The field opens on the shown text; sent back as it is, it reads.
    CHECK(m.set("automatch", m.automatch()));
    CHECK(m.settings().automatch_ms == 400);
    CHECK(m.set("buffer", "256 frames") && m.settings().buffer_frames == 256);
    CHECK(m.set("autosave", "off") && m.settings().autosave_interval_s == 0);
    CHECK(m.set("device", "hw:UMC1820") && m.device() == "hw:UMC1820");
    CHECK(m.set("device", "system default") && m.settings().device_id.empty());

    // Sent, and the engine refuses: its reason shows, the old value stays,
    // and nothing was clamped on the way.
    const int before = sent;
    CHECK(m.set("automatch", "5"));
    CHECK(sent == before + 1);
    CHECK(m.settings().automatch_ms == 400);
    CHECK(m.refusal().contains("AutoMatch"));
    CHECK(fake.refusals() == 1);

    // Text that is no value is refused here, and the engine is not asked.
    CHECK(!m.set("buffer", "abc"));
    CHECK(sent == before + 1);
    CHECK(m.settings().buffer_frames == 256 && !m.refusal().isEmpty());
    CHECK(!m.set("automatch", ""));
    CHECK(!m.set("tempo", "120") && sent == before + 1);

    // A good value clears the last refusal.
    CHECK(m.set("backups", "5") && m.refusal().isEmpty() && m.backups() == "5");
    // The autosave copies kept (ADR-0303) are shown as the Report holds them
    // and sent whole like the others.
    CHECK(m.autosaveKeep() == "5");
    CHECK(m.set("autosavekeep", "none") && m.settings().autosave_keep == 0 &&
          m.autosaveKeep() == "none");
    CHECK(!m.set("autosavekeep", "many"));
}

void pending_is_said() {
    EngineSettingsControls m;
    api::EngineSettingsReport r;
    r.pending = api::kSettingsPendingSessionOpen | api::kSettingsPendingRestart;
    m.on_report(r);
    CHECK(m.pendingText().contains("session"));
    CHECK(m.pendingText().contains("engine next starts"));
    r.pending = 0;
    m.on_report(r);
    CHECK(m.pendingText().isEmpty());
}

void no_settings_path_is_said() {
    EngineSettingsControls m;
    m.set_sender([](const api::EngineSettingsSet&) { return uint64_t{0}; });
    m.on_report(api::EngineSettingsReport{});
    CHECK(!m.set("backups", "3"));
    CHECK(m.refusal().contains("no settings path"));
    CHECK(m.settings().backup_count == api::EngineSettings{}.backup_count);
}

void the_adapter_carries_sets_and_reports() {
    SettingsEngine backend;
    ControlAdapter adapter(backend);
    std::string error;
    CHECK(adapter.connect(error));
    EngineSettingsControls m;
    m.set_sender([&](const api::EngineSettingsSet& s) { return adapter.send_settings(s); });
    adapter.setSettingsSink([&](const api::EngineSettingsReport& r) { m.on_report(r); });

    std::vector<CommandOutcome> replies;
    backend.announce();   // the Report after Hello
    adapter.poll(replies);
    CHECK(m.reported() && m.settings().backup_count == 20);

    CHECK(m.set("backups", "9"));
    CHECK(m.settings().backup_count == 20);   // shown only once the Report answers
    adapter.poll(replies);
    CHECK(m.settings().backup_count == 9 && backend.store().held().backup_count == 9);

    CHECK(m.set("buffer", "8"));   // under the range: the engine refuses it
    adapter.poll(replies);
    CHECK(m.settings().buffer_frames == 0 && m.refusal().contains("buffer"));
    CHECK(backend.store().held().buffer_frames == 0);
}

}  // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    controls_follow_the_report();
    pending_is_said();
    no_settings_path_is_said();
    the_adapter_carries_sets_and_reports();
    if (failures != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("preferences engine settings: ok\n");
    return 0;
}
