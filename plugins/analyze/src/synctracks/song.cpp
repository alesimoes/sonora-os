// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/song.h"

#include <algorithm>
#include <cmath>

#include "beat/classical_beat_detector.h"
#include "key/classical_key_detector.h"
#include "key/decimator.h"

namespace sonora::analyze::synctracks {

namespace {

void add_into(std::vector<float>& acc, const std::vector<float>& x) {
    if (acc.size() < x.size()) acc.resize(x.size(), 0.0f);
    for (std::size_t i = 0; i < x.size(); ++i) acc[i] += x[i];
}

bool beat_of(const std::vector<float>& x, const std::atomic<bool>* cancel, double rate, TempoSource& out) {
    const std::vector<std::vector<float>> planar{x};
    MemorySource src(planar, kSongRate);
    RunOptions run;
    run.cancel = cancel;
    ClassicalBeatDetector det;
    BeatResult b;
    std::string why;
    if (!det.detect(src, run, b, why) || b.beats.empty()) return false;
    out.bpm = b.bpm;
    out.confidence = std::clamp(b.confidence, 0.0, 1.0);
    out.beats.clear();
    for (auto f : b.beats) out.beats.push_back(double(f) * rate / kSongRate);
    return true;
}

}  // namespace

void SongAccumulator::add(std::size_t unit, const std::vector<std::vector<float>>& members, const UnitFeatures& f) {
    std::vector<float> mono;
    for (const auto& m : members) add_into(mono, m);
    key::Decimator dec;
    std::vector<float> low;
    if (dec.prepare(rate_, kSongRate)) dec.process(mono.data(), mono.size(), low);
    add_into(mix_, low);
    if (f.perc < 0.5 && f.strong >= 8) {
        add_into(pitched_, low);
        any_pitched_ = true;
    }
    const double score = double(f.strong) * (0.25 + f.perc);
    top_.push_back({unit, score, std::move(low)});
    std::stable_sort(top_.begin(), top_.end(), [](const Kept& a, const Kept& b) { return a.score > b.score; });
    if (top_.size() > kTopUnits) top_.pop_back();
}

bool SongAccumulator::tempo_sources(std::vector<UnitFeatures>& units, const std::atomic<bool>* cancel,
                                    std::vector<TempoSource>& out) const {
    out.clear();
    std::size_t largest = 0;
    for (const auto& u : units) largest = std::max(largest, u.strong);
    TempoSource mix;
    if (beat_of(mix_, cancel, rate_, mix)) {
        mix.strong = largest;
        out.push_back(mix);
    }
    if (cancel && cancel->load()) return false;
    for (const Kept& k : top_) {
        TempoSource s;
        if (!beat_of(k.audio, cancel, rate_, s)) continue;
        s.strong = units[k.unit].strong;
        units[k.unit].has_beat = true;
        units[k.unit].beat = s;
        out.push_back(s);
        if (cancel && cancel->load()) return false;
    }
    return true;
}

void SongAccumulator::key(SyncReport& r) const {
    if (!any_pitched_) return;
    const std::vector<std::vector<float>> planar{pitched_};
    MemorySource src(planar, kSongRate);
    ClassicalKeyDetector det;
    KeyResult k;
    std::string why;
    if (!det.detect(src, RunOptions{}, k, why) || !tonic_name(k.tonic)) return;
    r.key = std::string(tonic_name(k.tonic)) + (k.mode == KeyMode::major ? " major" : " minor");
    r.key_confidence = std::clamp(k.confidence, 0.0, 1.0);
}

std::size_t auto_reference(const std::vector<UnitFeatures>& units, const std::vector<double>& beats, double rate,
                           bool click, double& tight_out, std::string& error) {
    std::size_t best = units.size();
    double bs = -1.0, bt = 0.0;
    bool any_beat = false;
    for (std::size_t i = 0; i < units.size(); ++i) {
        if (!units[i].has_beat) continue;
        any_beat = true;
        int sub = 4;
        const double t = tightness(units[i].onsets, beats, &sub);
        const double c = coverage(units[i].onsets, beats, rate);
        // 5.4 (54fa0e7e2): a reference qualifies by a time, not a phase:
        // spread_ms <= 15 and cover >= 0.5. A loose part is no reference:
        // aligning the band to it is worse than nothing.
        if (spread_ms(t, beats, sub, rate) > 15.0 || c < 0.5) continue;
        const double s = units[i].beat.confidence * std::log(1.0 + double(units[i].strong)) * (0.25 + units[i].perc) * t * t * c;
        if (s > bs) bs = s, best = i, bt = t;
    }
    if (!any_beat) {
        error = "sync-tracks: no track has a beat to follow";
        return units.size();
    }
    if (best == units.size()) {
        // No automatic switch to the grid: the operator chooses it (5.4).
        error = click ? "sync-tracks: no track is steady enough to follow; the song was played to a click: try the Grid reference"
                      : "sync-tracks: no track is steady enough to follow";
        return units.size();
    }
    tight_out = bt;
    return best;
}

}  // namespace sonora::analyze::synctracks
