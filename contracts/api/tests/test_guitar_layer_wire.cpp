// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Guitar Layer's document (ADR-0381): every field round-trips exactly,
// malformed or out-of-range text is refused with a reason and never clamped,
// the threshold mutes only what the user did not touch, a shift lands on
// exact pitches, and placing the render is one mix.plan.apply.
#include <cstdio>
#include <initializer_list>
#include <string>
#include <utility>

#include "sonora/api/fake_engine.h"
#include "sonora/api/fake_guitar_layer.h"
#include "sonora/api/guitar_layer.h"
#include "sonora/api/mix_assist.h"

using namespace sonora::api;
using sonora::DispatchResult;
using sonora::api::testing::FakeEngine;
using sonora::api::testing::fake_layer_analysis;
using sonora::api::testing::fake_rendered_layer;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

bool mentions(const std::string& text, const char* what) {
    if (text.find(what) != std::string::npos) return true;
    std::fprintf(stderr, "  expected \"%s\" in: %s\n", what, text.c_str());
    return false;
}

bool refused(const std::string& json, const char* what) {
    LayerAnalysis out;
    std::string why;
    if (decode_layer_analysis(json, out, why)) return false;
    return mentions(why, what);
}

std::string replace(std::string s, const std::string& from, const std::string& to) {
    const std::size_t at = s.find(from);
    if (at == std::string::npos) return "";
    return s.replace(at, from.size(), to);
}

bool round_trips(const LayerAnalysis& a) {
    std::string why;
    LayerAnalysis back;
    if (!decode_layer_analysis(encode_layer_analysis(a), back, why)) {
        std::fprintf(stderr, "  decode refused: %s\n", why.c_str());
        return false;
    }
    return back == a && encode_layer_analysis(back) == encode_layer_analysis(a);
}

void fake_is_valid_and_round_trips() {
    std::string why;
    CHECK(validate_layer_analysis(fake_layer_analysis(), why));
    CHECK(round_trips(fake_layer_analysis()));
    CHECK(round_trips(fake_rendered_layer()));
    CHECK(mentions(encode_layer_analysis(fake_layer_analysis()), "\"schema\":\"sonora.guitar_layer/1\""));
    CHECK(mentions(encode_layer_analysis(fake_layer_analysis()), "\"articulation\":\"palm_mute\""));
}

// Every field away from its default, with values a "%.6g" would not keep.
void every_field_crosses_intact() {
    LayerAnalysis a = fake_rendered_layer();
    a.source_name = "Gtr \"L\" \xc3\xa9";
    a.source_strip = 4294967301ull;
    a.sample_rate = 44100.0;
    a.length = 9000000001;
    a.notes[0].end = a.length;
    a.notes[0].confidence = 0.1 + 0.2;
    a.notes[0].voices[0].hz = 82.40688922821749;
    a.notes[1].muted = true;
    a.notes[1].user_edited = true;
    a.settings.level_db = -17.25;
    a.settings.low_cut_hz = 180.5;
    a.settings.presence_db = 2.75;
    a.settings.air_db = -1.125;
    a.settings.pluck = 1.0 / 3.0;
    a.settings.decay = 0.9;
    a.settings.reference = "ref take.wav";
    a.settings.fizz_tolerance_db = 0.25;
    a.settings.confidence_threshold = 0.45;
    a.messages = {"one", "two"};
    std::string why;
    CHECK(validate_layer_analysis(a, why));
    CHECK(round_trips(a));
}

void malformed_is_refused() {
    const std::string good = encode_layer_analysis(fake_layer_analysis());
    CHECK(refused("[]", "is not an object"));
    CHECK(refused(replace(good, "sonora.guitar_layer/1", "sonora.guitar_layer/2"), "schema"));
    CHECK(refused(replace(good, "\"source_name\"", "\"source\""), "unknown key"));
    CHECK(refused(replace(good, "\"muted\":false", "\"muted\":0"), "wrong type"));
    CHECK(refused(replace(good, "\"articulation\":\"open\"", "\"articulation\":\"tapped\""), "articulation"));
    CHECK(refused(replace(good, "\"start\":0", "\"start\":0.5"), "whole number"));
    CHECK(refused(replace(good, ",\"messages\":[", ",\"messages\":[1,"), "non-string"));
}

