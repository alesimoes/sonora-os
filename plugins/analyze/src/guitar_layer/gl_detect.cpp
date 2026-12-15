// SPDX-License-Identifier: GPL-3.0-or-later
#include "gl_detect.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <utility>

#include "gl_articulation.h"
#include "gl_filters.h"
#include "gl_onsets.h"
#include "gl_pitch.h"
#include "gl_spectrum.h"
#include "sonora/pitch/pyin_tracker.h"

namespace sonora::analyze::guitar_layer {

namespace {

constexpr double kSkipAttackS = 0.02;
constexpr double kPitchSpanS = 0.2;
constexpr double kMinSpanS = 0.04;
constexpr double kPyinLowPassHz = 1500.0;
constexpr double kAgreeCents = 50.0;

struct Candidate {
    api::LayerNote note;
    double high_db = -200.0;
    double drop_db = 0.0;
};

std::int64_t frames(double s, double rate) { return static_cast<std::int64_t>(std::lround(s * rate)); }

double cents(double a, double b) { return 1200.0 * std::log2(a / b); }

// 0..1 mapped onto 0.5..1: one weak factor alone cannot mute a note, two can.
double factor(double x) { return 0.5 + 0.5 * std::clamp(x, 0.0, 1.0); }

bool pyin_contour(const Mono& in, pitch::Contour& out) {
    Mono low = in;
    filter_in_place(low.samples, {lowpass(kPyinLowPassHz, 0.5412, in.rate), lowpass(kPyinLowPassHz, 1.3066, in.rate)});
    pitch::PyinConfig c;
    c.min_hz = 60.0;
    c.max_hz = 1400.0;
    pitch::PyinTracker t(c);
    std::string why;
    return t.track(low.samples, static_cast<std::uint32_t>(std::lround(in.rate)), out, why);
}

// The contour's voiced frames in [first, last): their median in Hz and the
// share of them within kAgreeCents of `hz`.
bool pyin_agreement(const pitch::Contour& c, std::int64_t first, std::int64_t last, double hz, double& median_hz,
                    double& agree) {
    if (c.hop == 0) return false;
    // A note at the very start can reach back before frame 0; a negative
    // start cast to size_t would skip the whole contour.
    first = std::max<std::int64_t>(0, first);
    if (last <= first) return false;
    std::vector<double> voiced;
    for (std::size_t i = std::size_t(first) / c.hop; i < c.frames.size() && std::int64_t(i * c.hop) < last; ++i)
        if (c.frames[i].voiced) voiced.push_back(pitch::cents_to_hz(c.frames[i].cents, c.a4_hz));
    const std::size_t all = std::size_t(std::max<std::int64_t>(1, (last - first) / std::int64_t(c.hop)));
    if (voiced.size() * 2 < all) return false;
    std::nth_element(voiced.begin(), voiced.begin() + std::ptrdiff_t(voiced.size() / 2), voiced.end());
    median_hz = voiced[voiced.size() / 2];
    std::size_t near = 0;
    for (const double v : voiced) near += std::fabs(cents(v, hz)) < kAgreeCents ? 1 : 0;
    agree = double(near) / double(voiced.size());
    return true;
}

// The winner in each half of a long enough stretch, against the whole one's.
double sub_stability(SpectrumMaker& maker, const Mono& in, std::int64_t first, std::int64_t last, double base) {
    if (last - first < frames(0.12, in.rate)) return 1.0;
    const std::int64_t mid = (first + last) / 2;
    int agree = 0;
    for (const auto& span : {std::make_pair(first, mid), std::make_pair(mid, last)}) {
        Spectrum s;
        maker.make(in, std::size_t(span.first), std::size_t(span.second), s);
        double sal = 0.0, margin = 0.0;
        const double c = best_candidate(s, sal, margin);
        agree += c > 0.0 && std::fabs(cents(c, base)) < kAgreeCents ? 1 : 0;
    }
    return agree / 2.0;
}

void add_voices(const std::vector<double>& hz, api::LayerNote& n) {
    for (const double f : hz) {
        const int st = api::layer_semitone_of(f);
        if (st < api::kMinLayerSemitone || st > api::kMaxLayerSemitone || n.voices.size() == api::kMaxLayerVoices)
            continue;
        bool repeat = false;
        for (const api::LayerVoice& v : n.voices) repeat = repeat || v.semitone == st;
        if (!repeat) n.voices.push_back({f, st});
    }
}

struct Context {
    const Mono& in;
    const Envelope& env;
    const pitch::Contour& contour;
    SpectrumMaker maker;
};

bool analyse_note(Context& cx, const Onset& on, std::int64_t next, Candidate& out) {
    const double rate = cx.in.rate;
    const std::int64_t end = note_end(cx.env, rate, on.at, next);
    std::int64_t first = on.at + frames(kSkipAttackS, rate);
    std::int64_t last = std::min(end, on.at + frames(kPitchSpanS, rate));
    if (last - first < frames(kMinSpanS, rate)) first = on.at + frames(0.005, rate);
    if (last - first < frames(0.02, rate)) return false;
    Spectrum s;
    cx.maker.make(cx.in, std::size_t(first), std::size_t(last), s);
    const Voicing v = analyse_voicing(s);
    if (!v.found) return false;

    std::vector<double> voices = v.voices_hz;
    double stability = sub_stability(cx.maker, cx.in, first, last, v.base_hz);
    double median = 0.0, agree = 0.0;
    if (!v.power_chord && v.peeled == 0 && pyin_agreement(cx.contour, first, last, voices[0], median, agree)) {
        if (std::fabs(cents(median, voices[0])) < kAgreeCents) voices[0] = median;
        stability = 0.5 * stability + 0.5 * agree;
    }
    api::LayerNote& n = out.note;
    n.start = on.at;
    n.end = end;
    add_voices(voices, n);
    if (n.voices.empty()) return false;
    n.confidence = factor(v.margin / 0.35) * factor(stability) * factor(on.strength / 0.5);
    if (v.peeled > 0) n.confidence = std::min(n.confidence, api::kLayerPolyConfidenceCap);
    Spectrum early;
    cx.maker.make(cx.in, std::size_t(on.at), std::size_t(std::min(end, on.at + frames(0.08, rate))), early);
    out.high_db = high_ratio_db(early);
    out.drop_db = attack_drop_db(cx.env, rate, on.at, end);
    return true;
}

double median_of(std::vector<double> v) {
    if (v.empty()) return 0.0;
    std::nth_element(v.begin(), v.begin() + std::ptrdiff_t(v.size() / 2), v.end());
    return v[v.size() / 2];
}

void summarise(DetectResult& r) {
    std::size_t poly = 0, low = 0;
    for (const api::LayerNote& n : r.notes) {
        if (!n.muted) continue;
        (n.voices.size() > 2 && n.confidence <= api::kLayerPolyConfidenceCap ? poly : low) += 1;
    }
    if (r.notes.empty()) r.messages.push_back("No notes found: the guitar is silent or too noisy here.");
    if (poly) r.messages.push_back(std::to_string(poly) + " chords of 3 or more voices muted: low confidence");
    if (low) r.messages.push_back(std::to_string(low) + " notes muted under the confidence threshold");
}

}  // namespace

bool detect_notes(const Mono& in, const DetectOptions& o, DetectResult& out, bool& cancelled, std::string& error) {
    cancelled = false;
    out = DetectResult{};
    if (!(in.rate >= 8000.0)) {
        error = "guitar-layer: the audio has no usable sample rate";
        return false;
    }
    const Envelope env = make_envelope(in);
    std::vector<Onset> onsets;
    if (!detect_onsets(in, env, onsets, o.cancel)) {
        cancelled = true;
        return false;
    }
    pitch::Contour contour;
    if (o.use_pyin && !onsets.empty() && !pyin_contour(in, contour)) contour = pitch::Contour{};
    Context cx{in, env, contour, {}};
    std::vector<Candidate> found;
    for (std::size_t i = 0; i < onsets.size(); ++i) {
        if (o.cancel && o.cancel->load()) {
            cancelled = true;
            return false;
        }
        const std::int64_t next = i + 1 < onsets.size() ? onsets[i + 1].at : std::int64_t(in.size());
        Candidate c;
        if (analyse_note(cx, onsets[i], next, c)) found.push_back(std::move(c));
    }
    std::vector<double> highs;
    for (const Candidate& c : found) highs.push_back(c.high_db);
    const double median_high = median_of(highs);
    for (Candidate& c : found) {
        c.note.articulation = is_palm_mute(c.drop_db, c.high_db, median_high) ? api::LayerArticulation::PalmMute
                                                                            : api::LayerArticulation::Open;
        c.note.muted = c.note.confidence < o.confidence_threshold;
        out.notes.push_back(std::move(c.note));
    }
    summarise(out);
    return true;
}

}  // namespace sonora::analyze::guitar_layer
