// SPDX-License-Identifier: GPL-3.0-or-later
//
// Pitch marks for the offline TD-PSOLA render (ADR-0360 section 2.2).
//
// Per voiced run of the pYIN contour:
//   1. The signal is low-passed near lowpass_f0_factor x the local f0 by four
//      moving averages whose length follows the tracked period (a sinc^4
//      response: zero phase, side lobes below -50 dB, so a strong formant
//      harmonic cannot put a second peak in the cycle), and a moving average
//      one period long is subtracted (it passes only what lies below f0).
//   2. The positive peaks of that signal are the candidates. A chain of them
//      is chosen by dynamic programming: a step costs the squared log
//      departure of its length from the tracked period, each mark earns its
//      peak's height. This is the class of method of the TD-PSOLA marking
//      literature (Moulines and Charpentier, Speech Communication 9, 1990;
//      Veldhuis, "Consistent pitch marking", ICSLP 2000); no code taken.
//   3. The chain fixes which cycle is which, not where in the cycle the grain
//      should sit. A grain windowed around the pulse's energy maximum carries
//      one response of the vocal tract and smooth phase between harmonics,
//      which is what lets overlap-add keep the formants at a new spacing. So
//      every mark is moved by a fraction of its period to the maximum of the
//      cycle-synchronous energy profile, and that fraction may only glide
//      between cycles: a jump would be a phase jump in the render.
//
// Between voiced runs marks are laid at the fixed unvoiced step. Offline:
// allocates per run.
#include "sonora/pitch/marks.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace sonora::pitch {

namespace {

// sinc^4(x) = 0.5 at x = 0.319: four boxes of this fraction of the corner's
// period put the -6 dB point on the corner.
constexpr double kBoxPerCornerPeriod = 0.319;
// A step 12 % off the tracked period costs as much as one full-height mark
// earns; a half or double period costs more than 20 marks.
constexpr double kPeriodTolerance = 0.12;
constexpr double kShortestStep = 0.5;
constexpr double kLongestStep = 2.6;
constexpr double kRestartCost = 40.0;
constexpr double kMaxHeight = 2.0;
// The energy profile of a cycle: bins across one period, summed over this
// many cycles each side.
constexpr int kProfileBins = 32;
constexpr int kProfileCycles = 6;
// The mark's place in the cycle moves at most this fraction of a period a
// cycle: about one sample at 220 Hz and 48 kHz.
constexpr double kPhaseSlew = 0.004;

struct Run {
    std::size_t first_frame = 0;
    std::size_t last_frame = 0;
};

std::vector<Run> voiced_runs(const Contour& contour) {
    std::vector<Run> runs;
    const std::size_t n = contour.frames.size();
    for (std::size_t i = 0; i < n; ++i) {
        if (!contour.frames[i].voiced) continue;
        std::size_t j = i;
        while (j + 1 < n && contour.frames[j + 1].voiced) ++j;
        runs.push_back(Run{i, j});
        i = j;
    }
    return runs;
}

// One voiced run cut out of the input with a margin, and the tracked period
// at each of its samples.
struct Segment {
    std::size_t origin = 0;  // sample of the input at index 0
    std::size_t begin = 0;   // the run itself, as indices of the segment
    std::size_t end = 0;
    std::vector<double> x;
    std::vector<double> period;
};

double frame_period(const Contour& c, std::size_t frame) {
    return double(c.rate) / cents_to_hz(double(c.frames[frame].cents), c.a4_hz);
}

Segment cut_segment(const std::vector<float>& mono, const Contour& c, const Run& run) {
    double longest = 0.0;
    for (std::size_t f = run.first_frame; f <= run.last_frame; ++f) {
        longest = std::max(longest, frame_period(c, f));
    }
    const std::size_t margin = std::size_t(3.0 * longest) + 2;
    const std::size_t half_hop = c.hop / 2;
    const std::size_t run_begin = run.first_frame * c.hop > half_hop ? run.first_frame * c.hop - half_hop : 0;
    const std::size_t run_end = std::min(mono.size(), run.last_frame * c.hop + half_hop + 1);
    Segment s;
    s.origin = run_begin > margin ? run_begin - margin : 0;
    const std::size_t stop = std::min(mono.size(), run_end + margin);
    s.begin = run_begin - s.origin;
    s.end = run_end - s.origin;
    s.x.assign(mono.begin() + std::ptrdiff_t(s.origin), mono.begin() + std::ptrdiff_t(stop));
    s.period.resize(s.x.size());
    for (std::size_t i = 0; i < s.x.size(); ++i) {
        // Linear between the run's frames, held outside them.
        const double pos = double(s.origin + i) / double(c.hop);
        const double clamped = std::min(std::max(pos, double(run.first_frame)), double(run.last_frame));
        const std::size_t f0 = std::size_t(clamped);
        const std::size_t f1 = std::min(f0 + 1, run.last_frame);
        const double t = clamped - double(f0);
        s.period[i] = frame_period(c, f0) * (1.0 - t) + frame_period(c, f1) * t;
    }
    return s;
}

// A zero-phase moving average whose length (in samples, fractional) is
// scale * period[i]. The running integral is read between samples, so the
// output is continuous in the length: an integer length would step as the
// period glides and plant false peaks.
void moving_average(const std::vector<double>& in, const std::vector<double>& period, double scale,
                    std::vector<double>& out) {
    const std::size_t n = in.size();
    std::vector<double> integral(n + 1, 0.0);
    for (std::size_t i = 0; i < n; ++i) integral[i + 1] = integral[i] + in[i];
    const auto area = [&](double t) {
        const double c = std::min(std::max(t, 0.0), double(n));
        const std::size_t i = std::min(std::size_t(c), n - 1);
        return integral[i] + (c - double(i)) * in[i];
    };
    out.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        const double half = std::max(0.5, 0.5 * scale * period[i]);
        const double centre = double(i) + 0.5;
        out[i] = (area(centre + half) - area(centre - half)) / (2.0 * half);
    }
}

