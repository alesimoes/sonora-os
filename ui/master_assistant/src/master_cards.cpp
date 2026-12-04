// SPDX-License-Identifier: GPL-3.0-or-later
//
// The proposed chain as four cards (spec 2.7). A card is a summary of one
// step, written from the step's own values; the full list of the selected
// step is the Insert panel's cells (ADR-0304). A step the proposal does not
// hold is a pruned "Not needed" card: it is absent from the plan, and the
// card says why. Names are the processors' descriptor names; role lines are
// generic.
#include <algorithm>
#include <cmath>

#include "sonora/ui_master_assistant/master_format.h"

namespace sonora::ui_master {

using namespace sonora::analyze;

std::string edit_key(std::size_t step, const std::string& param_id) {
    return std::to_string(step) + ":" + param_id;
}

namespace {

struct Slot {
    const char* plugin;
    const char* role;
    const char* name;
    const char* pruned_reason;
};
constexpr Slot kSlots[] = {
    {"eq", "Corrective EQ", "Sonora EQ", "0 dB, nothing to cut"},
    {"multiband", "Multiband", "Sonora Multiband", "no band swings: nothing to compress"},
    {"imager", "Imager", "Sonora Imager", "width 100 %, nothing to narrow"},
    {"mastering", "Mastering console", "Sonora Mastering Console", "the console always holds the ceiling"},
};

double value(const ProposalStep& s, const std::string& id, double fallback) {
    for (const auto& p : s.params)
        if (p.id == id) return p.value;
    return fallback;
}

void eq_lines(const ProposalStep& s, std::vector<std::string>& out) {
    int cuts = 0;
    double deepest = 0.0, deepest_hz = 0.0;
    for (int k = 1; k <= 4; ++k) {
        const std::string p = "bell" + std::to_string(k);
        if (value(s, p + "_on", 0.0) < 0.5) continue;
        ++cuts;
        const double g = value(s, p + "_gain", 0.0);
        if (g < deepest) {
            deepest = g;
            deepest_hz = value(s, p + "_freq", 0.0);
        }
    }
    out.push_back(fmt("%d cut%s", cuts, cuts == 1 ? "" : "s"));
    if (cuts > 0) out.push_back(fmt("deepest %.1f dB at %.0f Hz", deepest, deepest_hz));
    if (value(s, "hpf_on", 0.0) > 0.5) out.push_back(fmt("high-pass %.0f Hz", value(s, "hpf_freq", 25.0)));
    if (std::fabs(value(s, "output", 0.0)) > 0.05) out.push_back(fmt("output %+.1f dB", value(s, "output", 0.0)));
}

void multiband_lines(const ProposalStep& s, std::vector<std::string>& out) {
    out.push_back(value(s, "bands", 0.0) > 0.5 ? "4 bands" : "3 bands");
    double ratio = 1.0, threshold = 0.0;
    for (int b = 1; b <= 4; ++b) {
        const std::string p = "b" + std::to_string(b);
        const double r = value(s, p + "_ratio", 1.0);
        if (r > ratio) {
            ratio = r;
            threshold = value(s, p + "_threshold", 0.0);
        }
    }
    out.push_back(fmt("ratio up to %.1f:1", ratio));
    if (ratio > 1.0) out.push_back(fmt("threshold %.0f dB", threshold));
}

void imager_lines(const ProposalStep& s, std::vector<std::string>& out) {
    out.push_back(fmt("low width %.0f %%", value(s, "width_low", 100.0)));
    out.push_back(fmt("below %.0f Hz", value(s, "low_xover", 120.0)));
    out.push_back(fmt("mid %.0f %%, high %.0f %%", value(s, "width_mid", 100.0), value(s, "width_high", 100.0)));
}

void console_lines(const ProposalStep& s, std::vector<std::string>& out) {
    out.push_back(fmt("gain %+.1f dB", value(s, "gain", 0.0)));
    out.push_back(fmt("ceiling %.1f dBTP", value(s, "ceiling", 0.0)));
    out.push_back(fmt("shelves %+.1f / %+.1f dB", value(s, "low_gain", 0.0), value(s, "high_gain", 0.0)));
    out.push_back(fmt("saturator %.0f %%", value(s, "sat_mix", 0.0)));
}

std::vector<std::string> lines_for(const std::string& plugin, const ProposalStep& s) {
    std::vector<std::string> out;
    if (plugin == "eq") eq_lines(s, out);
    else if (plugin == "multiband") multiband_lines(s, out);
    else if (plugin == "imager") imager_lines(s, out);
    else console_lines(s, out);
    return out;
}

bool edited_step(const std::vector<std::string>& edited, std::size_t step) {
    const std::string prefix = std::to_string(step) + ":";
    return std::any_of(edited.begin(), edited.end(), [&](const std::string& k) { return k.rfind(prefix, 0) == 0; });
}

}  // namespace

std::vector<CardView> chain_cards(const ChainProposal& p, const std::vector<std::string>& edited, bool ghosted) {
    std::vector<CardView> out;
    for (const Slot& slot : kSlots) {
        CardView c;
        c.role = slot.role;
        c.name = slot.name;
        c.ghosted = ghosted;
        std::size_t index = 0;
        const ProposalStep* step = nullptr;
        for (std::size_t i = 0; i < p.steps.size(); ++i)
            if (p.steps[i].plugin_id == slot.plugin) {
                step = &p.steps[i];
                index = i;
            }
        if (!step) {
            c.pruned = true;
            c.pruned_text = std::string("Not needed: ") + slot.pruned_reason;
        } else {
            c.step = static_cast<int>(index);
            c.lines = lines_for(slot.plugin, *step);
            c.edited = edited_step(edited, index);
        }
        out.push_back(std::move(c));
    }
    return out;
}

}  // namespace sonora::ui_master
