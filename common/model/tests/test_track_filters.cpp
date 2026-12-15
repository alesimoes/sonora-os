// SPDX-License-Identifier: GPL-3.0-or-later
//
// The strip filters (ADR-0371): defaults, clamping and range checks;
// TrackMix::filters through SetMix (refused out of range and on a MIDI
// track, not an undo step); the operation codec and the undo window; the
// session file (format 35, written only when not the default; a format 33
// file opens with both out, and an older file that claims the key is
// refused).
#include <cmath>
#include <fstream>
#include <limits>
#include <sstream>

#include "model_test.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/session_file.h"
#include "sonora/model/track_filters.h"

using namespace model_test;

namespace {

AddTrack midi_track(Ids& ids, const std::string& name) {
    AddTrack op;
    op.track = ids();
    op.playlist = ids();
    op.name = name;
    op.playlist_name = name + ".01";
    op.kind = TrackKind::Midi;
    op.channels = 0;
    return op;
}

struct Rig {
    History h{new_session(settings())};
    AddTrack vox, keys;
};

int build(Rig& r) {
    Ids ids(r.h.current());
    r.vox = add_track(ids, "Vox");
    CHECK_APPLY(r.h, r.vox);
    r.keys = midi_track(ids, "Keys");
    CHECK_APPLY(r.h, r.keys);
    return 0;
}

TrackMix mix_of(const History& h, Id track) { return *h.current().mix.find(track); }

TrackFilters engaged() {
    TrackFilters f;
    f.hp = {true, 120.0f, kFilterSlopeSteep};
    f.lp = {true, 9000.0f, kFilterSlopeGentle};
    return f;
}

int test_defaults_and_clamp() {
    const TrackFilters d;
    CHECK(!d.hp.enabled && !d.lp.enabled && d.is_default());
    CHECK(d.hp.freq_hz == 80.0f && d.lp.freq_hz == 12000.0f);
    CHECK(d.hp.slope_db == 12 && d.lp.slope_db == 12);
    std::string where;
    CHECK(track_filters_problem(d, where).empty());

    TrackFilters wild;
    wild.hp = {true, 5.0f, 18};
    wild.lp = {true, 50000.0f, 24};
    CHECK(!track_filters_problem(wild, where).empty() && where == "hp.freq_hz");
    const TrackFilters c = clamp_track_filters(wild);
    CHECK(c.hp.freq_hz == kHpfMinHz && c.hp.slope_db == 12);
    CHECK(c.lp.freq_hz == kLpfMaxHz && c.lp.slope_db == 24);
    CHECK(track_filters_problem(c, where).empty());
    wild.lp.freq_hz = std::numeric_limits<float>::quiet_NaN();
    CHECK(clamp_track_filters(wild).lp.freq_hz == kLpfDefaultHz);
    TrackFilters slope = d;
    slope.lp.slope_db = 6;
    CHECK(!track_filters_problem(slope, where).empty() && where == "lp.slope_db");
    return 0;
}

int test_set_mix() {
    Rig r;
    if (build(r) != 0) return 1;
    CHECK(mix_of(r.h, r.vox.track).filters.is_default());
    const std::size_t depth = r.h.undo_depth();
    TrackMix m = mix_of(r.h, r.vox.track);
    m.filters = engaged();
    CHECK_APPLY(r.h, SetMix{m});
    CHECK(mix_of(r.h, r.vox.track).filters == engaged());
    // A strip setting, like the fader: no undo step (ADR-0009 §3).
    CHECK(r.h.undo_depth() == depth);

    std::string error;
    const Snapshot before = r.h.current();
    TrackMix bad = m;
    bad.filters.hp.freq_hz = 3000.0f;
    CHECK(!r.h.apply(SetMix{bad}, error));
    CHECK(mentions(error, "filters.hp.freq_hz"));
    TrackMix k = mix_of(r.h, r.keys.track);
    k.filters.hp.enabled = true;
    CHECK(!r.h.apply(SetMix{k}, error));
    CHECK(mentions(error, "only an audio track has the strip filters"));
    CHECK(r.h.current() == before);
    return 0;
}

int test_codec_and_window() {
    TrackMix m;
    m.track = 7;
    m.input = {0};
    std::string plain, bytes, error;
    CHECK(encode_operation(SetMix{m}, plain, error));
    CHECK(plain.find("filters") == std::string::npos);
    m.filters = engaged();
    CHECK(encode_operation(SetMix{m}, bytes, error));
    CHECK(mentions(bytes, "\"filters\""));
    Operation back;
    CHECK(decode_operation(bytes, back, error));
    const auto* s = back.get_if<SetMix>();
    CHECK(s != nullptr && s->mix == m);
    std::string wrong = bytes;
    wrong.replace(wrong.find("\"slope\": 24"), 11, "\"slope\": 18");
    CHECK(!decode_operation(wrong, back, error) && mentions(error, "filters.hp.slope"));

    Rig r;
    if (build(r) != 0) return 1;
    TrackMix v = mix_of(r.h, r.vox.track);
    v.filters = engaged();
    CHECK_APPLY(r.h, SetMix{v});
    WindowParts parts;
    CHECK(encode_window(r.h, parts, error));
    std::optional<History> window;
    CHECK(decode_window(parts, window, error));
    CHECK(window && window->current() == r.h.current());
    CHECK(window->current().mix.find(r.vox.track)->filters == engaged());
    return 0;
}

std::string with_version(std::string text, int v) {
    const std::size_t at = text.find("\"sonora_session\": 37");
    if (at == std::string::npos) return {};
    text.replace(at, 20, "\"sonora_session\": " + std::to_string(v));
    return text;
}

int test_session_file() {
    Rig r;
    if (build(r) != 0) return 1;
    std::string plain, error;
    CHECK(serialize(r.h.current(), WriteInfo{"test", 1}, plain, error));
    CHECK(plain.find("filters") == std::string::npos);
    TrackMix m = mix_of(r.h, r.vox.track);
    m.filters = engaged();
    CHECK_APPLY(r.h, SetMix{m});
    std::string file;
    CHECK(serialize(r.h.current(), WriteInfo{"test", 1}, file, error));
    CHECK(file.find("\"filters\"") != std::string::npos);
    Loaded l;
    LoadError le;
    CHECK(deserialize(file, l, le));
    CHECK(l.file_version == 37 && kFormatVersion == 37);
    CHECK(l.snapshot.mix.find(r.vox.track)->filters == engaged());
    std::string again;
    CHECK(serialize(l.snapshot, WriteInfo{"test", 1}, again, error) && again == file);

    Loaded nope;
    std::string range = file;
    range.replace(range.find("\"hz\": 120"), 9, "\"hz\": 900000");
    CHECK(!deserialize(range, nope, le) && mentions(le.text(), "filters.hp.hz"));

    // Formats 33 and 34 have no strip filters: they open with both out, and
    // one that claims the key is not such a file.
    for (const int v : {33, 34}) {
        Loaded old;
        CHECK(deserialize(with_version(plain, v), old, le));
        CHECK(old.repairs.empty());
        for (const auto& t : old.snapshot.edit->tracks) {
            CHECK(old.snapshot.mix.find(t->id)->filters.is_default());
        }
        CHECK(!deserialize(with_version(file, v), nope, le));
        CHECK(mentions(le.text(), "version 34 does not define"));
    }
    return 0;
}

// The frozen format 33 fixture opens with every strip filter out.
int test_v33_fixture() {
    std::ifstream in(std::string(SONORA_MODEL_FIXTURES) + "/v33-current.sonora", std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    CHECK(!s.str().empty());
    Loaded l;
    LoadError le;
    CHECK(deserialize(s.str(), l, le));
    CHECK(l.file_version == 33);
    for (const auto& t : l.snapshot.edit->tracks) {
        CHECK(l.snapshot.mix.find(t->id)->filters.is_default());
    }
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    int run = 0;
    const auto t = [&](int (*f)()) {
        ++run;
        failed += f();
    };
    t(test_defaults_and_clamp);
    t(test_set_mix);
    t(test_codec_and_window);
    t(test_session_file);
    t(test_v33_fixture);
    if (failed != 0) {
        std::fprintf(stderr, "model_track_filters: %d of %d failed\n", failed, run);
        return 1;
    }
    std::printf("model_track_filters: %d passed\n", run);
    return 0;
}
