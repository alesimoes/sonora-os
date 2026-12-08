// SPDX-License-Identifier: GPL-3.0-or-later
//
// Finisher profiles: what "balanced" means for a kind of programme (Master)
// or for an instrument (Track). They are DATA (data/profiles_master.json,
// data/profiles_track.json; the same idea as ADR-0172's mastering rules):
// a spectral target relative to pink noise, a Side-over-Mid target, the
// band limits, and the compressor's law. The files are compiled into the
// library so a plugin bundle carries them, and the same parser reads a file
// a user or a test supplies.
//
// The master curves fall below pink noise from 100 Hz up, by the slope each
// profile names (-0.3 to -2.9 dB/octave re pink over 100 Hz - 10 kHz) and
// faster above 4 kHz: slopes from a corpus of Creative-Commons tracks
// (brain/research/modern-master-spectral-targets.md, ADR-0356 decision 8),
// each moved 1.0 dB/octave brighter by the owner's listening (decision 13),
// the contour shape from Pestana et al. (AES 135, 2013). Confidence is
// medium for Balanced, Rock and Bright and low for the rest (each profile's
// `source` says so); the low end, the Side targets and the compressors are
// ours. Not fitted to any product or recording. The instrument curves
// (Track) are our own starting shapes.
//
// Everything here allocates and parses text: control or worker threads
// only. The audio thread sees a ProfileRt, copied by value.
#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "sonora/finisher/config.h"

namespace sonora::finisher {

struct Profile {
    std::string id;  // stable: sessions and tips name it
    std::string name_en;
    std::string name_pt;
    // Where the spectral target comes from: a published figure (named, with
    // the number used) or "ours". Shown by an editor, checked by the tests.
    std::string source;
    Variant scope = Variant::Master;
    ProfileRt rt;
};

inline constexpr int kProfileSchema = 1;
inline constexpr std::size_t kMaxProfiles = 32;
inline constexpr std::size_t kMaxCurvePoints = 64;

// (hz, db) points onto the 24 band centres: linear in log f, held at the
// ends. hz strictly ascending and > 0, db finite, 2 .. kMaxCurvePoints.
bool curve_from_points(const std::vector<double>& hz, const std::vector<double>& db, BandArray& out,
                       std::string& error);

// {"schema": 1, "scope": "master" | "track", "profiles": [...]}; strict:
// an unknown key, a missing one or a wrong type is an error naming it.
bool parse_profiles(std::string_view text, std::vector<Profile>& out, std::string& error);

// The compiled-in set for a variant, parsed once. Empty only if the
// embedded data is broken, which test_profiles would have caught.
const std::vector<Profile>& factory_profiles(Variant scope);
std::string_view embedded_profiles_json(Variant scope);

const Profile* find_profile(const std::vector<Profile>& set, std::string_view id);

// Which profile of `set` a measured long-term shape (dB re pink per band,
// any offset) is nearest to: least RMS difference of the mean-removed
// shapes inside each profile's own limits. Offline; null for an empty set
// or a shape with under four finite bands in every profile's limits.
const Profile* suggest_profile(const std::vector<Profile>& set, const BandArray& measured_db);

}  // namespace sonora::finisher
