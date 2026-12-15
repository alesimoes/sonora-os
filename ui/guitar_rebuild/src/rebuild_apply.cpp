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

// The corrective bands packed into AS EQ inserts, each holding one high-pass,
// one low-pass, one low shelf, one high shelf and four bells, in proposal order
// (the same count as api::rebuild_eq_insert_count).
struct EqInsert {
    Params params;
    std::size_t bells = 0;
    bool used[4] = {false, false, false, false};   // hp, lp, low shelf, high shelf
};

bool place_band(EqInsert& e, const api::RebuildEqBand& b) {
    using K = api::RebuildEqKind;
    if (b.kind == K::Bell) {
        if (e.bells >= api::kAsEqBellsPerInsert) return false;
        bell(e.params, ++e.bells, b.freq_hz, b.gain_db, b.q);
        return true;
    }
    const int slot = b.kind == K::HighPass ? 0 : b.kind == K::LowPass ? 1 : b.kind == K::LowShelf ? 2 : 3;
    if (e.used[slot]) return false;
    e.used[slot] = true;
    const char* name[] = {"hpf", "lpf", "low_shelf", "high_shelf"};
    const std::string n = name[slot];
    put(e.params, n + "_on", 1);
    put(e.params, n + "_freq", b.freq_hz);
    if (slot >= 2) {
        put(e.params, n + "_gain", b.gain_db);
        put(e.params, n + "_q", b.q);
    }
    return true;
}

std::vector<EqInsert> pack_bands(const std::vector<api::RebuildEqBand>& bands) {
    std::vector<EqInsert> out;
    for (const auto& b : bands) {
        bool placed = false;
        for (auto& e : out) placed = placed || place_band(e, b);
        if (placed) continue;
        out.emplace_back();
        place_band(out.back(), b);
    }
    return out;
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

bool add_layer(const api::RebuildLayer& y, model::Id from, std::uint8_t send_slot, PluginResolver& resolver,
               const std::function<model::Id()>& reserve_id, std::vector<model::Operation>& out, std::string& why) {
    model::AddBus ab;
    ab.bus = reserve_id();
    ab.name = y.name;
    out.push_back(ab);

    model::AddSend as;
    as.strip = from;
    as.send = reserve_id();
    as.slot = send_slot;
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

bool check_room(const api::RebuildProposal& p, const GuitarBus& bus, std::size_t inserts_needed, std::string& why) {
    if (inserts_needed > bus.free_inserts.size()) {
        why = "Needs " + std::to_string(inserts_needed) + " free insert slot" + (inserts_needed == 1 ? "" : "s") +
              " on " + bus.name + "; it has " + std::to_string(bus.free_inserts.size()) + ". Nothing was applied.";
        return false;
    }
    // Sends leave the new track when there is one, which has every slot free.
    if (!p.render.rendered() && p.layers.size() > bus.free_sends.size()) {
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

// The rendered file as a new audio track on the guitar bus's own output.
bool add_render_track(const api::RebuildRender& r, const GuitarBus& bus, const std::function<model::Id()>& reserve_id,
                      model::Id& track, std::vector<model::Operation>& out, std::string& why) {
    if (bus.render_frames == 0 || bus.render_channels == 0) {
        why = "The rendered file '" + r.audio_file + "' could not be read; nothing was applied.";
        return false;
    }
    model::AddTrack at;
    at.track = track = reserve_id();
    at.name = r.track_name;
    at.channels = bus.render_channels;
    at.playlist = reserve_id();
    at.playlist_name = r.track_name;
    // The model wants an input per channel; the track plays a file, so which
    // ones is immaterial.
    for (std::uint16_t c = 0; c < bus.render_channels; ++c) at.mix.input.push_back(c);
    out.push_back(at);

    model::AddSource src;
    src.source.id = reserve_id();
    src.source.path = r.audio_file;
    src.source.channels = bus.render_channels;
    src.source.length = static_cast<model::Frames>(bus.render_frames);
    src.source.format = model::AudioFormat::Float32;
    src.source.kind = model::SourceKind::Imported;
    out.push_back(src);

    model::PlaceRegion place;   // the source and its region travel together (ADR-0307 amendment)
    place.playlist = at.playlist;
    place.region.id = reserve_id();
    place.region.name = r.track_name;
    place.region.position = 0;
    place.region.length = src.source.length;
    for (std::uint16_t c = 0; c < bus.render_channels; ++c) place.region.channels.push_back({src.source.id, c});
    out.push_back(place);

    model::SetOutput route;
    route.strip = track;
    route.output = bus.output;
    out.push_back(route);

    model::SetBusMix mute{bus.mix};
    mute.mix.bus = bus.id;
    mute.mix.mute = true;
    out.push_back(mute);
    return true;
}

}  // namespace

bool build_rebuild_members(const api::RebuildProposal& p, const GuitarBus& bus, PluginResolver& resolver,
                           const std::function<model::Id()>& reserve_id, std::vector<model::Operation>& out,
                           std::string& why) {
    const bool rendered = p.render.rendered();
    if (!rendered && p.corrective_eq.empty() && p.layers.empty()) {
        why = "There is nothing to apply.";
        return false;
    }
    if (!api::validate_rebuild_proposal(p, why)) return false;
    std::vector<EqInsert> eqs;
    if (!rendered) eqs = pack_bands(p.corrective_eq);
    if (!check_room(p, bus, eqs.size(), why)) return false;

    std::vector<model::Operation> ops;
    model::Id from = bus.id;
    if (rendered && !add_render_track(p.render, bus, reserve_id, from, ops, why)) return false;
    for (std::size_t i = 0; i < eqs.size(); ++i) {
        const std::string id = bus.channels == 1 ? "eq-mono" : "eq";
        if (!add_insert(resolver, id, bus.id, bus.free_inserts[i], std::move(eqs[i].params), reserve_id, ops, why))
            return false;
    }
    for (std::size_t i = 0; i < p.layers.size(); ++i) {
        const std::uint8_t slot = rendered ? static_cast<std::uint8_t>(i) : bus.free_sends[i];
        if (!add_layer(p.layers[i], from, slot, resolver, reserve_id, ops, why)) return false;
    }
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
