// SPDX-License-Identifier: GPL-3.0-or-later
#include "detect.h"

#include <algorithm>
#include <cmath>

#include "drum_dsp.h"
#include "drum_hits.h"

namespace sonora::analyze::drumkit_extract {
namespace {

using drum::Onset;
using drum::OnsetKind;
using drumkit::Drum;
using drumkit::SourceKind;

// The detector's thresholds are quantiles of the piece it is given: 30 s keeps
// a quiet verse from being judged against a loud chorus.
constexpr std::size_t kChunk = 30 * 48000;
constexpr std::size_t kMargin = 48000;
constexpr std::size_t kSameHit = 1920;    // 40 ms
constexpr std::size_t kDoubleKick = 3600;  // 75 ms, the detector's own rule
constexpr float kBleedBelowDb = 24.0f;
constexpr float kWrongClassBelow = 0.4f;
constexpr std::size_t kMinForTemplate = 4;

std::vector<Onset> onsets_in_chunks(const std::vector<float>& x, const std::atomic<bool>* cancel) {
    std::vector<Onset> out;
    for (std::size_t core = 0; core < x.size(); core += kChunk) {
        if (cancel && cancel->load()) return {};
        const std::size_t lo = core > kMargin ? core - kMargin : 0;
        const std::size_t hi = std::min(x.size(), core + kChunk + kMargin);
        const std::vector<float> piece(x.begin() + static_cast<std::ptrdiff_t>(lo),
                                       x.begin() + static_cast<std::ptrdiff_t>(hi));
        for (Onset o : drum::detect_onsets(piece)) {
            o.sample += lo;
            if (o.sample < core || o.sample >= core + kChunk) continue;
            if (!out.empty() && o.sample < out.back().sample + kSameHit) continue;
            out.push_back(o);
        }
    }
    return out;
}

float peak_between(const std::vector<float>& x, std::size_t a, std::size_t b) {
    float p = 0.0f;
    for (std::size_t i = a; i < std::min(b, x.size()); ++i) p = std::max(p, std::fabs(x[i]));
    return p;
}

// A second stroke has a new click: 6 dB over what the first one left in the
// 10 ms before. A tail seen twice does not.
void keep_double_kicks(const std::vector<float>& x, std::vector<Onset>& onsets) {
    const std::vector<float> hp = drum::causal_highpass(x, 250.0, drum::kRate);
    for (std::size_t i = 1; i < onsets.size(); ++i) {
        const std::size_t o = onsets[i].sample;
        if (onsets[i - 1].kind != OnsetKind::Kick || o >= onsets[i - 1].sample + kDoubleKick) continue;
        if (onsets[i].kind == OnsetKind::Hat || onsets[i].kind == OnsetKind::Crash) continue;
        const float after = peak_between(hp, o, o + 480);
        const float before = peak_between(hp, o > 576 ? o - 576 : 0, o > 96 ? o - 96 : 0);
        if (after >= 2.0f * before) {
            onsets[i].kind = OnsetKind::Kick;
        } else {
            onsets.erase(onsets.begin() + static_cast<std::ptrdiff_t>(i));
            --i;
        }
    }
}

bool is_cymbal(OnsetKind k) { return k == OnsetKind::Hat || k == OnsetKind::Crash; }

bool drum_of(OnsetKind k, SourceKind source, Drum& drum) {
    if (source == SourceKind::Kick || source == SourceKind::Snare) {
        drum = source == SourceKind::Kick ? Drum::Kick : Drum::Snare;
        return !is_cymbal(k);
    }
    drum = k == OnsetKind::Kick ? Drum::Kick : Drum::Snare;
    return k == OnsetKind::Kick || k == OnsetKind::Snare;
}

// What ends a hit's clean stretch. Hats do not: one sits on every eighth, and
// the score reads their energy instead.
bool is_boundary(OnsetKind k, SourceKind source) {
    if (source == SourceKind::Kick || source == SourceKind::Snare) return k != OnsetKind::Hat;
    return k == OnsetKind::Kick || k == OnsetKind::Snare || k == OnsetKind::Crash;
}

// Six 10 ms frames of ten log bands, in dB with a 40 dB floor. Band energy
// over time, not the waveform: a snare's wires are noise and never correlate.
std::vector<float> pattern(const std::vector<float>& x, std::size_t onset) {
    constexpr std::size_t kFrame = 480, kFrames = 6, kBands = 10, kFft = 1024;
    std::vector<float> p;
    p.reserve(kFrames * kBands);
    for (std::size_t t = 0; t < kFrames; ++t) {
        const auto power = drum::hit_power_spectrum(x, onset + t * kFrame, kFrame, 8.0, kFft, drum::kRate, 1.0);
        for (std::size_t b = 0; b < kBands; ++b) {
            const double lo = 40.0 * std::pow(400.0, double(b) / kBands), hi = 40.0 * std::pow(400.0, double(b + 1) / kBands);
            p.push_back(static_cast<float>(drum::db10(drum::band_power(power, kFft, drum::kRate, lo, hi) + 1e-20)));
        }
    }
    const float floor_db = *std::max_element(p.begin(), p.end()) - 40.0f;
    for (float& v : p) v = std::max(v, floor_db);
    return p;
}

float correlation(const std::vector<float>& a, const std::vector<float>& b) {
    double ma = 0.0, mb = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i) ma += a[i], mb += b[i];
    ma /= double(a.size());
    mb /= double(b.size());
    double ab = 0.0, aa = 0.0, bb = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        ab += (a[i] - ma) * (b[i] - mb);
        aa += (a[i] - ma) * (a[i] - ma);
        bb += (b[i] - mb) * (b[i] - mb);
    }
    return aa > 0.0 && bb > 0.0 ? static_cast<float>(std::max(0.0, ab / std::sqrt(aa * bb))) : 0.0f;
}

