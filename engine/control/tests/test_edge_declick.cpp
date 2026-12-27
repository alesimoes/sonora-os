// SPDX-License-Identifier: GPL-3.0-or-later
//
// Hard clip edges (ADR-0386): a cut inside a file steps as the document has
// it, and with declick_frames set no two samples of the mix are further apart
// than a 2 ms fade makes them; a split of one source plays bit for bit as the
// clip it was cut from; clips that meet are crossfaded, the same audio on both
// sides unheard; the ends of an imported file and the operator's own fades
// stay as they are; a consolidated range has the edges playback has; and the
// document is never changed.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "sonora/bounce.h"
#include "sonora/closed_take.h"
#include "sonora/consolidate.h"
#include "sonora/model/operations.h"
#include "sonora/session.h"
#include "sonora/wav_reader.h"
#include "sonora/wav_writer.h"

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

using namespace sonora;
namespace fs = std::filesystem;

constexpr uint32_t kRate = 48000;
constexpr uint32_t kDeclick = default_declick_frames(kRate);
constexpr int64_t kFile = 48000;
constexpr float kLevel = 0.5f;
// The steepest a 2 ms fade of a clip at kLevel, or a crossfade between two of
// opposite sign, moves in one frame, with room; far below the step of a cut.
constexpr float kSmooth = 0.02f;
constexpr float kStep = 0.3f;

enum Source { kHigh = 0, kLow = 1, kHighAgain = 2, kSine = 3, kSources = 4 };

float sample_of(int source, int64_t i) {
    switch (source) {
        case kLow: return -kLevel;
        case kSine: return kLevel * std::sin(0.1f * static_cast<float>(i % 1000));
        default: return kLevel;
    }
}

struct Rig {
    std::string dir;
    std::unique_ptr<Session> session;
    std::unique_ptr<model::Document> doc;
    model::Id playlist = 0;
    model::Id track = 0;
    model::Id sources[kSources] = {};
    std::string error;

    bool apply(const model::Operation& op) {
        model::ReplicationUpdate u;
        if (doc->apply(op, u, error)) return true;
        std::fprintf(stderr, "refused: %s\n", error.c_str());
        return false;
    }

    // The placed region's id, or 0.
    model::Id place(int source, int64_t position, int64_t length, int64_t offset) {
        model::PlaceRegion p;
        p.playlist = playlist;
        p.region.id = doc->current().next_id;
        p.region.name = "r";
        p.region.position = position;
        p.region.length = length;
        p.region.source_offset = offset;
        p.region.channels.push_back({sources[source], 0});
        p.split_right_id = p.region.id + 1;
        return apply(p) ? p.region.id : 0;
    }
};

bool make_rig(Rig& r, const std::string& dir) {
    fs::remove_all(dir);
    r.dir = dir;
    SessionConfig cfg;
    cfg.dir = dir;
    cfg.track_count = 1;
    cfg.ring_seconds = 0.1;
    cfg.sample_rate = kRate;
    cfg.playback.declick_frames = kDeclick;
    r.session = std::make_unique<Session>(cfg);
    if (!r.session->create_dirs()) return false;
    r.doc = std::make_unique<model::Document>(engine_document(*r.session));
    r.track = r.doc->current().edit->tracks[0]->id;
    r.playlist = r.doc->current().edit->tracks[0]->active_playlist;
    for (int s = 0; s < kSources; ++s) {
        const std::string name = "Audio Files/s" + std::to_string(s) + ".wav";
        WavWriter w;
        if (!w.open(dir + "/" + name, kRate, 1, WavWriter::Format::Float32, 0)) return false;
        std::vector<float> data(static_cast<std::size_t>(kFile));
        for (int64_t i = 0; i < kFile; ++i) data[static_cast<std::size_t>(i)] = sample_of(s, i);
        if (!w.write(data.data(), data.size()) || !w.close()) return false;
        model::AddSource add;
        add.source.id = r.doc->current().next_id;
        add.source.path = name;
        add.source.channels = 1;
        add.source.length = kFile;
        add.source.format = model::AudioFormat::Float32;
        add.source.kind = model::SourceKind::Imported;
        if (!r.apply(add)) return false;
        r.sources[s] = add.source.id;
    }
    return true;
}

// The left side of [0, end), bounced offline.
bool heard(Rig& r, int64_t end, uint32_t declick, std::vector<float>& left) {
    api::BounceOptions o;
    o.format = api::BounceFormat::Float32;
    o.end = static_cast<uint64_t>(end);
    BounceHooks hooks;
    hooks.declick_frames = declick;
    BounceResult res;
    std::string why;
    if (!bounce_offline(r.doc->current(), r.dir, o, hooks, res, why)) {
        std::fprintf(stderr, "bounce: %s\n", why.c_str());
        return false;
    }
    WavReader rd;
    if (!rd.open(r.dir + "/" + res.relative_path, why) || rd.channels() != 2 ||
        rd.frames() != end) {
        return false;
    }
    std::vector<float> both(static_cast<std::size_t>(end) * 2);
    if (rd.read(0, end, both.data()) != end) return false;
    left.resize(static_cast<std::size_t>(end));
    for (std::size_t i = 0; i < left.size(); ++i) left[i] = both[2 * i];
    return true;
}

float largest_step(const std::vector<float>& x) {
    float most = 0.0f;
    for (std::size_t i = 1; i < x.size(); ++i) most = std::max(most, std::fabs(x[i] - x[i - 1]));
    return most;
}

