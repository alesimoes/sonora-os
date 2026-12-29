// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/analyze/tonematch_report.h"
#include "sonora/ui_tone_match/tone_match_chain.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace sonora::ui_tone_match {

namespace {

struct Label {
    const char* id;
    const char* name;
    const char* unit;
    double fallback;
    const char* choices;  // comma list, or null
};

// The descriptors' own names and units (plugins/native/<id>/src). The eq's
// bell ids are matched by their suffix.
constexpr Label kLabels[] = {
    {"drive", "Drive", "dB", 12.0, nullptr},
    {"shape", "Shape", "", 0.0, "soft,warm,hard"},
    {"mode", "Mode", "", 0.0, "saturate,exciter"},
    {"focus", "Focus", "Hz", 3000.0, nullptr},
    {"tone", "Tone", "dB", 0.0, nullptr},
    {"input", "Input", "dB", 0.0, nullptr},
};

// The drum chain's gate, transient shaper and compressor (ADR-0325 §3): the
// same ids mean different things per plugin, so the plugin is part of the key.
struct PluginLabel {
    const char* plugin;
    const char* id;
    const char* name;
    const char* unit;
    double fallback;  // the neutral setting: what a reset goes back to
};

constexpr PluginLabel kPluginLabels[] = {
    {"gate", "threshold", "Threshold", "dB", -80.0},      {"gate", "range", "Range", "dB", 0.0},
    {"gate", "attack", "Attack", "ms", 1.0},              {"gate", "hold", "Hold", "ms", 50.0},
    {"gate", "release", "Release", "ms", 100.0},          {"transient", "attack", "Attack", "dB", 0.0},
    {"transient", "sustain", "Sustain", "dB", 0.0},       {"compressor", "threshold", "Threshold", "dB", 0.0},
    {"compressor", "ratio", "Ratio", "", 1.0},            {"compressor", "attack", "Attack", "ms", 10.0},
    {"compressor", "release", "Release", "ms", 100.0},
};

const PluginLabel* find_plugin_label(const std::string& plugin, const std::string& id) {
    for (const auto& l : kPluginLabels)
        if (plugin == l.plugin && id == l.id) return &l;
    return nullptr;
}

std::vector<std::string> split_labels(const char* list) {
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

// "bell3_freq" -> 3, else 0.
int bell_number(const std::string& id) {
    if (id.size() > 5 && id.compare(0, 4, "bell") == 0 && id[4] >= '1' && id[4] <= '9') return id[4] - '0';
    return 0;
}

bool ends_with(const std::string& s, const char* suffix) {
    const std::string x(suffix);
    return s.size() >= x.size() && s.compare(s.size() - x.size(), x.size(), x) == 0;
}

const analyze::SearchParam* find_search_param(const analyze::InstrumentProfile& profile,
                                              const std::string& plugin, const std::string& id) {
    for (const auto& p : profile.params)
        if (p.plugin_id == plugin && p.param_id == id) return &p;
    return nullptr;
}

bool make_cell(const analyze::InstrumentProfile& profile, const std::string& plugin,
               const analyze::ProposalParam& q, CellParam& out) {
    const analyze::SearchParam* sp = find_search_param(profile, plugin, q.id);
    if (!sp) return false;
    out.key = q.id;
    out.value = q.value;
    out.min = sp->min;
    out.max = sp->max;
    out.log = sp->log;
    out.choices = sp->choices;
    const int bell = bell_number(q.id);
    if (bell > 0) {
        const bool freq = ends_with(q.id, "_freq");
        out.name = freq ? "Frequency" : "Gain";
        out.unit = freq ? "Hz" : "dB";
        out.default_value = freq ? std::sqrt(sp->min * sp->max) : 0.0;
        return true;
    }
    for (const auto& l : kLabels) {
        if (q.id != l.id) continue;
        out.name = l.name;
        out.unit = l.unit;
        out.default_value = l.fallback;
        out.labels = split_labels(l.choices);
        return true;
    }
    if (const PluginLabel* l = find_plugin_label(plugin, q.id)) {
        out.name = l->name;
        out.unit = l->unit;
        out.default_value = std::min(std::max(l->fallback, sp->min), sp->max);
        return true;
    }
    out.name = q.id;
    out.default_value = sp->min;
    return true;
}

const analyze::ProposalParam* find_param(const analyze::ProposalStep& s, const char* id) {
    for (const auto& p : s.params)
        if (p.id == id) return &p;
    return nullptr;
}

std::string signed_db(double v) {
    char b[40];
    std::snprintf(b, sizeof b, "%+.1f dB", v);
    return b;
}

std::string plain(const char* fmt, double v) {
    char b[48];
    std::snprintf(b, sizeof b, fmt, v);
    return b;
}

void saturator_readouts(const analyze::ProposalStep& s, CardView& c) {
    if (const auto* d = find_param(s, "drive")) c.readout1 = "Drive " + plain("%.1f dB", d->value);
    if (const auto* sh = find_param(s, "shape")) {
        static const char* const names[] = {"soft", "warm", "hard"};
        const int i = static_cast<int>(std::lround(sh->value));
        if (i >= 0 && i < 3) c.readout2 = std::string("Shape ") + names[i];
    }
}

// The two bells that move the sound most: largest |gain|, shown as
// "250 Hz  +3.0 dB".
void eq_readouts(const analyze::ProposalStep& s, CardView& c) {
    struct Bell {
        double freq = 0.0, gain = 0.0;
        bool have_f = false, have_g = false;
    } bells[10];
    for (const auto& p : s.params) {
        const int n = bell_number(p.id);
        if (n <= 0) continue;
        if (ends_with(p.id, "_freq")) bells[n].freq = p.value, bells[n].have_f = true;
        if (ends_with(p.id, "_gain")) bells[n].gain = p.value, bells[n].have_g = true;
    }
    std::vector<int> order;
    for (int n = 1; n <= 9; ++n)
        if (bells[n].have_f && bells[n].have_g) order.push_back(n);
    std::stable_sort(order.begin(), order.end(),
                     [&](int a, int b) { return std::fabs(bells[a].gain) > std::fabs(bells[b].gain); });
    auto text = [&](int n) { return plain("%.0f Hz", bells[n].freq) + "  " + signed_db(bells[n].gain); };
    if (!order.empty()) c.readout1 = text(order[0]);
    if (order.size() > 1) c.readout2 = text(order[1]);
}

CardView card_of(const analyze::ChainProposal& p, std::size_t i, const std::vector<std::string>& edited,
                 const NcProbe& nc) {
    const analyze::ProposalStep& s = p.steps[i];
    CardView c;
    c.step = static_cast<int>(i);
    c.role = step_role(p, i);
    c.name = step_plugin_name(s.plugin_id);
    if (analyze::cabinet_step(s)) {
        c.name = s.ir_id.empty() ? std::string("Cabinet") : s.ir_id;
    } else if (s.plugin_id == "saturator") saturator_readouts(s, c);
    else if (s.plugin_id == "eq") eq_readouts(s, c);
    else if (s.plugin_id == "amp") {
        if (const auto* in = find_param(s, "input")) c.readout1 = "Input " + signed_db(in->value);
        if (!s.capture_id.empty()) c.name = s.capture_id;  // verbatim
        c.nc_tag = nc && !s.capture_id.empty() && nc("capture", s.capture_id);
    } else if (s.plugin_id == "cab") {
        c.name = s.ir_id.empty() ? std::string("No IR") : s.ir_id;
    }
    const std::string prefix = std::to_string(i) + ":";
    for (const auto& e : edited)
        if (e.compare(0, prefix.size(), prefix) == 0) c.edited = true;
    return c;
}

}  // namespace

std::string edit_key(std::size_t step, const std::string& param_id) {
    return std::to_string(step) + ":" + param_id;
}

std::string step_plugin_name(const std::string& plugin_id) {
    if (plugin_id == "eq") return "Equalizer";
    if (plugin_id == "saturator") return "Saturator";
    if (plugin_id == "amp") return "Amp";
    if (plugin_id == "cab") return "Cabinet";
    if (plugin_id == "gate") return "Gate";
    if (plugin_id == "transient") return "Transient shaper";
    if (plugin_id == "compressor") return "Compressor";
    if (plugin_id == "tonematch") return "Tone Match";
    return plugin_id;
}

std::string step_role(const analyze::ChainProposal& p, std::size_t index) {
    const std::string& id = p.steps[index].plugin_id;
    if (analyze::cabinet_step(p.steps[index])) return "Cab";
    if (id == "saturator") return "Saturator";
    if (id == "amp") return "Amp";
    if (id == "cab") return "Cab";
    // The first step of the chain, when it is an eq, is the pre-EQ; any
    // later eq is the post-EQ.
    return index == 0 ? "Pre EQ" : "Post EQ";
}

std::vector<CardView> build_cards(const analyze::ChainProposal& p, bool captures_installed,
                                  const std::vector<std::string>& edited, const NcProbe& nc) {
    bool has_amp = false;
    for (const auto& s : p.steps) has_amp = has_amp || (s.plugin_id == "amp" && !analyze::cabinet_step(s));
    // The ghost keeps the chain's shape visible: it sits where the amp
    // would, before the cab or the post-EQ, else at the end.
    std::size_t ghost_at = p.steps.size();
    for (std::size_t i = 0; i < p.steps.size(); ++i)
        if (p.steps[i].plugin_id == "cab" || analyze::cabinet_step(p.steps[i]) ||
            (p.steps[i].plugin_id == "eq" && i > 0)) {
            ghost_at = i;
            break;
        }
    const bool ghost = !captures_installed && !has_amp;
    std::vector<CardView> cards;
    for (std::size_t i = 0; i <= p.steps.size(); ++i) {
        if (ghost && i == ghost_at) {
            CardView g;
            g.ghost = true;
            g.role = "Amp";
            g.name = "No amp";
            g.ghost_text = analyze::kNoCapturesMessage;
            cards.push_back(std::move(g));
        }
        if (i < p.steps.size()) cards.push_back(card_of(p, i, edited, nc));
    }
    return cards;
}

std::vector<CellSection> build_sections(const analyze::ChainProposal& p, std::size_t index,
                                        const analyze::InstrumentProfile& profile) {
    std::vector<CellSection> out;
    if (index >= p.steps.size()) return out;
    const analyze::ProposalStep& s = p.steps[index];
    for (const auto& q : s.params) {
        CellParam cell;
        if (!make_cell(profile, s.plugin_id, q, cell)) continue;
        const int bell = s.plugin_id == "eq" ? bell_number(q.id) : 0;
        const std::string group = bell > 0 ? "Bell " + std::to_string(bell) : std::string();
        auto it = std::find_if(out.begin(), out.end(), [&](const CellSection& c) { return c.name == group; });
        if (it == out.end()) {
            out.push_back({group, {}});
            it = out.end() - 1;
        }
        it->params.push_back(std::move(cell));
    }
    return out;
}

double param_position(const CellParam& p, double value) {
    if (!(p.max > p.min)) return 0.0;
    double u;
    if (p.log && p.min > 0.0) u = std::log(std::max(value, p.min) / p.min) / std::log(p.max / p.min);
    else u = (value - p.min) / (p.max - p.min);
    return u < 0.0 ? 0.0 : (u > 1.0 ? 1.0 : u);
}

double param_value_at(const CellParam& p, double position) {
    analyze::SearchParam sp;
    sp.min = p.min;
    sp.max = p.max;
    sp.log = p.log;
    sp.choices = p.choices;
    return analyze::denormalise(sp, position);
}

std::string format_param(const CellParam& p, double value) {
    if (p.choices > 1) {
        const int i = static_cast<int>(std::lround(value));
        if (i >= 0 && i < static_cast<int>(p.labels.size())) return p.labels[static_cast<std::size_t>(i)];
        return plain("%.0f", value);
    }
    if (p.unit == "Hz") return plain("%.0f Hz", value);
    if (p.unit == "dB") return plain("%.1f dB", value);
    if (p.unit == "ms") return plain("%.1f ms", value);
    return plain("%.2f", value);
}

}  // namespace sonora::ui_tone_match
