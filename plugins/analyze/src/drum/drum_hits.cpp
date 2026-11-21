// SPDX-License-Identifier: GPL-3.0-or-later
#include "drum_hits.h"

#include <algorithm>
#include <cmath>

#include "drum_dsp.h"

namespace sonora::analyze::drum {
namespace {

constexpr std::size_t kFrame = 96;  // 2 ms
constexpr std::size_t kHop = 48;    // 1 ms
constexpr double kRiseDb = 9.0;
constexpr std::size_t kRefractory = 1920;  // 40 ms

double rms(const std::vector<float>& x, std::size_t a, std::size_t b) {
    b = std::min(b, x.size());
    if (a >= b) return 0.0;
    double s = 0.0;
    for (std::size_t i = a; i < b; ++i) s += double(x[i]) * double(x[i]);
    return std::sqrt(s / double(b - a));
}

// The sample where the hit leaves the noise: the first one reaching a fifth
// of the peak of the next 15 ms. The 1 ms envelope frame only says roughly
// where; averaging hits needs them lined up to a sample or two.
std::size_t refine_onset(const std::vector<float>& x, std::size_t approx) {
    const std::size_t a = approx > 288 ? approx - 288 : 0, b = std::min(x.size(), approx + 720);
    double pk = 0.0;
    for (std::size_t i = a; i < b; ++i) pk = std::max(pk, double(std::fabs(x[i])));
    for (std::size_t i = a; i < b; ++i)
        if (std::fabs(x[i]) >= 0.2 * pk) return i;
    return approx;
}

OnsetKind classify(const std::vector<float>& x, std::size_t o) {
    constexpr std::size_t kLen = 2048, kFft = 4096;
    const auto p = hit_power_spectrum(x, o, kLen, 10.0, kFft, kRate);
    const double lo = db10(band_power(p, kFft, kRate, 30.0, 150.0));
    const double mid = db10(band_power(p, kFft, kRate, 150.0, 1000.0));
    const double hi = db10(band_power(p, kFft, kRate, 2000.0, 10000.0));
    const double early = rms(x, o, o + 2400), late = rms(x, o + 7200, o + 9600);
    const double late_db = 20.0 * std::log10(std::max(late, 1e-9) / std::max(early, 1e-9));
    if (hi > mid + 10.0 && hi > lo + 10.0) return late_db > -12.0 ? OnsetKind::Crash : OnsetKind::Hat;
    if (lo > mid + 4.0 && lo > hi + 4.0) return late_db > -4.0 ? OnsetKind::Bass : OnsetKind::Kick;
    if (mid + 0.0 > lo || hi > lo) return OnsetKind::Snare;
    return OnsetKind::Other;
}

float peak_db_of(const std::vector<float>& x, std::size_t o) {
    double pk = 0.0;
    for (std::size_t i = o; i < std::min(x.size(), o + 1440); ++i) pk = std::max(pk, double(std::fabs(x[i])));
    return static_cast<float>(20.0 * std::log10(std::max(pk, 1e-9)));
}

bool is_class(OnsetKind k, InstrumentClass c) {
    return k == (c == InstrumentClass::Snare ? OnsetKind::Snare : OnsetKind::Kick);
}

struct Candidate {
    std::size_t index;  // into the onsets
    std::string reason;
    double gap = 0.0;   // samples to the next onset that is not a hat, capped at the window
};

}  // namespace

std::vector<Onset> detect_onsets(const std::vector<float>& x) {
    std::vector<Onset> out;
    if (x.size() < 4 * kFrame) return out;
    const auto band = bandpass_zero_phase(x, 30.0, 16000.0, kRate);
    std::vector<double> env;
    for (std::size_t i = 0; i + kFrame <= band.size(); i += kHop) {
        const double r = rms(band, i, i + kFrame);
        env.push_back(db10(r * r));
    }
    const double top = *std::max_element(env.begin(), env.end());
    const double floor_db = top - 50.0;
    std::size_t last = 0;
    bool have_last = false;
    for (std::size_t j = 4; j + 1 < env.size(); ++j) {
        if (env[j] < floor_db || env[j] - env[j - 4] < kRiseDb || env[j] < env[j - 1]) continue;
        if (have_last && j * kHop < last + kRefractory) continue;
        const std::size_t o = refine_onset(band, j * kHop);
        if (have_last && o < last + kRefractory) continue;
        Onset on;
        on.sample = o;
        on.peak_db = peak_db_of(x, o);
        out.push_back(on);
        last = o;
        have_last = true;
    }
    for (Onset& o : out) o.kind = classify(x, o.sample);
    return out;
}

bool looks_like_mix(const std::vector<float>& x, InstrumentClass cls) {
    const auto onsets = detect_onsets(x);
    if (onsets.empty()) return false;
    std::size_t foreign = 0;
    for (const Onset& o : onsets) foreign += is_class(o.kind, cls) ? 0 : 1;
    return foreign * 10 >= onsets.size() * 3;
}

bool ClassHitExtractor::extract(const float* mono, std::size_t frames, double region_start_s, InstrumentClass cls,
                                HitMap& out, std::string& error) {
    if (!mono || frames == 0 || cls == InstrumentClass::Guitar) {
        error = "hits: no drum region to analyse";
        return false;
    }
    const std::vector<float> x(mono, mono + frames);
    const auto onsets = detect_onsets(x);
    const std::size_t window = static_cast<std::size_t>(hit_window_ms(cls) * 1e-3 * kRate);

    std::size_t own = 0, other = 0;
    for (const Onset& o : onsets) {
        if (is_class(o.kind, cls)) ++own;
        else if (o.kind == OnsetKind::Kick || o.kind == OnsetKind::Snare) ++other;
    }
    if (!mix_ && other > own) {
        error = std::string("hits: class mismatch: most hits sound like a ") +
                (cls == InstrumentClass::Kick ? "snare" : "kick") + ", not a " + instrument_class_name(cls);
        return false;
    }

    std::vector<Candidate> cands;
    for (std::size_t i = 0; i < onsets.size(); ++i) {
        const OnsetKind k = onsets[i].kind;
        const bool mine = is_class(k, cls);
        const bool accepted = mine || (!mix_ && (k == OnsetKind::Other || k == OnsetKind::Bass));
        if (!accepted && (mix_ || (k != OnsetKind::Kick && k != OnsetKind::Snare))) continue;
        Candidate c{i, "", 0.0};
        const std::size_t o = onsets[i].sample;
        if (!accepted) {
            c.reason = std::string("looks like a ") + (cls == InstrumentClass::Kick ? "snare" : "kick");
        } else if (o + window / 2 > x.size()) {
            c.reason = "cut by the end of the region";
        } else {
            c.gap = double(window);
            for (std::size_t j = 0; j < onsets.size(); ++j) {
                if (j == i || onsets[j].kind == OnsetKind::Hat) continue;
                const std::size_t p = onsets[j].sample;
                if (p > o && p < o + window) {
                    c.reason = onsets[j].kind == OnsetKind::Crash ? "cymbal crash in the window"
                                                                   : "another onset in the window";
                    break;
                }
                if (p < o && o - p < 2880) c.reason = "another onset in the window";
                if (p < o && o - p < 24000 && onsets[j].kind == OnsetKind::Crash) c.reason = "cymbal crash in the window";
            }
            if (c.reason.empty())
                for (std::size_t j = i + 1; j < onsets.size(); ++j)
                    if (onsets[j].kind != OnsetKind::Hat) {
                        c.gap = std::min(double(window), double(onsets[j].sample - o));
                        break;
                    }
        }
        cands.push_back(std::move(c));
    }

    std::vector<std::size_t> clean;
    for (std::size_t c = 0; c < cands.size(); ++c)
        if (cands[c].reason.empty()) clean.push_back(c);
    std::stable_sort(clean.begin(), clean.end(), [&](std::size_t a, std::size_t b) {
        if (cands[a].gap != cands[b].gap) return cands[a].gap > cands[b].gap;
        return onsets[cands[a].index].peak_db > onsets[cands[b].index].peak_db;
    });
    const std::size_t keep = static_cast<std::size_t>(std::max(wanted_, 1));
    for (std::size_t r = keep; r < clean.size(); ++r)
        cands[clean[r]].reason = "not among the " + std::to_string(keep) + " cleanest";

    out = HitMap{};
    out.cls = cls;
    out.window_ms = hit_window_ms(cls);
    for (const Candidate& c : cands) {
        Hit h;
        h.onset_s = static_cast<float>(region_start_s + double(onsets[c.index].sample) / kRate);
        h.peak_db = onsets[c.index].peak_db;
        h.used = c.reason.empty();
        h.reason = c.reason;
        out.hits.push_back(std::move(h));
    }
    return true;
}

std::vector<std::size_t> used_onset_samples(const HitMap& m, double region_start_s) {
    std::vector<std::size_t> out;
    for (const Hit& h : m.hits)
        if (h.used) out.push_back(static_cast<std::size_t>(std::llround((double(h.onset_s) - region_start_s) * kRate)));
    return out;
}

}  // namespace sonora::analyze::drum