int test_a_cut_to_silence_does_not_click() {
    Rig r;
    CHECK(make_rig(r, "test_declick_silence"));
    CHECK(r.place(kHigh, 6000, 6000, 1000) != 0);
    const uint64_t revision = r.doc->current().revision;
    std::vector<float> raw, smooth;
    CHECK(heard(r, 20000, 0, raw));
    CHECK(largest_step(raw) > kStep);
    CHECK(heard(r, 20000, kDeclick, smooth));
    CHECK(largest_step(smooth) < kSmooth);
    // Inside the clip only, and only at its edges.
    for (std::size_t i = 0; i < raw.size(); ++i) {
        const auto t = static_cast<int64_t>(i);
        const bool edge = (t >= 6000 && t < 6000 + kDeclick) || (t >= 12000 - kDeclick && t < 12000);
        if (!edge) CHECK(raw[i] == smooth[i]);
    }
    CHECK(r.doc->current().revision == revision);
    return 0;
}

int test_a_split_plays_bit_for_bit() {
    Rig r;
    CHECK(make_rig(r, "test_declick_split"));
    const model::Id whole = r.place(kSine, 0, kFile, 0);
    CHECK(whole != 0);
    std::vector<float> before, after;
    CHECK(heard(r, 20000, kDeclick, before));
    model::SplitRegion split;
    split.playlist = r.playlist;
    split.region = whole;
    split.at = 7001;
    split.new_right_id = r.doc->current().next_id;
    CHECK(r.apply(split));
    CHECK(heard(r, 20000, kDeclick, after));
    CHECK(before == after);
    return 0;
}

int test_clips_that_meet_are_crossfaded() {
    // Audio before the cut in the right file; then only after it in the left.
    for (const int64_t offset : {int64_t{1000}, int64_t{0}}) {
        Rig r;
        CHECK(make_rig(r, "test_declick_meet"));
        CHECK(r.place(kHigh, 0, 8000, 0) != 0);
        CHECK(r.place(kLow, 8000, kFile - offset, offset) != 0);
        std::vector<float> raw, smooth;
        CHECK(heard(r, 16000, 0, raw));
        CHECK(largest_step(raw) > 2 * kStep);
        CHECK(heard(r, 16000, kDeclick, smooth));
        CHECK(largest_step(smooth) < kSmooth);
        const std::size_t cut = 8000;
        // The attack at the cut is whole when the file has audio before it.
        if (offset > 0) CHECK(smooth[cut] == raw[cut]);
        if (offset == 0) CHECK(smooth[cut - 1] == raw[cut - 1]);
    }
    return 0;
}

// What a consolidated or frozen range leaves: another file with the same
// audio beside the clip it came from. No dip at the join.
int test_the_same_audio_from_another_file_has_no_dip() {
    Rig r;
    CHECK(make_rig(r, "test_declick_same_audio"));
    CHECK(r.place(kHigh, 0, 8000, 0) != 0);
    CHECK(r.place(kHighAgain, 8000, kFile, 0) != 0);
    std::vector<float> smooth;
    CHECK(heard(r, 16000, kDeclick, smooth));
    for (const float v : smooth) CHECK(std::fabs(v - smooth[0]) < 1e-5f);
    return 0;
}

int test_file_ends_and_own_fades_stay() {
    Rig r;
    CHECK(make_rig(r, "test_declick_own"));
    // A whole file: its start and end are not cuts.
    CHECK(r.place(kHigh, 1000, kFile, 0) != 0);
    // A clip the operator faded at both ends.
    const model::Id own = r.place(kHigh, 60000, 4000, 2000);
    CHECK(own != 0);
    for (const model::FadeEnd end : {model::FadeEnd::In, model::FadeEnd::Out}) {
        model::SetFade f;
        f.playlist = r.playlist;
        f.region = own;
        f.end = end;
        f.fade.length = 1000;
        CHECK(r.apply(f));
    }
    std::vector<float> raw, smooth;
    CHECK(heard(r, 70000, 0, raw));
    CHECK(heard(r, 70000, kDeclick, smooth));
    CHECK(raw == smooth);
    return 0;
}

int test_consolidate_keeps_what_playback_plays() {
    Rig r;
    CHECK(make_rig(r, "test_declick_consolidate"));
    CHECK(r.place(kHigh, 0, 4000, 500) != 0);
    CHECK(r.place(kLow, 4000, 4000, 1000) != 0);
    CHECK(r.place(kSine, 10000, 4000, 1000) != 0);
    std::vector<float> played, rendered;
    CHECK(heard(r, 16000, kDeclick, played));
    ConsolidateRequest rq;
    rq.track = r.track;
    rq.start = 0;
    rq.end = 14000;
    std::vector<model::ReplicationUpdate> updates;
    std::string why;
    const bool done =
        consolidate(*r.doc, *r.session, r.dir, rq, ConsolidateHooks{}, updates, why);
    if (!done) std::fprintf(stderr, "consolidate: %s\n", why.c_str());
    CHECK(done);
    CHECK(heard(r, 16000, kDeclick, rendered));
    for (std::size_t i = 0; i < played.size(); ++i) {
        // The session's format may be 24-bit.
        CHECK(std::fabs(played[i] - rendered[i]) < 1e-5f);
    }
    return 0;
}

}  // namespace

int main() {
    if (test_a_cut_to_silence_does_not_click() != 0) return 1;
    if (test_a_split_plays_bit_for_bit() != 0) return 1;
    if (test_clips_that_meet_are_crossfaded() != 0) return 1;
    if (test_the_same_audio_from_another_file_has_no_dip() != 0) return 1;
    if (test_file_ends_and_own_fades_stay() != 0) return 1;
    if (test_consolidate_keeps_what_playback_plays() != 0) return 1;
    std::printf("edge_declick: all passed\n");
    return 0;
}
