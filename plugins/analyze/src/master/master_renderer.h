// SPDX-License-Identifier: GPL-3.0-or-later
//
// The real MasterRenderer (ADR-0318 §5, plan S3): a stereo buffer through the
// proposal's steps with the native processors the Master can hold, the same
// code the host runs. It is the tonematch renderer, generalised (not a copy):
// NativeChainRenderer::render_planar() does the work, this class adds the
// gain-reduction meter.
//
// Gain reduction is what the console's compressor, saturator and limiter took
// from the signal: the signal into the console is rendered a second time
// through the console's linear part (its shelves, bells and gain, as an eq
// step, linear_part_of()), and the two are compared in 50 ms blocks, as an RMS
// ratio in dB.
// Peak is the worst block, average the mean over the blocks above -90 dBFS.
// Short peaks are averaged within a block, so this reads the level the chain
// removed, not the instantaneous limiter gain. The multiband's reduction is
// not counted: it is a visible insert of its own.
// Offline only; allocates.
#pragma once

#include <string>

#include "chain_renderer.h"
#include "sonora/analyze/master_search.h"

namespace sonora::analyze::master {

constexpr double kGrBlockS = 0.05;

class NativeMasterRenderer final : public MasterRenderer {
public:
    bool render(const ChainProposal& chain, const StereoBuffer& in, StereoBuffer& out, double& gr_peak_db,
                double& gr_average_db, std::string& error) override;

    int renders() const { return renders_; }

private:
    tonematch::NativeChainRenderer main_;
    tonematch::NativeChainRenderer reference_;
    int renders_ = 0;
};

// The console's linear part as an eq step.
ProposalStep linear_part_of(const ProposalStep& console);

// The block-wise gain reduction of `actual` against `linear`, both planar.
void gain_reduction(const std::vector<std::vector<float>>& linear, const std::vector<std::vector<float>>& actual,
                    double rate, double& peak_db, double& average_db);

}  // namespace sonora::analyze::master
