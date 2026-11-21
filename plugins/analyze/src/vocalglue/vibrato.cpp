// SPDX-License-Identifier: GPL-3.0-or-later
#include "vibrato.h"

#include <algorithm>
#include <cmath>

namespace sonora::analyze::vocalglue {

namespace {

constexpr double kPi = 3.14159265358979323846;

// The note's track in cents, gaps filled by straight lines and the ends held.
// `voiced_fraction` is measured before the filling.
std::vector<double> note_track(const NoteSegmentation& seg, std::uint64_t first, std::size_t n,
                               double& voiced_fraction) {
    std::vector<double> c(n, 0.0);
    std::vector<bool> ok(n, false);
    std::size_t voiced = 0;
    for (std::size_t i = 0; i < n; ++i) {
        const float m = seg.contour_midi[std::size_t(first) + i];
        if (m > 0.0f) c[i] = double(m) * 100.0, ok[i] = true, ++voiced;
    }
    voiced_fraction = double(voiced) / double(n);
    if (voiced == 0) return c;
    std::size_t last = n;  // last voiced index seen
    for (std::size_t i = 0; i < n; ++i) {
        if (ok[i]) {
            if (last == n) {
                for (std::size_t k = 0; k < i; ++k) c[k] = c[i];
            } else {
                for (std::size_t k = last + 1; k < i; ++k)
                    c[k] = c[last] + (c[i] - c[last]) * double(k - last) / double(i - last);
            }
            last = i;
        }
    }
    for (std::size_t k = last + 1; k < n; ++k) c[k] = c[last];
    return c;
}

// Moving average of 2 * half + 1 points; beyond the ends the track is
// continued by point reflection (2 * end value - mirrored value), which keeps
// a straight line straight.
std::vector<double> box_pass(const std::vector<double>& x, std::size_t half) {
    const long n = long(x.size());
    const auto at = [&](long j) {
        if (j < 0) return 2.0 * x[0] - x[std::size_t(std::min(-j, n - 1))];
        if (j >= n) return 2.0 * x[std::size_t(n - 1)] - x[std::size_t(std::max(0L, 2 * (n - 1) - j))];
        return x[std::size_t(j)];
    };
    std::vector<double> y(x.size());
    for (long i = 0; i < n; ++i) {
        double s = 0.0;
        for (long k = -long(half); k <= long(half); ++k) s += at(i + k);
        y[std::size_t(i)] = s / double(2 * half + 1);
    }
    return y;
}

// 32-tap Blackman-windowed sinc at 512 fractional positions (+1 to
// interpolate the last), each row scaled to unit gain at DC.
struct SincTable {
    static constexpr int kTaps = 32, kPhases = 512, kHalf = kTaps / 2;
    float c[kPhases + 1][kTaps];
    SincTable() {
        for (int p = 0; p <= kPhases; ++p) {
            const double f = double(p) / kPhases;
            double sum = 0.0, row[kTaps];
            for (int k = 0; k < kTaps; ++k) {
                const double x = double(k - (kHalf - 1)) - f;
                const double s = std::fabs(x) < 1e-12 ? 1.0 : std::sin(kPi * x) / (kPi * x);
                const double w = 0.42 + 0.5 * std::cos(kPi * x / kHalf) + 0.08 * std::cos(2.0 * kPi * x / kHalf);
                row[k] = s * w;
                sum += row[k];
            }
            for (int k = 0; k < kTaps; ++k) c[p][k] = float(row[k] / sum);
        }
    }
};

float read_at(const std::vector<float>& x, double q) {
    static const SincTable table;
    const double fl = std::floor(q);
    const double ph = (q - fl) * SincTable::kPhases;
    const int p0 = std::min(int(ph), SincTable::kPhases - 1);
    const float t = float(ph - p0);
    const long i0 = long(fl) - (SincTable::kHalf - 1);
    double acc = 0.0;
    for (int k = 0; k < SincTable::kTaps; ++k) {
        const long at = i0 + k;
        if (at < 0 || at >= long(x.size())) continue;
        const float w = table.c[p0][k] * (1.0f - t) + table.c[p0 + 1][k] * t;
        acc += double(w) * double(x[std::size_t(at)]);
    }
    return float(acc);
}

}  // namespace

bool split_vibrato(const NoteSegmentation& seg, const VocalNote& note, VibratoSplit& out) {
    const std::uint64_t hop = seg.contour_hop;
    if (!note.voiced || hop == 0 || seg.contour_midi.empty()) return false;
    const double hop_s = double(hop) / seg.sample_rate;
    const std::uint64_t first = (note.start + hop - 1) / hop;
    const std::uint64_t last = std::min<std::uint64_t>((note.end - 1) / hop, seg.contour_midi.size() - 1);
    if (last < first) return false;
    const std::size_t n = std::size_t(last - first + 1);
    const std::size_t half = std::max<std::size_t>(1, std::size_t(std::lround(kVibratoBoxS / hop_s / 2.0)));
    if (double(n) * hop_s < kVibratoMinNoteS || n <= 2 * half + 1) return false;

    double voiced = 0.0;
    const std::vector<double> track = note_track(seg, first, n, voiced);
    if (voiced < kVibratoMinVoiced) return false;
    const std::vector<double> slow = box_pass(box_pass(track, half), half);

    VibratoSplit s;
    s.first_frame = first;
    s.dev_cents.resize(n);
    std::vector<float> mag(n);
    for (std::size_t i = 0; i < n; ++i) {
        const double d = std::max(-kVibratoMaxCents, std::min(kVibratoMaxCents, track[i] - slow[i]));
        s.dev_cents[i] = float(d);
        mag[i] = float(std::fabs(d));
    }
    const std::size_t k = std::min(n - 1, std::size_t(0.95 * double(n)));
    std::nth_element(mag.begin(), mag.begin() + std::ptrdiff_t(k), mag.end());
    s.peak_cents = double(mag[k]);
    if (s.peak_cents < kVibratoMinCents) return false;
    out = std::move(s);
    return true;
}

bool warp_vibrato(const std::vector<float>& lead, const NoteSegmentation& seg, const VocalNote& note, double scale,
                  std::vector<float>& out) {
    VibratoSplit sp;
    if (!split_vibrato(seg, note, sp) || note.end > lead.size()) return false;
    const std::size_t len = std::size_t(note.end - note.start);
    const double hop = double(seg.contour_hop);
    const std::size_t nf = sp.dev_cents.size();
    const auto dev_at = [&](double sample) {
        const double u = std::max(0.0, std::min(double(nf - 1), sample / hop - double(sp.first_frame)));
        const std::size_t i = std::min(nf - 2, std::size_t(u));  // nf > 2 * half + 1 >= 3
        const double f = u - double(i);
        return double(sp.dev_cents[i]) * (1.0 - f) + double(sp.dev_cents[i + 1]) * f;
    };
    // Reading position: the integral of the extra rate, with its end value
    // taken out linearly so the note's last sample is read where it was.
    std::vector<double> excess(len + 1, 0.0);
    for (std::size_t j = 0; j < len; ++j) {
        const double dev = dev_at(double(note.start + j));
        excess[j + 1] = excess[j] + (std::exp2((scale - 1.0) * dev / 1200.0) - 1.0);
    }
    std::vector<float> y(len);
    for (std::size_t j = 0; j < len; ++j) {
        const double q = double(note.start) + double(j) + excess[j] - excess[len] * double(j) / double(len);
        y[j] = read_at(lead, q);
    }
    out = std::move(y);
    return true;
}

}  // namespace sonora::analyze::vocalglue
