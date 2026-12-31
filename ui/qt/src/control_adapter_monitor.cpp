// SPDX-License-Identifier: GPL-3.0-or-later
//
// The adapter's half of AS Loudness (ADR-0354, protocol 120, state layout 14):
// the two commands, the tap's readings and the scope ring. The only file of
// the interface that spells the contract's names for them
// (api/loudness_monitor.h, api/scope_ring.h, StateView::monitor_tap and
// scope_ring); a rename there is a change here and nowhere else.
#include <vector>

#include "control_adapter.h"
#include "sonora/api/balance_analysis.h"
#include "sonora/api/loudness_monitor.h"
#include "sonora/api/scope_ring.h"

namespace sonora::ui {

namespace {

api::MonitorSourceKind to_api(MonitorKind k) {
    switch (k) {
        case MonitorKind::Master: return api::MonitorSourceKind::Master;
        case MonitorKind::Bus: return api::MonitorSourceKind::Bus;
        case MonitorKind::Track: return api::MonitorSourceKind::Track;
        case MonitorKind::Off: break;
    }
    return api::MonitorSourceKind::Off;
}

MonitorKind from_api(uint32_t k) {
    switch (static_cast<api::MonitorSourceKind>(k)) {
        case api::MonitorSourceKind::Master: return MonitorKind::Master;
        case api::MonitorSourceKind::Bus: return MonitorKind::Bus;
        case api::MonitorSourceKind::Track: return MonitorKind::Track;
        case api::MonitorSourceKind::Off: break;
    }
    return MonitorKind::Off;
}

}  // namespace

uint64_t ControlAdapter::send_monitor_source(MonitorKind kind, uint64_t strip_id) {
    api::SetLoudnessMonitorSource c;
    c.kind = to_api(kind);
    c.strip_id = static_cast<uint32_t>(strip_id);
    const uint64_t seq = engine_.send(api::monitor_source_request(c));
    await(seq, api::kCommandLoudnessMonitorSource, false);
    return seq;
}

uint64_t ControlAdapter::send_monitor_reset() {
    const uint64_t seq = engine_.send(api::monitor_reset_request(api::ResetLoudnessMonitor{}));
    await(seq, api::kCommandLoudnessMonitorReset, false);
    return seq;
}

uint64_t ControlAdapter::send_balance_analysis(bool enabled) {
    api::SetBalanceAnalysis set;
    set.enabled = enabled;
    const uint64_t seq = engine_.send(api::balance_analysis_request(set));
    await(seq, api::kCommandBalanceAnalysisSet, false);
    return seq;
}

uint64_t ControlAdapter::send_balance_reset() {
    const uint64_t seq = engine_.send(api::balance_reset_request(api::ResetBalanceAnalysis{}));
    await(seq, api::kCommandBalanceAnalysisReset, false);
    return seq;
}

void ControlAdapter::fill_monitor_tap(EngineFrame& out) const {
    const api::MeterFields m = engine_.state().monitor_tap();
    LoudnessReading& l = out.monitor_tap;
    l.momentary = m.momentary;
    l.short_term = m.short_term;
    l.max_momentary = m.max_momentary;
    l.max_short_term = m.max_short_term;
    l.integrated = m.integrated;
    l.range_lu = m.range_lu;
    l.true_peak_max_db = m.true_peak_max_db;
    l.nonfinite = m.nonfinite;
    l.correlation = m.correlation;
    l.balance_lr_db = m.balance_lr_db;
    l.balance_ms_db = m.balance_ms_db;
}

bool ControlAdapter::read_scope(ScopeCopy& out) const {
    const api::ScopeRing* ring = engine_.state().scope_ring();
    if (ring == nullptr) return false;
    // copy_latest hands out only pairs of the current source and drops what
    // the writer overwrote meanwhile; the header fields are read around it.
    std::vector<api::ScopePair> raw(kScopeMaxPairs);
    uint32_t generation = 0;
    const std::size_t n = api::copy_latest(*ring, raw.data(), raw.size(), &generation);
    out.write_count = ring->write_count.load(std::memory_order_acquire);
    out.generation = generation;
    out.decimation = ring->decimation.load(std::memory_order_relaxed);
    out.sample_rate = ring->sample_rate.load(std::memory_order_relaxed);
    out.kind = from_api(ring->source_kind.load(std::memory_order_relaxed));
    out.source_id = ring->source_id.load(std::memory_order_relaxed);
    out.pairs.resize(n);
    for (std::size_t i = 0; i < n; ++i) out.pairs[i] = ScopePair{raw[i].left, raw[i].right};
    return true;
}

}  // namespace sonora::ui
