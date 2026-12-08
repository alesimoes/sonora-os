// SPDX-License-Identifier: GPL-3.0-or-later
//
// The centre contour and the notes of ADR-0360 section 2.3.
//
// Two measures keep a vibrato from splitting a note and a step from being
// smeared away. The centre is two box filters whose ends continue a vibrato
// by whole periods (a plain reflection leaves the end on the vibrato's value,
// up to its full depth off). The split test does not read that centre: two
// 200 ms boxes spread a step over 400 ms, so it compares the mean over one
// vibrato period before a frame with the mean after it, at four periods
// covering 4.5 to 7 Hz, and takes the smallest difference. A vibrato nulls at
// least one of them; a step shows in all four, sharpest where it happens.
#include <algorithm>
#include <cmath>

#include "note_internal.h"

namespace sonora::pitch {
namespace detail {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kMaxBridgeMs = 30.0;
constexpr double kFaultWindowMs = 100.0;  // each side of a frame
constexpr double kEndFitMs = 450.0;

}  // namespace

std::size_t frames_for(double ms, const Contour& c) {
    return std::max<std::size_t>(1, std::size_t(std::lround(ms / c.frame_ms())));
}

double median_of(std::vector<double> v) {
    if (v.empty()) return 0.0;
    const std::size_t mid = v.size() / 2;
    std::nth_element(v.begin(), v.begin() + long(mid), v.end());
    double m = v[mid];
    if (v.size() % 2 == 0) m = 0.5 * (m + *std::max_element(v.begin(), v.begin() + long(mid)));
    return m;
}

namespace {

// A median keeps a real step where it is (the window's majority is the side
// the frame is on), so only a short excursion stands out from it. It must
// also be entered or left by a jump no vibrato makes (60 cents in one frame;
// 150 cents at 7 Hz moves 33), or a deep vibrato's peaks near a run's end,
// where the window is one-sided, would be cut off.
void replace_faults(std::vector<double>& x, std::size_t half, double fault_cents) {
    const std::vector<double> in = x;
    const std::size_t n = in.size();
    std::vector<double> median(n);
    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t lo = i > half ? i - half : 0;
        const std::size_t hi = std::min(n, i + half + 1);
        median[i] = median_of({in.begin() + long(lo), in.begin() + long(hi)});
    }
    const auto out = [&](std::size_t i) { return std::fabs(in[i] - median[i]) > fault_cents; };
    const auto jump = [&](std::size_t i) { return i > 0 && i < n && std::fabs(in[i] - in[i - 1]) > 60.0; };
    for (std::size_t a = 0; a < n; ++a) {
        if (!out(a)) continue;
        std::size_t b = a + 1;
        while (b < n && out(b)) ++b;
        if (jump(a) || jump(b))
            for (std::size_t i = a; i < b; ++i) x[i] = median[i];
        a = b - 1;
    }
}

// Gaussian elimination with partial pivoting on the normal equations.
bool solve(double (&a)[5][6], int n, double (&x)[5]) {
    for (int c = 0; c < n; ++c) {
        int p = c;
        for (int r = c + 1; r < n; ++r)
            if (std::fabs(a[r][c]) > std::fabs(a[p][c])) p = r;
        if (std::fabs(a[p][c]) < 1e-9) return false;
        std::swap_ranges(a[c], a[c] + 6, a[p]);
        for (int r = c + 1; r < n; ++r) {
            const double f = a[r][c] / a[c][c];
            for (int k = c; k < 6; ++k) a[r][k] -= f * a[c][k];
        }
    }
    for (int r = n - 1; r >= 0; --r) {
        double s = a[r][5];
        for (int k = r + 1; k < n; ++k) s -= a[r][k] * x[k];
        x[r] = s / a[r][r];
    }
    return true;
}

// Residual energy of the fit with the first `terms` of {1, u, u^2, cos, sin};
// u runs -0.5..0.5 over the span.
double fit(const double* y, std::size_t n, double radians_a_frame, int terms, double (&coef)[5]) {
    double a[5][6] = {};
    const auto basis = [&](std::size_t i, double (&b)[5]) {
        const double u = double(i) / double(n - 1) - 0.5;
        b[0] = 1.0, b[1] = u, b[2] = u * u;
        b[3] = std::cos(radians_a_frame * double(i)), b[4] = std::sin(radians_a_frame * double(i));
    };
    double b[5];
    for (std::size_t i = 0; i < n; ++i) {
        basis(i, b);
        for (int r = 0; r < terms; ++r) {
            for (int k = 0; k < terms; ++k) a[r][k] += b[r] * b[k];
            a[r][5] += b[r] * y[i];
        }
    }
    if (!solve(a, terms, coef)) return HUGE_VAL;
    double err = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        basis(i, b);
        double v = 0.0;
        for (int k = 0; k < terms; ++k) v += coef[k] * b[k];
        err += (y[i] - v) * (y[i] - v);
    }
    return err;
}

