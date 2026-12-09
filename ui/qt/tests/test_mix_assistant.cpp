// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix Assistant window's model (claude.assistant, slice U2), state by
// state (docs/design/mix-assistant-window.md section 6), against FakeEngine's
// scripted plan and features and a FakeTransport. No test opens a socket or
// needs a key; the audio thread is never involved.
#include <QGuiApplication>
#include <QTest>
#include <QVariantMap>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "assistant_rig.h"
#include "assistant_runner.h"
#include "control_adapter.h"
#include "features_source.h"
#include "mix_assistant_model.h"
#include "sonora/api/fake_engine.h"
#include "sonora/assistant/key_store.h"

using namespace sonora;
using namespace sonora::ui;
using namespace assistant_rig;

namespace {

int failures = 0;

const char* const kKey = "sk-test-0123456789abcdef";

api::testing::FakeEngine::Config engine_config(bool with_assist) {
    api::testing::FakeEngine::Config cfg;
    if (with_assist) cfg.capabilities.push_back(api::kCapabilityMixAssist);
    return cfg;
}

struct Rig {
    api::testing::FakeEngine fake;
    ControlAdapter adapter{fake};
    MemoryAssistantPrefs prefs;
    assistant::MemoryKeyStore keys;
    assistant::FakeTransport transport;
    std::atomic<int> built{0};
    AssistantRunner runner{
        prefs, keys, [this](const std::string&) -> std::unique_ptr<assistant::HttpTransport> {
            ++built;
            return std::make_unique<Forward>(transport);
        }};
    FeaturesSource features{[this]() -> std::uint64_t {
        CommandContext ctx;
        return adapter.send(api::kCommandMixFeatures, ctx);
    }};
    model::Snapshot snap = session();
    MixAssistantModel model{
        MixAssistantModel::Hooks{
            [this](const std::string& command, const std::string& argument) -> std::uint64_t {
                CommandContext ctx;
                ctx.argument = argument;
                return adapter.send(command, ctx);
            },
            [this]() {
                const auto& caps = adapter.info().capabilities;
                return std::find(caps.begin(), caps.end(), api::kCapabilityMixAssist) != caps.end();
            },
            [this]() { return snap; }},
        runner, features};

    explicit Rig(bool with_assist = true, bool script = true) : fake(engine_config(with_assist)) {
        std::string err;
        if (!adapter.connect(err)) std::fprintf(stderr, "rig: %s\n", err.c_str());
        if (script) fake.set_mix_plan(native_plan(snap));
        fake.set_mix_features(features_json());
    }
    std::string features_json(bool measured = true) const {
        return assistant_rig::features(snap, measured);
    }

