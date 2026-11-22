// SPDX-License-Identifier: GPL-3.0-or-later
//
// Blind decay-time estimate from free decays in running audio. The line fit
// between -5 and -25 dB below a decay's start and its extrapolation to -60 dB
// is the T20 convention of ISO 3382-1 (the same fit `reverb_measure.cpp` uses
// on an impulse response); finding the decays in a mix instead of an impulse
// follows the maximum-likelihood / free-decay family of blind RT estimators
// (R. Ratnam et al., "Blind estimation of reverberation time", JASA 114(5),
// 2003; H. W. Loellmann et al., ICASSP 2010), reduced to a per-band envelope
// walk because the stems are separated and the result is only a warm start
// for the search.
#include <algorithm>
#include <cmath>
#include <string>

#include "refx_descriptors.h"
#include "refx_signal.h"

namespace sonora::analyze {

namespace {

constexpr double kHopS = 0.005;
constexpr std::size_t kSmooth = 4;       // frames averaged in energy: 20 ms
constexpr double kFitTopDb = 5.0;        // the fit runs from -5 ...
constexpr double kFitBottomDb = 25.0;    // ... to -25 dB below the decay's start
constexpr double kOnsetTolDb = 4.0;      // a rise above the running minimum ends the decay
constexpr double kStartWithinDb = 20.0;  // decays starting >20 dB under the loudest are noise
constexpr double kMinRt = 0.1, kMaxRt = 8.0;
constexpr std::size_t kMinDecays = 3;
constexpr double kExcerptS = 20.0;
constexpr std::size_t kWindow = 10;  // frames either side of a decay's start

struct BandSpec {
    const char* id;
    double hz;
};
constexpr BandSpec kOctaves[] = {{"decay_s_250", 250.0},
                               {"decay_s_500", 500.0},
                               {"decay_s_1k", 1000.0},
                               {"decay_s_2k", 2000.0},
                               {"decay_s_4k", 4000.0}};

// Energy-domain moving average of the frame powers, back in dB: 5 ms frames
// of a narrow band fluctuate by several dB, 20 ms ones by about 1.5.
std::vector<double> smooth_db(const std::vector<double>& db) {
    std::vector<double> out(db.size());
    for (std::size_t i = 0; i < db.size(); ++i) {
        const std::size_t lo = i >= kSmooth / 2 ? i - kSmooth / 2 : 0;
        const std::size_t hi = std::min(db.size(), lo + kSmooth);
        double e = 0.0;
        for (std::size_t j = lo; j < hi; ++j) e += std::pow(10.0, db[j] / 10.0);
        out[i] = 10.0 * std::log10(std::max(e / double(hi - lo), 1e-12));
    }
    return out;
}

// Least-squares slope (dB per frame) of env[a..b].
double slope(const std::vector<double>& env, std::size_t a, std::size_t b) {
    const double n = double(b - a + 1);
    double sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0;
    for (std::size_t i = a; i <= b; ++i) {
        const double x = double(i - a);
        sx += x;
        sy += env[i];
        sxx += x * x;
        sxy += x * env[i];
    }
    const double den = n * sxx - sx * sx;
    return den > 0.0 ? (n * sxy - sx * sy) / den : 0.0;
}

std::vector<double> decays(const std::vector<double>& env) {
    std::vector<double> rts;
    if (env.size() < 8) return rts;
    const double loudest = refx::percentile(env, 0.98);
    std::size_t i = 2;
    while (i + 2 < env.size()) {
        // The start of a decay is the top of a window of +-50 ms that then
        // falls: the smoothed end of a note is no sharp edge, least of all
        // under a long tail, so a fixed "falls 2 dB in 15 ms" test misses it.
        const std::size_t lo = i >= kWindow ? i - kWindow : 0, hi = std::min(env.size() - 1, i + kWindow);
        double top_here = env[lo];
        for (std::size_t k = lo; k <= hi; ++k) top_here = std::max(top_here, env[k]);
        const bool falling = env[i] >= top_here && i + kWindow < env.size() && env[i + kWindow] <= env[i] - 1.0 &&
                             env[i] > loudest - kStartWithinDb;
        if (!falling) {
            ++i;
            continue;
        }
        const double start = env[i];
        double run_min = start;
        std::size_t j = i + 1, top = 0, bottom = 0;
        for (; j < env.size() && env[j] <= run_min + kOnsetTolDb; ++j) {
            run_min = std::min(run_min, env[j]);
            if (!top && run_min <= start - kFitTopDb) top = j;
            if (!bottom && run_min <= start - kFitBottomDb) {
                bottom = j;
                break;
            }
        }
        if (top && bottom && bottom > top + 2) {
            const double s = slope(env, top, bottom);  // dB per frame, negative on a decay
            if (s < 0.0) {
                const double rt = 60.0 * kHopS / -s;
                if (rt >= kMinRt && rt <= kMaxRt) rts.push_back(rt);
            }
        }
        i = std::max(j, i + 1);
    }
    return rts;
}

double median(std::vector<double> v) { return refx::percentile(std::move(v), 0.5); }

}  // namespace

bool RefxReverbDescriptor::describe(const RefxStemAudio& stem, double, RefxEffect& out, std::string& error) {
    out = RefxEffect{};
    out.kind = RefxKind::Reverb;
    out.method = RefxMethod::Dsp;
    out.grade = RefxGrade::NotReached;
    if (stem.audio.left.size() != stem.audio.right.size()) {
        error = "reverb: channels differ in length";
        return false;
    }
    if (refx::leak_blocks_time_based(stem)) {
        out.reason = "the stem leaks the other stems too much (" + std::to_string(int(std::lround(stem.leak_db))) +
                     " dB): their tails would be read as this stem's";
        return true;
    }
    const double rate = stem.audio.sample_rate;
    const RefxStereo ex = refx::loudest_excerpt(stem.audio, kExcerptS);
    std::vector<double> mid, side;
    refx::mid_side(ex, mid, side);
    const std::size_t hop = std::max<std::size_t>(1, static_cast<std::size_t>(kHopS * rate));
    std::size_t gaps_1k = 0;
    for (const auto& b : kOctaves) {
        const auto env = smooth_db(refx::frame_db(refx::band(mid, rate, b.hz / 1.41421356, b.hz * 1.41421356), hop));
        const auto rts = decays(env);
        if (rts.size() < kMinDecays) continue;
        out.params.push_back({b.id, median(rts)});
        if (b.hz == 1000.0) gaps_1k = rts.size();
    }
    bool has_1k = false;
    for (const auto& p : out.params) has_1k = has_1k || p.id == "decay_s_1k";
    if (!has_1k) {
        out.params.clear();
        out.reason = "no clean decays (fewer than 3 notes or hits ending before the next) to read a tail from";
        return true;
    }
    out.params.push_back({"decays_1k", double(gaps_1k)});
    out.grade = RefxGrade::Approximate;
    out.reason = "blind estimate from " + std::to_string(gaps_1k) +
                 " free decays at 1 kHz (T20 fit); other instruments' tails can lengthen it";
    return true;
}

}  // namespace sonora::analyze
