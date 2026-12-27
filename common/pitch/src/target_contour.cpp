// SPDX-License-Identifier: GPL-3.0-or-later
//
// The edit as a target contour (ADR-0360 section 3), computed as an offset
// from the source: target = source + offset. For an edited note
//
//     offset = correction * (degree - median) + (drift - 1) * (centre - median)
//            + (vibrato - 1) * (source - centre) + added vibrato
//
// which is the ADR's formula less the source, so "keep everything" is offset
// 0 exactly, not a sum that rounds back to the source. In the glides into and
// out of a note the offset is held at the steady edge's value, so the
// singer's own glide is what is heard; offsets of adjacent notes cross-fade
// over a raised cosine.
#include <algorithm>
#include <cmath>
#include <utility>

#include "note_internal.h"
#include "sonora/pitch/target_contour.h"

namespace sonora::pitch {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kMinJoinS = 0.06;
constexpr double kLevelJoinS = 0.03;  // gain and formant ramps
constexpr double kMinVibratoAttackS = 0.04;
constexpr double kVibratoReleaseS = 0.06;
constexpr double kFaultCents = 200.0;  // NoteConfig::fault_cents

double raised_cosine(double u) { return 0.5 - 0.5 * std::cos(kPi * std::clamp(u, 0.0, 1.0)); }

// An edit note on the frame grid. Frames are [first, end); the steady ones,
// whose values the offset follows, are [steady_first, steady_last].
struct Span {
    std::size_t first = 0, end = 0;
    std::size_t steady_first = 0, steady_last = 0;
    bool pitched = false;  // has a voiced frame
    double median = 0.0;
    const api::TuneNote* edit = nullptr;

