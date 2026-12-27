// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_pitch/edit_note.h"

#include <algorithm>
#include <cmath>
#include <string>

#include "sonora/pitch/contour_shifter.h"

namespace sonora::ui_pitch {
namespace {

// A leftover of an analysed note shorter than this beside a saved edit is the
// edit's edge, not a note of its own.
constexpr double kMinLeftoverSeconds = 0.04;
// Below this a wavering is not a vibrato anyone would shape.
constexpr double kLeastVibratoCents = 8.0;

EditNote untouched_note(const pitch::VoiceAnalysis& a, std::size_t start, std::size_t end,
                        double fallback, int key, pitch::Scale scale) {
    EditNote n;
    n.tune = untouched_tune(start, end);
    n.sung_cents = sung_median(a, start, end, fallback);
    find_sung_vibrato(a, n);
    n.tune.target_cents = std::clamp(int(std::lround(nearest_degree(n.sung_cents, key, scale))),
                                     int(api::kTuneTargetMin), int(api::kTuneTargetMax));
    return n;
}

}  // namespace

api::TuneNote untouched_tune(std::size_t start, std::size_t end) {
    api::TuneNote n;
    n.start = start;
    n.end = end;
    n.correction_pct = 0;
    n.drift_pct = 100;
    return n;
}

bool changes_sound(const api::TuneNote& n) {
    return n.correction_pct != 0 || n.drift_pct != 100 || n.vibrato_pct != 100 ||
           n.transition_ms != 0 || n.formant_cents != 0 || std::fabs(n.gain_db) >= 0.005 ||
           n.vibrato_depth_cents != 0 || api::tune_moved(n);
}

void find_sung_vibrato(const pitch::VoiceAnalysis& a, EditNote& n) {
    n.sung_rate_hz = n.sung_depth_cents = 0.0;
    std::size_t most = 0;
    for (const pitch::VoiceNote& v : a.notes) {
        const std::size_t from = std::max(v.start, std::size_t(n.tune.start));
        const std::size_t to = std::min(v.end, std::size_t(n.tune.end));
        if (to <= from || to - from <= most) continue;
        most = to - from;
        const bool sung = v.vibrato_rate_hz > 0.0 && v.vibrato_depth_cents >= kLeastVibratoCents;
        n.sung_rate_hz = sung ? v.vibrato_rate_hz : 0.0;
        n.sung_depth_cents = sung ? v.vibrato_depth_cents : 0.0;
    }
}

double sounding_cents(const EditNote& n) {
    return n.sung_cents +
           double(n.tune.correction_pct) / 100.0 * (double(n.tune.target_cents) - n.sung_cents);
}

std::pair<double, double> reach(const EditNote& n) {
    const double most = pitch::kRenderMaxCents;
    return {std::max(std::ceil(n.sung_cents - most), double(api::kTuneTargetMin)),
            std::min(std::floor(n.sung_cents + most), double(api::kTuneTargetMax))};
}

bool same_note(const EditNote& a, const EditNote& b) {
    const api::TuneNote &x = a.tune, &y = b.tune;
    return a.placed == b.placed && x.start == y.start && x.end == y.end &&
           x.target_cents == y.target_cents && x.correction_pct == y.correction_pct &&
           x.drift_pct == y.drift_pct && x.vibrato_pct == y.vibrato_pct &&
           x.transition_ms == y.transition_ms && x.formant_cents == y.formant_cents &&
           x.gain_db == y.gain_db && x.vibrato_rate_hz == y.vibrato_rate_hz &&
           x.vibrato_depth_cents == y.vibrato_depth_cents &&
           x.vibrato_delay_ms == y.vibrato_delay_ms && x.vibrato_attack_ms == y.vibrato_attack_ms &&
           x.move_start == y.move_start && x.move_end == y.move_end &&
           a.full_start == b.full_start && a.full_end == b.full_end && a.timing_pct == b.timing_pct;
}

double nearest_degree(double cents, int key, pitch::Scale scale) {
    pitch::Note probe;
    probe.median_cents = cents;
    pitch::PitchPlan one(std::vector<pitch::Note>{probe});
    std::string ignored;
    if (!one.snap_to_scale(key, scale, 100.0, ignored)) return cents;
    return cents + one.edit(0).shift_cents;
}

double sung_median(const pitch::VoiceAnalysis& a, std::size_t start, std::size_t end,
                   double fallback) {
    const std::size_t hop = a.contour.hop;
    if (hop == 0) return fallback;
    std::vector<float> values;
    const std::size_t count = std::min(a.contour.frames.size(), a.centre_cents.size());
    for (std::size_t i = (start + hop - 1) / hop; i < count && i * hop < end; ++i) {
        if (a.contour.frames[i].voiced) values.push_back(a.centre_cents[i]);
    }
    if (values.empty()) return fallback;
    const auto mid = values.begin() + std::ptrdiff_t(values.size() / 2);
    std::nth_element(values.begin(), mid, values.end());
    return *mid;
}

std::vector<EditNote> edit_notes(const pitch::VoiceAnalysis& a,
                                 const std::vector<api::TuneNote>& saved, int key,
                                 pitch::Scale scale) {
    std::vector<EditNote> out;
    for (const api::TuneNote& s : saved) {
        EditNote n;
        n.tune = s;
        n.sung_cents = sung_median(a, s.start, s.end, double(s.target_cents));
        n.placed = true;
        find_sung_vibrato(a, n);
        n.full_start = s.move_start;
        n.full_end = s.move_end;
        out.push_back(n);
    }
    const auto shortest = std::size_t(kMinLeftoverSeconds * double(a.contour.rate));
    for (const pitch::VoiceNote& v : a.notes) {
        std::size_t from = v.start;
        bool cut = false;
        const auto keep = [&](std::size_t start, std::size_t end) {
            if (end > start && (!cut || end - start >= shortest)) {
                out.push_back(untouched_note(a, start, end, v.median_cents, key, scale));
            }
        };
        // `saved` is in order and does not overlap (parse_tune_param).
        for (const api::TuneNote& s : saved) {
            if (s.end <= from || s.start >= v.end) continue;
            cut = true;
            if (s.start > from) keep(from, std::size_t(s.start));
            from = std::size_t(s.end);
        }
        if (from < v.end) keep(from, v.end);
    }
    std::sort(out.begin(), out.end(),
              [](const EditNote& x, const EditNote& y) { return x.tune.start < y.tune.start; });
    return out;
}

}  // namespace sonora::ui_pitch
