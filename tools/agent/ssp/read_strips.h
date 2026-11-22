// SPDX-License-Identifier: GPL-3.0-or-later
//
// The strips of a staged session document, in the order the mixer shows
// them: tracks, aux buses, VCAs, then the master (the document's
// monitor_bus). The read views that list or look up a strip share this.
#pragma once

#include <string>
#include <vector>

#include <sonora/json/json.h>

namespace sonora::agent::ssp::read {

struct Strip {
    std::string id;     // "trk:3", "bus:60", "vca:7", "master"
    std::string kind;   // "audio", "midi", "instrument", "bus", "vca", "master"
    std::string owner;  // the id's number, or "master": what "ins:<owner>/<slot>" names
    const json::Value* value = nullptr;
};

std::vector<Strip> strips_of(const json::Value& doc);
// Null when no strip has that opaque id.
const Strip* find_strip(const std::vector<Strip>& strips, const std::string& id);

// One insert as the model sees it: opaque id, plugin identity, state and up
// to `max_params` parameter values (the count is always given; insert.get
// returns them all).
json::Value insert_view(const Strip& owner, const json::Value& insert, std::size_t max_params);

}  // namespace sonora::agent::ssp::read
