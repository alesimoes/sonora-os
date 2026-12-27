// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/pitch/root_line.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>

#include "root_partials.h"
#include "sonora/pitch/onsets.h"
#include "sonora/pitch/tracker.h"

namespace sonora::pitch {

namespace {

using roots::Fit;
using roots::Frame;
using roots::kHopSeconds;

constexpr double kGridCents = 25.0;
// In units of a frame's best score: what the path pays to move. A new root must
// win for several frames; a bend or a string's drift slides a step at a time.
constexpr float kNewRoot = 1.6f;
constexpr float kSlide = 0.1f;
constexpr int kSlideSteps = 2;
constexpr double kOneNoteCents = 60.0;
// A series that explains less than this of a stretch's energy is noise.
constexpr double kLeastExplained = 0.2;
constexpr double kSnapSeconds = 0.060;

struct Stretch {
    std::size_t first = 0, last = 0;  // frames, [first, last)
};

double loud_level(const std::vector<Frame>& frames) {
    std::vector<double> v;
    v.reserve(frames.size());
    for (const Frame& f : frames) v.push_back(f.level_db);
    const auto at = std::ptrdiff_t(0.95 * double(v.size() - 1));
    std::nth_element(v.begin(), v.begin() + at, v.end());
    return v[std::size_t(at)];
}

std::vector<Stretch> sounding(const std::vector<Frame>& frames, const RootLineConfig& c) {
    const double loud = loud_level(frames);
    const double open = std::max(c.floor_db, loud + c.open_db), close = std::max(c.floor_db, loud + c.close_db);
    std::vector<Stretch> out;
    bool on = false;
    for (std::size_t i = 0; i < frames.size(); ++i) {
        const double level = frames[i].partials.empty() ? -200.0 : frames[i].level_db;
        if (!on && level > open) out.push_back({i, frames.size()});
        if (on && level <= close) out.back().last = i;
        on = on ? level > close : level > open;
    }
    return out;
}

std::vector<double> grid(const RootLineConfig& c) {
    std::vector<double> g;
    for (double x = hz_to_cents(c.min_hz, 440.0); x <= hz_to_cents(c.max_hz, 440.0); x += kGridCents) g.push_back(x);
    return g;
}

// The best path of grid steps over the stretch: Viterbi, where any root can
// follow any other at kNewRoot and a near one at less.
std::vector<int> best_path(const std::vector<Frame>& frames, const Stretch& s, const std::vector<double>& g) {
    const std::size_t n = g.size(), len = s.last - s.first;
    std::vector<int16_t> from(n * len, 0);
    std::vector<float> total(n, 0.0f), next(n), score(n);
    for (std::size_t t = 0; t < len; ++t) {
        float top = 0.0f;
        for (std::size_t k = 0; k < n; ++k) {
            score[k] = float(roots::fit_root(frames[s.first + t], g[k]).score);
            top = std::max(top, score[k]);
        }
        const auto best = std::size_t(std::max_element(total.begin(), total.end()) - total.begin());
        for (std::size_t k = 0; k < n; ++k) {
            float v = total[best] - kNewRoot;
            std::size_t prev = best;
            for (int d = -kSlideSteps; d <= kSlideSteps; ++d) {
                const std::ptrdiff_t j = std::ptrdiff_t(k) + d;
                if (j < 0 || j >= std::ptrdiff_t(n)) continue;
                const float stay = total[std::size_t(j)] - kSlide * float(std::abs(d));
                if (stay > v || (stay == v && d == 0)) {
                    v = stay;
                    prev = std::size_t(j);
                }
            }
            next[k] = v + (top > 0.0f ? score[k] / top : 0.0f);
            from[t * n + k] = int16_t(prev);
        }
        total.swap(next);
    }
    std::vector<int> path(len);
    auto k = int(std::max_element(total.begin(), total.end()) - total.begin());
    for (std::size_t t = len; t-- > 0;) {
        path[t] = k;
        k = from[t * n + std::size_t(k)];
    }
    return path;
}

struct Piece {
    std::size_t first = 0, last = 0;
    double cents = 0.0, explained = 0.0;
};

double median(std::vector<double> v) {
    const auto mid = std::ptrdiff_t(v.size() / 2);
    std::nth_element(v.begin(), v.begin() + mid, v.end());
    return v[std::size_t(mid)];
}

Piece make_piece(const std::vector<Frame>& frames, const std::vector<double>& g, const Stretch& s,
                 const std::vector<int>& path, std::size_t first, std::size_t last) {
    Piece p;
    p.first = first;
    p.last = last;
    std::vector<double> cents;
    for (std::size_t i = first; i < last; ++i) {
        const Fit f = roots::fit_root(frames[i], g[std::size_t(path[i - s.first])]);
        cents.push_back(f.cents);
        p.explained += f.explained / double(last - first);
    }
    p.cents = median(std::move(cents));
    return p;
}

// The path cut where its root changes. A piece too short to be a note goes to
// the one before it, or to the one after at the start of the stretch.
void cut_path(const std::vector<Frame>& frames, const std::vector<double>& g, const Stretch& s,
              const std::vector<int>& path, std::size_t shortest, std::vector<Piece>& out) {
    std::vector<std::size_t> cuts{s.first};
    double here = g[std::size_t(path[0])];
    for (std::size_t t = 1; t < path.size(); ++t) {
        const double c = g[std::size_t(path[t])];
        const std::size_t at = s.first + t;
        if (std::fabs(c - here) < kOneNoteCents) continue;
        here = c;
        if (at - cuts.back() >= shortest) cuts.push_back(at);
        else if (cuts.size() > 1) cuts.back() = at;
    }
    if (cuts.size() > 1 && s.last - cuts.back() < shortest) cuts.pop_back();
    for (std::size_t i = 0; i < cuts.size(); ++i)
        out.push_back(make_piece(frames, g, s, path, cuts[i], i + 1 < cuts.size() ? cuts[i + 1] : s.last));
}

int64_t snapped(int64_t at, const std::vector<uint64_t>& onsets, int64_t reach) {
    const auto it = std::lower_bound(onsets.begin(), onsets.end(), uint64_t(std::max<int64_t>(0, at - reach)));
    int64_t best = at, distance = reach + 1;
    for (auto o = it; o != onsets.end() && int64_t(*o) <= at + reach; ++o) {
        const int64_t d = std::llabs(int64_t(*o) - at);
        if (d < distance) {
            distance = d;
            best = int64_t(*o);
        }
    }
    return best;
}

// One line: no overlaps, repeats joined, short holes given to the note before.
std::vector<RootNote> tidy(const std::vector<RootNote>& in, const RootLineConfig& c, double rate) {
    const auto join = int64_t(c.join_ms * 1e-3 * rate), bridge = int64_t(c.bridge_ms * 1e-3 * rate);
    std::vector<RootNote> out;
    for (const RootNote& n : in) {
        if (n.end <= n.start) continue;
        if (!out.empty()) {
            RootNote& p = out.back();
            const int64_t hole = n.start - p.end;
            const bool same = std::fabs(1200.0 * std::log2(n.hz / p.hz)) < kOneNoteCents;
            if (same && hole < join) {
                const double a = double(p.end - p.start), b = double(n.end - n.start);
                p.hz = std::exp2((a * std::log2(p.hz) + b * std::log2(n.hz)) / (a + b));
                p.confidence = (a * p.confidence + b * n.confidence) / (a + b);
                p.end = n.end;
                continue;
            }
            if (hole < bridge) p.end = n.start;
        }
        out.push_back(n);
    }
    return out;
}

}  // namespace

bool find_root_line(const std::vector<float>& mono, uint32_t rate, const RootLineConfig& config,
                    std::vector<RootNote>& out, std::string& why, const RootLineControl& control) {
    out.clear();
    why.clear();
    if (rate < 8000) {
        why = "The audio's sample rate is too low to find notes in.";
        return false;
    }
    if (mono.empty()) return true;
    std::vector<Frame> frames;
    if (!roots::listen(mono, rate, frames, control.cancel, control.percent)) return false;

    const std::vector<double> g = grid(config);
    const auto shortest = std::size_t(std::lround(config.shortest_ms * 1e-3 / kHopSeconds));
    const auto length = int64_t(mono.size());
    const std::vector<uint64_t> onsets = find_onsets(mono, rate);
    std::vector<RootNote> found;
    for (const Stretch& s : sounding(frames, config)) {
        if (control.cancel && control.cancel->load()) return false;
        if (s.last - s.first < shortest) continue;
        std::vector<Piece> pieces;
        const std::size_t before = found.size();
        cut_path(frames, g, s, best_path(frames, s, g), shortest, pieces);
        for (const Piece& p : pieces) {
            if (p.explained < kLeastExplained) continue;
            RootNote n;
            n.start = snapped(int64_t(double(p.first) * kHopSeconds * rate), onsets, int64_t(kSnapSeconds * rate));
            n.end = std::min(length, int64_t(double(p.last) * kHopSeconds * rate));
            if (!found.empty() && found.back().end > n.start) {
                // The note before ends where this one was picked.
                found.back().end = std::max(found.back().start, n.start);
            } else if (found.size() > before) {
                found.back().end = n.start;
            }
            n.hz = cents_to_hz(p.cents, 440.0);
            n.confidence = std::clamp((p.explained - kLeastExplained) / 0.4, 0.0, 1.0);
            found.push_back(n);
        }
    }
    out = tidy(found, config, double(rate));
    if (control.percent) control.percent->store(100);
    return true;
}

}  // namespace sonora::pitch
