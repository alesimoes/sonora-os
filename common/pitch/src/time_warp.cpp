// SPDX-License-Identifier: GPL-3.0-or-later
//
// The output is laid down one 15 ms step at a time. Each step goes on reading
// the input where the last one stopped, unless the map has drifted away; then
// it splices to the place near the map's that looks most like what would have
// come next, so a voice is cut at the same point of its cycle. The splice is
// a crossfade over the step, its gain corrected by the likeness of the two
// sides: neither a voice nor a breath dips there.
#include "sonora/pitch/time_warp.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace sonora::pitch {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kStepSeconds = 0.015;    // longer than a cycle at 67 Hz
constexpr double kSearchSeconds = 0.010;  // either side: a whole cycle at 50 Hz
// What a place at the edge of the search loses against one on the map.
constexpr double kDistanceCost = 0.15;
// Quieter than the loudest step by this (30 dB) there is no cycle to keep.
constexpr double kQuietPower = 1e-3;
constexpr double kQuietDriftSeconds = 0.002;
// Where the map only shifts, the exact place is taken as soon as the splice
// cannot be heard: the two sides are alike, or neither is a voice.
constexpr double kAlike = 0.9;
constexpr double kNoiseLike = 0.5;
constexpr double kNearSeconds = 0.002;  // likeness this close to itself says nothing
// The first pass of the search reads every third sample at every other place.
constexpr long kCoarsePlaces = 2;
constexpr long kCoarseSamples = 3;

class Splicer {
public:
    Splicer(std::vector<float> mono, uint32_t rate, const TimeMap& map)
        : x_(std::move(mono)), map_(map), step_(std::max(8L, std::lround(kStepSeconds * rate))),
          reach_(std::max(4L, std::lround(kSearchSeconds * rate))),
          near_(std::lround(kNearSeconds * rate)),
          quiet_drift_(std::lround(kQuietDriftSeconds * rate)) {
        double loudest = 0.0;
        for (long i = 0; i + step_ <= long(x_.size()); i += step_) {
            loudest = std::max(loudest, power(i));
        }
        quiet_ = kQuietPower * loudest;
    }

    long step() const { return step_; }

    // The input sample heard at `heard`, when reading on would reach `going`.
    // Both name the end of the step being laid.
    long place(double heard, long going) const {
        const long wanted = std::lround(map_.sung_at(heard));
        if (going == wanted) return going;
        const bool rigid = map_.rigid_at(heard);
        if (power(going - step_) <= quiet_) {
            return rigid || std::labs(going - wanted) > quiet_drift_ ? wanted : going;
        }
        return search(wanted, going, rigid);
    }

    // Likeness, -1 to 1, of the steps that end at `a` and at `b`.
    double alike(long a, long b, long stride = 1) const {
        double ab = 0.0, aa = 0.0, bb = 0.0;
        for (long i = -step_; i < 0; i += stride) {
            const double u = at(a + i), v = at(b + i);
            ab += u * v, aa += u * u, bb += v * v;
        }
        const double norm = aa * bb;
        return norm > 1e-24 ? ab / std::sqrt(norm) : 0.0;
    }

private:
    double at(long i) const { return i >= 0 && i < long(x_.size()) ? double(x_[std::size_t(i)]) : 0.0; }

    double power(long from) const {
        double sum = 0.0;
        for (long i = from; i < from + step_; ++i) sum += at(i) * at(i);
        return sum;
    }

