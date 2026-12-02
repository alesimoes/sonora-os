// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/monitor_tap_publisher.h"

#include "sonora/api/scope_ring.h"
#include "sonora/api/state_block.h"
#include "sonora/monitor_tap.h"

namespace sonora {

namespace {

api::MeterFields readings_of(const dsp::TrackMeter& m, uint64_t& nonfinite_seen) {
    api::MeterFields f;
    f.momentary = m.momentary_lufs();
    f.short_term = m.short_term_lufs();
    f.max_momentary = m.max_momentary_lufs();
    f.max_short_term = m.max_short_term_lufs();
    f.integrated = m.integrated_lufs();
    f.range_lu = m.loudness_range_lu();
    f.true_peak_max_db = m.true_peak_max_dbtp();
    f.correlation = m.correlation();
    f.balance_lr_db = m.balance_lr_db();
    f.balance_ms_db = m.balance_ms_db();
    const uint64_t n = m.nonfinite_samples();
    f.nonfinite = n > 0xFFFFFFFFull ? 0xFFFFFFFFu : static_cast<uint32_t>(n);
    nonfinite_seen = n;
    return f;
}

}  // namespace

MonitorTapPublisher::MonitorTapPublisher()
    : scratch_(new float[2 * MonitorTap::kRingPairs]()) {}

MonitorTapPublisher::~MonitorTapPublisher() = default;

void MonitorTapPublisher::publish(const MonitorTap& tap, api::StateWriter& writer) {
    api::ScopeRing* ring = writer.scope_ring();
    if (ring == nullptr) return;
    if (!formatted_) {
        ring->sample_rate.store(tap.sample_rate(), std::memory_order_relaxed);
        ring->decimation.store(tap.decimation(), std::memory_order_relaxed);
        formatted_ = true;
    }
    // generation() is stored after the source and its first index, so they
    // belong to it or to a newer switch, which the next publish takes up.
    const uint32_t gen = tap.generation();
    if (gen != generation_) {
        generation_ = gen;
        api::scope_ring_switch(*ring, gen, static_cast<api::MonitorSourceKind>(tap.active_kind()),
                               tap.active_index());
        cursor_ = tap.source_start();
    }
    if (tap.active_kind() == TapSource::Off) {
        writer.publish_monitor_tap(api::MeterFields{});
        return;
    }
    uint64_t first = cursor_;
    const std::size_t n = tap.copy_pairs(cursor_, scratch_.get(), MonitorTap::kRingPairs, &first);
    for (std::size_t k = 0; k < n; ++k) {
        const api::ScopePair p{scratch_[2 * k], scratch_[2 * k + 1]};
        api::scope_ring_write(*ring, &p, 1);
    }
    cursor_ = first + n;
    writer.publish_monitor_tap(readings_of(tap.meter(), nonfinite_seen_));
}

}  // namespace sonora
