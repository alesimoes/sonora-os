// SPDX-License-Identifier: GPL-3.0-or-later
#include "insert_graphs.h"

#include <algorithm>
#include <cctype>
#include <cmath>


namespace sonora::ui {

namespace {

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool ends_with(const std::string& s, const std::string& tail) {
    return s.size() > tail.size() && s.compare(s.size() - tail.size(), tail.size(), tail) == 0;
}

// Which role of a band a key plays, and the band's prefix.
enum class Role { None, Freq, Gain, Q, On, Bypass };

Role role_of(const std::string& key, std::string& prefix) {
    static const struct {
        const char* tail;
        Role role;
    } kTails[] = {{"_freq", Role::Freq}, {"_gain", Role::Gain}, {"_q", Role::Q},
                  {"_on", Role::On},     {"_bypass", Role::Bypass}};
    for (const auto& t : kTails) {
        if (ends_with(key, t.tail)) {
            prefix = key.substr(0, key.size() - std::char_traits<char>::length(t.tail));
            return t.role;
        }
    }
    return Role::None;
}

float midpoint(const api::PluginParam& p) { return p.min + (p.max - p.min) * 0.5f; }

}  // namespace

const api::PluginCurveInfo* graph_curve(const api::PluginInfo& plugin, GraphKind& kind) {
    kind = GraphKind::None;
    for (const api::PluginCurveInfo& c : plugin.curves) {
        if (c.x_log && c.x_unit == "Hz") {
            kind = GraphKind::Frequency;
            return &c;
        }
    }
    for (const api::PluginCurveInfo& c : plugin.curves) {
        if (!c.x_log && c.x_unit == "dB" && c.y_unit == "dB") {
            kind = GraphKind::Transfer;
            return &c;
        }
    }
    // A cycle of an LFO (x in cycles, y the modulation) and the echoes of a
    // delay (x in seconds, y in dB): the units the models publish them in.
    for (const api::PluginCurveInfo& c : plugin.curves) {
        if (!c.x_log && c.x_unit == "cycle" && c.y_unit == "mod") {
            kind = GraphKind::Shape;
            return &c;
        }
        if (!c.x_log && c.x_unit == "s" && c.y_unit == "dB") {
            kind = GraphKind::Decay;
            return &c;
        }
    }
    return nullptr;
}

const api::PluginCurveInfo* graph_aux_curve(const api::PluginInfo& plugin, GraphKind kind,
                                            const api::PluginCurveInfo& main) {
    for (const api::PluginCurveInfo& c : plugin.curves) {
        if (c.id == main.id) continue;
        if (kind == GraphKind::Transfer && c.x_unit == "harmonic" && c.y_unit == "dB") return &c;
        if ((kind == GraphKind::Shape || kind == GraphKind::Decay) && c.x_unit == main.x_unit &&
            c.y_unit == main.y_unit)
            return &c;
    }
    return nullptr;
}

std::vector<GraphBand> graph_bands(const api::PluginInfo& plugin, const std::string& curve_id) {
    std::vector<GraphBand> bands;
    for (const api::PluginParam& p : plugin.params) {
        std::string prefix;
        const Role role = role_of(p.key, prefix);
        if (role == Role::None || p.curve_source != curve_id) continue;
        auto it = std::find_if(bands.begin(), bands.end(), [&](const GraphBand& b) { return b.id == prefix; });
        if (it == bands.end()) {
            GraphBand b;
            b.id = prefix;
            bands.push_back(b);
            it = std::prev(bands.end());
        }
        switch (role) {
            case Role::Freq: it->freq = &p; it->name = p.section; break;
            case Role::Gain: it->gain = &p; break;
            case Role::Q: it->q = &p; break;
            case Role::On: it->on = &p; if (it->name.empty()) it->name = p.name; break;
            case Role::Bypass: it->bypass = &p; break;
            case Role::None: break;
        }
    }
    bands.erase(std::remove_if(bands.begin(), bands.end(), [](const GraphBand& b) { return b.freq == nullptr; }),
                bands.end());
    int n = 0;
    for (GraphBand& b : bands) {
        b.number = ++n;
        if (b.name.empty()) b.name = b.id;
    }
    return bands;
}

std::string band_tag(const std::string& name, int number) {
    std::string tag;
    bool word_start = true;
    for (const char raw : name) {
        const unsigned char c = static_cast<unsigned char>(raw);
        if (std::isdigit(c)) {
            tag.push_back(raw);
            word_start = true;
        } else if (std::isalpha(c)) {
            if (word_start) tag.push_back(static_cast<char>(std::toupper(c)));
            word_start = false;
        } else {
            word_start = true;
        }
    }
    if (tag.size() > 3) tag.resize(3);
    return tag.empty() ? std::to_string(number) : tag;
}

bool band_bypassed(const GraphBand& band, float on_value, float bypass_value) {
    if (band.from_wire) return !band.active;
    if (band.on != nullptr && on_value <= midpoint(*band.on)) return true;
    return band.bypass != nullptr && bypass_value > midpoint(*band.bypass);
}

GraphThreshold graph_threshold(const api::PluginInfo& plugin) {
    GraphThreshold t;
    for (const api::PluginParam& p : plugin.params) {
        const std::string key = lower(p.key), name = lower(p.name);
        if (t.threshold == nullptr && p.unit == "dB" && (key == "threshold" || name == "threshold")) t.threshold = &p;
        if (t.knee == nullptr && (key == "knee" || name == "knee")) t.knee = &p;
    }
    return t;
}

namespace {

const api::PluginParam* param_at(const api::PluginInfo& plugin, int32_t index) {
    if (index < 0) return nullptr;
    for (const api::PluginParam& p : plugin.params) {
        if (p.index == static_cast<uint32_t>(index)) return &p;
    }
    return nullptr;
}

}  // namespace

std::vector<GraphBand> graph_bands_from_nodes(const api::PluginInfo& plugin,
                                              const std::vector<api::PluginGraphNode>& nodes) {
    std::vector<GraphBand> bands;
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        const api::PluginGraphNode& n = nodes[i];
        if (n.kind != static_cast<uint32_t>(api::PluginNodeKind::Band)) continue;
        GraphBand b;
        b.freq = param_at(plugin, n.x_param);
        if (b.freq == nullptr) continue;
        b.gain = param_at(plugin, n.y_param);
        b.q = param_at(plugin, n.q_param);
        b.on = param_at(plugin, n.on_param);
        b.from_wire = true;
        b.active = n.active;
        b.id = "node" + std::to_string(i);
        b.number = static_cast<int>(bands.size()) + 1;
        b.name = !b.freq->section.empty() ? b.freq->section : b.freq->name;
        bands.push_back(b);
    }
    return bands;
}