    void claude_on() {
        std::string err;
        keys.save(kKey, err);
        prefs.set_enabled(true);
        transport.reply(200, claude_reply());
    }
    // What the shell's tick does with the engine's replies.
    void pump() {
        std::vector<CommandOutcome> replies;
        adapter.poll(replies);
        for (const CommandOutcome& r : replies) {
            model.on_reply(r);
            features.on_reply(r);
        }
    }
    // Returns as soon as `done`; the wait is on the state, not on the clock.
    template <class Pred>
    bool until(Pred done) {
        return QTest::qWaitFor(
            [&] {
                pump();
                return done();
            },
            std::chrono::seconds(20));
    }
    bool settled() { return until([&] { return !model.busy(); }); }
};

QVariantMap step(const QVariantList& list, int i) { return list.at(i).toMap(); }
QString row(const QVariantMap& s, int i, const char* key) {
    return s.value("rows").toList().at(i).toMap().value(QLatin1String(key)).toString();
}

void idle_says_what_it_is() {
    Rig r;
    CHECK(r.model.state() == "idle" && r.model.available());
    CHECK(r.model.status() == "Native planners run on this machine.");
    CHECK(r.model.countText() == "0 of 0 steps checked" && !r.model.canApply());
    CHECK(r.model.canSuggest() && r.model.scopes().size() == 5 && r.model.scope() == 0);
    CHECK(r.model.nativeSteps().isEmpty() && !r.model.claudeGroup() && r.model.claudeLine().isEmpty());
}

void an_engine_without_the_assistant_offers_nothing() {
    Rig r(false);
    CHECK(!r.model.available() && r.model.state() == "unavailable");
    CHECK(r.model.status() == "The engine does not offer the Mix Assistant.");
    CHECK(!r.model.canSuggest());
    r.model.suggest();
    CHECK(r.fake.mix_plan_scopes().empty());
}

void suggest_with_claude_off_shows_native_and_says_why() {
    Rig r;
    r.model.suggest();
    CHECK(r.model.state() == "planning" && r.model.status() == "Planning...");
    CHECK(!r.model.canSuggest());
    CHECK(r.settled());
    CHECK(r.fake.mix_plan_scopes().size() == 1 && r.fake.mix_plan_scopes()[0] == api::MixPlanScope::All);
    const QVariantList steps = r.model.nativeSteps();
    CHECK(steps.size() == 2);
    // The mixer's order, not the planner's: the send on Vox comes before Gtr.
    CHECK(step(steps, 0).value("key").toString() == "n:space.1" && step(steps, 1).value("key").toString() == "n:gain.1");
    CHECK(step(steps, 0).value("source").toString() == "Native" && step(steps, 0).value("checked").toBool());
    CHECK(row(step(steps, 0), 0, "subject") == "Track Vox send A");
    CHECK(row(step(steps, 0), 0, "before") == "-6.0 dB" && row(step(steps, 0), 0, "after") == "-9.0 dB");
    CHECK(row(step(steps, 1), 0, "field") == "gain" && row(step(steps, 1), 0, "after") == "-6.0 dB");
    CHECK(r.model.claudeLine() == "Claude is off (Settings)" && !r.model.claudeGroup());
    CHECK(r.model.checkedCount() == 2 && r.model.applyLabel() == "Apply (2)");
    CHECK(r.model.countText() == "2 of 2 steps checked");
    // Off means no connection at all: nothing built, nothing sent.
    CHECK(r.transport.calls() == 0 && r.built == 0);
    CHECK(r.model.state() == "ready" && r.model.status().isEmpty());
}

void the_scope_goes_on_the_wire() {
    Rig r;
    r.model.setScope(2);
    r.model.setScope(9);   // out of range: ignored
    CHECK(r.model.scope() == 2);
    r.model.suggest();
    CHECK(r.settled());
    CHECK(r.fake.mix_plan_scopes().size() == 1 && r.fake.mix_plan_scopes()[0] == api::MixPlanScope::Buses);
}

void the_style_goes_on_the_wire_for_space_scopes_only() {
    Rig r;
    CHECK(r.model.style() == 0 && r.model.styles().at(0) == "Auto" && r.model.styleEnabled());
    r.model.setScope(4);   // Space
    r.model.setStyle(3);   // Wide Hall
    r.model.setStyle(99);  // out of range: ignored
    CHECK(r.model.style() == 3);
    r.model.suggest();
    CHECK(r.settled());
    CHECK(r.fake.mix_plan_styles().size() == 1 && r.fake.mix_plan_styles()[0] == "wide_hall");
    CHECK(r.model.nativeSteps().size() == 2);
    // Scope Gain plans no space: the style is dimmed and not sent.
    r.model.setScope(1);
    CHECK(!r.model.styleEnabled());
    r.model.suggest();
    CHECK(r.settled());
    CHECK(r.fake.mix_plan_styles().size() == 2 && r.fake.mix_plan_styles()[1].empty());
    // Auto sends no style.
    r.model.setScope(0);
    r.model.setStyle(0);
    r.model.suggest();
    CHECK(r.settled());
    CHECK(r.fake.mix_plan_styles()[2].empty());
}

void switched_on_without_a_key_says_so() {
    Rig r;
    r.prefs.set_enabled(true);
    r.model.suggest();
    CHECK(r.settled());
    CHECK(r.model.claudeLine() == "Claude: no API key stored" && !r.model.claudeGroup());
    CHECK(r.model.nativeSteps().size() == 2);
    CHECK(r.transport.calls() == 0 && r.built == 0);
}

void claude_steps_arrive_badged_and_unchecked() {
    Rig r;
    r.claude_on();
    r.model.setIntent("vocal forward");
    r.model.suggest();
    CHECK(r.model.claudeGroup() && r.model.claudePending());
    // Native shows as soon as it lands, while Claude is still asked.
    CHECK(r.until([&] { return r.model.nativeSteps().size() == 2; }));
    CHECK(r.settled());
    const QVariantList claude = r.model.claudeSteps();
    CHECK(claude.size() == 1 && r.model.claudeGroup() && !r.model.claudePending());
    CHECK(step(claude, 0).value("source").toString() == "Claude" && step(claude, 0).value("key").toString() == "c:claude.1");
    CHECK(!step(claude, 0).value("checked").toBool());   // nothing from Claude is pre-applied
    CHECK(row(step(claude, 0), 0, "subject") == "Track Vox" && row(step(claude, 0), 0, "after") == "1.5 dB");
    CHECK(r.model.claudeLine().isEmpty());
    CHECK(r.model.totalCount() == 3 && r.model.checkedCount() == 2);
    CHECK(r.transport.calls() == 1);
    CHECK(r.transport.last_body().find("vocal forward") != std::string::npos);
    CHECK(r.transport.last_key() == kKey && r.transport.last_body().find(kKey) == std::string::npos);
}

void a_refused_reply_keeps_native_and_says_why() {
    Rig r;
    r.claude_on();
    r.transport.reply(200, "nope");
    r.model.suggest();
    CHECK(r.settled());
    CHECK(r.model.nativeSteps().size() == 2 && r.model.claudeSteps().isEmpty());
    CHECK(r.model.claudeLine() == "Claude: reply refused, native suggestions only");
    CHECK(!r.model.claudeDetail().isEmpty() && !r.model.claudeGroup());
    r.transport.fail(assistant::TransportStatus::Offline);
    r.model.suggest();
    CHECK(r.settled());
    CHECK(r.model.claudeLine() == "Claude: offline, native suggestions only");
    CHECK(r.model.nativeSteps().size() == 2);
}

void a_features_failure_is_a_line_not_silence() {
    Rig r;
    r.claude_on();
    r.fake.set_mix_features("");   // the fake answers Ok with nothing to read
    r.model.suggest();
    CHECK(r.settled());
    CHECK(r.model.claudeSteps().isEmpty() && !r.model.claudeLine().isEmpty());
    CHECK(r.model.claudeDetail().startsWith("session features"));
    CHECK(r.transport.calls() == 0);
}

void cancelling_claude_drops_its_answer() {
    Rig r;
    r.claude_on();
    r.model.suggest();
    CHECK(r.until([&] { return r.model.nativeSteps().size() == 2; }));
    r.model.cancelClaude();
    // S11: the operator chose it, so no group and no line.
    CHECK(!r.model.claudeGroup() && r.model.claudeLine().isEmpty() && !r.model.claudePending());
    CHECK(r.settled());
    CHECK(r.model.claudeSteps().isEmpty());
    // A second Suggest is answered after the dropped one: it alone shows.
    r.model.suggest();
    CHECK(r.settled());
    CHECK(r.model.claudeSteps().size() == 1);
}

void escape_cancels_what_is_in_flight_then_closes() {
    Rig r;
    r.model.setOpen(true);
    r.model.suggest();
    r.model.cancel();   // first press: drops the request
    CHECK(r.model.open() && !r.model.busy());
    r.pump();           // its answer arrives late and is ignored
    CHECK(r.model.nativeSteps().isEmpty());
    r.model.cancel();   // nothing in flight: closes
    CHECK(!r.model.open());
}

void apply_sends_the_checked_members_as_one_step() {
    Rig r;
    r.claude_on();
    r.model.suggest();
    CHECK(r.settled());
    r.model.setChecked("n:gain.1", false);
    r.model.setChecked("c:claude.1", true);
    CHECK(r.model.checkedCount() == 2 && r.model.applyLabel() == "Apply (2)");
    r.model.apply();
    CHECK(!r.model.canApply());   // waiting for the engine: no second Apply
    r.model.apply();
    CHECK(r.settled());
    CHECK(r.fake.mix_plan_applied().size() == 1);
    const api::MixPlanApply& sent = r.fake.mix_plan_applied()[0];
    CHECK(sent.base_revision == r.snap.revision && sent.members.size() == 2);
    CHECK(sent.members[0] == send_member(r.snap, 6, -9.0f));
    model::Operation op;
    std::string why;
    CHECK(model::decode_operation(sent.members[1], op, why) && op.get_if<model::SetMix>() != nullptr);
    // S10: cleared, with where the undo is; no second Apply on a stale base.
    CHECK(r.model.totalCount() == 0 && !r.model.claudeGroup());
    CHECK(r.model.status() == "Applied 2 steps. Undo: Edit > Undo Mix Assistant");
    CHECK(r.model.statusKind() == "secondary" && !r.model.canApply());
    CHECK(r.model.countText() == "0 of 0 steps checked");
    // The report outlives the cleared plan: where each change landed.
    const QVariantList applied = r.model.appliedLines();
    CHECK(applied.size() == 2);
    if (applied.size() == 2) {
        CHECK(applied[0].toMap().value("text").toString() ==
              "Track Vox: send A to Bus Verb -9.0 dB (from -6.0 dB)");
        CHECK(applied[1].toMap().value("text").toString() ==
              "Track Vox: fader 1.5 dB (from 0.0 dB)");
        CHECK(applied[1].toMap().value("track").toInt() == 0);
    }
    CHECK(r.model.appliedText().startsWith("- Track Vox: send A"));
    // ...until the next analysis.
    r.model.suggest();
    CHECK(r.model.appliedLines().isEmpty() && r.model.appliedText().isEmpty());
}

void a_stale_plan_is_refused_and_kept_to_be_read() {
    Rig r;
    r.model.suggest();
    CHECK(r.settled());
    // The session moves on: the engine now plans on another revision.
    api::MixPlanReply moved = native_plan(r.snap);
    moved.base_revision += 1;
    r.fake.set_mix_plan(moved);
    r.model.apply();
    CHECK(r.settled());
    CHECK(r.fake.mix_plan_applied().empty());
    CHECK(r.model.listLocked() && r.model.state() == "stale");
    CHECK(r.model.status() == api::kMixPlanStale && r.model.statusKind() == "caution");
    CHECK(!r.model.canApply() && r.model.totalCount() == 2);
    r.model.setChecked("n:gain.1", false);   // the list is for reading now
    CHECK(r.model.checkedCount() == 2);
    // A new Suggest replaces it.
    r.fake.set_mix_plan(native_plan(r.snap));
    r.model.suggest();
    CHECK(r.settled());
    CHECK(!r.model.listLocked() && r.model.canApply() && r.model.status().isEmpty());
}

void answers_taken_on_two_sessions_cannot_be_one_undo() {
    Rig r;
    r.claude_on();
    // Claude's features were taken a revision later than the native plan.
    model::Snapshot later = r.snap;
    later.revision += 1;
    r.fake.set_mix_features(features(later));
    r.model.suggest();
    CHECK(r.settled());
    r.model.setChecked("c:claude.1", true);
    r.model.apply();
    CHECK(r.fake.mix_plan_applied().empty());
    CHECK(r.model.listLocked() && r.model.status() == api::kMixPlanStale);
}

void nothing_to_change_and_no_plan_are_said() {
    Rig r;
    api::MixPlanReply none;
    none.base_revision = r.snap.revision;
    r.fake.set_mix_plan(none);
    r.model.suggest();
    CHECK(r.settled());
    CHECK(r.model.nativeSteps().isEmpty() && !r.model.canApply());
    CHECK(r.model.nativeNote() == "Native planners found nothing to change for this scope.");

    Rig e(true, false);   // the engine has nothing scripted: it refuses
    e.model.suggest();
    CHECK(e.settled());
    CHECK(e.model.nativeNote() == "session is empty" && e.model.totalCount() == 0);
}

void analysing_is_said_when_tracks_are_not_measured_yet() {
    Rig r;
    r.claude_on();
    r.fake.set_mix_features(r.features_json(false));
    r.model.suggest();
    CHECK(r.settled());
    CHECK(r.model.status() == "Analysing 2 tracks, suggest again when done.");
    CHECK(r.model.statusKind() == "secondary" && r.model.nativeSteps().size() == 2);
}

void another_refusal_is_in_alarm_and_apply_stays_possible() {
    MemoryAssistantPrefs prefs;
    assistant::MemoryKeyStore keys;
    AssistantRunner runner(prefs, keys, {});
    FeaturesSource features([]() -> std::uint64_t { return 0; });
    const model::Snapshot snap = session();
    std::uint64_t seq = 0;
    MixAssistantModel m(
        MixAssistantModel::Hooks{[&seq](const std::string&, const std::string&) { return ++seq; },
                                 []() { return true; }, [&snap]() { return snap; }},
        runner, features);
    m.suggest();
    CommandOutcome plan;
    plan.seq = 1;
    plan.command = api::kCommandProposeMixPlan;
    plan.message = api::encode_mix_plan_reply(native_plan(snap));
    m.on_reply(plan);
    CHECK(m.totalCount() == 2);
    m.apply();
    CommandOutcome refused;
    refused.seq = 2;
    refused.command = api::kCommandApplyMixPlan;
    refused.result = DispatchResult::Failed;
    refused.message = "a take is recording";
    m.on_reply(refused);
    CHECK(m.status() == "a take is recording" && m.statusKind() == "alarm");
    // S9: the list is kept and Apply is possible again; it is not a stale plan.
    CHECK(m.canApply() && !m.listLocked() && m.totalCount() == 2);
    // A reply for another seq is not this window's.
    CommandOutcome stranger = refused;
    stranger.seq = 99;
    stranger.message = "someone else";
    m.on_reply(stranger);
    CHECK(m.status() == "a take is recording");
}

void a_new_session_and_closing_forget_the_plan() {
    Rig r;
    r.model.setIntent("vocal forward");
    r.model.setScope(1);
    r.model.suggest();
    CHECK(r.settled() && r.model.totalCount() == 2);
    r.model.reset();   // a session opened
    CHECK(r.model.totalCount() == 0 && r.model.state() == "idle");
    CHECK(r.model.intent() == "vocal forward" && r.model.scope() == 1);

    r.model.setOpen(true);
    r.model.suggest();
    r.model.setOpen(false);   // closing with a request in flight drops it
    CHECK(!r.model.busy());
    r.pump();
    CHECK(r.model.totalCount() == 0);
    r.model.setOpen(true);
    CHECK(r.model.totalCount() == 0 && r.model.state() == "idle");
}

void the_intent_is_cut_at_the_cap() {
    Rig r;
    r.model.setIntent(QString(400, QLatin1Char('a')));
    CHECK(r.model.intent().size() == 300);
}

void a_reference_style_goes_on_the_wire_and_a_library_style_replaces_it() {
    Rig r;
    CHECK(r.model.referenceStyle().isEmpty());
    r.model.setScope(1);  // Gain: no space planned, so the reference moves it to Space
    std::string said;
    CHECK(r.model.use_reference_style("ref1", said));
    CHECK(r.model.scope() == 4 && r.model.referenceStyle() == "refx:ref1");
    CHECK(r.settled());
    CHECK(r.fake.mix_plan_styles().size() == 1 && r.fake.mix_plan_styles()[0] == "refx:ref1");
    // Picking a library style takes its place.
    r.model.setStyle(2);
    CHECK(r.model.referenceStyle().isEmpty());
    r.model.suggest();
    CHECK(r.settled());
    CHECK(r.fake.mix_plan_styles()[1] == "warm_plate");
    // A busy assistant keeps the style chosen and says why no plan was asked for.
    r.model.suggest();
    CHECK(!r.model.use_reference_style("ref2", said) && !said.empty());
    CHECK(r.model.referenceStyle() == "refx:ref2");
    r.model.forget_reference_style();
    CHECK(r.model.referenceStyle().isEmpty());
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    idle_says_what_it_is();
    an_engine_without_the_assistant_offers_nothing();
    suggest_with_claude_off_shows_native_and_says_why();
    the_scope_goes_on_the_wire();
    the_style_goes_on_the_wire_for_space_scopes_only();
    a_reference_style_goes_on_the_wire_and_a_library_style_replaces_it();
    switched_on_without_a_key_says_so();
    claude_steps_arrive_badged_and_unchecked();
    a_refused_reply_keeps_native_and_says_why();
    a_features_failure_is_a_line_not_silence();
    cancelling_claude_drops_its_answer();
    apply_sends_the_checked_members_as_one_step();
    a_stale_plan_is_refused_and_kept_to_be_read();
    answers_taken_on_two_sessions_cannot_be_one_undo();
    nothing_to_change_and_no_plan_are_said();
    analysing_is_said_when_tracks_are_not_measured_yet();
    another_refusal_is_in_alarm_and_apply_stays_possible();
    a_new_session_and_closing_forget_the_plan();
    the_intent_is_cut_at_the_cap();
    escape_cancels_what_is_in_flight_then_closes();
    if (failures == 0) std::printf("test_ui_mix_assistant: all passed\n");
    return failures == 0 ? 0 : 1;
}
