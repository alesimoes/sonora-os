// SPDX-License-Identifier: GPL-3.0-or-later
//
// latency.report's fake (protocol 129): a real state block, written with
// StateWriter the way the engine's publisher writes it and read back with
// StateView, so a test checks the report against the same publish path the
// served read (slice B2) will use, not against a second copy of the fields.
#pragma once

#include <cstddef>
#include <memory>
#include <new>
#include <string>
#include <vector>

#include "sonora/api/latency_report.h"
#include "sonora/api/state_block.h"
#include "sonora/api/state_view.h"

namespace sonora::api::testing {

class FakeLatencyState {
public:
    FakeLatencyState(uint32_t tracks, uint32_t buses)
        : bytes_(state_block_bytes(tracks, buses)),
          memory_(static_cast<std::byte*>(::operator new(bytes_, std::align_val_t{64}))),
          tracks_(tracks) {
        ok_ = writer_.init(memory_.get(), bytes_, tracks, tracks, 10'000'000, buses);
        std::string error;
        ok_ = ok_ && view_.attach(memory_.get(), bytes_, error);
    }

    bool ok() const { return ok_; }

    // One publish of these fields, then the report of the frame read back.
    LatencyReport report(const TransportFields& transport, const std::vector<TrackFields>& tracks,
                         const MixBusFields& mix, uint32_t sample_rate,
                         const std::vector<LatencyStripIdentity>& identities) {
        const std::vector<float> peaks(tracks_ * 2 + 2, 0.0f);
        writer_.publish(transport, tracks.data(), peaks.data(), nullptr, nullptr, &mix);
        StateFrame frame;
        view_.frame(frame);
        return make_latency_report(frame, sample_rate, identities);
    }

private:
    struct AlignedDelete {
        void operator()(std::byte* p) const { ::operator delete(p, std::align_val_t{64}); }
    };

    std::size_t bytes_;
    std::unique_ptr<std::byte, AlignedDelete> memory_;
    uint32_t tracks_;
    StateWriter writer_;
    StateView view_;
    bool ok_ = false;
};

}  // namespace sonora::api::testing
