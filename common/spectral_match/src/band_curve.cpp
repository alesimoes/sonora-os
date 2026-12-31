// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/spectral_match/band_curve.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <utility>

namespace sonora::spectral_match {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kMatchFromHz = 150.0;
constexpr double kMatchToHz = 5000.0;

double median(std::vector<double> v) {
    if (v.empty()) return 0.0;
    const std::size_t mid = v.size() / 2;
    std::sort(v.begin(), v.end());
    return v.size() % 2 != 0 ? v[mid] : 0.5 * (v[mid - 1] + v[mid]);
}

}  // namespace

double curve_hz(std::size_t point) {
    return kCurveLowHz * std::exp2(static_cast<double>(point) / kCurvePointsPerOctave);
}

Curve curve_db(const Curve& power) {
    Curve db{};
    for (std::size_t i = 0; i < kCurvePoints; ++i) {
        db[i] = power[i] > 0.0 ? std::max(10.0 * std::log10(power[i]), kCurveFloorDb) : kCurveFloorDb;
    }
    return db;
}

bool CurveAverager::prepare(double sample_rate, std::uint32_t slots) {
    const double sixth = std::exp2(1.0 / 6.0);
    const double top_hz = curve_hz(kCurvePoints - 1) * sixth;
    if (!(sample_rate >= 2.0 * top_hz) || slots == 0 || !fft_.prepare(kCurveFft)) return false;
    slots_ = slots;
    gate_first_ = 0;
    gate_count_ = 1;
    history_.assign(std::size_t{slots} * 2 * kCurveFft, 0.0f);
    window_.resize(kCurveFft);
    for (std::uint32_t i = 0; i < kCurveFft; ++i) {
        window_[i] = 0.5 - 0.5 * std::cos(2.0 * kPi * i / kCurveFft);
    }
    work_.resize(kCurveFft);
    below_.assign(kCurveFft / 2 + 2, 0.0);
    sums_.assign(slots, Curve{});
    const double lines = kCurveFft / 2 + 1.0;
    for (std::size_t p = 0; p < kCurvePoints; ++p) {
        const double centre = curve_hz(p) * kCurveFft / sample_rate;
        // Half a line up: line k's lower edge is k - 1/2.
        const double lo = std::min(centre / sixth + 0.5, lines);
        const double hi = std::min(centre * sixth + 0.5, lines);
        Band& b = bands_[p];
        b.lo = static_cast<std::uint32_t>(lo);
        b.hi = static_cast<std::uint32_t>(hi);
        b.lo_part = lo - b.lo;
        b.hi_part = hi - b.hi;
    }
    filled_ = 0;
    windows_ = 0;
    return true;
}

bool CurveAverager::set_gate(std::uint32_t first, std::uint32_t count) {
    if (count == 0 || first >= slots_ || count > slots_ - first) return false;
    gate_first_ = first;
    gate_count_ = count;
    return true;
}

void CurveAverager::push(const float* const* planes, std::uint32_t slots, std::size_t frames) {
    if (slots_ == 0) return;
    for (std::size_t done = 0; done < frames;) {
        const std::size_t n = std::min<std::size_t>(frames - done, kCurveFft - filled_);
        for (std::uint32_t s = 0; s < slots_; ++s) {
            for (std::uint32_t side = 0; side < 2; ++side) {
                float* const to = plane(s, side) + filled_;
                if (s < slots) {
                    const float* const from = planes[2 * s + side] + done;
                    std::copy(from, from + n, to);
                } else {
                    std::fill(to, to + n, 0.0f);
                }
            }
        }
        filled_ += static_cast<std::uint32_t>(n);
        done += n;
        if (filled_ == kCurveFft) take_window();
    }
}

void CurveAverager::break_stream() { filled_ = 0; }

void CurveAverager::reset() {
    filled_ = 0;
    windows_ = 0;
    std::fill(sums_.begin(), sums_.end(), Curve{});
}

Curve CurveAverager::mean(std::uint32_t slot) const {
    Curve out{};
    if (slot >= slots_ || windows_ == 0) return out;
    for (std::size_t i = 0; i < kCurvePoints; ++i) {
        out[i] = sums_[slot][i] / static_cast<double>(windows_);
    }
    return out;
}

bool CurveAverager::audible() {
    double sum = 0.0;
    for (std::uint32_t side = 0; side < 2; ++side) {
        for (std::uint32_t i = 0; i < kCurveFft; ++i) {
            double x = 0.0;
            for (std::uint32_t s = 0; s < gate_count_; ++s) x += plane(gate_first_ + s, side)[i];
            sum += x * x;
        }
    }
    // A sample that is not finite would stay in the averages for good.
    if (!std::isfinite(sum)) return false;
    return sum / (2.0 * kCurveFft) >= std::pow(10.0, kCurveGateDbfs / 10.0);
}

void CurveAverager::take_window() {
    if (audible()) {
        for (std::uint32_t s = 0; s < slots_; ++s) add_spectrum(s);
        ++windows_;
    }
    for (std::uint32_t s = 0; s < slots_; ++s) {
        for (std::uint32_t side = 0; side < 2; ++side) {
            float* const p = plane(s, side);
            std::copy(p + kCurveHop, p + kCurveFft, p);
        }
    }
    filled_ = kCurveFft - kCurveHop;
}