struct Candidate {
    std::size_t at = 0;   // index in the segment
    double height = 0.0;  // against the local amplitude, 0..kMaxHeight
};

std::vector<Candidate> find_candidates(const Segment& s, const MarkConfig& config) {
    std::vector<double> y = s.x, tmp;
    const double box = kBoxPerCornerPeriod / std::max(0.5, config.lowpass_f0_factor);
    for (int pass = 0; pass < 4; ++pass) {
        moving_average(y, s.period, box, tmp);
        y.swap(tmp);
    }
    moving_average(y, s.period, 1.0, tmp);
    for (std::size_t i = 0; i < y.size(); ++i) y[i] -= tmp[i];

    std::vector<double> power(y.size()), mean_power;
    for (std::size_t i = 0; i < y.size(); ++i) power[i] = y[i] * y[i];
    moving_average(power, s.period, 2.0, mean_power);

    std::vector<Candidate> out;
    for (std::size_t i = std::max<std::size_t>(s.begin, 1); i + 1 < std::min(s.end, y.size()); ++i) {
        if (!(y[i] > 0.0 && y[i] > y[i - 1] && y[i] >= y[i + 1])) continue;
        // A sine of this mean power peaks at sqrt(2 * power).
        const double amplitude = std::sqrt(2.0 * mean_power[i]) + 1e-12;
        out.push_back(Candidate{i, std::min(kMaxHeight, y[i] / amplitude)});
    }
    return out;
}

// The cheapest chain of candidates through the run. A candidate nothing
// reaches within kLongestStep periods restarts the chain at a price, so a
// hole in the signal costs the marks it hides and no more.
std::vector<std::size_t> best_chain(const Segment& s, const std::vector<Candidate>& cand,
                                    const MarkConfig& config) {
    const std::size_t n = cand.size();
    if (n == 0) return {};
    constexpr std::size_t kNone = std::numeric_limits<std::size_t>::max();
    std::vector<double> best(n);
    std::vector<std::size_t> from(n, kNone);
    // The cheapest chain ending anywhere too far back to step from.
    double far_best = std::numeric_limits<double>::infinity();
    std::size_t far_at = kNone, far_next = 0;
    for (std::size_t j = 0; j < n; ++j) {
        const double period_j = s.period[cand[j].at];
        // Starting late gives up the marks before it.
        double cost = config.height_weight * double(cand[j].at - s.begin) / period_j;
        std::size_t prev = kNone;
        while (far_next < j &&
               double(cand[j].at - cand[far_next].at) > kLongestStep * period_j) {
            if (best[far_next] < far_best) far_best = best[far_next], far_at = far_next;
            ++far_next;
        }
        if (far_at != kNone && far_best + kRestartCost < cost) {
            cost = far_best + kRestartCost;
            prev = far_at;
        }
        for (std::size_t i = far_next; i < j; ++i) {
            const double period = 0.5 * (period_j + s.period[cand[i].at]);
            const double step = double(cand[j].at - cand[i].at) / period;
            if (step < kShortestStep || step > kLongestStep) continue;
            const double off = std::log(step) / kPeriodTolerance;
            const double c = best[i] + config.period_weight * off * off;
            if (c < cost) cost = c, prev = i;
        }
        best[j] = cost - config.height_weight * cand[j].height;
        from[j] = prev;
    }
    std::size_t last = 0;
    double last_cost = std::numeric_limits<double>::infinity();
    for (std::size_t j = 0; j < n; ++j) {
        // Ending early gives up the marks after it.
        const double c = best[j] + config.height_weight * double(s.end - cand[j].at) / s.period[cand[j].at];
        if (c < last_cost) last_cost = c, last = j;
    }
    std::vector<std::size_t> chain;
    for (std::size_t j = last; j != kNone; j = from[j]) chain.push_back(cand[j].at);
    std::reverse(chain.begin(), chain.end());
    return chain;
}