    long search(long wanted, long going, bool rigid) const {
        const auto cost = [&](long at) {
            return kDistanceCost * double(std::labs(at - wanted)) / double(reach_);
        };
        long best = wanted;
        double best_score = -2.0, elsewhere = -1.0;
        const auto consider = [&](long at, long stride) {
            const double likeness = alike(going, at, stride);
            if (std::labs(at - going) > near_) elsewhere = std::max(elsewhere, likeness);
            if (likeness - cost(at) > best_score) best = at, best_score = likeness - cost(at);
        };
        for (long d = -reach_; d <= reach_; d += kCoarsePlaces) consider(wanted + d, kCoarseSamples);
        if (rigid && (alike(going, wanted) > kAlike || elsewhere < kNoiseLike)) return wanted;
        const long coarse = best;
        best_score = -2.0;
        for (long d = -kCoarsePlaces; d <= kCoarsePlaces; ++d) consider(coarse + d, 1);
        // Reading on is no splice at all.
        if (std::labs(going - wanted) <= reach_ && 1.0 - cost(going) >= best_score) return going;
        return best;
    }

    std::vector<float> x_;
    const TimeMap& map_;
    long step_, reach_, near_, quiet_drift_;
    double quiet_ = 0.0;
};

std::vector<float> mix_of(const Planar& in) {
    std::vector<float> mono(in[0].size(), 0.0f);
    for (const std::vector<float>& ch : in) {
        for (std::size_t i = 0; i < mono.size(); ++i) mono[i] += ch[i];
    }
    return mono;
}

float sample(const std::vector<float>& x, long i) {
    return i >= 0 && i < long(x.size()) ? x[std::size_t(i)] : 0.0f;
}

bool check(const Planar& in, uint32_t rate, const TimeMap& map, std::string& why) {
    if (in.empty() || in[0].empty() || rate == 0) {
        why = "tune: no audio to move in time";
        return false;
    }
    for (const std::vector<float>& ch : in) {
        if (ch.size() != in[0].size()) {
            why = "tune: the channels differ in length";
            return false;
        }
    }
    const std::vector<TimeMap::Anchor>& a = map.anchors();
    bool ok = a.empty() || (a.size() >= 2 && a.front().sung == 0 && a.front().heard == 0 &&
                            a.back().sung == int64_t(in[0].size()));
    for (std::size_t i = 1; ok && i < a.size(); ++i) {
        ok = a[i].sung > a[i - 1].sung && a[i].heard > a[i - 1].heard;
    }
    if (!ok) why = "tune: the time map does not cover the audio";
    return ok;
}

}  // namespace

bool warp_time(const Planar& input, uint32_t rate, const TimeMap& map, Planar& output,
               std::string& why) {
    if (!check(input, rate, map, why)) return false;
    if (map.identity()) {
        output = input;
        return true;
    }
    const long length = long(map.anchors().back().heard);
    const Splicer splicer(mix_of(input), rate, map);
    const long step = splicer.step();
    std::vector<double> rise(static_cast<std::size_t>(step));
    for (long i = 0; i < step; ++i) {
        rise[std::size_t(i)] = 0.5 - 0.5 * std::cos(kPi * double(i) / double(step));
    }
    Planar out(input.size(), std::vector<float>(static_cast<std::size_t>(length), 0.0f));
    long read = 0;  // the input sample the step at `t` begins with
    for (long t = 0; t < length; t += step) {
        const long going = read + step;
        const long next = splicer.place(double(std::min(t + step, length)), going);
        const long n = std::min(step, length - t);
        if (next == going) {
            for (std::size_t c = 0; c < input.size(); ++c) {
                for (long i = 0; i < n; ++i) out[c][std::size_t(t + i)] = sample(input[c], read + i);
            }
        } else {
            const double likeness = std::clamp(splicer.alike(going, next), 0.0, 1.0);
            for (long i = 0; i < n; ++i) {
                const double in = rise[std::size_t(i)], fade = 1.0 - in;
                const double level = std::sqrt(in * in + fade * fade + 2.0 * likeness * in * fade);
                for (std::size_t c = 0; c < input.size(); ++c) {
                    out[c][std::size_t(t + i)] = float((fade * double(sample(input[c], read + i)) +
                                                        in * double(sample(input[c], next - step + i))) /
                                                       level);
                }
            }
        }
        read = next;
    }
    output = std::move(out);
    return true;
}

}  // namespace sonora::pitch
