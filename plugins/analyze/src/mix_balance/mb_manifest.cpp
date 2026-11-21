// SPDX-License-Identifier: GPL-3.0-or-later
#include "mb_manifest.h"

#include <cmath>

#include "sonora/analyze/tonematch_json.h"

namespace sonora::analyze::mixbalance {
namespace {

constexpr const char* kDoc = "mixbalance manifest";
constexpr double kMaxGainDb = 48.0;

bool role_ok(const std::string& r) {
    for (const char* k : {"vocal", "bass", "kick", "snare", "guitar", "keys", "other"})
        if (r == k) return true;
    return false;
}

bool read_track(const json::Value& o, ManifestTrack& t, std::string& error) {
    namespace tj = tonematch_json;
    if (!tj::keys_ok(o, {"id", "file", "name", "role", "gain_db", "leader"}, {"id", "file"}, kDoc, error) ||
        !tj::read_string(o, "id", t.id, kDoc, error) || !tj::read_string(o, "file", t.file, kDoc, error))
        return false;
    if ((o.find("name") && !tj::read_string(o, "name", t.name, kDoc, error)) ||
        (o.find("role") && !tj::read_string(o, "role", t.role, kDoc, error)) ||
        (o.find("gain_db") && !tj::read_double(o, "gain_db", t.gain_db, kDoc, error)) ||
        (o.find("leader") && !tj::read_bool(o, "leader", t.leader, kDoc, error)))
        return false;
    if (t.id.empty() || t.file.empty()) {
        error = std::string(kDoc) + ": a track needs an id and a file";
        return false;
    }
    if (!t.role.empty() && !role_ok(t.role)) {
        error = std::string(kDoc) + ": track '" + t.id + "' has an unknown role '" + t.role + "'";
        return false;
    }
    if (std::fabs(t.gain_db) > kMaxGainDb) {
        error = std::string(kDoc) + ": track '" + t.id + "' has a gain beyond " + std::to_string(int(kMaxGainDb)) + " dB";
        return false;
    }
    return true;
}

}  // namespace

bool parse_manifest(std::string_view text, Manifest& out, std::string& error) {
    namespace tj = tonematch_json;
    json::Value root;
    if (!tj::parse_root(text, root, kDoc, error) || !tj::keys_ok(root, {"tracks"}, {"tracks"}, kDoc, error)) return false;
    const json::Value* tracks = root.find("tracks");
    if (!tracks->is_array() || tracks->items().empty()) {
        error = std::string(kDoc) + ": 'tracks' must be a non-empty array";
        return false;
    }
    Manifest m;
    int leaders = 0;
    for (const auto& o : tracks->items()) {
        ManifestTrack t;
        if (!read_track(o, t, error)) return false;
        for (const auto& other : m.tracks)
            if (other.id == t.id) {
                error = std::string(kDoc) + ": track id '" + t.id + "' twice";
                return false;
            }
        leaders += t.leader ? 1 : 0;
        m.tracks.push_back(std::move(t));
    }
    if (leaders > 1) {
        error = std::string(kDoc) + ": more than one leader";
        return false;
    }
    out = std::move(m);
    return true;
}

std::string choose_leader(const Manifest& m, const std::vector<MixTrackInput>& tracks, std::string& note) {
    note.clear();
    for (const auto& t : m.tracks)
        if (t.leader) return t.id;
    std::string best;
    double best_ms = 0.0;
    for (std::size_t i = 0; i < m.tracks.size() && i < tracks.size(); ++i) {
        if (m.tracks[i].role != "vocal") continue;
        double ms = 0.0;
        for (float v : tracks[i].audio.samples) ms += double(v) * double(v);
        if (ms > best_ms) {
            best_ms = ms;
            best = m.tracks[i].id;
        }
    }
    if (!best.empty()) note = "role model not installed, using rules";
    return best;
}

}  // namespace sonora::analyze::mixbalance
