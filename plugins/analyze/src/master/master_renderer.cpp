// SPDX-License-Identifier: GPL-3.0-or-later
#include "master_renderer.h"

#include <algorithm>
#include <cmath>

#include "master_space.h"

namespace sonora::analyze::master {

ProposalStep linear_part_of(const ProposalStep& console) {
    auto v = [&console](const char* id, double fallback) {
        const ProposalParam* p = find_param(console, id);
        return p ? p->value : fallback;
    };
    ProposalStep s;
    s.plugin_id = "eq";
    // The console's tonal stage (mastering.cpp kRoutes): a shelf at 100 Hz,
    // two bells at Q 0.7, a shelf at 10 kHz, then the gain. The EQ it is built
    // from costs a third of the console, and this reference runs once per render.
    s.params = {{"low_shelf_on", 1.0},
                {"low_shelf_freq", 100.0},
                {"low_shelf_gain", v("low_gain", 0.0)},
                {"bell1_on", 1.0},
                {"bell1_freq", v("lowmid_freq", 300.0)},
                {"bell1_gain", v("lowmid_gain", 0.0)},
                {"bell1_q", 0.7},
                {"bell2_on", 1.0},
                {"bell2_freq", v("highmid_freq", 3000.0)},
                {"bell2_gain", v("highmid_gain", 0.0)},
                {"bell2_q", 0.7},
                {"bell3_on", 0.0},
                {"bell4_on", 0.0},
                {"high_shelf_on", 1.0},
                {"high_shelf_freq", 10000.0},
                {"high_shelf_gain", v("high_gain", 0.0)},
                {"output", v("gain", 0.0)}};
    return s;
}

void gain_reduction(const std::vector<std::vector<float>>& linear, const std::vector<std::vector<float>>& actual,
                    double rate, double& peak_db, double& average_db) {
    peak_db = 0.0;
    average_db = 0.0;
    const std::size_t n = std::min(linear[0].size(), actual[0].size());
    const std::size_t block = std::max<std::size_t>(1, static_cast<std::size_t>(kGrBlockS * rate));
    constexpr double kFloorMs = 1e-9;  // -90 dBFS: not programme
    double sum = 0.0;
    std::size_t blocks = 0;
    for (std::size_t at = 0; at + block <= n; at += block) {
        double lin = 0.0, act = 0.0;
        for (std::size_t c = 0; c < linear.size(); ++c)
            for (std::size_t i = at; i < at + block; ++i) {
                lin += double(linear[c][i]) * double(linear[c][i]);
                act += double(actual[c][i]) * double(actual[c][i]);
            }
        lin /= double(block) * double(linear.size());
        act /= double(block) * double(linear.size());
        if (lin < kFloorMs) continue;
        const double gr = std::max(0.0, 10.0 * std::log10(lin / std::max(act, 1e-20)));
        peak_db = std::max(peak_db, gr);
        sum += gr;
        ++blocks;
    }
    average_db = blocks ? sum / double(blocks) : 0.0;
}

bool NativeMasterRenderer::render(const ChainProposal& chain, const StereoBuffer& in, StereoBuffer& out,
                                  double& gr_peak_db, double& gr_average_db, std::string& error) {
    ++renders_;
    if (in.left.empty() || in.left.size() != in.right.size()) {
        error = "master render: empty audio or unequal channels";
        return false;
    }
    std::vector<std::vector<float>> ch = {in.left, in.right};
    tonematch::NativeChainRenderer::Tap tap;
    tap.plugin = "mastering";
    if (!main_.render_planar(chain, ch, in.sample_rate, error, &tap)) return false;
    gr_peak_db = 0.0;
    gr_average_db = 0.0;
    const ProposalStep* console = find_step(chain, "mastering");
    if (tap.taken && console) {
        ChainProposal linear;
        linear.steps.push_back(linear_part_of(*console));
        std::vector<std::vector<float>> lin = std::move(tap.signal);
        if (!reference_.render_planar(linear, lin, in.sample_rate, error)) return false;
        gain_reduction(lin, ch, in.sample_rate, gr_peak_db, gr_average_db);
    }
    out.sample_rate = in.sample_rate;
    out.left = std::move(ch[0]);
    out.right = std::move(ch[1]);
    return true;
}

}  // namespace sonora::analyze::master