// Where the chain stepped over a cycle (a missing peak, a restart) the cycles
// between are laid evenly, so the render sees one mark a period throughout.
std::vector<double> fill_skipped(const Segment& s, const std::vector<std::size_t>& chain) {
    std::vector<double> marks;
    for (std::size_t k = 0; k < chain.size(); ++k) {
        if (k > 0) {
            const double gap = double(chain[k] - chain[k - 1]);
            const double period = 0.5 * (s.period[chain[k]] + s.period[chain[k - 1]]);
            const int cycles = int(std::lround(gap / period));
            for (int i = 1; i < cycles; ++i) {
                marks.push_back(double(chain[k - 1]) + gap * double(i) / double(cycles));
            }
        }
        marks.push_back(double(chain[k]));
    }
    return marks;
}

double period_at(const Segment& s, double at) {
    const double c = std::min(std::max(at, 0.0), double(s.period.size() - 1));
    return s.period[std::size_t(c)];
}

double wrap_half(double phase) { return phase - std::floor(phase + 0.5); }

// The place of the energy maximum in the cycle, as a fraction of the period
// from each mark (-0.5 .. 0.5), from the energy profile summed over the
// neighbouring cycles; followed from cycle to cycle at kPhaseSlew.
std::vector<double> energy_phase(const Segment& s, const std::vector<double>& marks) {
    std::vector<double> power(s.x.size()), energy;
    for (std::size_t i = 0; i < power.size(); ++i) power[i] = s.x[i] * s.x[i];
    moving_average(power, s.period, 0.25, energy);

    const std::size_t n = marks.size();
    std::vector<double> profile(n * kProfileBins, 0.0);
    for (std::size_t k = 0; k < n; ++k) {
        const double period = period_at(s, marks[k]);
        for (int b = 0; b < kProfileBins; ++b) {
            const double at = marks[k] + (double(b) / kProfileBins - 0.5) * period;
            if (at < 0.0 || at >= double(energy.size())) continue;
            profile[k * kProfileBins + std::size_t(b)] = energy[std::size_t(at)];
        }
    }
    std::vector<double> phase(n, 0.0);
    std::vector<double> sum(kProfileBins);
    for (std::size_t k = 0; k < n; ++k) {
        std::fill(sum.begin(), sum.end(), 0.0);
        const std::size_t lo = k > std::size_t(kProfileCycles) ? k - kProfileCycles : 0;
        const std::size_t hi = std::min(n - 1, k + kProfileCycles);
        for (std::size_t m = lo; m <= hi; ++m) {
            for (int b = 0; b < kProfileBins; ++b) sum[std::size_t(b)] += profile[m * kProfileBins + std::size_t(b)];
        }
        const int peak = int(std::max_element(sum.begin(), sum.end()) - sum.begin());
        const double left = sum[std::size_t((peak + kProfileBins - 1) % kProfileBins)];
        const double right = sum[std::size_t((peak + 1) % kProfileBins)];
        const double curve = left - 2.0 * sum[std::size_t(peak)] + right;
        const double fine = curve < 0.0 ? 0.5 * (left - right) / curve : 0.0;
        const double target = (double(peak) + fine) / kProfileBins - 0.5;
        if (k == 0) {
            phase[k] = target;
        } else {
            const double move = wrap_half(target - phase[k - 1]);
            phase[k] = phase[k - 1] + std::min(std::max(move, -kPhaseSlew), kPhaseSlew);
        }
    }
    return phase;
}

