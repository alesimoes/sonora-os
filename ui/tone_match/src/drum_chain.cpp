// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_tone_match/drum_chain.h"

#include <cstdio>

namespace sonora::ui_tone_match {

namespace {

const analyze::ProposalParam* find_param(const analyze::ProposalStep& s, const char* id) {
    for (const auto& p : s.params)
        if (p.id == id) return &p;
    return nullptr;
}

std::string fmt(const char* f, double v) {
    char b[48];
    std::snprintf(b, sizeof b, f, v);
    return b;
}

void fill_readouts(const analyze::ProposalStep& s, CardView& c) {
    if (s.plugin_id == "gate") {
        if (const auto* t = find_param(s, "threshold")) c.readout1 = "Threshold " + fmt("%.1f dB", t->value);
        if (const auto* r = find_param(s, "range")) c.readout2 = "Range " + fmt("%.1f dB", r->value);
    } else if (s.plugin_id == "transient") {
        if (const auto* a = find_param(s, "attack")) c.readout1 = "Attack " + fmt("%+.1f dB", a->value);
        if (const auto* u = find_param(s, "sustain")) c.readout2 = "Sustain " + fmt("%+.1f dB", u->value);
    } else if (s.plugin_id == "compressor") {
        if (const auto* t = find_param(s, "threshold")) c.readout1 = "Threshold " + fmt("%.1f dB", t->value);
        if (const auto* r = find_param(s, "ratio")) c.readout2 = "Ratio " + fmt("%.1f", r->value) + ":1";
    }
    // eq and saturator readouts are the guitar cards' own (build_cards).
}

}  // namespace

std::string drum_step_role(const analyze::ChainProposal& p, std::size_t index) {
    const std::string& id = p.steps[index].plugin_id;
    if (id == "gate") return "Gate";
    if (id == "transient") return "Transient";
    if (id == "compressor") return "Compressor";
    if (id == "saturator") return "Saturator";
    for (std::size_t i = 0; i < index; ++i)
        if (p.steps[i].plugin_id == "eq") return "Post EQ";
    return "Pre EQ";
}

std::vector<CardView> build_drum_cards(const analyze::ChainProposal& p, const std::vector<std::string>& edited) {
    std::vector<CardView> cards = build_cards(p, true, edited, {});
    for (auto& c : cards) {
        if (c.step < 0) continue;
        const std::size_t i = static_cast<std::size_t>(c.step);
        c.role = drum_step_role(p, i);
        fill_readouts(p.steps[i], c);
    }
    return cards;
}

std::string drum_apply_label(analyze::InstrumentClass cls) {
    return std::string("Tone Match: ") + analyze::instrument_class_name(cls);
}

}  // namespace sonora::ui_tone_match