double at_fraction(const std::vector<double>& x, double pos) {
    const double p = std::max(0.0, std::min(pos, double(x.size() - 1)));
    const std::size_t i = std::size_t(p);
    const std::size_t j = std::min(i + 1, x.size() - 1);
    return x[i] + (x[j] - x[i]) * (p - double(i));
}

// The value `k` frames before x[0].
double before_first(const std::vector<double>& x, std::size_t k, const Extension& e) {
    if (e.mode == End::Hold) return x[0];
    if (e.mode == End::Periodic) {
        const double m = std::ceil(double(k) / e.period);
        return at_fraction(x, m * e.period - double(k)) - e.slope * m * e.period;
    }
    return 2.0 * x[0] - x[std::min(k, x.size() - 1)];
}

}  // namespace

std::vector<Run> voiced_runs(const Contour& c, const NoteConfig& config) {
    std::vector<Run> runs;
    const std::size_t bridge = frames_for(kMaxBridgeMs, c);
    const std::size_t n = c.frames.size();
    std::size_t i = 0;
    while (i < n) {
        if (!c.frames[i].voiced) {
            ++i;
            continue;
        }
        Run run;
        run.first = i;
        run.cents.push_back(c.frames[i].cents);
        std::size_t last = i;
        for (std::size_t j = i + 1; j < n && j - last <= bridge + 1; ++j) {
            if (!c.frames[j].voiced) continue;
            const double from = c.frames[last].cents, to = c.frames[j].cents;
            for (std::size_t g = last + 1; g <= j; ++g)
                run.cents.push_back(from + (to - from) * double(g - last) / double(j - last));
            last = j;
        }
        replace_faults(run.cents, frames_for(kFaultWindowMs, c), config.fault_cents);
        i = last + 1;
        runs.push_back(std::move(run));
    }
    return runs;
}

Vibrato fit_vibrato(const double* y, std::size_t n, double frame_s) {
    Vibrato out;
    const double seconds = double(n) * frame_s;
    if (n < 8 || seconds < 0.25) return out;
    double trend[5] = {};
    const double flat_err = fit(y, n, 0.0, 3, trend);
    double best_err = flat_err, best[5] = {}, best_hz = 0.0;
    for (int k = 0; k <= 100; ++k) {
        const double hz = 3.5 + 0.05 * k;
        if (hz * seconds < 1.2) continue;  // too little of a cycle to tell from a bend
        double coef[5] = {};
        const double err = fit(y, n, 2.0 * kPi * hz * frame_s, 5, coef);
        if (err < best_err) {
            best_err = err, best_hz = hz;
            std::copy(coef, coef + 5, best);
        }
    }
    const double depth = std::hypot(best[3], best[4]);
    // Under 10 cents is jitter; a sinusoid explaining less than 60 % of what
    // the trend leaves is not a vibrato.
    if (best_hz == 0.0 || depth < 10.0 || depth > 250.0 || best_err > 0.4 * flat_err) return out;
    out.rate_hz = best_hz;
    out.depth_cents = depth;
    out.level_cents = best[0];
    const double span = double(n - 1);
    out.slope_first = (best[1] - best[2]) / span;  // derivative at u = -0.5
    out.slope_last = (best[1] + best[2]) / span;
    return out;
}

