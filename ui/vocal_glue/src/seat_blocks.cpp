// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_vocal_glue/seat_blocks.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace sonora::ui_vocal_glue {

using analyze::ProposalStep;
using analyze::StepTarget;

namespace {

struct ParamSpec {
    const char* plugin;
    const char* id;
    const char* name;
    const char* unit;  // "", "Hz", "dB", "ms", "s", "%", ":1"
    double min, max;
    bool log;
    const char* choices;  // comma list, or null
};

// The descriptors' ranges (spec 3.1). The bed cut's three values are the
// plugin "cut".
constexpr ParamSpec kSpecs[] = {
    {"eq", "hpf_on", "High-pass", "", 0, 1, false, "off,on"},
    {"eq", "hpf_freq", "Frequency", "Hz", 10, 2000, true, nullptr},
    {"eq", "bell1_freq", "Frequency", "Hz", 20, 20000, true, nullptr},
    {"eq", "bell1_gain", "Gain", "dB", -24, 24, false, nullptr},
    {"eq", "bell1_q", "Q", "", 0.1, 18, true, nullptr},
    {"eq", "bell2_freq", "Frequency", "Hz", 20, 20000, true, nullptr},
    {"eq", "bell2_gain", "Gain", "dB", -24, 24, false, nullptr},
    {"eq", "bell2_q", "Q", "", 0.1, 18, true, nullptr},
    {"eq", "high_shelf_on", "Air shelf", "", 0, 1, false, "off,on"},
    {"eq", "high_shelf_freq", "Frequency", "Hz", 1000, 20000, true, nullptr},
    {"eq", "high_shelf_gain", "Gain", "dB", -24, 24, false, nullptr},
    {"eq", "high_shelf_q", "Q", "", 0.5, 1.5, false, nullptr},
    {"deesser", "frequency", "Frequency", "Hz", 2000, 16000, true, nullptr},
    {"deesser", "threshold", "Threshold", "dB", -60, 0, false, nullptr},
    {"deesser", "range", "Range", "dB", 0, 40, false, nullptr},
    {"deesser", "ratio", "Ratio", ":1", 1, 20, true, nullptr},
    {"compressor", "threshold", "Threshold", "dB", -60, 0, false, nullptr},
    {"compressor", "ratio", "Ratio", ":1", 1, 20, true, nullptr},
    {"compressor", "attack", "Attack", "ms", 0.05, 300, true, nullptr},
    {"compressor", "release", "Release", "ms", 5, 3000, true, nullptr},
    {"compressor", "makeup", "Make-up", "dB", -12, 24, false, nullptr},
    {"saturator", "drive", "Drive", "dB", 0, 36, false, nullptr},
    {"saturator", "mix", "Mix", "%", 0, 100, false, nullptr},
    {"reverb", "predelay", "Pre-delay", "ms", 0, 200, false, nullptr},
    {"reverb", "decay", "Decay", "s", 0.2, 20, true, nullptr},
    {"reverb", "size", "Size", "%", 0, 100, false, nullptr},
    {"reverb", "low_cut", "Low cut", "Hz", 20, 1000, true, nullptr},
    {"reverb", "high_cut", "High cut", "Hz", 1000, 20000, true, nullptr},
    {"delay", "time_l", "Time", "ms", 1, 2000, true, nullptr},
    {"delay", "feedback", "Feedback", "%", 0, 95, false, nullptr},
    {"delay", "hpf", "High-pass", "Hz", 20, 2000, true, nullptr},
    {"cut", "freq_hz", "Frequency", "Hz", 1000, 5000, true, nullptr},
    {"cut", "gain_db", "Gain", "dB", -3, 0, false, nullptr},
    {"cut", "q", "Q", "", 0.7, 4, true, nullptr},
};

const ParamSpec* find_spec(const std::string& plugin, const std::string& id) {
    for (const auto& s : kSpecs)
        if (plugin == s.plugin && id == s.id) return &s;
    return nullptr;
}

std::string fmt(const char* f, double v) {
    char b[64];
    std::snprintf(b, sizeof b, f, v);
    return b;
}

std::vector<std::string> split(const char* list) {
    std::vector<std::string> out;
    if (!list) return out;
    std::string cur;
    for (const char* c = list;; ++c) {
        if (*c == ',' || *c == '\0') {
            out.push_back(cur);
            cur.clear();
            if (*c == '\0') break;
        } else {
            cur += *c;
        }
    }
    return out;
}

CellParam make_cell(const ParamSpec& s, const std::string& key, double value) {
    CellParam c;
    c.key = key;
    c.name = s.name;
    c.value = value;
    c.min = s.min;
    c.max = s.max;
    c.log = s.log;
    c.unit = s.unit;
    c.labels = split(s.choices);
    c.choices = c.labels.empty() ? 0 : static_cast<int>(c.labels.size());
    c.default_value = std::min(s.max, std::max(s.min, value));
    return c;
}

// The values of a block as (id, value) pairs, whatever it maps to.
std::vector<analyze::ProposalParam> block_params(const analyze::VocalGlueProposal& p, const SeatBlock& b) {
    if (b.cut >= 0) {
        const auto& c = p.bed_cuts[static_cast<std::size_t>(b.cut)];
        return {{"freq_hz", c.freq_hz}, {"gain_db", c.gain_db}, {"q", c.q}};
    }
    return p.chain.steps[static_cast<std::size_t>(b.step)].params;
}

std::string block_plugin(const analyze::VocalGlueProposal& p, const SeatBlock& b) {
    return b.cut >= 0 ? "cut" : p.chain.steps[static_cast<std::size_t>(b.step)].plugin_id;
}

bool value_of(const std::vector<analyze::ProposalParam>& v, const char* id, double& out) {
    for (const auto& q : v)
        if (q.id == id) {
            out = q.value;
            return true;
        }
    return false;
}

struct Piece {
    const char* id;
    const char* format;  // one %f
};

std::string join_pieces(const std::vector<analyze::ProposalParam>& v, std::initializer_list<Piece> pieces) {
    std::string out;
    for (const auto& pc : pieces) {
        double x = 0.0;
        if (!value_of(v, pc.id, x)) continue;
        if (!out.empty()) out += "   ";
        out += fmt(pc.format, x);
    }
    return out;
}

std::string section_of(const std::string& plugin, const std::string& id) {
    if (plugin != "eq") return {};
    if (id.rfind("hpf_", 0) == 0) return "High-pass";
    if (id.rfind("bell1_", 0) == 0) return "Bell 1";
    if (id.rfind("bell2_", 0) == 0) return "Bell 2";
    if (id.rfind("high_shelf_", 0) == 0) return "Air shelf";
    return {};
}

}  // namespace

