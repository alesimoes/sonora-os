// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_tone_match/tone_params.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace sonora::ui_tone_match {

namespace tmc = sonora::tonematch;

namespace {

// Where each parameter sits in the panel: group and display name, by contract id.
struct Placement {
    tmc::Param param;
    const char* group;
    const char* name;
};

constexpr Placement kLayout[] = {
    {tmc::Param::InputDb, "Input and gate", "Input"},
    {tmc::Param::GateThresholdDb, "Input and gate", "Gate"},
    {tmc::Param::ModelVariant, "Model", "Model"},
    {tmc::Param::CabIr, "Model", "Cab IR"},
    {tmc::Param::EqLowDb, "Trim EQ", "Low"},
    {tmc::Param::EqLowMidDb, "Trim EQ", "Low mid"},
    {tmc::Param::EqHighMidDb, "Trim EQ", "High mid"},
    {tmc::Param::EqHighDb, "Trim EQ", "High"},
    {tmc::Param::OutputDb, "Level", "Output"},
    {tmc::Param::Mix, "Level", "Mix"},
};

std::string plain(const char* f, double v) {
    char b[48];
    std::snprintf(b, sizeof b, f, v);
    return b;
}

CellParam cell_of(const Placement& pl, float value) {
    const tmc::ParamSpec& sp = tmc::spec(pl.param);
    CellParam c;
    c.key = sp.id;
    c.name = pl.name;
    c.value = value;
    c.min = sp.min;
    c.max = sp.max;
    c.default_value = sp.def;
    if (pl.param == tmc::Param::ModelVariant) {
        c.choices = 3;
        c.labels = {"Auto", "Full", "Eco"};
    } else if (pl.param == tmc::Param::CabIr) {
        c.choices = 2;
        c.labels = {"Off", "On"};
    } else {
        c.unit = pl.param == tmc::Param::Mix ? "%" : "dB";
    }
    return c;
}

}  // namespace

ToneValues tone_defaults() {
    ToneValues v{};
    for (std::size_t i = 0; i < tmc::kParamCount; ++i) v[i] = tmc::param_specs()[i].def;
    return v;
}

std::vector<CellSection> tone_sections(const ToneValues& values) {
    std::vector<CellSection> out;
    for (const Placement& pl : kLayout) {
        if (out.empty() || out.back().name != pl.group) out.push_back({pl.group, {}});
        out.back().params.push_back(cell_of(pl, values[static_cast<std::size_t>(pl.param)]));
    }
    return out;
}

std::string tone_text(const CellParam& p, double value) {
    if (p.choices > 1) {
        const long i = std::lround(value);
        if (i >= 0 && i < static_cast<long>(p.labels.size())) return p.labels[static_cast<std::size_t>(i)];
        return plain("%.0f", value);
    }
    // The gate's floor is "no gate" in the plugin; -96.0 dB would read as a threshold.
    if (p.key == tmc::spec(tmc::Param::GateThresholdDb).id && value <= p.min + 1e-6) return "Off";
    if (p.key == tmc::spec(tmc::Param::Mix).id) return plain("%.0f %%", value * 100.0);
    return plain("%.1f dB", value);
}

int tone_index(const std::string& id) {
    for (std::size_t i = 0; i < tmc::kParamCount; ++i)
        if (id == tmc::param_specs()[i].id) return static_cast<int>(i);
    return -1;
}

bool tone_clamp(const std::string& id, double& value) {
    const int i = tone_index(id);
    if (i < 0 || !std::isfinite(value)) return false;
    const tmc::ParamSpec& sp = tmc::param_specs()[static_cast<std::size_t>(i)];
    value = std::clamp(value, static_cast<double>(sp.min), static_cast<double>(sp.max));
    if (sp.stepped) value = std::round(value);
    return true;
}

}  // namespace sonora::ui_tone_match
