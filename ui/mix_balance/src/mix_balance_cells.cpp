// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_mix_balance/mix_balance_cells.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>


namespace sonora::ui_mix_balance {

namespace {

struct Spec {
    std::string group;
    std::string name;
    double min = 0.0, max = 1.0;
    bool log = false;
    int choices = 0;
    std::string unit;
    double fixed_default = 0.0;
    bool has_default = false;
};

// "bell2_gain" -> ("bell", 2, "gain"); "b3_ratio" -> ("b", 3, "ratio");
// "low_shelf_gain" -> ("low_shelf", 0, "gain").
bool split_id(const std::string& id, std::string& family, int& n, std::string& what) {
    const std::size_t us = id.rfind('_');
    if (us == std::string::npos || us + 1 >= id.size()) return false;
    what = id.substr(us + 1);
    std::string head = id.substr(0, us);
    n = 0;
    if (!head.empty() && std::isdigit(static_cast<unsigned char>(head.back()))) {
        n = head.back() - '0';
        head.pop_back();
    }
    family = head;
    return true;
}

bool eq_spec(const std::string& family, int n, const std::string& what, bool bus, const analyze::MixLimits& lim,
             Spec& s) {
    const double lo = bus ? -lim.bus_eq_db : -lim.track_cut_db;
    const double hi = bus ? lim.bus_eq_db : lim.track_boost_db;
    std::string group;
    if (family == "bell" && n >= 1 && n <= 4) group = "Bell " + std::to_string(n);
    else if (family == "low_shelf") group = "Low shelf";
    else if (family == "high_shelf") group = "High shelf";
    else if (family == "hpf") group = "High-pass";
    else return false;
    s.group = group;
    if (what == "freq" && family != "hpf") {
        s.name = "Freq";
        s.min = 20.0;
        s.max = 20000.0;
        s.log = true;
        s.unit = "Hz";
    } else if (what == "freq") {
        s.name = "Freq";
        s.min = 10.0;
        s.max = 2000.0;
        s.log = true;
        s.unit = "Hz";
    } else if (what == "gain" && family != "hpf") {
        s.name = "Gain";
        s.min = lo;
        s.max = hi;
        s.unit = "dB";
        s.fixed_default = 0.0;
        s.has_default = true;
    } else if (what == "q" && family == "bell") {
        s.name = "Q";
        s.min = 0.1;
        s.max = 18.0;
        s.log = true;
    } else if (what == "on") {
        s.name = "On";
        s.min = 0.0;
        s.max = 1.0;
        s.choices = 2;
    } else {
        return false;
    }
    return true;
}

bool multiband_spec(const std::string& family, int n, const std::string& what, const analyze::MixLimits& lim,
                    Spec& s) {
    if (family != "b" || n < 1 || n > 4) return false;
    s.group = "Band " + std::to_string(n);
    if (what == "threshold") {
        s.name = "Threshold";
        s.min = -60.0;
        s.max = 0.0;
        s.unit = "dB";
    } else if (what == "ratio") {
        s.name = "Ratio";
        s.min = 1.0;
        s.max = lim.multiband_ratio;
        s.log = true;
        s.unit = ":1";
        s.fixed_default = 1.0;
        s.has_default = true;
    } else if (what == "attack") {
        s.name = "Attack";
        s.min = 0.05;
        s.max = 300.0;
        s.log = true;
        s.unit = "ms";
    } else if (what == "release") {
        s.name = "Release";
        s.min = 5.0;
        s.max = 3000.0;
        s.log = true;
        s.unit = "ms";
    } else if (what == "makeup") {
        s.name = "Make-up";
        s.min = -lim.multiband_makeup_db;
        s.max = lim.multiband_makeup_db;
        s.unit = "dB";
        s.fixed_default = 0.0;
        s.has_default = true;
    } else {
        return false;
    }
    return true;
}

bool find_spec(const std::string& plugin_id, const std::string& param_id, bool bus, const analyze::MixLimits& lim,
               Spec& s) {
    std::string family, what;
    int n = 0;
    if (!split_id(param_id, family, n, what)) return false;
    if (plugin_id == "eq") return eq_spec(family, n, what, bus, lim, s);
    if (plugin_id == "multiband") return multiband_spec(family, n, what, lim, s);
    return false;
}

}  // namespace

std::string cell_key(const std::string& strip, std::size_t step, const std::string& param_id) {
    return strip + "#" + std::to_string(step) + ":" + param_id;
}

bool split_cell_key(const std::string& key, std::string& strip, std::size_t& step, std::string& param_id) {
    const std::size_t hash = key.find('#');
    const std::size_t colon = key.find(':', hash == std::string::npos ? 0 : hash);
    if (hash == std::string::npos || colon == std::string::npos || colon + 1 >= key.size()) return false;
    char* end = nullptr;
    const std::string n = key.substr(hash + 1, colon - hash - 1);
    const unsigned long v = std::strtoul(n.c_str(), &end, 10);
    if (n.empty() || *end != '\0') return false;
    strip = key.substr(0, hash);
    step = static_cast<std::size_t>(v);
    param_id = key.substr(colon + 1);
    return true;
}

double clamp_param(const std::string& plugin_id, const std::string& param_id, bool bus,
                   const analyze::MixLimits& lim, double value) {
    Spec s;
    if (!find_spec(plugin_id, param_id, bus, lim, s)) return value;
    return std::min(s.max, std::max(s.min, value));
}

bool make_cell(const std::string& plugin_id, const std::string& param_id, bool bus, const analyze::MixLimits& lim,
               double value, CellParam& out) {
    Spec s;
    if (!find_spec(plugin_id, param_id, bus, lim, s)) return false;
    CellParam c;
    c.key = param_id;
    c.name = s.name;
    c.min = s.min;
    c.max = s.max;
    c.log = s.log;
    c.choices = s.choices;
    c.unit = s.unit == ":1" || s.unit == "ms" ? std::string() : s.unit;
    if (s.choices > 1) c.labels = {"Off", "On"};
    c.value = std::min(s.max, std::max(s.min, value));
    c.default_value = s.has_default ? s.fixed_default : c.value;
    out = std::move(c);
    return true;
}

std::vector<CellSection> build_step_sections(const analyze::ProposalStep& step, const std::string& strip,
                                             std::size_t index, bool bus, const analyze::MixLimits& lim) {
    std::vector<CellSection> out;
    for (const auto& q : step.params) {
        Spec s;
        CellParam cell;
        if (!find_spec(step.plugin_id, q.id, bus, lim, s) || !make_cell(step.plugin_id, q.id, bus, lim, q.value, cell))
            continue;
        cell.key = cell_key(strip, index, q.id);
        auto it = std::find_if(out.begin(), out.end(), [&](const CellSection& c) { return c.name == s.group; });
        if (it == out.end()) {
            out.push_back({s.group, {}});
            it = out.end() - 1;
        }
        it->params.push_back(std::move(cell));
    }
    return out;
}

std::string step_title(const std::string& plugin_id) { return plugin_id == "multiband" ? "Multiband" : "EQ"; }

namespace {

std::string plain(const char* fmt, double v) {
    char b[48];
    std::snprintf(b, sizeof b, fmt, v);
    return b;
}

}  // namespace

void step_summary(const analyze::ProposalStep& s, std::string& line1, std::string& line2) {
    line1.clear();
    line2.clear();
    // Active gain bands (eq) or the highest ratio (multiband): the card's two lines.
    if (s.plugin_id == "eq") {
        int n = 0;
        for (const auto& p : s.params)
            if (p.id.size() > 5 && p.id.compare(p.id.size() - 5, 5, "_gain") == 0 && p.value != 0.0) {
                std::string& l = n < 1 ? line1 : line2;
                if (n < 2) l = plain("%+.1f dB", p.value);
                ++n;
            }
        for (const auto& p : s.params)
            if (p.id == "hpf_freq") line2 = line2.empty() ? plain("HPF %.0f Hz", p.value) : line2;
        return;
    }
    double top = 1.0;
    for (const auto& p : s.params)
        if (p.id.size() > 6 && p.id.compare(p.id.size() - 6, 6, "_ratio") == 0) top = std::max(top, p.value);
    line1 = "4 bands";
    line2 = plain("up to %.1f:1", top);
}

}  // namespace sonora::ui_mix_balance
