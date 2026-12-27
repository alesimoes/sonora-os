// SPDX-License-Identifier: GPL-3.0-or-later
#include "mb_manifest.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <initializer_list>

#include "sonora/analyze/tonematch_json.h"

namespace sonora::analyze::mixbalance {
namespace {

constexpr const char* kDoc = "mixbalance manifest";
constexpr double kMaxGainDb = 48.0;

// Lower-case words of a track name: "Guit R 2.dup1" -> guit, r, 2, dup1.
std::vector<std::string> words_of(const std::string& name) {
    std::vector<std::string> out(1);
    for (char ch : name) {
        const unsigned char c = static_cast<unsigned char>(ch);
        if (std::isalnum(c)) out.back() += static_cast<char>(std::tolower(c));
        else if (!out.back().empty()) out.emplace_back();
    }
    if (out.back().empty()) out.pop_back();
    return out;
}

bool starts(const std::string& w, const char* prefix) { return w.rfind(prefix, 0) == 0; }

bool role_ok(const std::string& r) {
    for (const char* k : {"vocal", "bass", "kick", "snare", "toms", "cymbals", "guitar", "keys", "other"})
        if (r == k) return true;
    return false;
}

bool read_track(const json::Value& o, ManifestTrack& t, std::string& error) {
    namespace tj = tonematch_json;
    if (!tj::keys_ok(o, {"id", "file", "name", "role", "gain_db", "leader", "bus"}, {"id", "file"}, kDoc, error) ||
        !tj::read_string(o, "id", t.id, kDoc, error) || !tj::read_string(o, "file", t.file, kDoc, error))
        return false;
    if ((o.find("name") && !tj::read_string(o, "name", t.name, kDoc, error)) ||
        (o.find("role") && !tj::read_string(o, "role", t.role, kDoc, error)) ||
        (o.find("gain_db") && !tj::read_double(o, "gain_db", t.gain_db, kDoc, error)) ||
        (o.find("leader") && !tj::read_bool(o, "leader", t.leader, kDoc, error)) ||
        (o.find("bus") && !tj::read_string(o, "bus", t.bus, kDoc, error)))
        return false;
    if (t.id.empty() || t.file.empty()) {
        error = std::string(kDoc) + ": a track needs an id and a file";
        return false;
    }
    if (!t.role.empty() && !role_ok(t.role)) {
        error = std::string(kDoc) + ": track '" + t.id + "' has an unknown role '" + t.role + "'";
        return false;
    }
    // A fader pulled to the floor (the mixer writes -140 dB and below for
    // "off") is a silent track, not a bad manifest: refusing it failed the
    // whole run for one muted-by-fader strip.
    if (!std::isfinite(t.gain_db) || t.gain_db > kMaxGainDb) {
        error = std::string(kDoc) + ": track '" + t.id + "' has a gain beyond " + std::to_string(int(kMaxGainDb)) + " dB";
        return false;
    }
    return true;
}

}  // namespace

std::string role_from_name(const std::string& name) {
    // Word starts, English and Portuguese, the way engineers label tracks.
    // Order matters: "bass drum" and "bumbo" are a kick, not a bass.
    const std::vector<std::string> w = words_of(name);
    auto any = [&w](std::initializer_list<const char*> prefixes) {
        for (const std::string& x : w)
            for (const char* p : prefixes)
                if (starts(x, p)) return true;
        return false;
    };
    auto exact = [&w](std::initializer_list<const char*> words) {
        for (const std::string& x : w)
            for (const char* p : words)
                if (x == p) return true;
        return false;
    };
    for (std::size_t i = 0; i + 1 < w.size(); ++i)
        if (w[i] == "bass" && w[i + 1] == "drum") return "kick";
    if (any({"kick", "bumbo", "bmb", "bassdrum"}) ||
        std::find(w.begin(), w.end(), "bd") != w.end())
        return "kick";
    if (any({"snare", "caixa"}) || (!w.empty() && (starts(w.front(), "cx") || w.front() == "sn")))
        return "snare";
    if (any({"vox", "voz", "vozes", "vocal", "voc", "backing", "coro", "choir"}) ||
        std::find(w.begin(), w.end(), "bv") != w.end())
        return "vocal";
    if (any({"bass", "baixo"})) return "bass";
    if (any({"guit", "gtr", "violao"})) return "guitar";
    if (any({"key", "tecl", "piano", "synth", "organ", "orgao", "rhodes", "pad"})) return "keys";
    if (any({"hihat", "overhead", "cymbal", "prato", "chimbal", "crash"}) || exact({"hat", "hats", "hh", "oh", "ohs", "overs", "ride", "splash", "china"}))
        return "cymbals";
    if (any({"surdo"}) || exact({"tom", "toms", "tom1", "tom2", "tom3", "tom4"})) return "toms";
    return "other";
}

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
        if (t.role.empty() || t.role == "other") {
            t.role = role_from_name(t.name);
            m.roles_from_names = m.roles_from_names || t.role != "other";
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

bool multi_instrument(const Manifest& m) {
    int heard = 0, instruments = 0, not_vocal = 0;
    for (const auto& t : m.tracks) {
        if (t.gain_db <= kTrackOffDb) continue;
        ++heard;
        if (t.role != "vocal") ++not_vocal;
        if (t.role != "vocal" && t.role != "other") ++instruments;
    }
    return (heard >= 2 && instruments >= 1) || not_vocal >= kManyTracks;
}

MaskRule mask_rule(const Manifest& m, const std::string& leader) {
    MaskRule r;
    r.leader = leader;
    for (const auto& t : m.tracks) r.tags[t.id] = MaskTag{t.role, t.bus};
    return r;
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
    if (!best.empty())
        note = m.roles_from_names ? "role model not installed, roles from track names"
                                  : "role model not installed, using rules";
    return best;
}

}  // namespace sonora::analyze::mixbalance
