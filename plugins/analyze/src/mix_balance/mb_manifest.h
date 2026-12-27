// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tracks Mix Balance is asked to balance (ADR-0315 §1): a strict JSON
// manifest the UI writes from the session and the operator can write by hand.
//
//   {"tracks": [{"id": "3", "file": "bass.wav", "name": "Bass",
//                "role": "bass", "gain_db": -3.0, "leader": false,
//                "bus": "12"}, ...]}
//
// `id` is the session track's id as text (the planner finds the track by it),
// `file` the track's pre-fader render (relative to the manifest), `gain_db`
// the fader and pan law the bus sum should include (default 0), `role` one of
// vocal|bass|kick|snare|toms|cymbals|guitar|keys|other, `leader` the operator's star. At
// most one leader; ids unique. `bus` (optional) names the sub-bus the track
// feeds, empty or absent when it goes straight to the Master: no cut is
// proposed between two tracks on one sub-bus (mix_balance_mask_rule.h). A role left out or "other" is read from the
// track's name (role_from_name); a `gain_db` at or below kTrackOffDb (a fader
// pulled to the floor) is a silent track.
#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "sonora/analyze/mix_balance_mask_rule.h"
#include "sonora/analyze/mix_balance_search.h"

namespace sonora::analyze::mixbalance {

struct ManifestTrack {
    std::string id;
    std::string file;
    std::string name;
    std::string role;
    double gain_db = 0.0;
    bool leader = false;
    std::string bus;
};

struct Manifest {
    std::vector<ManifestTrack> tracks;
    bool roles_from_names = false;  // at least one role came from a name
};

// A track's gain at or below this is off: its render is not summed.
constexpr double kTrackOffDb = -90.0;
// This many heard tracks that are not vocals make a band even when no name
// says which instruments they are.
constexpr int kManyTracks = 5;

// vocal|bass|kick|snare|toms|cymbals|guitar|keys from the words of a track name ("Voz 2",
// "BaixoL", "Guit R", "BMB", "CX", "Teclado"), else "other". Rules, not a
// model: a name that says nothing leaves the track "other".
std::string role_from_name(const std::string& name);

bool parse_manifest(std::string_view text, Manifest& out, std::string& error);

// Whether the heard tracks are a band rather than voices: two or more with
// at least one instrument role, or kManyTracks that are not vocals. Auto
// then never picks the speech curve (ADR-0315, amendment 2026-12-08).
bool multi_instrument(const Manifest& m);

// The masking rule for these tracks: their roles and sub-buses, `leader` the
// lead the other tracks make room for.
MaskRule mask_rule(const Manifest& m, const std::string& leader);

// The starred track, else the loudest track whose role is "vocal", else none.
// `note` says how it was chosen when a role did ("role model not installed,
// using rules": the roles are the manifest's, no model reads the audio).
std::string choose_leader(const Manifest& m, const std::vector<MixTrackInput>& tracks, std::string& note);

}  // namespace sonora::analyze::mixbalance
