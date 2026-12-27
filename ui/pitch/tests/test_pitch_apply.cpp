// SPDX-License-Identifier: GPL-3.0-or-later
//
// Apply against the fake engine: the capability read from its Hello, the
// sample.edit "tune" text the edits come to, the engine's refusal held as a
// notice, editing again after an accepted render, and every refusal before
// anything is sent.
#include <memory>

#include "sonora/api/fake_engine.h"
#include "sonora/ui_pitch/pitch_engine.h"

#include "pitch_test_support.h"

using namespace sonora;
using namespace sonora::ui_pitch;
using namespace pitchtest;

namespace {

// Sends through the fake engine as the interface's link does.
class FakeEngineSink : public PitchCommandSink {
public:
    explicit FakeEngineSink(api::testing::FakeEngine& engine) : engine_(engine) {}
    uint64_t send(const std::string& command, const std::string& argument,
                  std::string&) override {
        ++sent;
        api::CommandRequest r;
        r.command = command;
        r.argument = argument;
        last_seq = engine_.send(r);
        return last_seq;
    }
    int sent = 0;
    uint64_t last_seq = 0;

private:
    api::testing::FakeEngine& engine_;
};

// The replies the engine has for us, handed to the model; the last one's
// reason in `message`.
int pump(api::testing::FakeEngine& engine, PitchEditorModel& model, std::string* message = nullptr) {
    api::Inbox in;
    engine.poll(in);
    for (const api::CommandReply& r : in.replies) {
        model.on_reply(r.seq, r.result == DispatchResult::Ok, r.message);
        if (message != nullptr) *message = r.message;
    }
    return int(in.replies.size());
}

std::unique_ptr<api::testing::FakeEngine> engine_with(const char* capability) {
    api::testing::FakeEngine::Config config;
    if (capability != nullptr) config.capabilities.push_back(capability);
    auto engine = std::make_unique<api::testing::FakeEngine>(config);
    std::string error;
    if (!engine->connect(error)) std::fprintf(stderr, "connect: %s\n", error.c_str());
    return engine;
}

PitchCapability capability_of(api::testing::FakeEngine& engine) {
    return pitch_capability(engine.hello().implemented_commands, engine.hello().capabilities);
}

int test_capability_absent() {
    // The older "pitch" verb is not enough: the editor needs "tune".
    auto engine = engine_with(api::kCapabilityPitch);
    const PitchCapability c = capability_of(*engine);
    CHECK(!c.available);
    CHECK(c.reason.find("pitch.tune") != std::string::npos);
    const PitchCapability none = pitch_capability({}, {api::kCapabilityPitchTune});
    CHECK(!none.available && none.reason.find("sample.edit") != std::string::npos);

    FakeEngineSink sink(*engine);
    PitchEditorModel m(&sink);
    m.set_capability(c);
    std::string why;
    CHECK(open_three(m) && m.correct_all(why));
    CHECK(!m.apply(why));
    CHECK(why == c.reason && m.notice() == c.reason);
    CHECK(sink.sent == 0 && !m.pending());
    return 0;
}

int test_apply_text() {
    auto engine = engine_with(api::kCapabilityPitchTune);
    const PitchCapability c = capability_of(*engine);
    CHECK(c.available && c.reason.empty());
    FakeEngineSink sink(*engine);
    PitchEditorModel m(&sink);
    m.set_capability(c);
    std::string why;
    CHECK(open_three(m));
    CHECK(m.begin_drag(1, why) && m.drag_to(200.0, why));
    m.end_drag();
    CHECK(m.select(2) && m.set_value(NoteField::Gain, -3.5, why));
    CHECK(m.apply(why));
    CHECK(sink.sent == 1 && m.pending());
    // The untouched first note is left out, so its audio stays as recorded.
    CHECK(m.last_argument() ==
          "tune 7 48000 192000 all "
          "n=48000:72000:-700:100:100:100:0;n=96000:120000:-500:0:100:100:0:0:-3.5");
    api::TuneSpec spec;
    const std::string param = m.last_argument().substr(m.last_argument().rfind(' ') + 1);
    CHECK(api::parse_tune_param(param, spec, why) && spec.notes.size() == 2);
    // Nothing moves while the render is on its way.
    CHECK(!m.apply(why));
    CHECK(why.find("still being rendered") != std::string::npos);
    CHECK(!m.correct_all(why) && !m.reset_edits(why));
    CHECK(sink.sent == 1);
    return 0;
}

int test_engine_refusal_is_held() {
    auto engine = engine_with(api::kCapabilityPitchTune);
    FakeEngineSink sink(*engine);
    PitchEditorModel m(&sink);
    m.set_capability(capability_of(*engine));
    std::string why;
    CHECK(open_three(m) && m.correct_all(why));
    CHECK(m.apply(why));
    std::string reason;
    CHECK(pump(*engine, m, &reason) == 1);
    // The fake renders nothing and refuses; its reason is held word for word,
    // and the edit is kept for another try.
    CHECK(!reason.empty());
    CHECK(!m.pending() && m.edited());
    CHECK(m.notice() == "pitch: not applied: " + reason);
    return 0;
}

// The notes describe the original, so the editor stays live after a render.
int test_edit_again_after_apply() {
    auto engine = engine_with(api::kCapabilityPitchTune);
    FakeEngineSink sink(*engine);
    PitchEditorModel m(&sink);
    m.set_capability({true, ""});
    std::string why;
    CHECK(open_three(m) && m.correct_all(why) && m.apply(why));
    const uint64_t seq = sink.last_seq;
    m.on_reply(seq + 5, true, "");  // someone else's reply changes nothing
    CHECK(m.pending());
    m.on_reply(seq, true, "");
    CHECK(!m.pending() && m.status().find("Undo brings the take back") != std::string::npos);
    CHECK(m.select(0) && m.set_value(NoteField::Vibrato, 0, why) && m.apply(why));
    CHECK(sink.sent == 2);
    return 0;
}

// A tuned region reopened later has no undo to go back with: resetting the
// notes and applying renders the take again.
int test_back_to_as_sung() {
    auto engine = engine_with(api::kCapabilityPitchTune);
    FakeEngineSink sink(*engine);
    PitchEditorModel m(&sink);
    m.set_capability({true, ""});
    m.set_target_fn(flat_target);
    std::string why;
    api::TuneNote saved;
    saved.start = 48000;
    saved.end = 72000;
    saved.target_cents = -900;
    CHECK(m.open(region(), three_notes(), {saved}, why) && m.can_apply());
    CHECK(m.reset_edits(why) && !m.edited() && m.can_apply());
    CHECK(m.apply(why));
    CHECK(m.last_argument().find(" all n=24000:48000:0:0:100:100:0") != std::string::npos);
    PitchEditorModel take(&sink);
    take.set_capability({true, ""});
    CHECK(open_three(take) && !take.can_apply());
    return 0;
}

// The engine went away mid-render: its reply never comes, and the editor must
// not wait for it for ever.
int test_engine_lost_while_rendering() {
    auto engine = engine_with(api::kCapabilityPitchTune);
    FakeEngineSink sink(*engine);
    PitchEditorModel m(&sink);
    m.set_capability({true, ""});
    std::string why;
    CHECK(open_three(m));
    m.engine_lost();
    CHECK(m.notice().empty());  // nothing was on its way
    CHECK(m.correct_all(why) && m.apply(why) && m.pending());
    m.engine_lost();
    CHECK(!m.pending() && m.edited() && m.can_apply());
    CHECK(m.notice().find("Apply again") != std::string::npos);
    CHECK(m.set_value(NoteField::Gain, -1, why));
    // It was only slow: the answer is taken after all.
    m.on_reply(sink.last_seq, true, "");
    CHECK(m.notice().empty() && m.status().find("Applied") == 0);
    return 0;
}

int test_refused_before_sending() {
    auto engine = engine_with(api::kCapabilityPitchTune);
    FakeEngineSink sink(*engine);
    std::string why;
    PitchEditorModel m(&sink);
    m.set_capability({true, ""});
    CHECK(open_three(m));
    CHECK(!m.apply(why) && why.find("nothing to change") != std::string::npos);

    // What the preview refuses, the engine would refuse too.
    m.set_target_fn([](const pitch::VoiceAnalysis&, const api::TuneSpec&, pitch::TargetContour&,
                       std::string& w) {
        w = "tune: past the render's range";
        return false;
    });
    CHECK(m.correct_all(why));
    CHECK(!m.apply(why) && why == "tune: past the render's range");

    std::vector<Sung> many;
    for (std::size_t i = 0; i < api::kMaxTuneNotes + 1; ++i) {
        many.push_back({i * 4800, i * 4800 + 4800, -900.0});
    }
    PitchEditorModel big(&sink);
    big.set_capability({true, ""});
    big.set_target_fn(flat_target);
    CHECK(big.open(region(), analysis(many, many.size() * 4800), {}, why));
    CHECK(big.correct_all(why));
    CHECK(!big.apply(why) && why.find("split the region and tune each part") != std::string::npos);

    PitchEditorModel unlinked;
    unlinked.set_capability({true, ""});
    CHECK(open_three(unlinked) && unlinked.correct_all(why));
    CHECK(!unlinked.apply(why) && why.find("no engine") != std::string::npos);
    PitchEditorModel closed(&sink);
    closed.set_capability({true, ""});
    CHECK(!closed.apply(why));
    CHECK(sink.sent == 0);
    return 0;
}

int test_session_reset_drops_pending_reply() {
    auto engine = engine_with(api::kCapabilityPitchTune);
    FakeEngineSink sink(*engine);
    PitchEditorModel m(&sink);
    m.set_capability({true, ""});
    std::string why;
    CHECK(open_three(m) && m.correct_all(why) && m.apply(why));
    m.reset_session();
    CHECK(pump(*engine, m) == 1);
    // The last session's refusal does not land on the new one.
    CHECK(m.notice().empty() && !m.pending());
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_capability_absent();
    failed += test_apply_text();
    failed += test_engine_refusal_is_held();
    failed += test_edit_again_after_apply();
    failed += test_back_to_as_sung();
    failed += test_engine_lost_while_rendering();
    failed += test_refused_before_sending();
    failed += test_session_reset_drops_pending_reply();
    if (failed == 0) std::printf("ui_pitch_apply: ok\n");
    return failed == 0 ? 0 : 1;
}
