// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/api/fake_scope_writer.h"

#include <cmath>

#include "sonora/api/state_monitor.h"

namespace sonora::api::testing {

FakeScopeWriter::FakeScopeWriter(ScopeRing& ring, std::uint32_t sample_rate)
    : ring_(ring), rate_(sample_rate), decimation_(scope_decimation(sample_rate)) {
    ring_.sample_rate.store(rate_, std::memory_order_relaxed);
    ring_.decimation.store(decimation_, std::memory_order_relaxed);
}

void FakeScopeWriter::select(MonitorSourceKind kind, std::uint32_t source_id) {
    ++generation_;
    phase_ = 0;
    scope_ring_switch(ring_, generation_, kind, source_id);
}

float FakeScopeWriter::left_at(std::uint64_t index, float frequency_hz, float amplitude) const {
    const double rate = static_cast<double>(rate_) / static_cast<double>(decimation_);
    const double w = 2.0 * 3.14159265358979323846 * static_cast<double>(frequency_hz) / rate;
    return amplitude * static_cast<float>(std::sin(w * static_cast<double>(index)));
}

void FakeScopeWriter::write_sine(std::size_t n, float frequency_hz, float right_gain,
                                 float amplitude) {
    for (std::size_t i = 0; i < n; ++i) {
        ScopePair p;
        p.left = left_at(phase_++, frequency_hz, amplitude);
        p.right = p.left * right_gain;
        scope_ring_write(ring_, &p, 1);
    }
}

}  // namespace sonora::api::testing
