// SPDX-License-Identifier: GPL-3.0-or-later
//
// A small real session for the bounce source tests: three mono tracks, each
// its own tone and pan, the third out on an aux bus with a gain and balance of
// its own. Files and regions are real, so an offline or live bounce of it is
// a render, not a stub.
#pragma once

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "sonora/closed_take.h"
#include "sonora/model/operations.h"
#include "sonora/model/replication.h"
#include "sonora/session.h"
#include "sonora/wav_reader.h"
#include "sonora/wav_writer.h"

namespace bounce_source_rig {

using namespace sonora;
namespace fs = std::filesystem;

constexpr uint32_t kRate = 48000;
constexpr int64_t kLength = 24000;
constexpr int kTracks = 3;
// One LSB of a 24-bit file at full scale.
constexpr double kLsb24 = 1.0 / 8388608.0;

inline float tone(int track, int64_t i) {
    static const int periods[kTracks] = {48, 60, 80};
    const int p = periods[track];
    return 0.1f * std::sin(2.0f * 3.14159265f * static_cast<float>(i % p) / static_cast<float>(p));
}

struct Rig {
    std::string dir;
    std::unique_ptr<Session> session;
    std::unique_ptr<model::Document> doc;
    model::Id bus = 0;

    model::Id track_id(int t) const {
        return doc->current().edit->tracks[static_cast<std::size_t>(t)]->id;
    }
};

inline bool apply(Rig& r, const model::Operation& op, std::string& err) {
    model::ReplicationUpdate u;
    return r.doc->apply(op, u, err);
}

inline bool add_track_audio(Rig& r, int t, std::string& err) {
    static const float pans[kTracks] = {-0.6f, 0.4f, -0.2f};
    const std::string rel = "Audio Files/t" + std::to_string(t) + ".wav";
    WavWriter w;
    if (!w.open(r.dir + "/" + rel, kRate, 1, WavWriter::Format::Float32, 0)) return false;
    std::vector<float> data(static_cast<std::size_t>(kLength));
    for (int64_t i = 0; i < kLength; ++i) data[static_cast<std::size_t>(i)] = tone(t, i);
    if (!w.write(data.data(), data.size()) || !w.close()) return false;

    const model::TrackEdit& track = *r.doc->current().edit->tracks[static_cast<std::size_t>(t)];
    model::AddSource add;
    add.source.id = r.doc->current().next_id;
    add.source.path = rel;
    add.source.channels = 1;
    add.source.length = kLength;
    add.source.format = model::AudioFormat::Float32;
    if (!apply(r, add, err)) return false;
    model::PlaceRegion p;
    p.playlist = track.active_playlist;
    p.region.id = r.doc->current().next_id;
    p.region.name = "r";
    p.region.position = 0;
    p.region.length = kLength;
    p.region.channels.push_back({add.source.id, 0});
    p.split_right_id = p.region.id + 1;
    if (!apply(r, p, err)) return false;

    const model::TrackMix* now = r.doc->current().mix.find(track.id);
    model::SetMix m;
    if (now != nullptr) m.mix = *now;
    m.mix.track = track.id;
    m.mix.pan = pans[t];
    m.mix.gain_db = -1.5f * static_cast<float>(t);
    return apply(r, m, err);
}

inline bool make_rig(Rig& r, const std::string& dir, std::string& err) {
    fs::remove_all(dir);
    r.dir = dir;
    SessionConfig cfg;
    cfg.dir = dir;
    cfg.name = "Source";
    cfg.track_count = kTracks;
    cfg.ring_seconds = 0.1;
    cfg.sample_rate = kRate;
    r.session = std::make_unique<Session>(cfg);
    if (!r.session->create_dirs()) return false;
    r.doc = std::make_unique<model::Document>(engine_document(*r.session));
    if (r.doc->current().edit->tracks.size() != kTracks) {
        err = "the engine document has the wrong track count";
        return false;
    }
    for (int t = 0; t < kTracks; ++t) {
        if (!add_track_audio(r, t, err)) return false;
    }
    model::AddBus bus;
    bus.bus = r.doc->current().next_id;
    bus.name = "Drums";
    if (!apply(r, bus, err)) return false;
    r.bus = bus.bus;
    model::SetBusMix bm;
    bm.mix.bus = bus.bus;
    bm.mix.gain_db = -4.5f;
    bm.mix.pan = 0.25f;
    if (!apply(r, bm, err)) return false;
    model::SetOutput o;
    o.strip = r.track_id(2);
    o.output = bus.bus;
    return apply(r, o, err);
}

inline bool read_stereo(const std::string& path, std::vector<float>& out) {
    WavReader rd;
    std::string e;
    if (!rd.open(path, e) || rd.channels() != 2 || rd.frames() != kLength) return false;
    out.assign(static_cast<std::size_t>(kLength) * 2, 0.0f);
    return rd.read(0, kLength, out.data()) == kLength;
}

inline double worst_difference(const std::vector<float>& a, const std::vector<float>& b) {
    if (a.size() != b.size()) return 1e9;
    double worst = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        worst = std::max(worst, std::fabs(static_cast<double>(a[i]) - static_cast<double>(b[i])));
    }
    return worst;
}

}  // namespace bounce_source_rig
