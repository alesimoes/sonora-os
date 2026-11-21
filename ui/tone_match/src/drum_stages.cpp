// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_tone_match/drum_stages.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace sonora::ui_tone_match {

namespace td = sonora::tonematch_drum;

namespace {

struct Stage {
    const char* role;
    const char* name;  // our own plugin names, no brand
    std::vector<td::Param> params;
};

const std::vector<Stage>& stages() {
    using P = td::Param;
    static const std::vector<Stage> s = {
        {"Gate", "Gate", {P::GateThresholdDb, P::GateRangeDb, P::GateReleaseMs}},
        {"Transient", "Transient", {P::TransientAttackDb, P::TransientSustainDb}},
        {"Compressor", "Compressor", {P::CompThresholdDb, P::CompRatio, P::CompAttackMs, P::CompReleaseMs}},
        {"EQ", "Four-bell EQ",
         {P::Eq1FreqHz, P::Eq1GainDb, P::Eq2FreqHz, P::Eq2GainDb, P::Eq3FreqHz, P::Eq3GainDb, P::Eq4FreqHz,
          P::Eq4GainDb}},
        {"Saturator", "Saturator", {P::SatDriveDb}},
    };
    return s;
}

std::string fmt(const char* f, double v) {
    char b[48];
    std::snprintf(b, sizeof b, f, v);
    return b;
}

bool ends(const std::string& s, const char* suffix) {
    const std::size_t n = std::strlen(suffix);
    return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
}

std::string readout(td::Param p, const td::PluginState& st) {
    const char* id = td::spec(p).id;
    if (p == td::Param::GateThresholdDb && st.at(p) <= td::spec(p).min + 0.5f) return "off";
    return format_drum_param(id, st.at(p));
}

std::string label_of(td::Param p) {
    static const std::pair<td::Param, const char*> names[] = {
        {td::Param::GateThresholdDb, "Threshold"}, {td::Param::GateRangeDb, "Range"},
        {td::Param::GateReleaseMs, "Release"},     {td::Param::TransientAttackDb, "Attack"},
        {td::Param::TransientSustainDb, "Sustain"}, {td::Param::CompThresholdDb, "Threshold"},
        {td::Param::CompRatio, "Ratio"},           {td::Param::CompAttackMs, "Attack"},
        {td::Param::CompReleaseMs, "Release"},     {td::Param::SatDriveDb, "Drive"},
    };
    for (const auto& n : names)
        if (n.first == p) return n.second;
    const std::string id = td::spec(p).id;  // eqN_freq_hz / eqN_gain_db
    const std::size_t at = id.find("eq");
    const std::string band = at == std::string::npos ? id : "Band " + id.substr(at + 2, 1);
    return band + (id.find("freq") != std::string::npos ? " frequency" : " gain");
}

bool changed(const td::PluginState& st, td::Param p) {
    return std::fabs(st.at(p) - td::spec(p).def) > 1e-4f;
}

// The EQ card shows the band with the largest gain: its frequency and gain.
void fill_eq(DrumStageCardView& c, const td::PluginState& st) {
    using P = td::Param;
    const P gains[] = {P::Eq1GainDb, P::Eq2GainDb, P::Eq3GainDb, P::Eq4GainDb};
    std::size_t best = 0;
    for (std::size_t i = 1; i < 4; ++i)
        if (std::fabs(st.at(gains[i])) > std::fabs(st.at(gains[best]))) best = i;
    const P freq = static_cast<P>(static_cast<std::size_t>(P::Eq1FreqHz) + 2 * best);
    c.readout1 = format_drum_param(td::spec(freq).id, st.at(freq));
    c.readout2 = format_drum_param(td::spec(gains[best]).id, st.at(gains[best]));
}

}  // namespace

std::string format_drum_param(const std::string& id, double v) {
    if (ends(id, "_hz")) return v >= 1000.0 ? fmt("%.1f kHz", v / 1000.0) : fmt("%.0f Hz", v);
    if (ends(id, "_ms")) return v >= 100.0 ? fmt("%.0f ms", v) : fmt("%.1f ms", v);
    if (ends(id, "_db")) return fmt("%+.1f dB", v);
    if (id.find("ratio") != std::string::npos) return fmt("%.1f:1", v);
    return fmt("%.2f", v);
}

