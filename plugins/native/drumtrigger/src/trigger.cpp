// SPDX-License-Identifier: GPL-3.0-or-later
#include "trigger.h"

#include <algorithm>
#include <cmath>

#include "sonora/dsp/math.h"

namespace sonora::native::dt {

namespace {
using drumtrigger::HitKind;
using drumtrigger::KeyMode;

constexpr double kLiveWaitSeconds = 0.002;
constexpr double kVetoSeconds = 0.005;
constexpr float kVetoRatio = 2.0f;  // 6 dB
constexpr double kRefusedSeconds = 0.060;
constexpr double kHistorySeconds = 0.080;
// A decision is always taken before the shortest retrigger time (10 ms) is
// over, so a second stroke never arrives while the first is still open.
constexpr double kLatestDecideSeconds = 0.009;

float to_db(float x) noexcept SONORA_RT { return static_cast<float>(dsp::gain_to_db(x, -120.0)); }
}  // namespace

void Trigger::prepare(double rate, std::uint32_t latency) {
    rate_ = rate;
    latency_ = latency;
    pre_ = static_cast<std::int64_t>(dsp::anchor_pre_frames(rate));
    post_ = static_cast<std::int64_t>(dsp::anchor_post_frames(rate));
    live_wait_ = static_cast<std::int64_t>(std::llround(kLiveWaitSeconds * rate));
    veto_ = static_cast<std::int64_t>(std::llround(kVetoSeconds * rate));
    shape_ = static_cast<std::int64_t>(std::floor(kShapeSeconds * rate));
    recent_ = static_cast<std::int64_t>(std::llround(0.008 * rate));
    last_decide_ = static_cast<std::int64_t>(std::llround(kLatestDecideSeconds * rate));
    detector_.prepare(rate);
    highpass_.prepare(rate);
    split_.prepare(rate);
    const auto history = static_cast<std::size_t>(kHistorySeconds * rate);
    in_.prepare(history);
    key_.prepare(history);
    src_.prepare(history);
    high_.prepare(history);
    for (auto& b : band_) b.prepare(history);
    window_.assign(static_cast<std::size_t>(pre_ + post_), 0.0f);
    voices_.prepare(rate);
    align_.prepare(rate);
    reset();
}

void Trigger::reset() noexcept {
    n_ = 0;
    detector_.reset();
    detector_.set_drum(drum_);
    highpass_.reset();
    split_.reset();
    in_.reset();
    key_.reset();
    src_.reset();
    high_.reset();
    for (auto& b : band_) b.reset();
    hit_ = Pending();
    voices_.reset();
    align_.reset();
    report_ = HitReport();
    for (auto& t : last_take_) t = drumkit::kMaxRoundRobins;
}

void Trigger::tick(float in, float key, const Controls& c, const PlayKit* kit, float out[2]) noexcept {
    if (c.drum != drum_) {
        drum_ = c.drum;
        detector_.set_drum(drum_);
    }
    const float x = c.key_mode == KeyMode::Trigger ? key : in;
    in_.push(in);
    key_.push(key);
    src_.push(x);
    high_.push(highpass_.tick(x));
    float band[kBands];
    split_.tick(x, band);
    for (int b = 0; b < kBands; ++b) band_[b].push(band[b]);

    switch (detector_.tick(x, c.threshold, c.retrigger, n_)) {
        case Detector::Event::Fire: open_hit(c, kit); break;
        case Detector::Event::BelowThreshold:
            count(HitKind::BelowThreshold, to_db(peak_of(src_, n_ - 2 * recent_, n_)));
            break;
        case Detector::Event::TooSoon: count(HitKind::TooSoon, to_db(peak_of(src_, n_ - recent_, n_))); break;
        case Detector::Event::None: break;
    }
    if (hit_.active) {
        if (!hit_.anchored && n_ >= hit_.fired + post_ - 1) find_anchor(c, kit);
        if (!hit_.decided && n_ >= hit_.decide && (hit_.anchored || latency_ == 0)) decide(c, kit);
        if (hit_.decided && hit_.anchored) {
            suggest();
            hit_.active = false;
        }
    }
    if (align_.tick(in_, n_)) {
        report_.suggest_ms = align_.offset_ms(rate_);
        report_.suggest_polarity = align_.negative() ? 1.0f : 0.0f;
    }
    voices_.render(n_, out);
    ++n_;
}

void Trigger::open_hit(const Controls& c, const PlayKit* kit) noexcept {
    hit_ = Pending();
    hit_.active = true;
    hit_.fired = n_;
    if (latency_ == 0) {
        // Live waits only when there is something to judge the hit by.
        const bool judge = c.key_mode == KeyMode::Veto || (kit != nullptr && c.reject > 0.0f);
        const bool sized = c.dynamics > 0.0f;
        hit_.decide = n_ + (judge || sized ? live_wait_ : 0);
    } else {
        hit_.decide = n_ + post_ - 1;
    }
}

// The same window, the same high-pass and the same rule the sample's anchor
// was made with (dsp/drum_anchor.h).
void Trigger::find_anchor(const Controls& c, const PlayKit* kit) noexcept {
    const std::int64_t from = hit_.fired - pre_;
    for (std::size_t i = 0; i < window_.size(); ++i) window_[i] = high_.at(from + static_cast<std::int64_t>(i));
    const dsp::DrumAnchor a = dsp::anchor_in_window(window_.data(), window_.size());
    hit_.anchor = a.found ? static_cast<double>(from) + a.frame : static_cast<double>(hit_.fired);
    hit_.anchored = true;
    if (latency_ == 0 || kit == nullptr) return;
    // Aligned: judge as late as the earliest sample of this drum allows, so
    // the leakage test hears as much of the hit as there is time for.
    const PlayDrum& d = kit->drum[static_cast<std::size_t>(c.drum)];
    const double latest =
        hit_.anchor + static_cast<double>(latency_) - d.max_anchor + std::min(c.offset, 0.0) - 1.0;
    hit_.decide = std::max(hit_.decide, static_cast<std::int64_t>(std::floor(latest)));
    hit_.decide = std::min(hit_.decide, hit_.fired + last_decide_);
}

float Trigger::peak_of(const History& h, std::int64_t from, std::int64_t to) const noexcept {
    float peak = 0.0f;
    for (std::int64_t i = from; i <= to; ++i) peak = std::max(peak, std::fabs(h.at(i)));
    return peak;
}

void Trigger::count(HitKind kind, float level_db) noexcept {
    report_.kind = kind;
    report_.level_db = level_db;
    report_.count = (report_.count + 1) % drumtrigger::kHitCountWrap;
}

bool Trigger::vetoed() const noexcept {
    const std::int64_t from = hit_.fired - veto_;
    const std::int64_t to = std::min(n_, hit_.fired + veto_);
    const float in = peak_of(in_, from, to);
    return peak_of(key_, from, to) >= kVetoRatio * in;
}

bool Trigger::leaks(const Controls& c, const PlayDrum& d) noexcept {
    if (!(c.reject > 0.0f) || c.key_mode == KeyMode::Trigger) return false;
    // Both windows start at the same place relative to the anchor.
    const PlaySample& ref = d.samples[d.first[d.layers - 1]];
    const double at = hit_.anchored ? hit_.anchor : static_cast<double>(hit_.fired);
    std::int64_t from = static_cast<std::int64_t>(std::llround(at - ref.anchor));
    if (from < 0) from = 0;
    const std::int64_t frames = std::min(n_ - from + 1, shape_);
    if (frames <= 0) return false;
    Shape3 live;
    double energy[kBands] = {0.0, 0.0, 0.0}, total = 0.0;
    float peak = 0.0f;
    for (std::int64_t i = 0; i < frames; ++i) {
        for (int b = 0; b < kBands; ++b) {
            const double v = band_[b].at(from + i);
            energy[b] += v * v;
        }
        const float m = std::fabs(src_.at(from + i));
        if (m > peak) {
            peak = m;
            live.peak_frame = static_cast<float>(i);
        }
    }
    for (double e : energy) total += e;
    if (!(total > 0.0)) return false;
    for (int b = 0; b < kBands; ++b) live.share[b] = static_cast<float>(energy[b] / total);
    return too_unlike(unlikeness(live, ref.shape.window(static_cast<std::size_t>(frames)), rate_), c.reject);
}

// The layer whose level is nearest the hit's, and a take chosen by the hit
// itself (its quantised peak and energy), so the same audio gives the same
// takes wherever playback started; moved by one if it would repeat.
const PlaySample& Trigger::choose(const PlayDrum& d, const Controls& c, float peak, double energy,
                                  float& gain) noexcept {
    const float rel = to_db(peak) - c.ref_db;
    std::uint32_t layer = 0;
    for (std::uint32_t l = 1; l < d.layers; ++l) {
        if (std::fabs(d.level_db[l] - (d.top_db + rel)) < std::fabs(d.level_db[layer] - (d.top_db + rel))) layer = l;
    }
    std::uint32_t take = 0;
    const std::uint32_t takes = d.count[layer];
    if (takes > 1) {
        const auto p = static_cast<std::uint32_t>(std::lround((to_db(peak) + 120.0f) * 4.0f));
        const auto e = static_cast<std::uint32_t>(std::lround((dsp::gain_to_db(energy, -200.0) + 200.0) * 2.0));
        std::uint32_t h = (p * 2654435761u) ^ (e * 2246822519u);
        h ^= h >> 15;
        take = h % takes;
        if (take == last_take_[layer]) take = (take + 1) % takes;
    }
    last_take_[layer] = take;
    const PlaySample& s = d.samples[d.first[layer] + take];
    float db = d.top_db + c.dynamics * rel - d.level_db[layer] + s.gain_db;
    db = std::max(-60.0f, std::min(24.0f, db));
    gain = static_cast<float>(dsp::db_to_gain(db));
    return s;
}

void Trigger::decide(const Controls& c, const PlayKit* kit) noexcept {
    hit_.decided = true;
    const std::int64_t from = hit_.fired - pre_;
    float peak = 0.0f;
    double energy = 0.0;
    for (std::int64_t i = from; i <= n_; ++i) {
        const float v = src_.at(i);
        peak = std::max(peak, std::fabs(v));
        energy += static_cast<double>(v) * v;
    }
    const PlayDrum* d = kit != nullptr ? &kit->drum[static_cast<std::size_t>(c.drum)] : nullptr;
    if (d != nullptr && d->empty()) d = nullptr;
    const bool refused = (c.key_mode == KeyMode::Veto && vetoed()) || (d != nullptr && leaks(c, *d));
    if (refused) {
        detector_.refuse(hit_.fired);
        report_.refused_from = from + latency_;
        report_.refused_to = report_.refused_from + static_cast<std::int64_t>(kRefusedSeconds * rate_);
        count(HitKind::Leakage, to_db(peak));
        hit_.active = false;
        return;
    }
    count(HitKind::Triggered, to_db(peak));
    if (d == nullptr) {
        hit_.active = false;
        return;
    }
    float gain = 0.0f;
    const PlaySample& s = choose(*d, c, peak, energy, gain);
    const double start = latency_ == 0 ? static_cast<double>(n_) + c.offset
                                       : hit_.anchor + static_cast<double>(latency_) - s.anchor + c.offset;
    voices_.start(kit, s, start, gain * c.polarity, c.length, n_);
    hit_.kit = kit;
    hit_.sample = &s;
    hit_.start = start - c.offset;
    hit_.accepted = true;
}

// Once the sample is chosen and the anchor known: the search for the offset
// that would put it best on this hit.
void Trigger::suggest() noexcept {
    if (!hit_.accepted) return;
    // The input frame the sample's frame 0 lines up with, by the anchors.
    const double ideal = hit_.anchor - hit_.sample->anchor;
    const std::int64_t live_at = std::llround(ideal);
    // Aligned already sits there; Live sits wherever detection put it.
    const double placed = latency_ == 0 ? ideal - hit_.start : 0.0;
    align_.start(hit_.kit, *hit_.sample, live_at, placed + (static_cast<double>(live_at) - ideal), n_);
}

}  // namespace sonora::native::dt