const char* block_group_id(BlockGroup g) noexcept {
    switch (g) {
    case BlockGroup::Vocal: return "vocal";
    case BlockGroup::Sends: return "sends";
    case BlockGroup::Cuts: return "cuts";
    case BlockGroup::Duck: return "duck";
    }
    return "vocal";
}

const char* block_group_title(BlockGroup g) noexcept {
    switch (g) {
    case BlockGroup::Vocal: return "VOCAL CHAIN";
    case BlockGroup::Sends: return "SENDS (new aux returns)";
    case BlockGroup::Cuts: return "BED CUTS (at most 3, each 3 dB or less)";
    case BlockGroup::Duck: return "BUS DUCKING (off by default)";
    }
    return "";
}

std::string plugin_display_name(const std::string& id) {
    if (id == "eq") return "EQ";
    if (id == "deesser") return "De-esser";
    if (id == "compressor") return "Compressor";
    if (id == "saturator") return "Saturator";
    if (id == "vocal_balance") return "Vocal balance";
    if (id == "reverb") return "Reverb";
    if (id == "delay") return "Delay";
    return id;
}

std::vector<SeatBlock> build_blocks(const analyze::VocalGlueProposal& p) {
    std::vector<SeatBlock> out;
    std::vector<std::string> seen;
    for (std::size_t i = 0; i < p.chain.steps.size(); ++i) {
        const ProposalStep& s = p.chain.steps[i];
        SeatBlock b;
        b.step = static_cast<int>(i);
        std::string base;
        if (s.target == StepTarget::Track) {
            b.group = BlockGroup::Vocal;
            base = s.plugin_id;
            b.optional = s.plugin_id == "vocal_balance";
        } else if (s.target == StepTarget::NewAux) {
            b.group = BlockGroup::Sends;
            base = "aux." + s.plugin_id;
            b.optional = s.plugin_id == "delay";
        } else {
            b.group = BlockGroup::Duck;
            base = "bus.duck";
            b.optional = true;
        }
        b.id = base;
        for (int n = 2; std::find(seen.begin(), seen.end(), b.id) != seen.end(); ++n) b.id = base + "." + std::to_string(n);
        seen.push_back(b.id);
        b.checked = !b.optional;
        out.push_back(b);
    }
    for (std::size_t i = 0; i < p.bed_cuts.size(); ++i) {
        SeatBlock b;
        b.id = "cut." + std::to_string(i + 1);
        b.group = BlockGroup::Cuts;
        b.cut = static_cast<int>(i);
        out.push_back(b);
    }
    // Display order: the groups as the spec lists them.
    std::stable_sort(out.begin(), out.end(),
                     [](const SeatBlock& a, const SeatBlock& b) { return static_cast<int>(a.group) < static_cast<int>(b.group); });
    return out;
}

