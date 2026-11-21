// SPDX-License-Identifier: GPL-3.0-or-later
//
// Settings > Assistant (claude.assistant, slice U3): off by default, the
// model name's limits, and "What is sent", which builds the request body and
// nothing else: no transport call.
#include <QGuiApplication>
#include <QTest>
#include <chrono>
#include <cstdio>
#include <string>

#include "assistant_page.h"
#include "assistant_rig.h"
#include "assistant_runner.h"
#include "features_source.h"
#include "sonora/assistant/key_store.h"

using namespace sonora;
using namespace sonora::ui;
using namespace assistant_rig;

namespace {

int failures = 0;

struct Rig {
    MemoryAssistantPrefs prefs;
    assistant::MemoryKeyStore keys;
    assistant::FakeTransport transport;
    int built = 0;
    AssistantRunner runner{
        prefs, keys, [this](const std::string&) -> std::unique_ptr<assistant::HttpTransport> {
            ++built;
            return std::make_unique<Forward>(transport);
        }};
    int asked = 0;
    std::uint64_t next_seq = 0;
    FeaturesSource features{[this]() -> std::uint64_t {
        ++asked;
        return ++next_seq;
    }};
    std::string intent = "vocal forward";
    AssistantSettingsModel page{
        AssistantSettingsModel::Hooks{[this]() { return intent; }},
        runner, features};

    void engine_says(bool ok, const std::string& text) {
        CommandOutcome r;
        r.seq = next_seq;
        r.command = api::kCommandMixFeatures;
        r.result = ok ? DispatchResult::Ok : DispatchResult::Failed;
        r.message = text;
        features.on_reply(r);
    }
};

void a_fresh_profile_is_off() {
    Rig r;
    CHECK(!r.page.enabled());
    CHECK(r.page.offLine() == "Claude is off (Settings)");
    CHECK(r.page.modelName() == kDefaultAssistantModel);
    CHECK(r.page.switchLabel() ==
          "Use Claude (sends track and insert names and measurements, never audio)");
    CHECK(!r.page.sheetOpen());
}

void the_switch_is_saved() {
    Rig r;
    r.page.setEnabled(true);
    CHECK(r.page.enabled() && r.prefs.enabled() && r.page.offLine().isEmpty());
    r.page.setEnabled(false);
    CHECK(!r.prefs.enabled());
}

void the_model_name_has_limits() {
    Rig r;
    r.page.setModelName("");
    CHECK(!r.page.modelRefusal().isEmpty() && r.page.modelName() == kDefaultAssistantModel);
    r.page.setModelName(QString(65, QLatin1Char('m')));
    CHECK(!r.page.modelRefusal().isEmpty() && r.page.modelName() == kDefaultAssistantModel);
    r.page.setModelName("  a-model  ");
    CHECK(r.page.modelRefusal().isEmpty() && r.page.modelName() == "a-model");
    CHECK(r.prefs.model() == "a-model");
}

void what_is_sent_is_a_dry_run_that_calls_nothing() {
    Rig r;
    r.page.showSent();
    // No Suggest has run: the engine is asked for the features, nobody else.
    CHECK(r.page.sheetOpen() && r.page.sheetBusy() && r.asked == 1);
    r.engine_says(true, features(session()));
    CHECK(!r.page.sheetBusy() && r.page.sheetError().isEmpty());
    CHECK(r.page.sheetBody().contains("\"name\": \"Vox\""));
    CHECK(r.page.sheetBody().contains("vocal forward"));   // the intent in the field now
    CHECK(r.page.sheetSize().startsWith("Size ") && r.page.sheetSize().endsWith(" KiB of 64 KiB"));
    CHECK(!r.page.sheetOverCap());
    // Nothing was sent.
    CHECK(r.transport.calls() == 0 && r.built == 0);
    // Nothing that leaves the machine but names and numbers.
    CHECK(!r.page.sheetBody().contains("path") && !r.page.sheetBody().contains("samples"));
    r.page.closeSent();
    CHECK(!r.page.sheetOpen());
}

void what_is_sent_uses_the_last_suggests_bundle() {
    Rig r;
    // A Suggest asked the runner with the switch off: nothing was sent, but
    // the bundle it built is the last one.
    r.runner.ask(features(session()), "less mud", session());
    r.intent = "something typed since";
    r.page.showSent();
    CHECK(r.asked == 0 && !r.page.sheetBusy());
    CHECK(r.page.sheetBody().contains("less mud") && !r.page.sheetBody().contains("something typed"));
    // A new session forgets it.
    r.page.closeSent();
    r.runner.forget_last();
    r.page.showSent();
    CHECK(r.asked == 1 && r.page.sheetBusy());
}

void a_refusing_engine_is_said() {
    Rig r;
    r.page.showSent();
    r.engine_says(false, "unknown command");
    CHECK(r.page.sheetBody().isEmpty());
    CHECK(r.page.sheetError() == "Nothing to show: unknown command");
}

void a_session_over_the_cap_says_it_would_not_be_asked() {
    Rig r;
    assistant::FeatureBundle b;
    b.base_revision = 1;
    b.sample_rate = 48000.0;
    for (int i = 0; i < 400; ++i) {
        assistant::TrackFeatures t;
        t.track_id = static_cast<std::uint64_t>(i + 1);
        t.name = std::string(250, 'x');
        b.tracks.push_back(t);
    }
    std::string json;
    std::string err;
    CHECK(assistant::encode_bundle_json(b, json, err));
    r.page.showSent();
    r.engine_says(true, json);
    CHECK(r.page.sheetOverCap() && r.page.sheetBody().isEmpty());
    CHECK(r.page.sheetSize() == "Too large: Claude would not be asked");
}

void closing_the_sheet_drops_a_late_answer() {
    Rig r;
    r.page.showSent();
    r.page.closeSent();
    r.engine_says(true, features(session()));
    CHECK(!r.page.sheetOpen() && r.page.sheetBody().isEmpty());
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    a_fresh_profile_is_off();
    the_switch_is_saved();
    the_model_name_has_limits();
    what_is_sent_is_a_dry_run_that_calls_nothing();
    what_is_sent_uses_the_last_suggests_bundle();
    a_refusing_engine_is_said();
    a_session_over_the_cap_says_it_would_not_be_asked();
    closing_the_sheet_drops_a_late_answer();
    if (failures == 0) std::printf("test_ui_assistant_page: all passed\n");
    return failures == 0 ? 0 : 1;
}
