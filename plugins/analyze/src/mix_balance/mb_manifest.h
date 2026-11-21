// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tracks Mix Balance is asked to balance (ADR-0315 §1): a strict JSON
// manifest the UI writes from the session and the operator can write by hand.
//
//   {"tracks": [{"id": "3", "file": "bass.wav", "name": "Bass",
//                "role": "bass", "gain_db": -3.0, "leader": false}, ...]}
//
// `id` is the session track's id as text (the planner finds the track by it),
// `file` the track's pre-fader render (relative to the manifest), `gain_db`
// the fader and pan law the bus sum should include (default 0), `role` one of
// vocal|bass|kick|snare|guitar|keys|other, `leader` the operator's star. At
// most one leader; ids unique.
#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "sonora/analyze/mix_balance_search.h"

namespace sonora::analyze::mixbalance {

struct ManifestTrack {
    std::string id;
    std::string file;
    std::string name;
    std::string role;
    double gain_db = 0.0;
    bool leader = false;
};

struct Manifest {
    std::vector<ManifestTrack> tracks;
};

bool parse_manifest(std::string_view text, Manifest& out, std::string& error);

// The starred track, else the loudest track whose role is "vocal", else none.
// `note` says how it was chosen when a role did ("role model not installed,
// using rules": the roles are the manifest's, no model reads the audio).
std::string choose_leader(const Manifest& m, const std::vector<MixTrackInput>& tracks, std::string& note);

}  // namespace sonora::analyze::mixbalance