std::string block_summary(const analyze::VocalGlueProposal& p, const SeatBlock& b) {
    const auto v = block_params(p, b);
    const std::string plugin = block_plugin(p, b);
    std::string s;
    if (plugin == "eq")
        s = join_pieces(v, {{"hpf_freq", "HPF %.0f Hz"}, {"bell1_gain", "Bell 1 %+.1f dB"}, {"bell2_gain", "Bell 2 %+.1f dB"},
                            {"high_shelf_gain", "Air %+.1f dB"}});
    else if (plugin == "deesser")
        s = join_pieces(v, {{"frequency", "%.0f Hz"}, {"threshold", "%.1f dB"}, {"range", "range %.1f dB"}});
    else if (plugin == "compressor")
        s = join_pieces(v, {{"threshold", "%.1f dB"}, {"ratio", "%.1f:1"}, {"attack", "att %.0f ms"}, {"release", "rel %.0f ms"}});
    else if (plugin == "saturator") s = join_pieces(v, {{"drive", "drive %.1f dB"}, {"mix", "mix %.0f %%"}});
    else if (plugin == "reverb") s = join_pieces(v, {{"predelay", "pre-delay %.0f ms"}, {"decay", "decay %.1f s"}});
    else if (plugin == "delay") s = join_pieces(v, {{"time_l", "%.0f ms"}, {"feedback", "feedback %.0f %%"}});
    else if (plugin == "cut") s = join_pieces(v, {{"freq_hz", "bell %.0f Hz"}, {"gain_db", "%+.1f dB"}, {"q", "Q %.1f"}});
    if (b.step >= 0 && p.chain.steps[static_cast<std::size_t>(b.step)].send_db) {
        if (!s.empty()) s += "   ";
        s += fmt("send %.1f dB", *p.chain.steps[static_cast<std::size_t>(b.step)].send_db);
    }
    if (s.empty() && b.optional) s = "(optional)";
    return s;
}

std::vector<CellSection> block_sections(const analyze::VocalGlueProposal& p, const SeatBlock& b) {
    const std::string plugin = block_plugin(p, b);
    std::vector<CellSection> out;
    for (const auto& q : block_params(p, b)) {
        const ParamSpec* sp = find_spec(plugin, q.id);
        if (!sp) continue;
        const std::string name = section_of(plugin, q.id);
        auto it = std::find_if(out.begin(), out.end(), [&](const CellSection& s) { return s.name == name; });
        if (it == out.end()) {
            out.push_back({name, {}});
            it = out.end() - 1;
        }
        it->params.push_back(make_cell(*sp, q.id, q.value));
    }
    return out;
}

bool edit_block_param(analyze::VocalGlueProposal& p, const SeatBlock& b, const std::string& key, double value) {
    const ParamSpec* sp = find_spec(block_plugin(p, b), key);
    if (!sp || !std::isfinite(value)) return false;
    double v = std::min(sp->max, std::max(sp->min, value));
    if (sp->choices) v = std::round(v);
    if (b.cut >= 0) {
        auto& c = p.bed_cuts[static_cast<std::size_t>(b.cut)];
        if (key == "freq_hz") c.freq_hz = v;
        else if (key == "gain_db") c.gain_db = v;
        else c.q = v;
        return true;
    }
    for (auto& q : p.chain.steps[static_cast<std::size_t>(b.step)].params)
        if (q.id == key) {
            q.value = v;
            return true;
        }
    return false;
}

std::string format_value(const CellParam& p, double v) {
    if (p.choices > 1) {
        const int i = static_cast<int>(std::lround(v));
        if (i >= 0 && i < static_cast<int>(p.labels.size())) return p.labels[static_cast<std::size_t>(i)];
    }
    if (p.unit == "Hz") return fmt("%.0f Hz", v);
    if (p.unit == "dB") return fmt("%.1f dB", v);
    if (p.unit == "ms") return fmt("%.1f ms", v);
    if (p.unit == "s") return fmt("%.2f s", v);
    if (p.unit == "%") return fmt("%.0f %%", v);
    if (p.unit == ":1") return fmt("%.1f:1", v);
    return fmt("%.2f", v);
}

}  // namespace sonora::ui_vocal_glue
