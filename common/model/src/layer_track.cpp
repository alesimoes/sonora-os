// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/model/layer_track.h"

#include <algorithm>

#include "sonora/model/match_track.h"

namespace sonora::model {

std::string layer_bus_name(const LayerFile& f) {
    const std::string base = f.track_name + " Bus";
    const auto taken = [&f](const std::string& n) {
        return std::find(f.bus_names.begin(), f.bus_names.end(), n) != f.bus_names.end();
    };
    std::string name = base;
    for (int n = 2; taken(name); ++n) name = base + " " + std::to_string(n);
    return name;
}

LayerTrackOps layer_track_ops(const LayerFile& f, const std::function<Id()>& next_id) {
    MatchFile mf;
    mf.path = f.path;
    mf.track_name = f.track_name;
    mf.channels = 1;   // the layer is mono; its bus places it
    mf.length = f.length;
    mf.position = f.position;
    mf.floating = true;
    const MatchTrackOps m = match_track_ops(mf, next_id);
    LayerTrackOps o;
    o.track = m.track;
    o.source = m.source;
    o.region = m.region;
    o.bus.bus = next_id();
    o.bus.name = layer_bus_name(f);
    o.route_bus = f.output != kMasterOutput;
    o.bus_output.strip = o.bus.bus;
    o.bus_output.output = f.output;
    o.track_output.strip = o.track.track;
    o.track_output.output = o.bus.bus;
    return o;
}

std::vector<Operation> layer_track_members(const LayerTrackOps& o) {
    std::vector<Operation> ops{Operation{o.track}, Operation{o.source}, Operation{o.region}, Operation{o.bus}};
    if (o.route_bus) ops.push_back(Operation{o.bus_output});
    ops.push_back(Operation{o.track_output});
    return ops;
}

}  // namespace sonora::model
