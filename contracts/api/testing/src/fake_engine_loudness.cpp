// SPDX-License-Identifier: GPL-3.0-or-later
//
// FakeEngine's loudness monitor tap (ADR-0354, protocol 120, layout 14):
// loudness.monitor.source judged as the engine judges it (the fake has
// cfg_.tracks tracks and no aux bus), and while a source is chosen, each
// publish writes a mono 1 kHz sine into the scope ring for the time since
// the last one, with steady readings.
#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>

#include "sonora/api/fake_engine.h"
#include "sonora/api/fake_scope_writer.h"
#include "sonora/api/loudness_monitor.h"

namespace sonora::api::testing {

bool FakeEngine::loudness_command(const CommandRequest& r, std::string& why) {
    if (r.command == kCommandLoudnessMonitorReset) {
        if (tap_kind_ != MonitorSourceKind::Off && scope_writer_) {
            scope_writer_->select(tap_kind_, tap_id_);
        }
        return true;
    }
    SetLoudnessMonitorSource s;
    if (!decode_monitor_source(r.argument, s, why)) return false;
    if (s.kind == MonitorSourceKind::Track && s.strip_id >= cfg_.tracks) {
        why = "there is no track " + std::to_string(std::uint64_t{s.strip_id} + 1);
        return false;
    }
    if (s.kind == MonitorSourceKind::Bus) {
        why = "there is no bus " + std::to_string(std::uint64_t{s.strip_id} + 1);
        return false;
    }
    tap_kind_ = s.kind;
    tap_id_ = s.kind == MonitorSourceKind::Track ? s.strip_id : 0;
    if (scope_writer_) scope_writer_->select(tap_kind_, tap_id_);
    return true;
}

void FakeEngine::publish_loudness_tap(std::uint64_t t0_ns, std::uint64_t t1_ns) {
    ScopeRing* ring = writer_.scope_ring();
    if (ring == nullptr) return;
    if (!scope_writer_) {
        scope_writer_ = std::make_unique<FakeScopeWriter>(*ring, cfg_.sample_rate);
        if (tap_kind_ != MonitorSourceKind::Off) scope_writer_->select(tap_kind_, tap_id_);
    }
    MeterFields readings;
    if (tap_kind_ != MonitorSourceKind::Off) {
        const std::uint64_t elapsed = t1_ns > t0_ns ? t1_ns - t0_ns : 0;
        const std::uint64_t pairs = std::min<std::uint64_t>(
            elapsed * scope_writer_->decimated_rate() / 1'000'000'000ull, kScopeRingPairs);
        scope_writer_->write_sine(static_cast<std::size_t>(pairs), 1000.0f, 1.0f);
        readings.momentary = -20.0f;
        readings.short_term = -20.0f;
        readings.max_momentary = -20.0f;
        readings.max_short_term = -20.0f;
        readings.integrated = -20.0f;
        readings.range_lu = 0.0f;
        readings.true_peak_max_db = -6.0f;
        readings.correlation = 1.0f;
        readings.balance_lr_db = 0.0f;
        readings.balance_ms_db = -200.0f;
    }
    writer_.publish_monitor_tap(readings);
}

}  // namespace sonora::api::testing
