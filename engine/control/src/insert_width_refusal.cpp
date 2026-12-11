// SPDX-License-Identifier: GPL-3.0-or-later
#include "insert_width_refusal.h"

#include <algorithm>
#include <vector>

#include "sonora/insert_shape.h"

namespace sonora {

namespace {

api::InsertShape known_shape(const PluginScanner::Catalog& c, const model::PluginRef& ref) {
    if (const api::PluginInfo* p = c.find_plugin(static_cast<api::PluginFormat>(ref.format), ref.id))
        return api::InsertShape{p->inputs, p->outputs, p->widen};
    const std::string id = ref.format == model::PluginFormat::Vst3 ? "vst3:" + ref.id : ref.id;
    if (const plugin::probe::Record* r = c.any_probe(id)) return record_shape(*r);
    return {};
}

std::string channels_text(uint16_t channels) {
    return std::to_string(channels) + (channels == 1 ? " channel" : " channels");
}

}  // namespace

std::string insert_width_refusal(const PluginScanner::Catalog& catalog, const model::TrackEdit& strip,
                                 std::uint8_t slot, model::Id replaced, const api::InsertShape& shape,
                                 const std::string& name) {
    if (shape.inputs == 0 || shape.outputs == 0) {
        return name + " has " + std::to_string(shape.inputs) + " in and " + std::to_string(shape.outputs) +
               " out; the track has " + channels_text(strip.channels);
    }
    std::vector<const model::Insert*> others;
    for (const model::Insert& in : strip.inserts)
        if (in.active && in.id != replaced) others.push_back(&in);
    std::sort(others.begin(), others.end(),
              [](const model::Insert* a, const model::Insert* b) { return a->slot < b->slot; });
    std::vector<api::InsertShape> before, after;
    std::size_t at = others.size();
    for (std::size_t i = 0; i < others.size(); ++i) {
        if (at == others.size() && others[i]->slot >= slot) {
            at = i;
            after.push_back(shape);
        }
        const api::InsertShape s = known_shape(catalog, others[i]->plugin);
        before.push_back(s);
        after.push_back(s);
    }
    if (at == others.size()) after.push_back(shape);
    const api::ChainWidth now = api::chain_width(strip.channels, before);
    const api::ChainWidth then = api::chain_width(strip.channels, after);
    // A chain already refused somewhere is the hosting's to show; only what
    // this plug-in breaks is refused here.
    if (then.refused < 0 || now.refused >= 0) return {};
    const bool widens = strip.channels == 1 && api::shape_widens(shape);
    if (std::size_t(then.refused) != at) {
        const model::PluginRef& later = others[std::size_t(then.refused) - 1]->plugin;
        return name + " makes this mono track stereo before " + (later.name.empty() ? later.id : later.name) +
               ", which already does; one insert per chain widens a mono track";
    }
    if (widens) {
        return name + " makes a mono track stereo, and an insert before it already does; one insert per chain "
                      "widens a mono track";
    }
    const uint16_t width = at == 0 ? strip.channels : then.widths[at - 1];
    return name + " has " + std::to_string(shape.inputs) + " in and " + std::to_string(shape.outputs) +
           " out; the track has " + channels_text(width) + (width != strip.channels ? " at that slot" : "");
}

}  // namespace sonora