// Bleed (far under the class's strong hits) goes; then each hit is scored
// against the element-wise median of its class.
void judge_class(const std::vector<float>& x, std::vector<Found>& hits, bool may_drop) {
    if (hits.size() < kMinForTemplate) return;
    std::vector<float> peaks;
    for (const Found& h : hits) peaks.push_back(h.peak_db);
    std::sort(peaks.begin(), peaks.end());
    const float strong = peaks[(peaks.size() - 1) * 9 / 10];
    hits.erase(std::remove_if(hits.begin(), hits.end(),
                              [&](const Found& h) { return h.peak_db < strong - kBleedBelowDb; }),
               hits.end());
    if (hits.size() < kMinForTemplate) return;
    std::vector<std::vector<float>> patterns;
    for (const Found& h : hits) patterns.push_back(pattern(x, h.onset));
    std::vector<float> median(patterns[0].size()), column(patterns.size());
    for (std::size_t k = 0; k < median.size(); ++k) {
        for (std::size_t i = 0; i < patterns.size(); ++i) column[i] = patterns[i][k];
        std::nth_element(column.begin(), column.begin() + static_cast<std::ptrdiff_t>(column.size() / 2), column.end());
        median[k] = column[column.size() / 2];
    }
    for (std::size_t i = 0; i < hits.size(); ++i) hits[i].likeness = correlation(patterns[i], median);
    if (may_drop)
        hits.erase(std::remove_if(hits.begin(), hits.end(),
                                  [](const Found& h) { return h.likeness < kWrongClassBelow; }),
                   hits.end());
}

}  // namespace

std::vector<Found> detect_hits(const std::vector<float>& x, SourceKind kind, const std::atomic<bool>* cancel) {
    std::vector<Onset> onsets = onsets_in_chunks(x, cancel);
    keep_double_kicks(x, onsets);

    std::vector<std::size_t> bounds;
    for (const Onset& o : onsets)
        if (is_boundary(o.kind, kind)) bounds.push_back(o.sample);

    std::vector<Found> kick, snare;
    for (const Onset& o : onsets) {
        Found f;
        if (!drum_of(o.kind, kind, f.drum)) continue;
        f.onset = o.sample;
        f.peak_db = o.peak_db;
        const auto after = std::upper_bound(bounds.begin(), bounds.end(), o.sample);
        f.next = after == bounds.end() ? x.size() : *after;
        const auto at = std::lower_bound(bounds.begin(), bounds.end(), o.sample);
        f.prev = at == bounds.begin() ? o.sample : *(at - 1);
        (f.drum == Drum::Kick ? kick : snare).push_back(f);
    }
    const bool may_drop = kind == SourceKind::Mix || kind == SourceKind::Drums;
    judge_class(x, kick, may_drop);
    judge_class(x, snare, may_drop);

    std::vector<Found> all = std::move(kick);
    all.insert(all.end(), snare.begin(), snare.end());
    std::sort(all.begin(), all.end(), [](const Found& a, const Found& b) { return a.onset < b.onset; });
    return all;
}

}  // namespace sonora::analyze::drumkit_extract