    bool changes_pitch() const {
        const api::TuneNote& e = *edit;
        return pitched && (e.correction_pct != 0 || e.drift_pct != 100 || e.vibrato_pct != 100 ||
                           e.vibrato_depth_cents != 0);
    }
};

// Frames the singer glides through, from the analysis notes.
std::vector<uint8_t> glide_frames(const VoiceAnalysis& a) {
    const std::size_t hop = a.contour.hop;
    std::vector<uint8_t> glide(a.contour.frames.size(), 0);
    for (const VoiceNote& n : a.notes)
        for (std::size_t i = (n.start + hop - 1) / hop; i < glide.size() && i * hop < n.end; ++i)
            glide[i] = i * hop < n.attack_end || i * hop >= n.release_start;
    return glide;
}

Span make_span(const VoiceAnalysis& a, const std::vector<uint8_t>& glide, const api::TuneNote& e) {
    const Contour& c = a.contour;
    Span s;
    s.edit = &e;
    s.first = std::size_t((e.start + c.hop - 1) / c.hop);
    s.end = std::min(c.frames.size(), std::size_t((e.end + c.hop - 1) / c.hop));
    std::vector<double> steady;
    for (const bool allow_glide : {false, true}) {
        for (std::size_t i = s.first; i < s.end; ++i) {
            if (!c.frames[i].voiced || (glide[i] && !allow_glide)) continue;
            if (steady.empty()) s.steady_first = i;
            s.steady_last = i;
            steady.push_back(a.centre_cents[i]);
        }
        if (!steady.empty()) break;
    }
    s.pitched = !steady.empty();
    s.median = detail::median_of(std::move(steady));
    return s;
}

double added_vibrato(const api::TuneNote& e, double sample, uint32_t rate) {
    if (e.vibrato_depth_cents == 0) return 0.0;
    // The contour is in the time the note was sung in; a note stretched
    // afterwards (ADR-0398) is still to be heard at the rate asked for.
    const double stretch = double(api::tune_heard_end(e) - api::tune_heard_start(e)) /
                           double(e.end - e.start);
    const double t = stretch * (sample - double(e.start)) / rate - e.vibrato_delay_ms / 1000.0;
    if (t <= 0.0) return 0.0;
    const double attack = std::max(kMinVibratoAttackS, e.vibrato_attack_ms / 1000.0);
    const double left = stretch * (double(e.end) - sample) / rate;
    return e.vibrato_depth_cents * raised_cosine(t / attack) * raised_cosine(left / kVibratoReleaseS) *
           std::sin(2.0 * kPi * e.vibrato_rate_hz * t);
}

double pitch_offset(const VoiceAnalysis& a, const Span& s, std::size_t i) {
    const api::TuneNote& e = *s.edit;
    const std::size_t at = std::clamp(i, s.steady_first, s.steady_last);
    const PitchFrame& f = a.contour.frames[at];
    const double centre = a.centre_cents[at];
    // An unvoiced frame inside the note has no vibrato; neither has a fault.
    double vibrato = f.voiced ? double(f.cents) - centre : 0.0;
    if (std::fabs(vibrato) > kFaultCents) vibrato = 0.0;
    return e.correction_pct / 100.0 * (e.target_cents - s.median) +
           (e.drift_pct - 100) / 100.0 * (centre - s.median) +
           (e.vibrato_pct - 100) / 100.0 * vibrato +
           added_vibrato(e, double(i * a.contour.hop), a.contour.rate);
}

// How one edited property enters and leaves its notes.
struct Blend {
    std::vector<uint8_t> active;  // a span that changes the property
    std::vector<std::size_t> join_frames;  // wanted length of the join into span k
    std::vector<std::pair<std::size_t, std::size_t>> window;  // join into span k, empty if none
    std::vector<std::size_t> in, out;  // ramps inside span k against unedited frames
};

// A join straddles two touching edited notes; against anything unedited the
// ramp lies wholly inside the edited note, which keeps the rest identical.
// `pitch` false: neither the singer's timing nor TRANS applies (gain, formant).
Blend plan_blend(const std::vector<Span>& spans, std::vector<uint8_t> active,
                 const Contour& c, double min_s, bool pitch) {
    const std::size_t n = spans.size();
    const std::size_t shortest = std::max<std::size_t>(1, std::size_t(std::lround(min_s * c.rate / c.hop)));
    Blend b;
    b.active = std::move(active);
    b.window.assign(n, {0, 0});
    b.in.assign(n, 0);
    b.out.assign(n, 0);
    const auto touches = [&](std::size_t k) { return k > 0 && spans[k - 1].end == spans[k].first; };
    for (std::size_t k = 0; k < n; ++k) {
        const Span& s = spans[k];
        if (!b.active[k]) continue;
        const std::size_t half_note = (s.end - s.first) / 2;
        const std::size_t wanted = pitch ? std::size_t(std::lround(
                                               s.edit->transition_ms / 1000.0 * c.rate / c.hop))
                                         : 0;
        const bool joined_before = touches(k) && b.active[k - 1];
        const bool joined_after = k + 1 < n && touches(k + 1) && b.active[k + 1];
        if (joined_before) {
            const Span& p = spans[k - 1];
            std::size_t from = s.first, to = s.first;
            if (wanted > 0) {
                from -= std::min(from, wanted / 2);
                to += wanted - wanted / 2;
            } else if (pitch && p.pitched && s.pitched) {
                from = std::min(from, p.steady_last + 1);
                to = std::max(to, s.steady_first);
            }
            from = std::min(from, s.first - std::min(s.first, shortest / 2));
            to = std::max(to, s.first + (shortest + 1) / 2);
            b.window[k] = {std::max(from, p.first + (p.end - p.first) / 2),
                           std::min(to, s.first + half_note)};
        }
        // Pitch needs no ramp against silence: there is no pitch to step from.
        const auto voiced = [&](std::size_t i) { return i < c.frames.size() && c.frames[i].voiced; };
        const std::size_t length = std::min(half_note, std::max(shortest, wanted));
        if (!joined_before && (!pitch || (s.first > 0 && voiced(s.first - 1)))) b.in[k] = length;
        if (!joined_after && (!pitch || voiced(s.end))) b.out[k] = std::min(half_note, shortest);
    }
    return b;
}

double weight(const Blend& b, const std::vector<Span>& spans, std::size_t k, std::size_t i) {
    const Span& s = spans[k];
    double w = i >= s.first && i < s.end ? 1.0 : 0.0;
    const auto crossfade = [&](std::pair<std::size_t, std::size_t> window) {
        return raised_cosine((double(i) - double(window.first) + 0.5) /
                             double(window.second - window.first));
    };
    const auto in_window = [&](std::pair<std::size_t, std::size_t> window) {
        return i >= window.first && i < window.second;
    };
    if (in_window(b.window[k])) w = crossfade(b.window[k]);
    if (k + 1 < spans.size() && in_window(b.window[k + 1])) w = 1.0 - crossfade(b.window[k + 1]);
    if (w == 0.0 || i < s.first || i >= s.end) return w;
    if (i - s.first < b.in[k]) w *= raised_cosine(double(i - s.first + 1) / double(b.in[k] + 1));
    if (s.end - 1 - i < b.out[k]) w *= raised_cosine(double(s.end - i) / double(b.out[k] + 1));
    return w;
}

// Adds value(k, i) of every active span into `into`, weighted.
template <class Value>
void mix(const Blend& b, const std::vector<Span>& spans, std::vector<double>& into, Value value) {
    for (std::size_t k = 0; k < spans.size(); ++k) {
        if (!b.active[k]) continue;
        std::size_t from = spans[k].first, to = spans[k].end;
        if (b.window[k].second > b.window[k].first) from = std::min(from, b.window[k].first);
        if (k + 1 < spans.size() && b.window[k + 1].second > b.window[k + 1].first)
            to = std::max(to, b.window[k + 1].second);
        for (std::size_t i = from; i < to && i < into.size(); ++i)
            into[i] += weight(b, spans, k, i) * value(spans[k], i);
    }
}

bool check_input(const VoiceAnalysis& a, const api::TuneSpec& edits, std::string& why) {
    const Contour& c = a.contour;
    if (c.hop == 0 || c.rate == 0 || c.frames.empty() || a.centre_cents.size() != c.frames.size()) {
        why = "tune: there is no analysis to edit";
        return false;
    }
    if (edits.notes.empty()) return true;  // the editor draws an unedited take this way
    return api::validate_tune_spec(edits, why) && api::tune_notes_fit(edits, c.length, why);
}

}  // namespace

