// SPDX-License-Identifier: GPL-3.0-or-later
#include "fixture_gen.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "gl_filters.h"
#include "sonora/native/saturator.h"
#include "sonora/pluck/pluck_string.h"

namespace sonora::analyze::guitar_layer::test {

namespace {

constexpr double kLeadS = 0.5;
constexpr double kDriveDb = 18.0;
constexpr double kHardShape = 2.0;

struct Step {
    double seconds;
    std::vector<int> semitones;
    bool palm;
    Kind kind;
};

std::vector<Step> part() {
    std::vector<Step> p;
    // Single notes E2 .. E5.
    for (const int s : {-29, -27, -24, -22, -19, -17, -15, -12, -10, -7, -5, -3, 0, 2, 4, 7, 5, 2, -2, -5, -9, -14})
        p.push_back({0.3, {s}, false, Kind::Single});
    // Power chords on the low strings: root, fifth, octave.
    for (const int r : {-29, -27, -26, -24, -22, -21, -19, -29, -24, -26})
        p.push_back({0.5, {r, r + 7, r + 12}, false, Kind::Power});
    // Palm-muted chugs.
    for (int i = 0; i < 8; ++i) p.push_back({0.15, {-29}, true, Kind::Single});
    for (int i = 0; i < 4; ++i) p.push_back({0.15, {-24}, true, Kind::Single});
    for (int i = 0; i < 4; ++i) p.push_back({0.2, {-27}, true, Kind::Single});
    // Three-voice chords: E major and A minor shapes.
    p.push_back({1.0, {-17, -13, -10}, false, Kind::Poly});
    p.push_back({1.0, {-12, -9, -5}, false, Kind::Poly});
    return p;
}

double uniform(std::uint64_t& s) { return pluck::burst_noise(s); }

void play(const Step& st, std::int64_t start, std::int64_t end, double rate, std::uint64_t& rng,
          std::vector<double>& mix) {
    for (const int semi : st.semitones) {
        pluck::StringSpec spec;
        spec.hz = api::layer_semitone_hz(semi) * std::exp2(8.0 * uniform(rng) / 1200.0);
        spec.t60_s = st.palm ? 0.25 : 1.5;
        spec.brightness = st.palm ? 0.2 : 0.7;
        spec.gain = 0.3;
        pluck::PluckString s;
        if (!s.start(spec, rate, rng++)) continue;
        const std::int64_t tail = static_cast<std::int64_t>(0.08 * rate);
        for (std::int64_t i = start; i < std::min<std::int64_t>(end + tail, std::int64_t(mix.size())); ++i) {
            if (i == end) s.damp(0.03);
            mix[std::size_t(i)] += s.tick();
        }
    }
}

void saturate(std::vector<float>& x, double rate) {
    auto sat = native::make_saturator();
    sat->prepare(rate, 512, 1);
    sat->set_param(native::saturator::kDrive, float(kDriveDb));
    sat->set_param(native::saturator::kShape, float(kHardShape));
    std::vector<float> out(x.size());
    for (std::size_t at = 0; at < x.size(); at += 512) {
        const std::uint32_t n = std::uint32_t(std::min<std::size_t>(512, x.size() - at));
        const float* in[1] = {x.data() + at};
        float* o[1] = {out.data() + at};
        const native::AudioBuffers io{in, o, nullptr, 1, 0, n};
        sat->process(io, nullptr, 0, native::Transport{});
    }
    x = std::move(out);
}

}  // namespace

Fixture make_fixture(double rate, int rounds, std::uint64_t seed) {
    Fixture f;
    f.audio.rate = rate;
    std::uint64_t rng = seed * 7919;
    const std::vector<Step> steps = part();
    double total = kLeadS;
    for (int r = 0; r < rounds; ++r)
        for (const Step& s : steps) total += s.seconds;
    std::vector<double> mix(std::size_t((total + 1.0) * rate), 0.0);
    double t = kLeadS;
    for (int r = 0; r < rounds; ++r)
        for (const Step& s : steps) {
            // A player's timing: up to 4 ms early or late, never across the step.
            const double jitter = 0.004 * uniform(rng);
            const std::int64_t start = std::int64_t(std::lround((t + jitter) * rate));
            const std::int64_t end = std::int64_t(std::lround((t + s.seconds) * rate)) - std::int64_t(0.01 * rate);
            play(s, start, end, rate, rng, mix);
            f.truth.push_back({start, end, s.semitones, s.palm, s.kind});
            t += s.seconds;
        }
    f.audio.samples.assign(mix.begin(), mix.end());
    filter_in_place(f.audio.samples, {lowpass(6000.0, 0.7071, rate)});
    saturate(f.audio.samples, rate);
    return f;
}

api::LayerAnalysis truth_document(const Fixture& f) {
    api::LayerAnalysis a;
    a.source_name = "Fixture Gtr";
    a.sample_rate = f.audio.rate;
    a.length = std::int64_t(f.audio.size());
    for (const TruthNote& t : f.truth) {
        api::LayerNote n;
        n.start = t.start;
        n.end = t.end;
        for (const int s : t.semitones) n.voices.push_back({api::layer_semitone_hz(s), s});
        n.articulation = t.palm ? api::LayerArticulation::PalmMute : api::LayerArticulation::Open;
        n.confidence = t.kind == Kind::Poly ? api::kLayerPolyConfidenceCap : 1.0;
        a.notes.push_back(n);
    }
    return a;
}

double Report::median_onset_ms() const {
    if (onset_error_ms.empty()) return 0.0;
    std::vector<double> v = onset_error_ms;
    std::sort(v.begin(), v.end());
    return v[v.size() / 2];
}

double Report::p95_onset_ms() const {
    if (onset_error_ms.empty()) return 0.0;
    std::vector<double> v = onset_error_ms;
    std::sort(v.begin(), v.end());
    return v[std::min(v.size() - 1, std::size_t(0.95 * double(v.size())))];
}

void print_notes(const std::vector<TruthNote>& truth, const DetectResult& r, double rate) {
    if (truth.empty()) return;
    for (std::size_t i = 0; i < r.notes.size(); ++i) {
        const api::LayerNote& n = r.notes[i];
        const NoteFeatures& x = r.features[i];
        std::size_t t = 0;
        for (std::size_t k = 1; k < truth.size(); ++k)
            if (std::llabs(truth[k].start - n.start) < std::llabs(truth[t].start - n.start)) t = k;
        const TruthNote& tr = truth[t];
        std::printf("  %7.3f s truth %c%c %3d | got %zu v root %3d conf %.2f%s pc %d peel %d margin %.2f stab %.2f str %.2f"
                    " drop %5.1f high %6.1f %s\n",
                    double(n.start) / rate, tr.kind == Kind::Single ? 'S' : tr.kind == Kind::Power ? 'P' : 'C',
                    tr.palm ? 'm' : ' ', tr.semitones[0], n.voices.size(), n.voices.empty() ? 0 : n.voices[0].semitone,
                    n.confidence, n.muted ? " MUTED" : "", x.power_chord ? 1 : 0, x.peeled, x.margin, x.stability,
                    x.strength, x.drop_db, x.high_db, n.articulation == api::LayerArticulation::PalmMute ? "palm" : "open");
    }
    for (const TruthNote& tr : truth) {
        bool seen = false;
        for (const api::LayerNote& n : r.notes) seen = seen || std::llabs(n.start - tr.start) <= std::int64_t(0.03 * rate);
        if (!seen) std::printf("  missed onset at %.3f s (truth root %d)\n", double(tr.start) / rate, tr.semitones[0]);
    }
}

Report score(const std::vector<TruthNote>& truth, const std::vector<api::LayerNote>& detected, double rate) {
    Report r;
    const auto pick = [&r](Kind k) -> Score& { return k == Kind::Single ? r.single : k == Kind::Power ? r.power : r.poly; };
    for (const TruthNote& t : truth) ++pick(t.kind).truth;
    const std::int64_t window = std::int64_t(0.03 * rate);
    std::vector<bool> used(truth.size(), false);
    for (const api::LayerNote& n : detected) {
        if (n.muted) continue;
        std::size_t nearest = 0;
        for (std::size_t i = 1; i < truth.size(); ++i)
            if (std::llabs(truth[i].start - n.start) < std::llabs(truth[nearest].start - n.start)) nearest = i;
        if (truth.empty()) break;
        const TruthNote& t = truth[nearest];
        Score& s = pick(t.kind);
        ++s.detected;
        if (used[nearest] || std::llabs(t.start - n.start) > window || n.voices[0].semitone != t.semitones[0]) continue;
        used[nearest] = true;
        ++s.hit;
        r.onset_error_ms.push_back(1000.0 * double(std::llabs(t.start - n.start)) / rate);
        if (t.kind == Kind::Single) {
            ++r.palm_judged;
            r.palm_right += (n.articulation == api::LayerArticulation::PalmMute) == t.palm ? 1 : 0;
        }
    }
    return r;
}

}  // namespace sonora::analyze::guitar_layer::test
