// SPDX-License-Identifier: GPL-3.0-or-later
//
// apply() for the family SessionOp (ADR-0059):
// sources, the monitor bus, the session settings and markers.
#include "apply_detail.h"

#include <algorithm>

namespace sonora::model::apply_detail {

bool Applier::operator()(const AddSource& op) {
    const Source& s = op.source;
    const std::string why = detail::source_problem(s);
    if (!why.empty()) return fail("source " + str(s.id) + ": " + why);
    if (!fresh(s.id)) return false;
    const std::string taken = path_taken(s.path);
    if (!taken.empty()) return fail("source " + str(s.id) + ": " + taken);
    // Every id below next_id is taken, so a fresh id is the largest and
    // appending keeps the pool sorted.
    auto pool = std::make_shared<SourcePool>(*before_.sources);
    pool->sources.push_back(s);
    after_ = before_;
    after_.sources = std::move(pool);
    after_.next_id = s.id + 1;
    return true;
}

bool Applier::operator()(const SetMonitorBus& op) {
    std::string where;
    const std::string why = detail::bus_problem(op.bus, where);
    if (!why.empty()) return fail("monitor_bus." + where + ": " + why);
    for (const Bus& path : before_.edit->buses) {
        const auto on_path = [&](std::uint32_t ch) {
            return ch >= path.hardware && ch < path.hardware + path.hardware_width;
        };
        // Implicit paths follow the strips routed to them, so they never
        // hold the Master off a pair.
        if (path.hardware != kNoHardwareOut && !path.implicit &&
            (on_path(op.bus.outputs[0]) || on_path(op.bus.outputs[1]))) {
            return fail("output " + std::to_string(path.hardware + 1u) + " carries the path \"" +
                        path.name + "\"");
        }
    }
    after_ = before_;
    after_.mix.bus = op.bus;
    return true;
}

bool Applier::operator()(const SetSettings& op) {
    std::string where;
    const std::string why = detail::settings_problem(op.settings, where);
    if (!why.empty()) return fail(where + ": " + why);
    if (op.settings.sample_rate != before_.settings.sample_rate) {
        return fail("the sample rate is fixed when the session is created"
                    " (every source was recorded at " +
                    std::to_string(before_.settings.sample_rate) + " Hz)");
    }
    after_ = before_;
    after_.settings = op.settings;
    return true;
}

bool Applier::operator()(const AddMarker& op) {
    return edit_markers([&](MarkerList& m) {
        const std::string why = detail::marker_problem(op.marker);
        if (!why.empty()) return fail("marker: " + why);
        if (!fresh(op.marker.id)) return false;
        m.markers.push_back(op.marker);
        next_id_ = op.marker.id + 1;
        return true;
    });
}

bool Applier::operator()(const MoveMarker& op) {
    return edit_markers([&](MarkerList& m) {
        for (Marker& k : m.markers) {
            if (k.id != op.marker) continue;
            k.position = op.position;
            const std::string why = detail::marker_problem(k);
            if (!why.empty()) return fail("marker: " + why);
            return true;
        }
        return fail("marker " + str(op.marker) + " does not exist");
    });
}

bool Applier::operator()(const SetMarkerRange& op) {
    return edit_markers([&](MarkerList& m) {
        for (Marker& k : m.markers) {
            if (k.id != op.marker) continue;
            k.position = op.position;
            k.length = op.length;
            const std::string why = detail::marker_problem(k);
            if (!why.empty()) return fail("marker: " + why);
            return true;
        }
        return fail("marker " + str(op.marker) + " does not exist");
    });
}

bool Applier::operator()(const RemoveMarker& op) {
    return edit_markers([&](MarkerList& m) {
        for (auto it = m.markers.begin(); it != m.markers.end(); ++it) {
            if (it->id == op.marker) {
                m.markers.erase(it);
                return true;
            }
        }
        return fail("marker " + str(op.marker) + " does not exist");
    });
}

bool Applier::operator()(const RelinkSource& op) {
    const std::vector<Source>& sources = before_.sources->sources;
    const auto it = std::find_if(sources.begin(), sources.end(),
                                 [&](const Source& s) { return s.id == op.source; });
    if (it == sources.end()) return fail("source " + str(op.source) + " does not exist");
    after_ = before_;
    if (it->path == op.path) return true;
    Source moved = *it;
    moved.path = op.path;
    const std::string why = detail::source_problem(moved);
    if (!why.empty()) return fail("source " + str(op.source) + ": " + why);
    const std::string taken = path_taken(op.path);
    if (!taken.empty()) return fail("source " + str(op.source) + ": " + taken);
    auto pool = std::make_shared<SourcePool>(*before_.sources);
    pool->sources[static_cast<std::size_t>(it - sources.begin())] = std::move(moved);
    after_.sources = std::move(pool);
    return true;
}

}  // namespace sonora::model::apply_detail