GraphThreshold graph_threshold_from_nodes(const api::PluginInfo& plugin,
                                          const std::vector<api::PluginGraphNode>& nodes) {
    GraphThreshold t;
    for (const api::PluginGraphNode& n : nodes) {
        const auto kind = static_cast<api::PluginNodeKind>(n.kind);
        if (t.threshold == nullptr && kind == api::PluginNodeKind::Threshold)
            t.threshold = param_at(plugin, n.x_param >= 0 ? n.x_param : n.y_param);
        if (t.threshold == nullptr && kind == api::PluginNodeKind::Ceiling)
            t.threshold = param_at(plugin, n.y_param >= 0 ? n.y_param : n.x_param);
        if (t.knee == nullptr && kind == api::PluginNodeKind::Knee)
            t.knee = param_at(plugin, n.x_param >= 0 ? n.x_param : n.y_param);
    }
    return t;
}

float snap_threshold(const api::PluginParam& p, float db, bool fine) {
    const float step = fine ? 0.1f : 0.5f;
    return std::clamp(std::round(db / step) * step, p.min, p.max);
}

void GraphWatch::set_link(Sender send, Capability available) {
    send_ = std::move(send);
    available_ = std::move(available);
}

void GraphWatch::send(const char* command, uint64_t insert) {
    if (!send_) return;
    CommandContext ctx;
    ctx.argument = std::to_string(insert);
    send_(command, ctx);
}

void GraphWatch::want(uint64_t insert) {
    wanted_ = insert;
    const bool can = available_ ? available_() : true;
    const uint64_t target = can ? wanted_ : 0;
    if (target == sent_) return;
    if (sent_ != 0) send(api::kCommandUnwatchPluginGraph, sent_);
    sent_ = target;
    if (sent_ != 0) send(api::kCommandWatchPluginGraph, sent_);
}

void GraphWatch::link_replaced() {
    sent_ = 0;
    want(wanted_);
}

}  // namespace sonora::ui