std::vector<std::string> shape_card_param_ids(std::size_t card) {
    std::vector<std::string> out;
    if (card < stages().size())
        for (td::Param p : stages()[card].params) out.push_back(td::spec(p).id);
    return out;
}

std::vector<DrumStageCardView> build_shape_cards(const td::PluginState& st, const std::vector<std::string>& edited) {
    std::vector<DrumStageCardView> out;
    for (const Stage& s : stages()) {
        DrumStageCardView c;
        c.role = s.role;
        c.name = s.name;
        bool any = false;
        for (td::Param p : s.params) {
            any = any || changed(st, p);
            const std::string id = td::spec(p).id;
            c.edited = c.edited || std::find(edited.begin(), edited.end(), id) != edited.end();
        }
        if (std::strcmp(s.role, "EQ") == 0) fill_eq(c, st);
        else {
            c.readout1 = label_of(s.params[0]) + " " + readout(s.params[0], st);
            if (s.params.size() > 1) c.readout2 = label_of(s.params[1]) + " " + readout(s.params[1], st);
        }
        c.ghost = !any;
        if (c.ghost) c.ghost_text = "No change";
        out.push_back(std::move(c));
    }
    return out;
}

DrumStageCardView build_timbre_card(const td::PluginState* st, bool nc) {
    DrumStageCardView c;
    c.role = "TIMBRE (neural)";
    if (st == nullptr || !st->has_timbre) {
        c.name = "not fitted";
        c.ghost = true;
        c.ghost_text = "Not fitted: Shape only.";
        return c;
    }
    // The architecture is ours to name; a model's own name comes from its
    // manifest, which the report does not carry, and is never read from a file name.
    c.name = st->timbre.architecture == tonematch::Architecture::Lstm ? "LSTM model" : "Feather WaveNet";
    c.readout1 = "Amount " + fmt("%.0f %%", 100.0 * double(st->at(td::Param::ShapeAmount)));
    const bool eco = static_cast<int>(st->at(td::Param::TimbreVariant)) == 3;
    c.readout2 = std::string("Eco ") + (eco ? "on" : "off");
    c.nc_tag = nc;
    return c;
}

DrumStageCardView build_voice_card() {
    DrumStageCardView c;
    c.role = "VOICE";
    c.name = "reserved";
    c.readout1 = "pending owner decision";
    c.readout2 = "Shape and Timbre do not depend on it.";
    c.ghost = true;
    c.disabled = true;
    c.focusable = false;
    c.tooltip =
        "Voice is a blend of a synthesised hit, not a replacement. It waits for the owner's decision "
        "(plan ai.tone_match_drums_neural section 1.4).";
    return c;
}

std::vector<CellSection> build_shape_cells(const td::PluginState& st, std::size_t card) {
    std::vector<CellSection> out;
    if (card >= stages().size()) return out;
    CellSection sec;
    for (td::Param p : stages()[card].params) {
        const td::ParamSpec& sp = td::spec(p);
        const std::string id = sp.id;
        CellParam c;
        c.key = id;
        c.name = label_of(p);
        c.value = st.at(p);
        c.min = sp.min;
        c.max = sp.max;
        c.log = ends(id, "_hz") || id.find("ratio") != std::string::npos || (ends(id, "_ms") && sp.min > 0.0f);
        c.default_value = sp.def;
        c.unit = ends(id, "_hz") ? "Hz" : ends(id, "_ms") ? "ms" : ends(id, "_db") ? "dB" : "";
        sec.params.push_back(std::move(c));
    }
    // Four-bell EQ: one section per bell, like the insert panel's own EQ.
    if (card == 3) {
        for (std::size_t b = 0; b < 4; ++b) {
            CellSection bell;
            bell.name = "Bell " + std::to_string(b + 1);
            bell.params = {sec.params[2 * b], sec.params[2 * b + 1]};
            out.push_back(std::move(bell));
        }
        return out;
    }
    out.push_back(std::move(sec));
    return out;
}

}  // namespace sonora::ui_tone_match