// The marks of one voiced run, as samples of the input.
std::vector<std::size_t> mark_run(const std::vector<float>& mono, const Contour& contour, const Run& run,
                                  const MarkConfig& config) {
    const Segment s = cut_segment(mono, contour, run);
    std::vector<double> marks = fill_skipped(s, best_chain(s, find_candidates(s, config), config));
    if (marks.empty()) {
        // No positive peak at all (a run the tracker called voiced on near
        // silence): one mark a tracked period, so the run stays one voiced run.
        for (double at = double(s.begin); at < double(s.end); at += period_at(s, at)) marks.push_back(at);
    }
    const std::vector<double> phase = energy_phase(s, marks);
    std::vector<double> moved(marks.size());
    for (std::size_t k = 0; k < marks.size(); ++k) moved[k] = marks[k] + phase[k] * period_at(s, marks[k]);
    // The move takes the first or last mark out of the run or leaves room
    // for one more: keep the run covered.
    while (!moved.empty() && moved.front() - period_at(s, moved.front()) >= double(s.begin)) {
        moved.insert(moved.begin(), moved.front() - period_at(s, moved.front()));
    }
    while (!moved.empty() && moved.back() + period_at(s, moved.back()) < double(s.end)) {
        moved.push_back(moved.back() + period_at(s, moved.back()));
    }
    std::vector<std::size_t> out;
    for (const double at : moved) {
        if (at < double(s.begin) || at >= double(s.end)) continue;
        const std::size_t sample = s.origin + std::size_t(std::lround(at));
        if (sample >= mono.size()) continue;
        // Two marks closer than half a period are one cycle counted twice.
        if (!out.empty() && double(sample) - double(out.back()) < kShortestStep * period_at(s, at)) continue;
        out.push_back(sample);
    }
    return out;
}

// Unvoiced marks strictly between `from` and `to`, evenly, about `step` apart.
void lay_unvoiced(double from, double to, double step, PitchMarks& marks) {
    const int parts = int(std::floor((to - from) / step + 0.5));
    for (int i = 1; i < parts; ++i) {
        const std::size_t at = std::size_t(std::lround(from + (to - from) * double(i) / double(parts)));
        if (at >= marks.length || (!marks.positions.empty() && at <= marks.positions.back())) continue;
        if (double(at) >= to) continue;
        marks.positions.push_back(at);
        marks.voiced.push_back(0);
    }
}

}  // namespace

bool find_pitch_marks(const std::vector<float>& mono, const Contour& contour, const MarkConfig& config,
                      PitchMarks& out, std::string& why) {
    if (mono.empty()) {
        why = "pitch marks: no audio to mark";
        return false;
    }
    if (contour.rate == 0 || contour.hop == 0 || contour.length != mono.size() ||
        contour.frames.size() != mono.size() / contour.hop + 1) {
        why = "pitch marks: the pitch contour does not cover the audio";
        return false;
    }
    if (!(config.unvoiced_step_ms > 0.0) || !(config.lowpass_f0_factor > 0.0)) {
        why = "pitch marks: the unvoiced step and the low-pass factor must be positive";
        return false;
    }
    PitchMarks marks;
    marks.rate = contour.rate;
    marks.length = mono.size();
    const double step = std::max(2.0, config.unvoiced_step_ms * double(contour.rate) / 1000.0);

    // The gap before a run starts on a mark at the previous run's last mark,
    // or at sample 0 when the take opens unvoiced.
    double gap_from = -1.0;
    for (const Run& run : voiced_runs(contour)) {
        const std::vector<std::size_t> voiced = mark_run(mono, contour, run, config);
        if (voiced.empty()) continue;
        std::size_t first = 0;
        while (first < voiced.size() && !marks.positions.empty() && voiced[first] <= marks.positions.back()) ++first;
        if (first == voiced.size()) continue;
        if (gap_from < 0.0 && double(voiced[first]) >= 0.75 * step) {
            marks.positions.push_back(0);
            marks.voiced.push_back(0);
            gap_from = 0.0;
        }
        if (gap_from >= 0.0) lay_unvoiced(gap_from, double(voiced[first]), step, marks);
        for (std::size_t k = first; k < voiced.size(); ++k) {
            marks.positions.push_back(voiced[k]);
            marks.voiced.push_back(1);
        }
        gap_from = double(marks.positions.back());
    }
    if (gap_from < 0.0) {
        marks.positions.push_back(0);
        marks.voiced.push_back(0);
        gap_from = 0.0;
    }
    lay_unvoiced(gap_from, double(mono.size()), step, marks);

    if (!validate_pitch_marks(marks, why)) return false;
    out = std::move(marks);
    return true;
}

}  // namespace sonora::pitch
