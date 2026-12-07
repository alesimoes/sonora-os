// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks Phase 2, the kit (design 18.1; validation D13's listing):
// roles from timbre with neutral names, names only as hints, same-source
// copies linked, the kit proposed until the operator confirms it, and the
// report block filled from the analysis.
#include "phase2_harness.h"
#include "synctracks/phase2/drum_inputs.h"
#include "synctracks/phase2/drum_roles.h"
#include "synctracks/phase2/phase2_fill.h"

using namespace phase2_test;

namespace {

const TrackRole* role_of(const DrumAnalysis& a, std::uint64_t id) {
    for (const auto& r : a.roles)
        if (r.id == id) return &r;
    return nullptr;
}

void names() {
    std::printf("names as hints\n");
    CHECK(role_from_name("BMB") == DrumRole::kick);
    CHECK(role_from_name("Kick In") == DrumRole::kick);
    CHECK(role_from_name("CX") == DrumRole::snare);
    CHECK(role_from_name("CX 2") == DrumRole::snare);
    CHECK(role_from_name("CXVerb") == DrumRole::none);
    CHECK(role_from_name("T1") == DrumRole::tom);
    CHECK(role_from_name("CH") == DrumRole::hat);
    CHECK(role_from_name("OVERS") == DrumRole::overhead);
    CHECK(role_from_name("Bass DI") == DrumRole::none);
}

std::vector<float> bass_track(const Song& s) {
    std::vector<float> x(std::size_t(s.beats.back() + 3.0 * kRate), 0.0f);
    for (std::size_t k = 0; k + 1 < s.beats.size(); k += 2)
        for (std::int64_t i = 0; i < std::int64_t(s.beats[k + 1] - s.beats[k]); ++i)
            add(x, std::int64_t(s.beats[k]) + i, 0.4 * std::sin(2.0 * kPi * 55.0 * i / kRate) * std::exp(-double(i) / kRate / 0.8));
    return x;
}

// A 50 Hz hit of time constant `tau_s` at 0.5 s and more at `others_s`
// seconds from it, classified as track_role does. `reread`: pair_decay
// replaced the 150-350 ms figure.
DrumRole low_hit_among(double tau_s, std::vector<double> others_s, bool& reread) {
    others_s.push_back(0.0);
    std::sort(others_s.begin(), others_s.end());
    std::vector<float> x(std::size_t(1.5 * kRate), 0.0f);
    std::vector<sonora::analyze::synctracks::Onset> on;
    std::size_t j = 0;
    for (const double rel : others_s) {
        const double at = (0.5 + rel) * kRate;
        for (std::size_t i = std::size_t(at); i < x.size(); ++i) {
            const double t = (double(i) - at) / kRate;
            x[i] += float(0.8 * std::sin(2.0 * kPi * 50.0 * t) * std::exp(-t / tau_s));
        }
        sonora::analyze::synctracks::Onset o;
        o.start = at;
        o.peak = at + 0.005 * kRate;
        o.strength = 1.0f;
        if (rel == 0.0) j = on.size();
        on.push_back(o);
    }
    const std::vector<float> none(x.size(), 0.0f);  // 50 Hz is all under 100 Hz and 400 Hz
    HitProfile p = hit_profile(x, x, x, none, on[j].peak, kRate);
    const double d = pair_decay(x, on, j, p, kRate);
    reread = d != p.decay;
    p.decay = d;
    return classify_hit(p);
}

void pair_tail() {
    std::printf("a low hit with one stroke 100 ms on: a decaying kick is a kick, a held note is not\n");
    bool reread = false;
    CHECK(low_hit_among(0.2, {0.100}, reread) == DrumRole::kick);  // D8's sixteenth
    CHECK(reread);
    CHECK(low_hit_among(0.8, {0.100}, reread) == DrumRole::none);
    CHECK(low_hit_among(0.8, {}, reread) == DrumRole::none);
    CHECK(!reread);
    // A run (strokes on both sides, or several after) keeps the 150-350 ms reading.
    low_hit_among(0.8, {0.080, 0.160, 0.240}, reread);
    CHECK(!reread);
    low_hit_among(0.8, {-0.100, 0.100}, reread);
    CHECK(!reread);
}

void kit_roles() {
    std::printf("roles on the synthetic kit (neutral names), a kick duplicate and a bass\n");
    Song s = backbeat(steady_beats(110.0, 16), 16, true);
    human(s, 6.0, 2.0, 91);
    std::vector<DrumTrackInput> in = inputs_of(render_kit(s, 9, {kKick, kSnare, kHat, kTom1, kTom2, kCymbal}));
    DrumTrackInput dup;
    dup.id = 20;
    dup.name = "Audio 20";
    dup.audio = in.front().audio;  // the kick, a duplicate
    in.push_back(dup);
    DrumTrackInput bass;
    bass.id = 30;
    bass.name = "Audio 30";
    bass.audio = bass_track(s);
    in.push_back(std::move(bass));
    const DrumAnalysis a = analyse(in);
    for (const auto& r : a.roles)
        std::printf("    %llu %s: %s (%.2f)%s, proposed %d, linked to %llu\n", (unsigned long long)r.id, r.name.c_str(),
                    drum_role_name(r.role), r.role_confidence, r.from_name ? " by name" : "", int(r.proposed),
                    (unsigned long long)r.linked_to);
    const DrumRole want[] = {DrumRole::kick, DrumRole::snare, DrumRole::hat, DrumRole::tom, DrumRole::tom, DrumRole::overhead};
    for (int d = 0; d < kDrums; ++d) {
        const TrackRole* r = role_of(a, std::uint64_t(d + 1));
        CHECK(r && r->role == want[d] && r->proposed && !r->from_name);
    }
    const TrackRole* dr = role_of(a, 20);
    CHECK(dr && dr->proposed && dr->linked_to == 1);
    const TrackRole* br = role_of(a, 30);
    CHECK(br && br->role == DrumRole::none && !br->proposed);
    CHECK(!a.kit_confirmed);
    CHECK(a.windows.size() == 1);

    std::printf("the operator's list wins and confirms\n");
    const DrumAnalysis c = analyse(in, {1, 2, 20});
    CHECK(c.kit_confirmed);
    CHECK(c.kit_members.size() == 3);
    const TrackRole* hr = role_of(c, 3);
    CHECK(hr && hr->proposed && !hr->in_kit);

    std::printf("the report block\n");
    const sonora::analyze::SyncPhase2 p = phase2_block(a, 4, false);
    CHECK(p.tracks.size() == a.roles.size());
    CHECK(p.windows.size() == a.windows.size());
    CHECK(int(p.beats.size()) == a.grid.beats);
    CHECK(p.scatter_ms > 0.0 && p.scatter_ms < 20.0);
    // One window, so one tempo; the map starts at frame 0 (a3d190277, 18.4):
    // a lead-in bar ends on the window's first beat when it starts later.
    const bool late = a.windows.size() == 1 && std::llround(a.windows.front().from_frame) > 0;
    CHECK(!p.tempo_entries.empty() && p.tempo_entries.front().at == 0);
    CHECK(p.tempo_entries.size() == (late ? 2u : 1u));
    if (late && p.tempo_entries.size() == 2) CHECK(p.tempo_entries.back().at == std::int64_t(std::llround(a.windows.front().from_frame)));
    const sonora::analyze::SyncPhase2 w = phase2_block(a, 4, true);
    CHECK(w.tempo_written && w.beats.size() == p.beats.size());
    // The written map's beats: whole-frame at, float bpm (18.4), the first on
    // the window's start, not on the lead-in's frame 0.
    if (!w.beats.empty() && !a.windows.empty()) CHECK(w.beats.front() == std::int64_t(std::llround(a.windows.front().from_frame)));
}

void units() {
    std::printf("the kit as one unit\n");
    using sonora::analyze::synctracks::UnitSpec;
    std::vector<UnitSpec> u = {{"Drums", {1, 2}}, {"Bass", {3}}, {"Room", {4}}};
    kit_as_one_unit(u, {1, 2, 4});
    CHECK(u.size() == 2);
    CHECK(u[0].name == "Kit" && u[0].track_ids == std::vector<std::uint64_t>({1, 2, 4}));
    CHECK(u[1].name == "Bass");
    const auto per = per_track_specs({{"Drums", {1, 2}}}, [](std::uint64_t id) { return id == 1 ? std::string("BMB") : std::string(); });
    CHECK(per.size() == 2 && per[0].name == "BMB" && per[1].name == "Drums #2");
}

}  // namespace

int main() {
    names();
    units();
    kit_roles();
    pair_tail();
    return sync_test::finish("analyze_synctracks_phase2_roles");
}