void CurveAverager::add_spectrum(std::uint32_t slot) {
    const float* const left = plane(slot, 0);
    const float* const right = plane(slot, 1);
    bool finite = true;
    for (std::uint32_t i = 0; i < kCurveFft; ++i) {
        work_[i] = {left[i] * window_[i], right[i] * window_[i]};
        finite = finite && std::isfinite(left[i]) && std::isfinite(right[i]);
    }
    if (!finite) return;
    // Both sides in one transform: with Z of L + iR,
    // |Z[k]|^2 + |Z[N - k]|^2 = 2 (|L[k]|^2 + |R[k]|^2).
    fft_.forward(work_.data());
    // One-sided mean square a line: 2 |X|^2 / (N * sum of window^2), and the
    // Hann window's squares sum to 3N / 8.
    const double scale = 1.0 / (0.375 * kCurveFft * static_cast<double>(kCurveFft));
    double sum = 0.0;
    const std::uint32_t half = kCurveFft / 2;
    for (std::uint32_t k = 0; k <= half; ++k) {
        below_[k] = sum;
        // DC and Nyquist have no mirror line; both lie outside the grid.
        const std::uint32_t mirror = k == 0 ? 0 : kCurveFft - k;
        sum += scale * (std::norm(work_[k]) + std::norm(work_[mirror]));
    }
    below_[half + 1] = sum;
    // The lines' power up to a fractional edge.
    const auto up_to = [&](std::uint32_t line, double part) {
        return line > half ? sum : below_[line] + part * (below_[line + 1] - below_[line]);
    };
    for (std::size_t p = 0; p < kCurvePoints; ++p) {
        const Band& b = bands_[p];
        sums_[slot][p] += std::max(0.0, up_to(b.hi, b.hi_part) - up_to(b.lo, b.lo_part));
    }
}

double match_level_db(const Curve& db) {
    std::vector<double> in_range;
    for (std::size_t i = 0; i < kCurvePoints; ++i) {
        const double hz = curve_hz(i);
        if (hz >= kMatchFromHz && hz <= kMatchToHz) in_range.push_back(db[i]);
    }
    return median(std::move(in_range));
}

Curve average_references(const std::vector<Curve>& db) {
    Curve out{};
    for (const Curve& song : db) {
        const double level = match_level_db(song);
        for (std::size_t i = 0; i < kCurvePoints; ++i) {
            out[i] += (song[i] - level) / static_cast<double>(db.size());
        }
    }
    return out;
}

Difference difference(const Curve& mix_db, const Curve& reference_db) {
    Difference d;
    for (std::size_t i = 0; i < kCurvePoints; ++i) d.db[i] = mix_db[i] - reference_db[i];
    // The median of the difference, not the difference of the medians.
    d.matched_db = match_level_db(d.db);
    for (double& v : d.db) v -= d.matched_db;
    return d;
}

std::vector<Region> find_regions(const Curve& diff) {
    std::vector<Region> found;
    const auto side = [&](std::size_t i) { return diff[i] >= kRegionDb ? 1 : diff[i] <= -kRegionDb ? -1 : 0; };
    for (std::size_t i = 0; i < kCurvePoints;) {
        const int s = side(i);
        Region r{i, i, i, diff[i]};
        for (++i; i < kCurvePoints && side(i) == s; ++i) {
            r.last = i;
            if (std::fabs(diff[i]) > std::fabs(r.peak_db)) {
                r.peak = i;
                r.peak_db = diff[i];
            }
        }
        if (s != 0 && r.last - r.first + 1 >= kRegionMinPoints) found.push_back(r);
    }
    if (found.size() > kMaxRegions) {
        std::stable_sort(found.begin(), found.end(), [](const Region& a, const Region& b) {
            return std::fabs(a.peak_db) > std::fabs(b.peak_db);
        });
        found.resize(kMaxRegions);
        std::sort(found.begin(), found.end(),
                  [](const Region& a, const Region& b) { return a.first < b.first; });
    }
    return found;
}

Owners region_owners(const Region& region, const std::vector<Curve>& power) {
    Owners o;
    double total = 0.0, first = 0.0, second = 0.0;
    for (std::size_t s = 0; s < power.size(); ++s) {
        double held = 0.0;
        for (std::size_t i = region.first; i <= region.last && i < kCurvePoints; ++i) held += power[s][i];
        total += held;
        if (held > first) {
            second = first;
            o.second = o.first;
            first = held;
            o.first = static_cast<int>(s);
        } else if (held > second) {
            second = held;
            o.second = static_cast<int>(s);
        }
    }
    if (!(total > 0.0)) return Owners{};
    o.first_share = first / total;
    if (o.first_share >= kOwnerShare || o.second < 0) {
        o.second = -1;
    } else {
        o.second_share = second / total;
    }
    return o;
}

std::vector<Curve> shares(const std::vector<Curve>& power) {
    std::vector<Curve> out(power.size(), Curve{});
    for (std::size_t i = 0; i < kCurvePoints; ++i) {
        double total = 0.0;
        for (const Curve& p : power) total += p[i];
        if (!(total > 0.0)) continue;
        for (std::size_t s = 0; s < power.size(); ++s) out[s][i] = power[s][i] / total;
    }
    return out;
}

std::vector<std::size_t> largest_sources(const std::vector<Curve>& share, std::size_t count) {
    std::vector<double> held;
    for (const Curve& s : share) held.push_back(std::accumulate(s.begin(), s.end(), 0.0));
    std::vector<std::size_t> order(share.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::stable_sort(order.begin(), order.end(),
                     [&](std::size_t a, std::size_t b) { return held[a] > held[b]; });
    if (order.size() > count) order.resize(count);
    return order;
}

}  // namespace sonora::spectral_match
