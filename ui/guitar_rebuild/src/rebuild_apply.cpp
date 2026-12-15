// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_guitar_rebuild/rebuild_apply.h"

#include <algorithm>

#include "sonora/model/op_codec.h"

namespace sonora::ui_guitar_rebuild {

namespace {

using Params = std::vector<model::ParamValue>;

void put(Params& p, const std::string& key, double v) { p.push_back({key, static_cast<float>(v)}); }

bool has_all(const ui_tone_match::ResolvedPlugin& rp, const Params& params, const std::string& id, std::string& why) {
    for (const auto& q : params)
        if (std::find(rp.param_keys.begin(), rp.param_keys.end(), q.key) == rp.param_keys.end()) {
            why = "The " + id + " plugin has no parameter '" + q.key + "'; nothing was applied.";
            return false;
        }
    return true;
}

// One insert of the plugin `plugin_id` on `strip`.
bool add_insert(PluginResolver& resolver, const std::string& plugin_id, model::Id strip, std::uint8_t slot,
                Params params, const std::function<model::Id()>& reserve_id, std::vector<model::Operation>& out,
                std::string& why) {
    ui_tone_match::ResolvedPlugin rp;
    if (!resolver.resolve(plugin_id, rp, why) || !has_all(rp, params, plugin_id, why)) return false;
    model::AddInsert op;
    op.track = strip;
    op.insert = reserve_id();
    op.slot = slot;
    op.plugin = rp.ref;
    op.params = std::move(params);
    out.push_back(std::move(op));
    return true;
}

void bell(Params& p, std::size_t n, double hz, double db, double q) {
    const std::string b = "bell" + std::to_string(n);
    put(p, b + "_on", 1);
    put(p, b + "_freq", hz);
    put(p, b + "_gain", db);
    put(p, b + "_q", q);
}

// The corrective bands onto the AS EQ's fixed set of bands.
bool corrective_params(const std::vector<api::RebuildEqBand>& bands, Params& p, std::string& why) {
    std::size_t bells = 0;
    bool used[4] = {false, false, false, false};   // hp, lp, low shelf, high shelf
    for (const auto& b : bands) {
        using K = api::RebuildEqKind;
        if (b.kind == K::Bell) {
            if (++bells > kEqBells) {
                why = "The proposal needs more than " + std::to_string(kEqBells) +
                      " bell bands; the AS EQ has " + std::to_string(kEqBells) + ". Nothing was applied.";
                return false;
            }
            bell(p, bells, b.freq_hz, b.gain_db, b.q);
            continue;
        }
        const int slot = b.kind == K::HighPass ? 0 : b.kind == K::LowPass ? 1 : b.kind == K::LowShelf ? 2 : 3;
        if (used[slot]) {
            why = std::string("The proposal has two ") + api::rebuild_eq_kind_name(b.kind) +
                  " bands; the AS EQ has one. Nothing was applied.";
            return false;
        }
        used[slot] = true;
        const char* name[] = {"hpf", "lpf", "low_shelf", "high_shelf"};
        const std::string n = name[slot];
        put(p, n + "_on", 1);
        put(p, n + "_freq", b.freq_hz);
        if (slot >= 2) {
            put(p, n + "_gain", b.gain_db);
            put(p, n + "_q", b.q);
        }
    }
    return true;
}

Params layer_eq_params(const api::RebuildLayer& y) {
    Params p;
    put(p, "hpf_on", 1);
    put(p, "hpf_freq", y.low_hz);
    put(p, "lpf_on", 1);
    put(p, "lpf_freq", y.high_hz);
    if (y.notch) bell(p, 1, y.notch_hz, y.notch_db, y.notch_q);
    return p;
}

bool add_layer(const api::RebuildLayer& y, std::size_t index, const GuitarBus& bus, PluginResolver& resolver,
               const std::function<model::Id()>& reserve_id, std::vector<model::Operation>& out, std::string& why) {
    model::AddBus ab;
    ab.bus = reserve_id();
    ab.name = y.name;
    out.push_back(ab);

    model::AddSend as;
    as.strip = bus.id;
    as.send = reserve_id();
    as.slot = bus.free_sends[index];
    as.bus = ab.bus;
    as.mix.level_db = static_cast<float>(y.send_db);
    out.push_back(as);

    if (!add_insert(resolver, "eq", ab.bus, 0, layer_eq_params(y), reserve_id, out, why)) return false;
    Params sat;
    put(sat, "drive", y.drive_db);
    if (!add_insert(resolver, "saturator", ab.bus, 1, std::move(sat), reserve_id, out, why)) return false;
    if (y.width_pct == 100.0) return true;
    // The width goes on the mid and high bands; the low band keeps its width,
    // so the lows stay as mono-safe as the proposal measured them.
    Params img;
    put(img, "width_mid", y.width_pct);
    put(img, "width_high", y.width_pct);
    return add_insert(resolver, "imager", ab.bus, 2, std::move(img), reserve_id, out, why);
}

bool check_room(const api::RebuildProposal& p, const GuitarBus& bus, std::string& why) {
    if (!p.corrective_eq.empty() && bus.free_inserts.empty()) {
        why = "Needs 1 free insert slot on " + bus.name + "; it has 0. Nothing was applied.";
        return false;
    }
    if (p.layers.size() > bus.free_sends.size()) {
        why = "Needs " + std::to_string(p.layers.size()) + " free send slots on " + bus.name + "; it has " +
              std::to_string(bus.free_sends.size()) + ". Nothing was applied.";
        return false;
    }
    for (const auto& y : p.layers)
        if (std::find(bus.bus_names.begin(), bus.bus_names.end(), y.name) != bus.bus_names.end()) {
            why = "A bus named '" + y.name + "' already exists; rename or remove it first. Nothing was applied.";
            return false;
        }
    return true;
}

}  // namespace

bool build_rebuild_members(const api::RebuildProposal& p, const GuitarBus& bus, PluginResolver& resolver,
                           const std::function<model::Id()>& reserve_id, std::vector<model::Operation>& out,
                           std::string& why) {
    if (p.corrective_eq.empty() && p.layers.empty()) {
        why = "There is nothing to apply.";
        return false;
    }
    if (!api::validate_rebuild_proposal(p, why) || !check_room(p, bus, why)) return false;
    std::vector<model::Operation> ops;
    if (!p.corrective_eq.empty()) {
        Params eq;
        if (!corrective_params(p.corrective_eq, eq, why)) return false;
        const std::string id = bus.channels == 1 ? "eq-mono" : "eq";
        if (!add_insert(resolver, id, bus.id, bus.free_inserts.front(), std::move(eq), reserve_id, ops, why))
            return false;
    }
    for (std::size_t i = 0; i < p.layers.size(); ++i)
        if (!add_layer(p.layers[i], i, bus, resolver, reserve_id, ops, why)) return false;
    out = std::move(ops);
    return true;
}

bool encode_members(const std::vector<model::Operation>& ops, std::vector<std::string>& out, std::string& why) {
    std::vector<std::string> members;
    for (const auto& op : ops) {
        std::string bytes;
        if (!model::encode_operation(op, bytes, why)) return false;
        members.push_back(std::move(bytes));
    }
    out = std::move(members);
    return true;
}

}  // namespace sonora::ui_guitar_rebuild
