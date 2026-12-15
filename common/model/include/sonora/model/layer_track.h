// SPDX-License-Identifier: GPL-3.0-or-later
//
// The track and bus that play a rendered AS Guitar Layer (ADR-0381 §4): a mono
// track "<source> Layer" holding the rendered file as one region where the
// bounce began, routed into its own aux bus "<source> Layer Bus", which plays
// where the guitar plays. The interface's Render and the engine's tests build
// it here, so they cannot drift. Sent as the members of one mix.plan.apply:
// one Compound, one undo step that removes the track, the bus and the region
// (the source stays pooled, as every undone AddSource's does).
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "sonora/model/operations.h"

namespace sonora::model {

struct LayerFile {
    std::string path;                 // relative to the session folder, under Audio Files/
    std::string track_name;           // "<source> Layer"
    Frames length = 0;
    Frames position = 0;              // the bounce's time reference
    Id output = kMasterOutput;        // where the guitar plays
    std::vector<std::string> bus_names;   // every bus in the session now
};

struct LayerTrackOps {
    AddTrack track;
    AddSource source;
    PlaceRegion region;
    AddBus bus;
    SetOutput bus_output;    // only when `output` is not the Master
    SetOutput track_output;  // the track into its bus
    bool route_bus = false;
};

// "<track_name> Bus", numbered past any name in `bus_names`.
std::string layer_bus_name(const LayerFile& f);

// Ids are taken in the order track, playlist, source, region, bus.
LayerTrackOps layer_track_ops(const LayerFile& f, const std::function<Id()>& next_id);

// The members in apply order, which is the ids' order.
std::vector<Operation> layer_track_members(const LayerTrackOps& o);

}  // namespace sonora::model
