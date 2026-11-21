// SPDX-License-Identifier: GPL-3.0-or-later
//
// Shared by the Mix Assistant tests: a small session, the features and the
// native plan the fake engine answers with, and a transport that forwards to
// a FakeTransport the test owns, so a test counts the calls a request made.
// No test here opens a socket or needs a key.
#pragma once

#include <cstdio>
#include <string>

#include "sonora/api/mix_assist.h"
#include "sonora/assistant/fake_transport.h"
#include "sonora/assistant/feature_bundle_json.h"
#include "sonora/model/history.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/operations.h"

namespace assistant_rig {

namespace model = sonora::model;
namespace api = sonora::api;
namespace assistant = sonora::assistant;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

// Track 1 "Vox" (gain 0) with send 6 to bus 5 "Verb"; track 2 "Gtr" (gain -3).
inline model::Snapshot session() {
    model::SessionSettings settings;
    settings.name = "rig";
    model::History h(model::new_session(settings));
    std::string err;
    const auto must = [&](const model::Operation& op) {
        if (!h.apply(op, err)) std::fprintf(stderr, "rig: %s\n", err.c_str());
    };
    model::AddTrack vox;
    vox.track = 1;
    vox.name = "Vox";
    vox.playlist = 2;
    vox.playlist_name = "Vox";
    vox.mix.input = {0};   // one capture channel per track channel
    must(vox);
    model::AddTrack gtr;
    gtr.track = 3;
    gtr.name = "Gtr";
    gtr.playlist = 4;
    gtr.playlist_name = "Gtr";
    gtr.mix.gain_db = -3.0f;
    gtr.mix.input = {1};
    must(gtr);
    must(model::AddBus{5, "Verb", model::BusMix{}});
    model::AddSend send;
    send.strip = 1;
    send.send = 6;
    send.slot = 0;
    send.bus = 5;
    send.mix.level_db = -6.0f;
    must(send);
    return h.current();
}

inline std::string track_gain_member(const model::Snapshot& at, model::Id track, float db) {
    model::TrackMix m = *at.mix.find(track);
    m.gain_db = db;
    std::string bytes;
    std::string err;
    if (!model::encode_operation(model::Operation(model::SetMix{m}), bytes, err))
        std::fprintf(stderr, "rig: %s\n", err.c_str());
    return bytes;
}

inline std::string send_member(const model::Snapshot& at, model::Id send, float db) {
    model::SendMix m = *at.mix.find_send(send);
    m.level_db = db;
    std::string bytes;
    std::string err;
    if (!model::encode_operation(model::Operation(model::SetSendMix{m}), bytes, err))
        std::fprintf(stderr, "rig: %s\n", err.c_str());
    return bytes;
}

// What the native planner answers: Gtr down 3 dB more, the send down 3 dB.
inline api::MixPlanReply native_plan(const model::Snapshot& at) {
    api::MixPlanReply plan;
    plan.base_revision = at.revision;
    plan.steps.push_back({"gain.1", "Trim Gtr", "Gtr is 3 dB hotter than Vox.",
                          {track_gain_member(at, 3, -6.0f)}});
    plan.steps.push_back({"space.1", "Lower the reverb send on Vox", "Reverb is masking the vocal.",
                          {send_member(at, 6, -9.0f)}});
    return plan;
}

// The session's features as the engine's mix.features answers them.
inline std::string features(const model::Snapshot& at, bool measured = true) {
    assistant::FeatureBundle b;
    b.base_revision = at.revision;
    b.sample_rate = 48000.0;
    assistant::TrackFeatures vox;
    vox.track_id = 1;
    vox.name = "Vox";
    vox.sends.push_back({6, 5, -6.0, false});
    vox.measured.measured = measured;
    assistant::TrackFeatures gtr;
    gtr.track_id = 3;
    gtr.name = "Gtr";
    gtr.gain_db = -3.0;
    gtr.measured.measured = measured;
    b.tracks = {vox, gtr};
    b.buses.push_back({5, "Verb", 0.0, {}});
    std::string json;
    std::string err;
    if (!assistant::encode_bundle_json(b, json, err)) std::fprintf(stderr, "rig: %s\n", err.c_str());
    return json;
}

// Claude's reply: Vox up 1.5 dB.
inline std::string claude_reply() {
    return R"({"steps":[{"op":"set_track_gain","track":1,"gain_db":1.5,)"
           R"("title":"Lift the vocal 1.5 dB","reason":"It sits under the guitar."}]})";
}

class Forward final : public assistant::HttpTransport {
public:
    explicit Forward(assistant::FakeTransport& to) : to_(to) {}
    assistant::TransportStatus post(const assistant::Request& request, const std::string& key,
                                    assistant::Response& out) override {
        return to_.post(request, key, out);
    }

private:
    assistant::FakeTransport& to_;
};

}  // namespace assistant_rig
