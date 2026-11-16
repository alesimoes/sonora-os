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

bool band_bypassed(const GraphBand& band, float on_value, float bypass_value) {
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
