// SPDX-License-Identifier: GPL-3.0-or-later
#include "score.h"

#include <algorithm>
#include <cmath>

#include "drum_dsp.h"

namespace sonora::analyze::drumkit_extract {
namespace {

using drumkit::Drum;
using drumkit::Reason;
using drumkit::ReasonCode;
using drumkit::Verdict;

constexpr std::size_t kHead = 4800;  // 100 ms
constexpr std::size_t kOverlap = 5760;  // 120 ms
constexpr float kGood = 75.0f, kUsable = 50.0f;
constexpr float kSayFrom = 4.0f;  // points lost before a reason is worth saying

double power(const std::vector<float>& x, std::size_t a, std::size_t b) {
    b = std::min(b, x.size());
    if (a >= b) return 0.0;
    double s = 0.0;
    for (std::size_t i = a; i < b; ++i) s += double(x[i]) * double(x[i]);
    return s / double(b - a);
}

double ratio_db(double num, double den) {
    return std::clamp(drum::db10((num + 1e-20) / (den + 1e-20)), -60.0, 60.0);
}

std::vector<float> segment(const std::vector<float>& x, std::size_t a, std::size_t len) {
    std::vector<float> s(len, 0.0f);
    for (std::size_t i = 0; i < len && a + i < x.size(); ++i) s[i] = x[a + i];
    return s;
}

// Where a drum of this kind has its weight.
struct Body {
    double low_hz, high_hz;
};
Body body_of(Drum drum) {
    switch (drum) {
        case Drum::Kick: return {40.0, 120.0};
        case Drum::Snare: return {150.0, 400.0};
        case Drum::HighTom: return {120.0, 350.0};
        case Drum::MidTom: return {90.0, 250.0};
        case Drum::FloorTom: break;
    }
    return {55.0, 180.0};
}

void punch_and_body(const std::vector<float>& x, const Found& h, Measured& out) {
    double peak = 0.0;
    for (std::size_t i = h.onset; i < std::min(x.size(), h.onset + 480); ++i)
        peak = std::max(peak, double(std::fabs(x[i])));
    out.punch_db = static_cast<float>(ratio_db(peak * peak, power(x, h.onset, h.onset + kHead)));
    constexpr std::size_t kFft = 8192;
    const auto p = drum::hit_power_spectrum(x, h.onset, kHead, 70.0, kFft, drum::kRate);
    const Body b = body_of(h.drum);
    const double body = drum::band_power(p, kFft, drum::kRate, b.low_hz, b.high_hz);
    out.body_db = static_cast<float>(ratio_db(body, drum::band_power(p, kFft, drum::kRate, 20.0, 20000.0)));
}

float median_of(std::vector<float> v) {
    if (v.empty()) return 0.0f;
    std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2), v.end());
    return v[v.size() / 2];
}

// Points lost: none at `from`, all of `points` at `to`.
float lost(float value, float from, float to, float points) {
    return std::clamp((value - from) / (to - from), 0.0f, 1.0f) * points;
}

}  // namespace

Measured measure_hit_cleanliness(const Audio& signal, const Audio* mix, const Found& h) {
    const std::vector<float>& x = signal.mono;
    Measured out;
    const std::size_t gap = h.next > h.onset ? h.next - h.onset : 0;
    out.m.free_ms = static_cast<float>(std::min(1000.0, double(gap) / 48.0));
    const bool after_one = h.prev < h.onset && h.onset - h.prev < kOverlap;
    out.overlapped = gap < kOverlap || after_one;

    const double hit = power(x, h.onset, h.onset + 1440);
    out.m.before_db = static_cast<float>(
        h.onset >= 576 ? ratio_db(power(x, h.onset - 576, h.onset - 96), hit) : -60.0);

    out.m.other_db = -60.0f;
    if (mix) {
        std::vector<float> rest = segment(mix->mono, h.onset, kHead);
        const std::vector<float> stem = segment(x, h.onset, kHead);
        for (std::size_t i = 0; i < rest.size(); ++i) rest[i] -= stem[i];
        out.m.other_db = static_cast<float>(ratio_db(power(rest, 0, kHead), power(stem, 0, kHead)));
    }

    const std::size_t from = h.onset + 2880, to = std::min({h.onset + 9600, h.next, x.size()});
    out.m.cymbal_db = -60.0f;
    if (to > from + 480) {
        const std::vector<float> top = drum::causal_highpass(segment(x, h.onset, to - h.onset), 7000.0, drum::kRate);
        out.m.cymbal_db = static_cast<float>(ratio_db(power(top, 2880, top.size()), hit));
    }
    out.m.clipped_run = flat_top_run(signal, h.onset, std::min(kHead, gap));
    out.m.likeness = h.likeness;
    punch_and_body(x, h, out);
    return out;
}

std::vector<Score> score_hits(const std::vector<Measured>& hits, Drum drum, bool from_mix) {
    std::vector<float> punch, body;
    for (const Measured& h : hits) punch.push_back(h.punch_db), body.push_back(h.body_db);
    const float punch_mid = median_of(punch), body_mid = median_of(body);
    const float weight = drum == Drum::Snare ? 15.0f : 8.0f;

    std::vector<Score> out;
    for (const Measured& h : hits) {
        const auto& m = h.m;
        Score s;
        float total = 100.0f;
        auto take = [&](float points, ReasonCode code, float value) {
            total -= points;
            if (points >= kSayFrom) s.reasons.push_back({code, value});
        };
        take(lost(-m.free_ms, -300.0f, -80.0f, 35.0f), ReasonCode::NextHit, m.free_ms);
        take(lost(m.before_db, -30.0f, -6.0f, 20.0f), ReasonCode::NotQuietBefore, m.before_db);
        take(lost(m.other_db, -18.0f, 6.0f, 30.0f), ReasonCode::OtherInstruments, m.other_db);
        take(lost(m.cymbal_db, -24.0f, -8.0f, 30.0f), ReasonCode::CymbalTail, m.cymbal_db);
        take(m.clipped_run >= 3 ? 25.0f : 0.0f, ReasonCode::Clipped, static_cast<float>(m.clipped_run));
        take(lost(-m.likeness, -0.9f, -0.5f, 20.0f), ReasonCode::UnlikeItsClass, m.likeness);
        // No reason code for these two: they order clean hits among themselves.
        total -= lost(punch_mid - h.punch_db, 1.0f, 6.0f, weight);
        total -= lost(body_mid - h.body_db, 1.0f, 6.0f, weight);
        if (from_mix) s.reasons.push_back({ReasonCode::NoSeparator, 0.0f});
        if (from_mix || h.overlapped || m.clipped_run >= 3) total = std::min(total, kGood - 1.0f);
        s.score = std::clamp(total, 0.0f, 100.0f);
        s.verdict = s.score >= kGood ? Verdict::Good : s.score >= kUsable ? Verdict::Usable : Verdict::Poor;
        out.push_back(std::move(s));
    }
    return out;
}

}  // namespace sonora::analyze::drumkit_extract
