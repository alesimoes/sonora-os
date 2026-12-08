// SPDX-License-Identifier: GPL-3.0-or-later
//
// Each note's figures and own centre, and the whole of ADR-0360 section 2.
#include <algorithm>
#include <cmath>
#include <tuple>
#include <utility>

#include "note_internal.h"
#include "sonora/pitch/pyin_tracker.h"

namespace sonora::pitch {
namespace detail {
namespace {

constexpr double kMaxGlideS = 0.25;
// A glide is over within this of where the note settles; what is left of it
// counts as drift, so it is kept small.
constexpr double kSettledCents = 6.0;

// What the note does once settled: a trend line and how far it strays.
struct Settled {
    double level = 0.0, slope = 0.0, middle = 0.0, tolerance = 0.0;
};

// From the middle of the note. A line, so a drifting note is not read as one
// long glide; with a vibrato the fitted trend, since a straight line through
// one and a half cycles tilts with the vibrato itself.
bool settled(const std::vector<double>& x, double frame_s, Settled& out) {
    const std::size_t n = x.size();
    const Vibrato v = fit_vibrato(x.data() + n / 8, n - 2 * (n / 8), frame_s);
    if (v.rate_hz > 0.0) {
        out = {v.level_cents, 0.5 * (v.slope_first + v.slope_last), 0.5 * double(n - 1),
               std::max(kSettledCents, 1.3 * v.depth_cents + 5.0)};
        return true;
    }
    const std::size_t lo = n / 4, hi = std::max(lo + 2, n - n / 4);
    if (hi > n) return false;
    double mx = 0.0, my = 0.0;
    for (std::size_t i = lo; i < hi; ++i) mx += double(i), my += x[i];
    mx /= double(hi - lo), my /= double(hi - lo);
    double sxy = 0.0, sxx = 0.0;
    for (std::size_t i = lo; i < hi; ++i) {
        sxy += (double(i) - mx) * (x[i] - my);
        sxx += (double(i) - mx) * (double(i) - mx);
    }
    out = {my, sxx > 0.0 ? sxy / sxx : 0.0, mx, 0.0};
    std::vector<double> off;
    for (std::size_t i = lo; i < hi; ++i)
        off.push_back(std::fabs(x[i] - (out.level + out.slope * (double(i) - mx))));
    const std::size_t at = std::size_t(0.95 * double(off.size() - 1));
    std::nth_element(off.begin(), off.begin() + long(at), off.end());
    out.tolerance = std::max(kSettledCents, 1.25 * off[at]);
    return true;
}

// Frames of glide at each end: those not yet settled.
std::pair<std::size_t, std::size_t> glides(const std::vector<double>& x, double frame_s) {
    const std::size_t n = x.size();
    Settled s;
    if (!settled(x, frame_s, s)) return {0, 0};
    const auto off = [&](std::size_t i) { return std::fabs(x[i] - (s.level + s.slope * (double(i) - s.middle))); };
    const double tolerance = s.tolerance;
    const std::size_t most = std::min(n / 3, std::size_t(kMaxGlideS / frame_s));
    std::size_t attack = 0, release = 0;
    while (attack < most && off(attack) > tolerance) ++attack;
    while (release < most && off(n - 1 - release) > tolerance) ++release;
    return {attack, release};
}

double drift_of(const std::vector<double>& y) {
    const std::size_t n = y.size();
    const double mx = 0.5 * double(n - 1);
    double my = 0.0;
    for (const double v : y) my += v;
    my /= double(n);
    double sxy = 0.0, sxx = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        sxy += (double(i) - mx) * (y[i] - my);
        sxx += (double(i) - mx) * (double(i) - mx);
    }
    return sxx > 0.0 ? sxy / sxx * double(n - 1) : 0.0;
}

}  // namespace

NoteShape describe_note(const std::vector<double>& x, const NoteConfig& config, double frame_s) {
    NoteShape shape;
    shape.centre = x;
    if (x.empty()) return shape;
    std::tie(shape.attack, shape.release) = glides(x, frame_s);
    const std::vector<double> steady(x.begin() + long(shape.attack), x.end() - long(shape.release));
    shape.vibrato = fit_vibrato(steady.data(), steady.size(), frame_s);

    // With a vibrato the box is one of its periods, an exact null.
    const Vibrato& v = shape.vibrato;
    const double box_s = v.rate_hz > 0.0 ? 1.0 / v.rate_hz : config.centre_box_ms / 1000.0;
    const std::size_t half = std::max<std::size_t>(1, std::size_t(std::lround((box_s / frame_s - 1.0) / 2.0)));
    // A steady part shorter than the two boxes' reach is mostly extension,
    // and an odd reflection doubles an end frame's error into the whole
    // centre: up to 80 cents off on a real take's short notes, which the
    // correction then aimed at. So short a note shows no drift the boxes
    // could read; its centre is its median.
    if (steady.size() < 4 * half + 1) {
        const double m = median_of(steady);
        std::fill(shape.centre.begin() + long(shape.attack), shape.centre.end() - long(shape.release), m);
        shape.median_cents = m;
        shape.drift_cents = 0.0;
        return shape;
    }
    Extension first, last;
    if (v.rate_hz > 0.0 && 1.0 / (v.rate_hz * frame_s) + 1.0 < double(steady.size())) {
        first = {End::Periodic, 1.0 / (v.rate_hz * frame_s), v.slope_first};
        last = {End::Periodic, 1.0 / (v.rate_hz * frame_s), v.slope_last};
    }
    const std::vector<double> centre = two_boxes(steady, half, first, last);
    std::copy(centre.begin(), centre.end(), shape.centre.begin() + long(shape.attack));
    shape.median_cents = median_of(centre);
    shape.drift_cents = drift_of(centre);
    return shape;
}

void refine_centre(const Contour& contour, const NoteConfig& config,
                   const std::vector<VoiceNote>& notes, std::vector<float>& centre) {
    const std::vector<Run> runs = voiced_runs(contour, config);
    const double frame_s = contour.frame_ms() / 1000.0;
    for (const VoiceNote& note : notes) {
        const std::size_t from = (note.start + contour.hop - 1) / contour.hop;
        const std::size_t to = (note.end + contour.hop - 1) / contour.hop;
        for (const Run& run : runs) {
            if (from < run.first || from >= run.first + run.cents.size()) continue;
            const std::size_t a = from - run.first;
            const std::size_t b = std::min(run.cents.size(), to - run.first);
            const NoteShape shape = describe_note(
                {run.cents.begin() + long(a), run.cents.begin() + long(b)}, config, frame_s);
            for (std::size_t i = 0; i < shape.centre.size(); ++i)
                if (contour.frames[from + i].voiced) centre[from + i] = float(shape.centre[i]);
        }
    }
}

bool analyse_contour(const std::vector<float>& mono, const Contour& contour,
                     const AnalysisConfig& config, VoiceAnalysis& out, std::string& why) {
    VoiceAnalysis a;
    a.contour = contour;
    centre_contour(contour, config.notes, a.centre_cents);
    if (!segment_voice_notes(mono, contour, a.centre_cents, config.notes, a.notes, why)) return false;
    refine_centre(contour, config.notes, a.notes, a.centre_cents);
    if (config.has_session_key) {
        a.key = config.session_key;
        a.key.confidence = 1.0;
        a.key.from_session = true;
    } else {
        a.key = estimate_key(a.notes);
    }
    out = std::move(a);
    return true;
}

}  // namespace detail

bool analyse_voice(const std::vector<float>& mono, uint32_t rate, const AnalysisConfig& config,
                   VoiceAnalysis& out, std::string& why) {
    Contour contour;
    if (!PyinTracker().track(mono, rate, contour, why)) return false;
    VoiceAnalysis a;
    if (!detail::analyse_contour(mono, contour, config, a, why)) return false;
    if (!find_pitch_marks(mono, contour, config.marks, a.marks, why)) return false;
    out = std::move(a);
    return true;
}

}  // namespace sonora::pitch
