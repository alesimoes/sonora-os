// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Track engine (ADR-0370): subtracts, sample by sample, the hum the
// finder's template describes, read from a table at the tracker's phase.
// Zero latency: the work that needs time (the lock, the averaging) is on the
// analysis side; what runs in the audio path is one table read per channel.
#pragma once

#include <complex>
#include <cstdint>
#include <vector>

#include "dehum_comb.h"
#include "dehum_finder.h"
#include "sonora/dsp/hum_synth.h"

namespace sonora::native::dehum {

struct TrackSettings {
    double top_hz = 8000.0, depth_db = 30.0, taper_db_per_oct = 0.0;
    bool listen = false;
};

class TrackStage {
public:
    bool prepare(double sample_rate, std::uint32_t channels);
    void reset() noexcept SONORA_RT;

    // y = x - beta * w(phase); with `listen`, y = beta * w. `beta0` and
    // `beta1` are the removal gain at the start and the end of the chunk
    // (depth smoothing, interpolated linearly). The tracker's phase moves
    // when the block is pushed, after the last chunk, so `done` is the number
    // of frames of this block already rendered before this chunk.
    void render(const HumFinder& finder, const float* const* in, float* const* out, std::uint32_t frames,
                std::uint32_t done, double beta0, double beta1, bool listen) noexcept SONORA_RT;
    // Table rebuilds the finder's progress asks for, within a budget of
    // `units` (a build job costs kBuildUnits). Returns the units left.
    std::uint32_t service(const HumFinder& finder, const TrackSettings& s, std::uint32_t units) noexcept SONORA_RT;
    // A table is half built, or due and free to start: the analysis keeps
    // its hands off the credit until the jobs are done. A table due while
    // the last one still fades in does not count (the next fade-end starts
    // it); counting it held the analysis back for the whole fade.
    bool waiting() const noexcept {
        for (std::uint32_t c = 0; c < ch_; ++c) {
            if (synth_[c].building() || (pending_[c] && !synth_[c].fading())) return true;
        }
        return false;
    }
    const Comb& comb() const noexcept { return comb_; }

    static constexpr std::uint32_t kBuildUnits = 3;

private:
    void rebuild(const dsp::HumTracker& t, const TrackSettings& s, std::uint32_t c) noexcept;
    bool changed(const TrackSettings& s) const noexcept;

    double fs_ = 48000.0;
    std::uint32_t ch_ = 0;
    dsp::HumSynth synth_[dsp::kHumMaxChannels];
    std::vector<std::complex<double>> coef_;
    Comb comb_, next_comb_;
    std::uint32_t epoch_ = 0;
    std::uint64_t built_gen_ = 0;
    TrackSettings built_;
    bool pending_[dsp::kHumMaxChannels] = {false, false};
    bool dirty_ = false;
};

}  // namespace sonora::native::dehum