bool target_contour(const VoiceAnalysis& analysis, const api::TuneSpec& edits, TargetContour& out,
                    std::string& why) {
    if (!check_input(analysis, edits, why)) return false;
    const Contour& c = analysis.contour;
    const std::size_t n = c.frames.size();
    const std::vector<uint8_t> glide = glide_frames(analysis);
    std::vector<Span> spans;
    std::vector<uint8_t> pitch_on, formant_on, gain_on;
    for (const api::TuneNote& e : edits.notes) {
        const Span s = make_span(analysis, glide, e);
        if (s.end <= s.first) continue;  // shorter than a frame
        spans.push_back(s);
        pitch_on.push_back(s.changes_pitch());
        formant_on.push_back(e.formant_cents != 0);
        gain_on.push_back(e.gain_db != 0.0);
    }

    std::vector<double> offset(n, 0.0), formant(n, 0.0), gain(n, 0.0);
    mix(plan_blend(spans, pitch_on, c, kMinJoinS, true), spans, offset,
        [&](const Span& s, std::size_t i) { return pitch_offset(analysis, s, i); });
    mix(plan_blend(spans, formant_on, c, kLevelJoinS, false), spans, formant,
        [](const Span& s, std::size_t) { return double(s.edit->formant_cents); });
    mix(plan_blend(spans, gain_on, c, kLevelJoinS, false), spans, gain,
        [](const Span& s, std::size_t) { return s.edit->gain_db; });

    TargetContour t;
    t.rate = c.rate;
    t.hop = c.hop;
    for (std::size_t i = 0; i < n; ++i) {
        const PitchFrame& f = c.frames[i];
        const double shift = f.voiced ? offset[i] : 0.0;
        // Written so a NaN fails it too.
        if (!(std::fabs(shift) <= kRenderMaxCents)) {
            why = "tune: a shift beyond 700 cents cannot be rendered; move the note closer";
            return false;
        }
        t.source_cents.push_back(f.cents);
        t.target_cents.push_back(float(f.cents + shift));
        t.formant_cents.push_back(float(formant[i]));
        t.gain_db.push_back(float(gain[i]));
        t.voiced.push_back(f.voiced ? 1 : 0);
    }
    out = std::move(t);
    return true;
}

RenderCurves curves_from_target(const TargetContour& target) {
    const std::size_t n = target.target_cents.size();
    RenderCurves c = unit_curves(target.rate, target.hop, n == 0 ? 0 : target.hop * (n - 1));
    for (std::size_t i = 0; i < n && i < c.frames(); ++i) {
        if (target.voiced[i]) {
            c.pitch_ratio[i] = float(std::exp2((double(target.target_cents[i]) - target.source_cents[i]) / 1200.0));
            c.formant_ratio[i] = float(std::exp2(double(target.formant_cents[i]) / 1200.0));
        }
        c.gain[i] = float(std::pow(10.0, double(target.gain_db[i]) / 20.0));
    }
    return c;
}

}  // namespace sonora::pitch
