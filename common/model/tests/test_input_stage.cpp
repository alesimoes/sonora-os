// SPDX-License-Identifier: GPL-3.0-or-later
//
// The strip's input trim and phase switch (ADR-0387): defaults, clamping
// and range; TrackMix::input_stage through SetMix (refused out of range and
// on a MIDI track, not an undo step); the operation codec and the undo
// window; the session file (format 39, written only when not the default;
// an older file opens neutral, one that claims the key is refused); and
// Commit and Process refused while the strip's top would play twice.
#include <limits>

#include "model_test.h"
#include "sonora/model/input_stage.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/render_in_place.h"
#include "sonora/model/session_file.h"

using namespace model_test;

namespace {

struct Rig {
    History h{new_session(settings())};
    AddTrack vox, keys;
};

int build(Rig& r) {
    Ids ids(r.h.current());
    r.vox = add_track(ids, "Vox");
    CHECK_APPLY(r.h, r.vox);
    r.keys.track = ids();
    r.keys.playlist = ids();
    r.keys.name = "Keys";
    r.keys.playlist_name = "Keys.01";
    r.keys.kind = TrackKind::Midi;
    r.keys.channels = 0;
    CHECK_APPLY(r.h, r.keys);
    return 0;
}

TrackMix mix_of(const History& h, Id track) { return *h.current().mix.find(track); }

InputStage engaged() { return InputStage{6.5f, true}; }

int test_defaults_and_clamp() {
    CHECK(InputStage{}.is_default() && input_stage_problem(InputStage{}).empty());
    CHECK(clamp_input_stage({99.0f, true}) == (InputStage{kTrimMaxDb, true}));
    CHECK(clamp_input_stage({-99.0f, false}) == (InputStage{kTrimMinDb, false}));
    CHECK(clamp_input_stage({std::numeric_limits<float>::quiet_NaN(), true}).trim_db == 0.0f);
    // On the step the engine carries: what is shown is what plays.
    CHECK(clamp_input_stage({3.02f, false}).trim_db == 3.0f);
    CHECK(clamp_input_stage({-3.04f, false}).trim_db == -3.05f);
    CHECK(!input_stage_problem({25.0f, false}).empty());
    CHECK(!input_stage_problem({std::numeric_limits<float>::quiet_NaN(), false}).empty());
    return 0;
}

int test_set_mix() {
    Rig r;
    if (build(r) != 0) return 1;
    CHECK(mix_of(r.h, r.vox.track).input_stage.is_default());
    const std::size_t depth = r.h.undo_depth();
    TrackMix m = mix_of(r.h, r.vox.track);
    m.input_stage = engaged();
    CHECK_APPLY(r.h, SetMix{m});
    CHECK(mix_of(r.h, r.vox.track).input_stage == engaged());
    CHECK(r.h.undo_depth() == depth);

    std::string error;
    TrackMix bad = m;
    bad.input_stage.trim_db = 30.0f;
    CHECK(!r.h.apply(SetMix{bad}, error) && mentions(error, "input_stage.trim_db"));
    TrackMix k = mix_of(r.h, r.keys.track);
    k.input_stage.invert = true;
    CHECK(!r.h.apply(SetMix{k}, error) && mentions(error, "only an audio track"));
    return 0;
}

int test_codec_and_window() {
    TrackMix m;
    m.track = 7;
    m.input = {0};
    std::string plain, bytes, error;
    CHECK(encode_operation(SetMix{m}, plain, error));
    CHECK(plain.find("input_stage") == std::string::npos);
    m.input_stage = engaged();
    CHECK(encode_operation(SetMix{m}, bytes, error) && mentions(bytes, "\"input_stage\""));
    Operation back;
    CHECK(decode_operation(bytes, back, error));
    const auto* s = back.get_if<SetMix>();
    CHECK(s != nullptr && s->mix == m);
    std::string wrong = bytes;
    const std::size_t at = wrong.find("6.5");
    CHECK(at != std::string::npos);
    wrong.replace(at, 3, "650");
    CHECK(!decode_operation(wrong, back, error) && mentions(error, "input_stage.trim_db"));

    Rig r;
    if (build(r) != 0) return 1;
    TrackMix v = mix_of(r.h, r.vox.track);
    v.input_stage = engaged();
    CHECK_APPLY(r.h, SetMix{v});
    WindowParts parts;
    CHECK(encode_window(r.h, parts, error));
    std::optional<History> window;
    CHECK(decode_window(parts, window, error));
    CHECK(window && window->current() == r.h.current());
    CHECK(window->current().mix.find(r.vox.track)->input_stage == engaged());
    return 0;
}

std::string at_38(std::string text) {
    const std::string now = "\"sonora_session\": " + std::to_string(kFormatVersion);
    const std::size_t at = text.find(now);
    if (at == std::string::npos) return {};
    return text.replace(at, now.size(), "\"sonora_session\": 38");
}

int test_session_file() {
    CHECK(kFormatVersion == 39);
    Rig r;
    if (build(r) != 0) return 1;
    std::string plain, file, again, error;
    CHECK(serialize(r.h.current(), WriteInfo{"test", 1}, plain, error));
    CHECK(plain.find("input_stage") == std::string::npos);
    TrackMix m = mix_of(r.h, r.vox.track);
    m.input_stage = engaged();
    CHECK_APPLY(r.h, SetMix{m});
    CHECK(serialize(r.h.current(), WriteInfo{"test", 1}, file, error));
    Loaded l;
    LoadError le;
    CHECK(deserialize(file, l, le));
    CHECK(l.snapshot.mix.find(r.vox.track)->input_stage == engaged());
    CHECK(serialize(l.snapshot, WriteInfo{"test", 1}, again, error) && again == file);

    Loaded old;
    CHECK(deserialize(at_38(plain), old, le));
    CHECK(old.repairs.empty() && old.snapshot.mix.find(r.vox.track)->input_stage.is_default());
    Loaded nope;
    CHECK(!deserialize(at_38(file), nope, le));
    CHECK(mentions(le.text(), "version 38 does not define"));
    return 0;
}

// Printed and played again: a flip would cancel itself. A freeze plays past
// the strip's top and a commit sets it to neutral (model_render_in_place), so
// both stay allowed; a Process Selection leaves the rest of the track needing it.
int test_a_print_that_would_play_twice_is_refused() {
    Rig r;
    if (build(r) != 0) return 1;
    Ids ids(r.h.current());
    const AddSource a = add_source(ids, 200000, 1, r.vox.track);
    CHECK_APPLY(r.h, a);
    CHECK_APPLY(r.h, (PlaceRegion{r.vox.playlist, region(ids(), a.source.id, 1000, 96000), 0}));
    AddInsert i;
    i.track = r.vox.track;
    i.insert = ids();
    i.slot = 0;
    i.plugin = PluginRef{PluginFormat::Lv2, "urn:test:p", "P", "1"};
    CHECK_APPLY(r.h, i);
    RenderRange range;
    std::string why;
    const auto asks = [&](RenderKind k) {
        return render_range_of(r.h.current(), r.vox.track, k, 2000, 50000, range, why);
    };
    CHECK(asks(RenderKind::Commit) && asks(RenderKind::Process) && asks(RenderKind::Freeze));
    TrackMix m = mix_of(r.h, r.vox.track);
    m.input_stage.invert = true;
    CHECK_APPLY(r.h, SetMix{m});
    CHECK(!asks(RenderKind::Process) && mentions(why, "phase") && mentions(why, "freeze"));
    CHECK(asks(RenderKind::Commit) && asks(RenderKind::Freeze));
    m.input_stage = InputStage{};
    m.filters.hp.enabled = true;
    CHECK_APPLY(r.h, SetMix{m});
    CHECK(!asks(RenderKind::Process) && asks(RenderKind::Commit) && asks(RenderKind::Freeze));
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_defaults_and_clamp();
    failed += test_set_mix();
    failed += test_codec_and_window();
    failed += test_session_file();
    failed += test_a_print_that_would_play_twice_is_refused();
    if (failed != 0) {
        std::fprintf(stderr, "model_input_stage: %d failed\n", failed);
        return 1;
    }
    std::printf("model_input_stage: ok\n");
    return 0;
}
