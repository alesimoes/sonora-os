// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/sync_pipeline.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "beat/classical_beat_detector.h"
#include "key/classical_key_detector.h"
#include "synctracks/joins.h"
#include "synctracks/offsets.h"
#include "synctracks/onsets.h"

namespace sonora::analyze::synctracks {

namespace {

struct Pass1 {
    std::vector<Onset> onsets;
    BeatResult beat;
    bool beat_found = false;
    std::size_t strong = 0;
    double percussive = 0.0;  // share of strong onsets with a sharp attack
    std::int64_t frames = 0;
};

// How many strong onsets rise from near quiet: drums do, a sustained bass
// or guitar mostly does not. Auto prefers the percussive unit, the one the
// others are played against.
double percussive_share(const std::vector<float>& x, double rate, const std::vector<Onset>& on, float min_strength) {
    const std::int64_t w = std::int64_t(0.02 * rate), n = std::int64_t(x.size());
    auto rms = [&](std::int64_t a, std::int64_t b) {
        a = std::max<std::int64_t>(0, a), b = std::min(n, b);
        double e = 0.0;
        for (std::int64_t i = a; i < b; ++i) e += double(x[std::size_t(i)]) * x[std::size_t(i)];
        return b > a ? std::sqrt(e / double(b - a)) : 0.0;
    };
    std::size_t strong = 0, sharp = 0;
    for (const Onset& o : on) {
        if (o.strength < min_strength) continue;
        ++strong;
        const std::int64_t f = std::int64_t(o.frame);
        if (rms(f - w, f) < 0.35 * rms(f, f + w)) ++sharp;
    }
    return strong ? double(sharp) / double(strong) : 0.0;
}

std::size_t strong_count(const std::vector<Onset>& v, float min_strength) {
    return std::size_t(std::count_if(v.begin(), v.end(), [&](const Onset& o) { return o.strength >= min_strength; }));
}

bool detect_beat(const std::vector<float>& mono, double rate, const std::atomic<bool>* cancel, BeatResult& out) {
    const std::vector<std::vector<float>> planar{mono};
    MemorySource src(planar, rate);
    RunOptions run;
    run.cancel = cancel;
    ClassicalBeatDetector det;
    std::string why;
    return det.detect(src, run, out, why) && !out.beats.empty();
}

void detect_key(const std::vector<float>& mono, double rate, SyncReport& r) {
    const std::vector<std::vector<float>> planar{mono};
    MemorySource src(planar, rate);
    ClassicalKeyDetector det;
    KeyResult k;
    std::string why;
    if (!det.detect(src, RunOptions{}, k, why) || !tonic_name(k.tonic)) return;
    r.key = std::string(tonic_name(k.tonic)) + (k.mode == KeyMode::major ? " major" : " minor");
    r.key_confidence = std::clamp(k.confidence, 0.0, 1.0);
}

// The reference's beats subdivided to sixteenths, moved onto the onset
// detector's own time base: the median distance from each beat to the
// reference's nearest onset. The beat pass places beats from the attack's
// first sample, and this detector a little later, so the two must not be
// compared raw.
std::vector<Onset> grid_onsets(const BeatResult& b, const std::vector<Onset>& ref, double rate) {
    std::vector<double> d;
    for (auto beat : b.beats) {
        double best = 1e18;
        for (const Onset& o : ref)
            if (std::fabs(o.frame - double(beat)) < std::fabs(best)) best = o.frame - double(beat);
        if (std::fabs(best) < 0.03 * rate) d.push_back(best);
    }
    const double bias = median_of(d);
    std::vector<Onset> g;
    for (std::size_t i = 0; i + 1 < b.beats.size(); ++i) {
        const double a = double(b.beats[i]), step = double(b.beats[i + 1] - b.beats[i]) / 4.0;
        for (int k = 0; k < 4; ++k) g.push_back({a + k * step + bias, 1.0f});
    }
    if (!b.beats.empty()) g.push_back({double(b.beats.back()) + bias, 1.0f});
    return g;
}

std::size_t pick_reference(const std::vector<UnitSpec>& units, const std::vector<Pass1>& p, const std::string& want) {
    if (want != "auto" && want != "grid") {
        for (std::size_t i = 0; i < units.size(); ++i)
            for (auto id : units[i].track_ids)
                if (std::to_string(id) == want) return i;
        return units.size();
    }
    std::size_t best = units.size();
    double bs = 0.0;
    for (std::size_t i = 0; i < units.size(); ++i) {
        if (!p[i].beat_found) continue;
        const double s = p[i].beat.confidence * double(p[i].strong) * (0.25 + p[i].percussive);
        if (s > bs) bs = s, best = i;
    }
    return best;
}

// Joins between the stretches; a pair with no clean join is kept as one.
void build_unit(const JoinContext& c, std::vector<Stretch> st, SyncUnit& u) {
    std::vector<SyncJoin> joins;
    for (std::size_t i = 1; i < st.size();) {
        SyncJoin j;
        if (plan_join(c, st[i - 1].last_at, st[i].first_at, st[i - 1].offset, st[i].offset, j) &&
            (joins.empty() || j.at > joins.back().at)) {
            joins.push_back(j);
            ++i;
            continue;
        }
        Stretch& a = st[i - 1];
        const Stretch& b = st[i];
        const double n = double(a.count + b.count);
        a.offset = std::int64_t(std::llround((double(a.offset) * a.count + double(b.offset) * b.count) / n));
        a.confidence = std::min(a.confidence, b.confidence);
        a.count += b.count;
        a.last_at = b.last_at;
        st.erase(st.begin() + std::ptrdiff_t(i));
        // The join before the merged stretch was planned for its old offset.
        if (!joins.empty()) {
            joins.pop_back();
            --i;
        }
    }
    for (std::size_t i = 0; i < st.size(); ++i) {
        SyncSegment s;
        s.start = i == 0 ? 0 : joins[i - 1].at - st[i].offset;
        s.offset = st[i].offset;
        s.confidence = std::clamp(st[i].confidence, 0.0, 1.0);
        s.matches = int(st[i].count);
        u.segments.push_back(s);
    }
    u.joins = std::move(joins);
}

}  // namespace

bool run_sync(UnitRenderer& renderer, const std::vector<UnitSpec>& units, const SyncSettings& set,
              const std::atomic<bool>* cancel, const std::function<void(int, int)>& progress, SyncReport& out,
              std::string& error) {
    if (units.empty()) return error = "sync-tracks: no audio track to analyse", false;
    const double rate = renderer.rate();
    const int total = int(units.size()) * 2;
    OffsetSettings os;
    os.max_lag = rate * set.max_lag_ms / 1000.0;
    os.change = rate * set.change_ms / 1000.0;
    auto cancelled = [&] { return cancel && cancel->load(); };

    std::vector<Pass1> p(units.size());
    std::vector<float> mono;
    for (std::size_t i = 0; i < units.size(); ++i) {
        if (!renderer.render(units[i], mono, error)) return false;
        p[i].frames = std::int64_t(mono.size());
        if (!detect_onsets(mono, rate, cancel, p[i].onsets) || cancelled()) return error = "cancelled", false;
        p[i].strong = strong_count(p[i].onsets, os.min_strength);
        p[i].percussive = percussive_share(mono, rate, p[i].onsets, os.min_strength);
        p[i].beat_found = detect_beat(mono, rate, cancel, p[i].beat);
        if (cancelled()) return error = "cancelled", false;
        if (progress) progress(int(i) + 1, total);
    }
    const std::size_t ref = pick_reference(units, p, set.reference);
    if (ref == units.size())
        return error = set.reference == "auto" || set.reference == "grid"
                           ? "sync-tracks: no track has a beat to follow"
                           : "sync-tracks: the reference track " + set.reference + " is not among the analysed tracks",
               false;
    const bool grid = set.reference == "grid";
    if (grid && !p[ref].beat_found) return error = "sync-tracks: the reference has no beat grid", false;

    SyncReport r;
    r.sample_rate = std::uint32_t(std::llround(rate));
    r.reference_mode = grid ? "grid" : set.reference == "auto" ? "auto" : "track";
    r.session_bpm = set.session_bpm;
    for (const Pass1& q : p) r.frames = std::max(r.frames, q.frames);
    if (p[ref].beat_found) {
        r.tempo_found = true;
        r.bpm = p[ref].beat.bpm;
        r.bpm_confidence = std::clamp(p[ref].beat.confidence, 0.0, 1.0);
        r.beats = p[ref].beat.beats;
    }
    // The onset settings need the beat: a stretch lasts at least one.
    os.min_frames = r.tempo_found ? rate * 60.0 / r.bpm : rate * 0.5;
    const std::vector<Onset> target = grid ? grid_onsets(p[ref].beat, p[ref].onsets, rate) : p[ref].onsets;
    const std::size_t target_strong = strong_count(target, os.min_strength);

    for (std::size_t i = 0; i < units.size(); ++i) {
        SyncUnit u;
        u.name = units[i].name;
        u.track_ids = units[i].track_ids;
        u.onsets = int(p[i].onsets.size());
        u.reference = i == ref;
        if (i == ref && !grid) {
            u.confidence = r.bpm_confidence;
            u.reason = "reference";
            r.units.push_back(std::move(u));
            if (progress) progress(int(units.size() + i) + 1, total);
            continue;
        }
        if (!renderer.render(units[i], mono, error)) return false;
        if (i == ref) detect_key(mono, rate, r);
        const auto deltas = match_onsets(p[i].onsets, target, os);
        auto st = segment_deltas(deltas, p[i].strong, os);
        // Matched against the sparser of the two: a busy part over a sparse
        // reference has onsets with nothing to match, and that is no doubt.
        u.confidence = std::clamp(unit_confidence(st, std::min(p[i].strong, std::max<std::size_t>(1, target_strong))), 0.0, 1.0);
        if (st.empty() || u.confidence < kSyncMinConfidence) {
            char why[96];
            std::snprintf(why, sizeof why, "low confidence (%.2f): left alone", u.confidence);
            u.reason = st.empty() ? "no onset matches the reference: left alone" : why;
        } else {
            JoinContext c{&mono, rate, &p[i].onsets, &r.beats, std::max(1, set.beats_per_bar)};
            build_unit(c, std::move(st), u);
            const bool nothing = u.segments.size() == 1 && std::llabs(u.segments[0].offset) < std::llround(rate / 4000.0) + 1;
            u.applied = !nothing;
            u.reason = nothing ? "already in time" : "";
        }
        r.units.push_back(std::move(u));
        if (cancelled()) return error = "cancelled", false;
        if (progress) progress(int(units.size() + i) + 1, total);
    }
    if (!grid && r.key.empty()) {
        if (!renderer.render(units[ref], mono, error)) return false;
        detect_key(mono, rate, r);
    }
    if (!sync_report_valid(r, error)) return false;
    out = std::move(r);
    return true;
}

}  // namespace sonora::analyze::synctracks