Extension end_extension(const std::vector<double>& x, bool last_end, double frame_s, End otherwise) {
    Extension e;
    e.mode = otherwise;
    const std::size_t n = std::min(x.size(), std::size_t(std::lround(kEndFitMs / 1000.0 / frame_s)));
    const Vibrato v = fit_vibrato(x.data() + (last_end ? x.size() - n : 0), n, frame_s);
    if (v.rate_hz <= 0.0) return e;
    const double period = 1.0 / (v.rate_hz * frame_s);
    if (period + 1.0 >= double(x.size())) return e;
    e.mode = End::Periodic;
    e.period = period;
    e.slope = last_end ? v.slope_last : v.slope_first;
    return e;
}

std::vector<double> extend(const std::vector<double>& x, std::size_t count, const Extension& first,
                           const Extension& last) {
    std::vector<double> out(x.size() + 2 * count);
    const std::vector<double> mirrored(x.rbegin(), x.rend());
    Extension tail = last;
    tail.slope = -last.slope;  // time runs backwards in the mirrored track
    for (std::size_t k = 1; k <= count; ++k) {
        out[count - k] = before_first(x, k, first);
        out[count + x.size() - 1 + k] = before_first(mirrored, k, tail);
    }
    std::copy(x.begin(), x.end(), out.begin() + long(count));
    return out;
}

std::vector<double> two_boxes(const std::vector<double>& x, std::size_t half, const Extension& first,
                              const Extension& last) {
    std::vector<double> y = extend(x, 2 * half, first, last);
    for (int pass = 0; pass < 2; ++pass) {
        std::vector<double> sum(y.size() + 1, 0.0);
        for (std::size_t i = 0; i < y.size(); ++i) sum[i + 1] = sum[i] + y[i];
        std::vector<double> z(y.size() - 2 * half);
        for (std::size_t i = 0; i < z.size(); ++i)
            z[i] = (sum[i + 2 * half + 1] - sum[i]) / double(2 * half + 1);
        y = std::move(z);
    }
    return y;
}

