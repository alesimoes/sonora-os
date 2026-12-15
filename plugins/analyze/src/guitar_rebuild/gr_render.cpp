// SPDX-License-Identifier: GPL-3.0-or-later
#include "gr_render.h"

#include <algorithm>
#include <cmath>

namespace sonora::analyze::guitar_rebuild {
namespace {

using sonora::analyze::ProposalParam;
using sonora::analyze::ProposalStep;

constexpr double kHighPassSlope = 3.0;  // 24 dB/oct: a layer's band edges must be steep

void add(ProposalStep& s, const std::string& id, double v) { s.params.push_back({id, v}); }

double clamp_q(double q) { return std::min(1.5, std::max(0.5, q)); }

// One AS EQ insert holds four bells; more bells chain over more inserts, the
// way Apply will put them on the strip. Shelves and passes go on the first.
std::vector<ProposalStep> eq_steps_from(const std::vector<api::RebuildEqBand>& bands) {
    std::vector<ProposalStep> steps;
    auto fresh = [&]() -> ProposalStep& {
        steps.emplace_back();
        steps.back().plugin_id = "eq";
        return steps.back();
    };
    fresh();
    int bells = 0;
    for (const auto& b : bands) {
        switch (b.kind) {
        case api::RebuildEqKind::Bell: {
            if (bells == 4) {
                fresh();
                bells = 0;
            }
            ProposalStep& st = steps.back();
            const std::string n = "bell" + std::to_string(++bells);
            add(st, n + "_freq", b.freq_hz);
            add(st, n + "_gain", b.gain_db);
            add(st, n + "_q", b.q);
            break;
        }
        case api::RebuildEqKind::LowShelf:
            add(steps.front(), "low_shelf_freq", b.freq_hz);
            add(steps.front(), "low_shelf_gain", b.gain_db);
            add(steps.front(), "low_shelf_q", clamp_q(b.q));
            break;
        case api::RebuildEqKind::HighShelf:
            add(steps.front(), "high_shelf_freq", b.freq_hz);
            add(steps.front(), "high_shelf_gain", b.gain_db);
            add(steps.front(), "high_shelf_q", clamp_q(b.q));
            break;
        case api::RebuildEqKind::HighPass:
            add(steps.front(), "hpf_on", 1.0);
            add(steps.front(), "hpf_freq", b.freq_hz);
            break;
        case api::RebuildEqKind::LowPass:
            add(steps.front(), "lpf_on", 1.0);
            add(steps.front(), "lpf_freq", b.freq_hz);
            break;
        }
    }
    return steps;
}

ChainProposal layer_chain(const api::RebuildLayer& l) {
    ChainProposal c;
    ProposalStep eq;
    eq.plugin_id = "eq";
    add(eq, "hpf_on", 1.0);
    add(eq, "hpf_freq", l.low_hz);
    add(eq, "hpf_slope", kHighPassSlope);
    add(eq, "lpf_on", 1.0);
    add(eq, "lpf_freq", l.high_hz);
    add(eq, "lpf_slope", kHighPassSlope);
    if (l.notch) {
        add(eq, "bell1_freq", l.notch_hz);
        add(eq, "bell1_gain", l.notch_db);
        add(eq, "bell1_q", l.notch_q);
    }
    c.steps.push_back(eq);
    ProposalStep sat;
    sat.plugin_id = "saturator";
    add(sat, "drive", l.drive_db);
    c.steps.push_back(sat);
    if (l.width_pct != 100.0) {
        ProposalStep im;
        im.plugin_id = "imager";
        add(im, "width_low", 100.0);
        add(im, "width_mid", l.width_pct);
        add(im, "width_high", l.width_pct);
        c.steps.push_back(im);
    }
    return c;
}

}  // namespace

ProposalRenderer::ProposalRenderer() {
    for (auto& l : layers_) l = std::make_unique<tonematch::NativeChainRenderer>();
}

bool ProposalRenderer::render(const api::RebuildProposal& p, const StereoBuffer& in, StereoBuffer& out,
                              std::string& error) {
    std::vector<std::vector<float>> main_sig = {in.l, in.r};
    if (!p.corrective_eq.empty()) {
        ChainProposal c;
        c.steps = eq_steps_from(p.corrective_eq);
        if (!main_.render_planar(c, main_sig, in.rate, error)) return false;
    }
    std::vector<std::vector<float>> sum = main_sig;
    for (std::size_t i = 0; i < p.layers.size() && i < api::kMaxRebuildLayers; ++i) {
        std::vector<std::vector<float>> sig = main_sig;
        if (!layers_[i]->render_planar(layer_chain(p.layers[i]), sig, in.rate, error)) return false;
        const float g = static_cast<float>(std::pow(10.0, p.layers[i].send_db / 20.0));
        for (std::size_t ch = 0; ch < 2; ++ch)
            for (std::size_t n = 0; n < sum[ch].size(); ++n) sum[ch][n] += g * sig[ch][n];
    }
    out.rate = in.rate;
    out.l = std::move(sum[0]);
    out.r = std::move(sum[1]);
    return true;
}

}  // namespace sonora::analyze::guitar_rebuild
