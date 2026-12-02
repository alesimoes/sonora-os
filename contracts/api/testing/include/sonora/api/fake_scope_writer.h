// SPDX-License-Identifier: GPL-3.0-or-later
//
// A test writer for the loudness monitor's ScopeRing (ADR-0354, layout 14):
// fills it with a known stereo signal so a reader (scope_reader in the UI,
// contract_scope_ring) can check what it gets back. Left is a sine; right is
// left times `right_gain` (1 mono, -1 out of phase, 0 left only).
#pragma once

#include <cstddef>
#include <cstdint>

#include "sonora/api/scope_ring.h"

namespace sonora::api::testing {

class FakeScopeWriter {
public:
    // `sample_rate` before decimation; the ring is told both.
    explicit FakeScopeWriter(ScopeRing& ring, std::uint32_t sample_rate = 48000);

    // A new source from the next pair on: generation moves, the phase restarts.
    void select(MonitorSourceKind kind, std::uint32_t source_id);
    // `n` pairs at the decimated rate.
    void write_sine(std::size_t n, float frequency_hz, float right_gain, float amplitude = 0.5f);
    // The value left has at decimated pair `index` of the current source.
    float left_at(std::uint64_t index, float frequency_hz, float amplitude = 0.5f) const;

    std::uint32_t generation() const { return generation_; }
    std::uint32_t decimated_rate() const { return rate_ / decimation_; }

private:
    ScopeRing& ring_;
    std::uint32_t rate_;
    std::uint32_t decimation_;
    std::uint32_t generation_ = 0;
    std::uint64_t phase_ = 0;   // pairs written since the last select
};

}  // namespace sonora::api::testing