namespace {

// The split test's four windows: one period at 6.9, 6.1, 5.3 and 4.5 Hz.
constexpr double kStepWindowsMs[] = {145.0, 165.0, 190.0, 220.0};

// The steps inside one stretch [from, to) over the threshold: steps the same
// way a little over a window apart never let the score fall under it, so each
// peak with a valley before the next is one. A flat top (a long portamento)
// is one step, cut in its middle.
void add_peaks(const std::vector<double>& score, std::size_t from, std::size_t to, std::size_t apart,
               std::vector<std::size_t>& out) {
    struct Peak {
        std::size_t first, last;
        double height;
    };
    std::vector<Peak> peaks;
    for (std::size_t b = from; b < to; ++b) {
        const std::size_t lo = std::max(from, b > apart ? b - apart : 0);
        const std::size_t hi = std::min(to, b + apart + 1);
        if (score[b] < *std::max_element(score.begin() + long(lo), score.begin() + long(hi))) continue;
        if (!peaks.empty()) {
            Peak& p = peaks.back();
            const double valley = *std::min_element(score.begin() + long(p.last), score.begin() + long(b + 1));
            if (valley >= 0.95 * std::min(p.height, score[b])) {
                if (score[b] > p.height + 1.0) p = {b, b, score[b]};
                else if (score[b] >= p.height - 1.0) p.last = b;
                continue;
            }
        }
        peaks.push_back({b, b, score[b]});
    }
    for (const Peak& p : peaks) out.push_back((p.first + p.last) / 2);
}

// Frames (of the run) where the pitch steps.
std::vector<std::size_t> pitch_steps(const std::vector<double>& x, const Contour& c,
                                     const NoteConfig& config) {
    const std::size_t n = x.size();
    const std::size_t margin = frames_for(config.min_note_ms, c);
    const std::size_t hold = frames_for(config.split_hold_ms, c);
    std::vector<std::size_t> out;
    if (n < 2 * margin) return out;
    const double frame_s = c.frame_ms() / 1000.0;
    const std::size_t reach = frames_for(kStepWindowsMs[3], c);
    const std::vector<double> wide = extend(x, reach, end_extension(x, false, frame_s, End::Hold),
                                            end_extension(x, true, frame_s, End::Hold));
    std::vector<double> sum(wide.size() + 1, 0.0);
    for (std::size_t i = 0; i < wide.size(); ++i) sum[i + 1] = sum[i] + wide[i];

    std::vector<double> scores(n + 1, 0.0);
    for (std::size_t b = margin; b <= n - margin; ++b) {
        const std::size_t at = b + reach;
        double smallest = HUGE_VAL;
        int rising = 0, falling = 0;
        for (const double ms : kStepWindowsMs) {
            const std::size_t w = frames_for(ms, c);
            const double step = (sum[at + w] - 2.0 * sum[at] + sum[at - w]) / double(w);
            smallest = std::min(smallest, std::fabs(step));
            (step > 0.0 ? rising : falling) += 1;
        }
        scores[b] = (rising == 0 || falling == 0) ? smallest : 0.0;
    }
    std::size_t from = margin;
    for (std::size_t b = margin; b <= n - margin + 1; ++b) {
        if (b <= n - margin && scores[b] > config.split_cents) continue;
        if (b - from >= hold) add_peaks(scores, from, b, margin, out);
        from = b + 1;
    }
    return out;
}

std::vector<double> frame_levels_db(const std::vector<float>& mono, const Contour& c, const Run& run) {
    const std::size_t half = std::size_t(0.01 * double(c.rate));
    std::vector<double> db(run.cents.size(), -100.0);
    for (std::size_t i = 0; i < db.size(); ++i) {
        const std::size_t at = (run.first + i) * c.hop;
        const std::size_t lo = at > half ? at - half : 0;
        const std::size_t hi = std::min(mono.size(), at + half);
        double e = 0.0;
        for (std::size_t s = lo; s < hi; ++s) e += double(mono[s]) * double(mono[s]);
        if (hi > lo && e > 0.0) db[i] = std::max(-100.0, 10.0 * std::log10(e / double(hi - lo)));
    }
    return db;
}

// Re-articulations: a rise of onset_db within 30 ms, cut at the dip. Faster
// than the level swing a vibrato makes under a formant.
std::vector<std::size_t> energy_onsets(const std::vector<double>& db, const Contour& c,
                                       const NoteConfig& config) {
    const std::size_t margin = frames_for(config.min_note_ms, c);
    const std::size_t back = frames_for(30.0, c);
    std::vector<std::size_t> out;
    for (std::size_t i = margin; i + margin <= db.size(); ++i) {
        const std::size_t lo = i > back ? i - back : 0;
        const auto dip = std::min_element(db.begin() + long(lo), db.begin() + long(i));
        const std::size_t at = std::size_t(dip - db.begin());
        if (db[i] - *dip < config.onset_db || at < margin) continue;
        out.push_back(at);
        i += margin;
    }
    return out;
}

double level_of(const std::vector<double>& x, std::size_t from, std::size_t to) {
    return median_of({x.begin() + long(from), x.begin() + long(to)});
}

// A short piece that never rests near one pitch is a scoop or a fall, not a
// note: most of a note lies within 40 cents of its median.
bool rests(const std::vector<double>& x, std::size_t from, std::size_t to) {
    const double level = level_of(x, from, to);
    std::size_t near = 0;
    for (std::size_t i = from; i < to; ++i) near += std::fabs(x[i] - level) <= 40.0 ? 1 : 0;
    return 5 * near >= 3 * (to - from);
}

// Boundaries including both ends; pieces under the minimum, and glides under
// `glide_below`, join the neighbour nearest in pitch, shortest first.
void join_short(std::vector<std::size_t>& cuts, const std::vector<double>& x, std::size_t minimum,
                std::size_t glide_below) {
    while (cuts.size() > 2) {
        std::size_t k = cuts.size();
        for (std::size_t i = 0; i + 1 < cuts.size(); ++i) {
            const std::size_t length = cuts[i + 1] - cuts[i];
            const bool stays = length >= minimum &&
                               (length >= glide_below || rests(x, cuts[i], cuts[i + 1]));
            if (!stays && (k == cuts.size() || length < cuts[k + 1] - cuts[k])) k = i;
        }
        if (k == cuts.size()) return;
        bool left = k + 2 == cuts.size();
        if (k > 0 && !left) {
            const double own = level_of(x, cuts[k], cuts[k + 1]);
            left = std::fabs(level_of(x, cuts[k - 1], cuts[k]) - own) <
                   std::fabs(level_of(x, cuts[k + 1], cuts[k + 2]) - own);
        }
        cuts.erase(cuts.begin() + long(left ? k : k + 1));
    }
}

VoiceNote make_note(const Contour& c, const Run& run, std::size_t from, std::size_t to,
                    const NoteConfig& config) {
    const NoteShape shape = describe_note(
        {run.cents.begin() + long(from), run.cents.begin() + long(to)}, config, c.frame_ms() / 1000.0);
    // Frame i is centred on i * hop, so a note's edges are half a hop out.
    const auto edge = [&](std::size_t frame) {
        const std::size_t at = (run.first + frame) * c.hop;
        return std::min(c.length, at > c.hop / 2 ? at - c.hop / 2 : 0);
    };
    VoiceNote note;
    note.start = edge(from);
    note.end = edge(to);
    note.attack_end = edge(from + shape.attack);
    note.release_start = edge(to - shape.release);
    note.median_cents = shape.median_cents;
    note.drift_cents = shape.drift_cents;
    note.vibrato_depth_cents = shape.vibrato.depth_cents;
    note.vibrato_rate_hz = shape.vibrato.rate_hz;
    return note;
}

}  // namespace
}  // namespace detail

