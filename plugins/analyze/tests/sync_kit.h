// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks Phase 2 kit tests: a synthetic kit plan input (no audio) with
// a known grid and known deviations, for the planner's rules (validation
// D8 to D11), and the drummer of validation section "Phase 2" as audio for
// the pipeline scenarios (D12 to D14).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

#include "sync_harness.h"
#include "synctracks/phase2/kit_plan.h"
#include "synctracks/phase2/kit_stage.h"

namespace sync_kit {

using namespace sync_test;
using sync_synth::frames;
using sync_synth::Rng;

constexpr double kBpm = 110.0;
constexpr int kBeats = 128;  // 32 bars of 4/4

inline double period() { return kRate * 60.0 / kBpm; }
inline double beat_frame(int k) { return 0.5 * kRate + k * period(); }

// Deviations in frames, one per beat: N(0, sd) clamped to +-clamp_ms, so
// that only the hits a scenario displaces pass Minimal's 2.5 sigma (the
// validation asserts "exactly those three"; an unclamped normal draws one
// 2.5-sigma hit in eighty by itself).
inline std::vector<double> deviations(double sd_ms, double clamp_ms, std::uint64_t seed) {
    Rng g(seed);
    std::vector<double> d(kBeats);
    for (double& x : d) x = frames(std::clamp(sd_ms * g.normal(), -clamp_ms, clamp_ms));
    return d;
}

inline Onset onset_at(double t, double end_ms = 4.0) {
    Onset o;
    o.peak = t;
    o.start = t - frames(1.0);
    o.end = t + frames(end_ms);
    o.strength = 1.0f;
    o.transient = true;
    o.amp = 1.0f;
    return o;
}

// The backbeat (kick on 1 and 3, snare on 2 and 4), one hit per beat at
// beat_frame(k) + dev[k], one window of scatter `sd_ms`.
inline KitInput backbeat(const std::vector<double>& dev, double sd_ms) {
    KitInput in;
    in.confirmed = true;
    for (int k = 0; k < kBeats; ++k) {
        KitHit h;
        h.onset = in.onsets.size();
        h.role = k % 2 == 0 ? KitRole::kick : KitRole::snare;
        h.grid = beat_frame(k);
        h.at = h.grid + dev[std::size_t(k)];
        h.spacing = period() / 4.0;
        h.window = 0;
        in.onsets.push_back(onset_at(h.at));
        in.hits.push_back(h);
    }
    in.windows.push_back(KitWindow{frames(sd_ms), true});
    return in;
}

// Inserts a kick `after_ms` after hit `i` (same grid position: it ran
// over), with the first hit's attack lasting `end_ms`; returns its index.
inline std::size_t add_kick_after(KitInput& in, std::size_t i, double after_ms, double end_ms) {
    in.onsets[in.hits[i].onset].end = in.hits[i].at + frames(end_ms);
    KitHit h = in.hits[i];
    h.role = KitRole::kick;
    h.at = in.hits[i].at + frames(after_ms);
    h.onset = in.onsets.size();
    in.onsets.push_back(onset_at(h.at));
    in.hits.insert(in.hits.begin() + std::ptrdiff_t(i) + 1, h);
    // Onset indices stay as given; the hits stay in time order.
    return i + 1;
}

inline KitSettings settings(KitPreset p) {
    KitSettings s;
    s.rate = kRate;
    s.preset = p;
    return s;
}

inline double final_error(const KitInput& in, const KitPlan& p, std::size_t i) {
    return in.hits[i].at + double(p.shift[i]) - in.hits[i].grid;
}

// ---- the drummer as audio (validation "Phase 2": kick, snare, hat and a
// stereo-less overhead hearing all of them 3 ms late with a cymbal on
// every downbeat, tau 600 ms) ----

struct Drummer {
    std::vector<double> beats;  // nominal, whole frames, kBeats + 1
    sync_synth::Kit kit;
    std::vector<float> kick, snare, hat, overhead;
};

// `dev` per beat (shared by every part in the beat, as `human`); then each
// kick index in `displace` is put exactly `displace_ms` off its beat (kick
// only), so it is beyond Minimal's 2.5 sigma whatever its beat drew.
inline Drummer drummer(const std::vector<double>& dev, const std::vector<std::size_t>& displace,
                       const std::vector<double>& displace_ms, std::uint64_t seed) {
    Drummer d;
    for (int k = 0; k <= kBeats; ++k) d.beats.push_back(std::round(beat_frame(k)));
    d.kit = sync_synth::kit(d.beats);
    auto beat_of = [&](double t) {
        const auto it = std::upper_bound(d.beats.begin(), d.beats.end(), t);
        return it == d.beats.begin() ? std::size_t(0) : std::min(std::size_t(it - d.beats.begin()) - 1, dev.size() - 1);
    };
    for (sync_synth::Notes* v : {&d.kit.kick, &d.kit.snare, &d.kit.hat})
        for (sync_synth::Note& n : *v) n.dev = dev[beat_of(n.time)];
    for (std::size_t i = 0; i < displace.size() && i < displace_ms.size(); ++i)
        if (displace[i] < d.kit.kick.size()) d.kit.kick[displace[i]].dev = frames(displace_ms[i]);
    const double seconds = d.beats.back() / kRate + 1.5;
    d.kick = d.snare = d.hat = sync_synth::silence(seconds);
    sync_synth::Notes kick = d.kit.kick, snare = d.kit.snare, hat = d.kit.hat;
    for (auto& n : kick) n.tau = 0.12;
    for (auto& n : snare) n.tau = 0.07;
    for (auto& n : hat) n.tau = 0.03, n.level *= 0.5;
    sync_synth::burst(d.kick, kick, seed, true);
    sync_synth::burst(d.snare, snare, seed + 1);
    sync_synth::burst(d.hat, hat, seed + 2);
    d.overhead = sync_synth::silence(seconds);
    for (const std::vector<float>* x : {&d.kick, &d.snare, &d.hat}) sync_synth::bleed(d.overhead, *x, -6.0, 3.0);
    sync_synth::Notes cymbal;
    for (std::size_t k = 0; k < d.beats.size(); k += 4) {
        sync_synth::Note n;
        n.time = d.beats[k] + frames(3.0);
        n.dev = dev[std::min(k, dev.size() - 1)];
        n.tau = 0.6;
        cymbal.push_back(n);
    }
    sync_synth::burst(d.overhead, cymbal, seed + 3, false, 0.3);
    return d;
}

inline std::vector<std::vector<float>> kit_mics(const Drummer& d) { return {d.kick, d.snare, d.hat, d.overhead}; }

// The test's drum analysis: the truth's grid and roles, tied to the kit
// unit's pooled onsets, so the pipeline scenarios test the planner and the
// pipeline, not the drum analysis (that is the Phase 2 analysis' suite).
struct TruthAnalysis {
    const Drummer* d = nullptr;
    double scatter_ms = 8.0;
    bool confirmed = true;
    std::vector<std::uint64_t> wanted;  // extra ids the analysis links to the kit
    bool operator()(const UnitSpec& kit, const Members&, const std::vector<Onset>& on, KitInput& in, std::string&) const {
        in = KitInput{};
        in.confirmed = confirmed;
        in.members_wanted = kit.track_ids;
        in.members_wanted.insert(in.members_wanted.end(), wanted.begin(), wanted.end());
        // The detector's constant latency against the notes' times.
        std::vector<double> lat;
        for (const sync_synth::Notes* v : {&d->kit.kick, &d->kit.snare})
            for (const sync_synth::Note& n : *v)
                for (const Onset& o : on)
                    if (std::fabs(o.peak - n.at()) < frames(5.0)) lat.push_back(o.peak - n.at());
        std::sort(lat.begin(), lat.end());
        const double bias = lat.empty() ? 0.0 : lat[lat.size() / 2];
        for (int role = 0; role < 2; ++role)
            for (const sync_synth::Note& n : role == 0 ? d->kit.kick : d->kit.snare) {
                std::size_t best = on.size();
                double bd = frames(5.0);
                for (std::size_t i = 0; i < on.size(); ++i)
                    if (std::fabs(on[i].peak - n.at() - bias) <= bd) bd = std::fabs(on[i].peak - n.at() - bias), best = i;
                if (best == on.size()) continue;
                KitHit h;
                h.onset = best;
                h.role = role == 0 ? KitRole::kick : KitRole::snare;
                h.at = on[best].peak;
                h.grid = n.time + bias;
                h.spacing = period() / 4.0;
                h.window = 0;
                in.hits.push_back(h);
            }
        std::sort(in.hits.begin(), in.hits.end(), [](const KitHit& a, const KitHit& b) { return a.at < b.at; });
        in.windows.push_back(KitWindow{frames(scatter_ms), true});
        return true;
    }
};

}  // namespace sync_kit
