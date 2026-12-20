// SPDX-License-Identifier: GPL-3.0-or-later
#include "measure_stats.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include "sonora/dsp/loudness.h"

namespace sonora::analyze::measure::detail {

namespace {

constexpr double kBlockSeconds = 0.4;
constexpr double kPowerFloor = 1e-30;
constexpr double kSideMidLimitDb = 100.0;
constexpr std::size_t kMeterChunk = 4800;

double to_db(double ratio) { return 20.0 * std::log10(std::max(ratio, 1e-12)); }

struct Sums {
    double ll = 0, rr = 0, lr = 0, ss = 0, mm = 0, peak = 0;
    double count = 0;
};

void add_samples(const Segment& s, Sums& t) {
    for (std::size_t i = 0; i < s.l.size(); ++i) {
        const double l = s.l[i], r = s.r[i];
        t.ll += l * l;
        t.rr += r * r;
        t.lr += l * r;
        const double side = 0.5 * (l - r), mid = 0.5 * (l + r);
        t.ss += side * side;
        t.mm += mid * mid;
        t.peak = std::max({t.peak, std::fabs(l), std::fabs(r)});
    }
    t.count += static_cast<double>(s.l.size());
}

struct Block {
    double rms = 0.0;
    double crest_db = 0.0;
};

Block block_of(const Segment& s, std::size_t first, std::size_t n) {
    double e = 0.0, peak = 0.0;
    for (std::size_t i = first; i < first + n; ++i) {
        e += 0.5 * (static_cast<double>(s.l[i]) * s.l[i] + static_cast<double>(s.r[i]) * s.r[i]);
        peak = std::max({peak, std::fabs(static_cast<double>(s.l[i])),
                         std::fabs(static_cast<double>(s.r[i]))});
    }
    Block b;
    b.rms = std::sqrt(e / static_cast<double>(n));
    b.crest_db = b.rms > 0.0 ? to_db(peak / b.rms) : 0.0;
    return b;
}

double crest400(const PreparedSignal& signal) {
    const std::size_t len = static_cast<std::size_t>(kBlockSeconds * signal.sample_rate);
    std::vector<Block> blocks;
    for (const Segment& s : signal.segments)
        for (std::size_t at = 0; at + len <= s.l.size(); at += len) blocks.push_back(block_of(s, at, len));
    // Shorter than one block everywhere: the whole of each section is the block.
    if (blocks.empty())
        for (const Segment& s : signal.segments) blocks.push_back(block_of(s, 0, s.l.size()));
    blocks.erase(std::remove_if(blocks.begin(), blocks.end(), [](const Block& b) { return b.rms <= 0.0; }),
                 blocks.end());
    if (blocks.empty()) return 0.0;
    std::sort(blocks.begin(), blocks.end(), [](const Block& a, const Block& b) { return a.rms > b.rms; });
    const std::size_t keep = (blocks.size() + 1) / 2;
    std::vector<double> crest;
    for (std::size_t i = 0; i < keep; ++i) crest.push_back(blocks[i].crest_db);
    std::sort(crest.begin(), crest.end());
    return keep % 2 ? crest[keep / 2] : 0.5 * (crest[keep / 2 - 1] + crest[keep / 2]);
}

bool run_meter(const PreparedSignal& signal, SignalStats& out, std::string& error) {
    dsp::LoudnessMeter meter;
    if (!meter.prepare(signal.sample_rate, static_cast<std::uint32_t>(signal.channels))) {
        error = "loudness: unsupported sample rate";
        return false;
    }
    for (const Segment& s : signal.segments) {
        for (std::size_t at = 0; at < s.l.size(); at += kMeterChunk) {
            const std::size_t n = std::min(kMeterChunk, s.l.size() - at);
            const float* ch[2] = {s.l.data() + at, s.r.data() + at};   // a mono meter reads ch[0] only
            meter.process(ch, static_cast<std::uint32_t>(n));
        }
    }
    out.lufs = std::max(meter.integrated_lufs(), -200.0);
    out.lra_lu = std::clamp(meter.loudness_range_lu(), 0.0, 100.0);
    const double tp = meter.true_peak_dbtp();
    out.true_peak_dbtp = std::isfinite(tp) ? std::clamp(tp, -200.0, 30.0) : -200.0;
    return true;
}

}  // namespace

double side_mid_db(double side_power, double mid_power) {
    const double v = 10.0 * std::log10((side_power + kPowerFloor) / (mid_power + kPowerFloor));
    return std::clamp(v, -kSideMidLimitDb, kSideMidLimitDb);
}

double correlation_of(double ll, double rr, double lr) {
    if (ll <= 0.0 && rr <= 0.0) return 1.0;
    if (ll <= 0.0 || rr <= 0.0) return 0.0;
    return std::clamp(lr / std::sqrt(ll * rr), -1.0, 1.0);
}

bool compute_stats(const PreparedSignal& signal, SignalStats& out, std::string& error) {
    SignalStats st;
    if (!run_meter(signal, st, error)) return false;
    Sums t;
    for (const Segment& s : signal.segments) add_samples(s, t);
    const double rms = std::sqrt(0.5 * (t.ll + t.rr) / t.count);
    st.crest_db = rms > 0.0 ? std::clamp(to_db(t.peak / rms), 0.0, 100.0) : 0.0;
    st.crest400_db = std::clamp(crest400(signal), 0.0, 100.0);
    st.correlation = correlation_of(t.ll, t.rr, t.lr);
    st.side_mid_db = side_mid_db(t.ss, t.mm);
    out = st;
    return true;
}

}  // namespace sonora::analyze::measure::detail