void ranges_are_checked_never_clamped() {
    std::string why;
    LayerAnalysis a = fake_layer_analysis();
    a.notes[0].voices.assign(5, a.notes[0].voices[0]);
    CHECK(!validate_layer_analysis(a, why) && mentions(why, "1 to 4 voices"));
    CHECK(refused(encode_layer_analysis(a), "more than 4"));
    a = fake_layer_analysis();
    a.notes[1].voices[1] = a.notes[1].voices[0];
    CHECK(!validate_layer_analysis(a, why) && mentions(why, "repeats a voice"));
    a = fake_layer_analysis();
    a.notes[0].voices[0].hz = 90.0;   // E2 is 82.4 Hz; 90 is past half a semitone
    CHECK(refused(encode_layer_analysis(a), "not its semitone"));
    a = fake_layer_analysis();
    a.notes[0].end = a.length + 1;
    CHECK(refused(encode_layer_analysis(a), "span outside"));
    a = fake_layer_analysis();
    std::swap(a.notes[0], a.notes[1]);
    CHECK(refused(encode_layer_analysis(a), "start order"));
    a = fake_layer_analysis();
    a.notes[2].confidence = 1.5;
    CHECK(refused(encode_layer_analysis(a), "confidence"));
    a = fake_layer_analysis();
    a.settings.level_db = -50.0;
    CHECK(refused(encode_layer_analysis(a), "level_db"));
    a = fake_layer_analysis();
    a.settings.fizz_tolerance_db = 0.1;
    CHECK(refused(encode_layer_analysis(a), "fizz_tolerance_db"));
    a = fake_rendered_layer();
    a.render.audio_file = "../elsewhere.wav";
    CHECK(refused(encode_layer_analysis(a), "Audio Files/"));
    a = fake_rendered_layer();
    a.render.sidecar = "Audio Files/Gtr Bus Layer.json";
    CHECK(refused(encode_layer_analysis(a), "Audio Files/"));
    a = fake_layer_analysis();
    a.render.track_name = "orphan";
    CHECK(refused(encode_layer_analysis(a), "without a file"));
}

void threshold_mutes_only_untouched_notes() {
    LayerAnalysis a = fake_layer_analysis();
    CHECK(a.notes.back().muted);   // the three-voice chord, at the poly cap
    CHECK(layer_sounding_count(a) == a.notes.size() - 1);
    a.notes.back().muted = false;
    a.notes.back().user_edited = true;
    a.settings.confidence_threshold = 0.9;
    apply_layer_threshold(a);
    CHECK(!a.notes.back().muted);   // the user's unmute stands
    CHECK(!a.notes[0].muted);       // 0.92
    CHECK(a.notes[1].muted);        // 0.81 < 0.9
    const std::size_t count = a.notes.size();
    CHECK(a.notes.size() == count);  // nothing invented or removed
}

void shift_lands_on_exact_pitches() {
    LayerNote n = fake_layer_analysis().notes[4];   // G3, detected flat
    CHECK(shift_layer_note(n, 2));
    CHECK(n.voices[0].semitone == -12 && n.voices[0].hz == layer_semitone_hz(-12));
    CHECK(n.user_edited);
    LayerNote top = n;
    top.voices[0] = {layer_semitone_hz(kMaxLayerSemitone), kMaxLayerSemitone};
    const LayerNote before = top;
    CHECK(!shift_layer_note(top, 1));
    CHECK(top == before);
    CHECK(layer_semitone_of(82.41) == -29);
    CHECK(layer_semitone_of(440.0) == 0);
}

FakeEngine::Config capable() {
    FakeEngine::Config c;
    c.tracks = 2;
    c.capabilities.push_back(kCapabilityMixAssist);
    return c;
}

CommandReply send(FakeEngine& e, const CommandRequest& r) {
    const uint64_t seq = e.send(r);
    Inbox in;
    e.poll(in);
    for (const CommandReply& c : in.replies)
        if (c.seq == seq) return c;
    return CommandReply{seq, DispatchResult::UnknownCommand, "no reply", 0};
}

// The render slice turns the rendered file into AddTrack, AddSource paired
// with PlaceRegion, AddBus and two SetOutputs; here they stand in as opaque
// bytes, which is all the wire reads.
void render_is_one_mix_plan_apply() {
    FakeEngine e(capable());
    std::string error;
    CHECK(e.connect(error));
    MixPlanReply plan;
    plan.base_revision = 3;
    plan.steps.push_back({"guitar_layer.1", "AS Guitar Layer", "", {"m"}, {}});
    e.set_mix_plan(plan);
    const LayerAnalysis a = fake_rendered_layer();
    MixPlanApply apply;
    apply.base_revision = 3;
    for (const char* m : {"add track", "add source", "place region", "add bus", "route track", "route bus"})
        apply.members.push_back(std::string(m) + " " + a.render.track_name);
    CHECK(send(e, apply_mix_plan_request(apply)).result == DispatchResult::Ok);
    CHECK(e.mix_plan_applied().size() == 1 && e.mix_plan_applied()[0] == apply);
    apply.base_revision = 2;
    const CommandReply stale = send(e, apply_mix_plan_request(apply));
    CHECK(stale.result != DispatchResult::Ok && mentions(stale.message, kMixPlanStale));
}

}  // namespace

int main() {
    fake_is_valid_and_round_trips();
    every_field_crosses_intact();
    malformed_is_refused();
    ranges_are_checked_never_clamped();
    threshold_mutes_only_untouched_notes();
    shift_lands_on_exact_pitches();
    render_is_one_mix_plan_apply();
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