void centre_contour(const Contour& contour, const NoteConfig& config, std::vector<float>& centre) {
    centre.clear();
    for (const PitchFrame& f : contour.frames) centre.push_back(f.cents);
    if (contour.frames.empty() || contour.hop == 0 || contour.rate == 0) return;
    const double frame_s = contour.frame_ms() / 1000.0;
    const std::size_t half = detail::frames_for(config.centre_box_ms / 2.0, contour);
    for (const detail::Run& run : detail::voiced_runs(contour, config)) {
        const std::vector<double> y = detail::two_boxes(
            run.cents, half, detail::end_extension(run.cents, false, frame_s, detail::End::Reflect),
            detail::end_extension(run.cents, true, frame_s, detail::End::Reflect));
        for (std::size_t i = 0; i < y.size(); ++i)
            if (contour.frames[run.first + i].voiced) centre[run.first + i] = float(y[i]);
    }
}

// The splits come from the one-sided means above, not from `centre` (see the
// file comment); the parameter stays for a segmenter that reads it.
bool segment_voice_notes(const std::vector<float>& mono, const Contour& contour,
                         const std::vector<float>& centre, const NoteConfig& config,
                         std::vector<VoiceNote>& notes, std::string& why) {
    notes.clear();
    if (contour.hop == 0 || contour.rate == 0 || centre.size() != contour.frames.size() ||
        mono.size() != contour.length) {
        why = "pitch: the contour does not belong to this audio";
        return false;
    }
    const std::size_t minimum = detail::frames_for(config.min_note_ms, contour);
    for (const detail::Run& run : detail::voiced_runs(contour, config)) {
        if (run.cents.size() < minimum) continue;
        std::vector<std::size_t> cuts = detail::pitch_steps(run.cents, contour, config);
        const std::vector<std::size_t> onsets = detail::energy_onsets(
            detail::frame_levels_db(mono, contour, run), contour, config);
        cuts.insert(cuts.end(), onsets.begin(), onsets.end());
        cuts.push_back(0);
        cuts.push_back(run.cents.size());
        std::sort(cuts.begin(), cuts.end());
        cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());
        detail::join_short(cuts, run.cents, minimum, detail::frames_for(150.0, contour));
        for (std::size_t k = 0; k + 1 < cuts.size(); ++k)
            notes.push_back(detail::make_note(contour, run, cuts[k], cuts[k + 1], config));
    }
    if (notes.empty()) {
        why = "pitch: no voiced note of " + std::to_string(long(config.min_note_ms)) +
              " ms or more; the audio is not a single pitched voice";
        return false;
    }
    return true;
}

}  // namespace sonora::pitch
