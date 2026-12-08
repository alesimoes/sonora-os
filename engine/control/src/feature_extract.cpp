// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/feature_extract.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "sonora/json/json.h"

namespace sonora {
namespace {

using json::Value;

// assistant/feature_bundle.h's kBands and feature_bundle_json.h's caps; the
// golden-file test fails if the assistant side moves. They guard the wire
// to the assistant; how many tracks a session may have is the engine's
// capacity, checked first (ADR-0359).
constexpr std::size_t kBands = 10;
constexpr std::size_t kBundleMaxTracks = 1024;
constexpr std::size_t kBundleMaxBuses = 256;

// Floats, as the assistant's encoder writes them, so both sides print the
// same digits for the same value.
Value num(double d) { return Value::number_float(static_cast<float>(d)); }
Value id(model::Id v) { return Value::integer(static_cast<std::int64_t>(v)); }

Value insert_names(const std::vector<model::Insert>& inserts) {
    Value a = Value::array();
    for (const model::Insert& i : inserts) a.push(Value::string(i.plugin.name));
    return a;
}

Value measurements(const TrackAnalysis* t) {
    // A track the pass could not read, or one it found silent, says so
    // rather than handing Claude a -200 dB "measurement".
    const bool measured = t != nullptr && t->problem.empty() && t->frames > 0;
    Value o = Value::object();
    o.set("measured", Value::boolean(measured));
    o.set("integrated_lufs", num(measured ? t->lufs : -200.0));
    o.set("true_peak_dbtp", num(measured ? t->true_peak_dbtp : -200.0));
    o.set("loudness_range_lu", num(0.0));
    o.set("crest_db", num(measured && !t->silent() ? t->crest_db() : 0.0));
    o.set("correlation", num(1.0));
    Value bands = Value::array();
    for (std::size_t b = 0; b < kBands; ++b) bands.push(num(0.0));
    o.set("band_db", std::move(bands));
    return o;
}

Value sends(const model::Snapshot& at, const std::vector<model::Send>& list) {
    Value a = Value::array();
    for (const model::Send& s : list) {
        const model::SendMix* mix = at.mix.find_send(s.id);
        Value o = Value::object();
        o.set("id", id(s.id));
        o.set("bus", id(s.bus));
        o.set("level_db", num(mix != nullptr ? mix->level_db : model::kMinGainDb));
        o.set("pre_fader", Value::boolean(mix != nullptr && mix->pre));
        a.push(std::move(o));
    }
    return a;
}

Value track(const model::Snapshot& at, const model::TrackEdit& t, const MixAnalysis* analysis) {
    const model::TrackMix* mix = at.mix.find(t.id);
    Value o = Value::object();
    o.set("id", id(t.id));
    o.set("name", Value::string(t.name));
    o.set("channels", Value::integer(t.channels));
    o.set("gain_db", num(mix != nullptr ? mix->gain_db : 0.0));
    o.set("pan", num(mix != nullptr ? mix->pan : 0.0));
    o.set("muted", Value::boolean(mix != nullptr && mix->mute));
    o.set("inserts", insert_names(t.inserts));
    o.set("sends", sends(at, t.sends));
    o.set("measurements", measurements(analysis != nullptr ? analysis->find(t.id) : nullptr));
    return o;
}

Value bus(const model::Snapshot& at, const model::Bus& b) {
    const model::BusMix* mix = at.mix.find_bus(b.id);
    Value o = Value::object();
    o.set("id", id(b.id));
    o.set("name", Value::string(b.name));
    o.set("gain_db", num(mix != nullptr ? mix->gain_db : 0.0));
    o.set("inserts", insert_names(b.inserts));
    return o;
}

}  // namespace

bool extract_features_json(const model::Snapshot& at, const MixAnalysis* analysis,
                           std::size_t track_capacity, std::string& out, std::string& error) {
    out.clear();
    // A document track plays on the engine track at its position, MIDI
    // included, so the count is every track, not only the audio ones.
    if (at.edit->tracks.size() > track_capacity) {
        error = "the session has " + std::to_string(at.edit->tracks.size()) +
                " tracks, more than the engine's " + std::to_string(track_capacity) +
                " (start it with a larger --max-tracks)";
        return false;
    }
    Value tracks = Value::array();
    std::size_t track_count = 0;
    for (const auto& t : at.edit->tracks) {
        if (t->channels == 0) continue;   // MIDI: no audio, nothing to mix
        if (++track_count > kBundleMaxTracks) {
            error = "the session has more than " + std::to_string(kBundleMaxTracks) +
                    " audio tracks, more than the Mix Assistant describes";
            return false;
        }
        tracks.push(track(at, *t, analysis));
    }
    Value buses = Value::array();
    std::size_t bus_count = 0;
    for (const model::Bus& b : at.edit->buses) {
        if (b.implicit) continue;   // a hardware path the operator never made
        if (++bus_count > kBundleMaxBuses) {
            error = "the session has more than " + std::to_string(kBundleMaxBuses) +
                    " aux buses, more than the Mix Assistant describes";
            return false;
        }
        buses.push(bus(at, b));
    }
    Value root = Value::object();
    root.set("base_revision", Value::integer(static_cast<std::int64_t>(at.revision)));
    root.set("sample_rate", num(at.settings.sample_rate));
    // The interface fills the operator's words in before it asks Claude.
    root.set("intent", Value::string(""));
    root.set("mix", measurements(nullptr));
    root.set("tracks", std::move(tracks));
    root.set("buses", std::move(buses));
    return json::write(root, out, error);
}

}  // namespace sonora
