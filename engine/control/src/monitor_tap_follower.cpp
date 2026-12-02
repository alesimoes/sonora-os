// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/monitor_tap_follower.h"

#include <algorithm>
#include <cstddef>

#include "sonora/api/scope_ring.h"
#include "sonora/monitor_tap.h"

namespace sonora {

static_assert(static_cast<uint32_t>(TapSource::Off) ==
                      static_cast<uint32_t>(api::MonitorSourceKind::Off) &&
                  static_cast<uint32_t>(TapSource::Master) ==
                      static_cast<uint32_t>(api::MonitorSourceKind::Master) &&
                  static_cast<uint32_t>(TapSource::Bus) ==
                      static_cast<uint32_t>(api::MonitorSourceKind::Bus) &&
                  static_cast<uint32_t>(TapSource::Track) ==
                      static_cast<uint32_t>(api::MonitorSourceKind::Track),
              "the core's tap sources number as the contract's");

namespace {

// Where document strip `id` is now, among the first `limit`; -1 if gone.
long track_at(const model::EditState& edit, model::Id id, uint32_t limit) {
    const std::size_t n = std::min<std::size_t>(edit.tracks.size(), limit);
    for (std::size_t i = 0; i < n; ++i) {
        if (edit.tracks[i] && edit.tracks[i]->id == id) return static_cast<long>(i);
    }
    return -1;
}

long bus_at(const model::EditState& edit, model::Id id, uint32_t limit) {
    const std::size_t n = std::min<std::size_t>(edit.buses.size(), limit);
    for (std::size_t i = 0; i < n; ++i) {
        if (edit.buses[i].id == id) return static_cast<long>(i);
    }
    return -1;
}

}  // namespace

MonitorTapFollower::MonitorTapFollower(MonitorTap& tap, uint32_t engine_tracks,
                                       uint32_t engine_buses)
    : tap_(tap), engine_tracks_(engine_tracks), engine_buses_(engine_buses) {}

bool MonitorTapFollower::select(const api::SetLoudnessMonitorSource& source,
                                const model::Snapshot& doc, std::string& why) {
    const auto kind = static_cast<TapSource>(source.kind);
    const uint32_t idx = source.strip_id;
    model::Id strip = 0;
    if (kind == TapSource::Track) {
        const std::size_t n = doc.edit ? std::min<std::size_t>(doc.edit->tracks.size(),
                                                               engine_tracks_)
                                       : 0;
        if (idx >= n || !doc.edit->tracks[idx]) {
            why = "there is no track " + std::to_string(std::uint64_t{idx} + 1);
            return false;
        }
        strip = doc.edit->tracks[idx]->id;
    } else if (kind == TapSource::Bus) {
        const std::size_t n =
            doc.edit ? std::min<std::size_t>(doc.edit->buses.size(), engine_buses_) : 0;
        if (idx >= n) {
            why = "there is no bus " + std::to_string(std::uint64_t{idx} + 1);
            return false;
        }
        strip = doc.edit->buses[idx].id;
    }
    strip_ = strip;
    session_id_ = doc.settings.session_id;
    // A new selection always restarts the gates (ADR-0354 §1), even the
    // same strip chosen again.
    tap_.select(kind, idx);
    tap_.request_reset();
    return true;
}

void MonitorTapFollower::reset() { tap_.request_reset(); }

void MonitorTapFollower::turn_off() {
    tap_.select(TapSource::Off, 0);
    strip_ = 0;
}

void MonitorTapFollower::follow(const model::Snapshot& doc) {
    const TapSource kind = tap_.selected_kind();
    if (kind == TapSource::Off) return;
    if (doc.settings.session_id != session_id_ || !doc.edit) {
        turn_off();
        return;
    }
    if (kind == TapSource::Master) return;
    const long at = kind == TapSource::Track ? track_at(*doc.edit, strip_, engine_tracks_)
                                             : bus_at(*doc.edit, strip_, engine_buses_);
    if (at < 0) {
        turn_off();
        return;
    }
    if (static_cast<uint32_t>(at) != tap_.selected_index()) {
        tap_.select(kind, static_cast<uint32_t>(at));
    }
}

}  // namespace sonora
