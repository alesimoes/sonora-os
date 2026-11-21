// SPDX-License-Identifier: GPL-3.0-or-later
#include "master_excerpt.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "sonora/dsp/loudness.h"

namespace sonora::analyze::master {
namespace {

constexpr double kShortTermS = 3.0;

StereoBuffer slice(const StereoBuffer& s, std::size_t first, std::size_t count) {
    StereoBuffer o;
    o.sample_rate = s.sample_rate;
    o.left.assign(s.left.begin() + static_cast<std::ptrdiff_t>(first),
                  s.left.begin() + static_cast<std::ptrdiff_t>(first + count));
    o.right.assign(s.right.begin() + static_cast<std::ptrdiff_t>(first),
                   s.right.begin() + static_cast<std::ptrdiff_t>(first + count));
    return o;
}

// st[e] = short-term loudness of the 3 s ending at second e (e >= 3).
bool short_term_series(const StereoBuffer& song, std::vector<double>& st, std::string& error) {
    dsp::LoudnessMeter meter;
    if (!meter.prepare(song.sample_rate, 2, nullptr, false)) {
        error = "unsupported sample rate for the loudness meter";
        return false;
    }
    const std::size_t per_second = static_cast<std::size_t>(song.sample_rate);
    const std::size_t seconds = song.left.size() / per_second;
    st.assign(seconds + 1, -200.0);
    std::size_t pos = 0;
    for (std::size_t e = 1; e <= seconds; ++e) {
        const float* p[2] = {song.left.data() + pos, song.right.data() + pos};
        meter.process(p, static_cast<std::uint32_t>(per_second));
        pos += per_second;
        st[e] = meter.short_term_lufs();
    }
    return true;
}

double energy(double lufs) { return std::pow(10.0, lufs / 10.0); }

// Mean energy of the short-term windows that lie wholly in [a, a + len).
// `lowest` is the quietest of them.
double window_energy(const std::vector<double>& st, std::size_t a, std::size_t len, double& lowest) {
    double sum = 0.0;
    int n = 0;
    lowest = 1e9;
    for (std::size_t e = a + static_cast<std::size_t>(kShortTermS); e <= a + len && e < st.size(); ++e) {
        sum += energy(st[e]);
        lowest = std::min(lowest, st[e]);
        ++n;
    }
    return n ? sum / n : 0.0;
}

}  // namespace

bool pick_excerpt(const StereoBuffer& song, double loud_s, double quiet_s, Excerpt& out, std::string& error) {
    out = Excerpt{};
    if (song.left.empty() || song.left.size() != song.right.size() || !(song.sample_rate >= 8000.0)) {
        error = "excerpt: empty audio or unequal channels";
        return false;
    }
    const std::size_t rate = static_cast<std::size_t>(song.sample_rate);
    const std::size_t total_s = song.left.size() / rate;
    const std::size_t loud_len = static_cast<std::size_t>(std::ceil(loud_s));
    const std::size_t quiet_len = static_cast<std::size_t>(std::ceil(quiet_s));
    if (total_s <= loud_len) {
        out.loud = song;  // the song is its own excerpt
        return true;
    }
    std::vector<double> st;
    if (!short_term_series(song, st, error)) return false;

    std::size_t best_a = 0;
    double best_e = -1.0, lowest = 0.0;
    for (std::size_t a = 0; a + loud_len <= total_s; ++a) {
        const double e = window_energy(st, a, loud_len, lowest);
        if (e > best_e) {
            best_e = e;
            best_a = a;
        }
    }
    out.loud_start = best_a * rate;
    out.loud = slice(song, out.loud_start, loud_len * rate);

    std::size_t quiet_a = 0;
    double quiet_e = 1e300;
    bool found = false;
    for (std::size_t a = 0; a + quiet_len <= total_s; ++a) {
        if (a < best_a + loud_len && a + quiet_len > best_a) continue;  // overlaps the loud part
        const double e = window_energy(st, a, quiet_len, lowest);
        if (e <= 0.0 || lowest <= kQuietFloorLufs) continue;
        if (e < quiet_e) {
            quiet_e = e;
            quiet_a = a;
            found = true;
        }
    }
    if (found) {
        out.has_quiet = true;
        out.quiet_start = quiet_a * rate;
        out.quiet = slice(song, out.quiet_start, quiet_len * rate);
    }
    return true;
}

}  // namespace sonora::analyze::master
