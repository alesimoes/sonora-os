// SPDX-License-Identifier: GPL-3.0-or-later
//
// A server on drivers/fake (Synchronous: blocks run only when asked), its
// document `tracks` tracks of `regions` regions each, cut from one short
// mono file, for the mix-only revision tests and bench (ADR-0296).
#pragma once

#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "sonora/closed_take.h"
#include "sonora/engine_control_in_process.h"
#include "sonora/fake_backend.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/operations.h"
#include "sonora/model/replication.h"
#include "sonora/session.h"
#include "sonora/wav_writer.h"

namespace mix_move {

namespace fs = std::filesystem;

constexpr uint32_t kRate = 48000;
constexpr uint32_t kQuantum = 128;
constexpr int64_t kRegionFrames = 240;

// One file per track: a document names a path once.
inline std::string source_path(int track) {
    return "Audio Files/mix_src_" + std::to_string(track + 1) + ".wav";
}

// A test that listens for clicks sets it before it makes its rig: the
// sources are then a 220 Hz sine of 0.14, with no step of their own (the
// default pattern jumps by most of its range every few samples).
inline bool& smooth_source() {
    static bool on = false;
    return on;
}

inline bool write_source(const fs::path& dir, int regions, int track) {
    fs::create_directories(dir / "Audio Files");
    const fs::path p = dir / source_path(track);
    sonora::WavWriter w;
    if (!w.open(p.string(), kRate, 1, sonora::WavWriter::Format::Float32, 0)) return false;
    std::vector<float> buf(static_cast<std::size_t>(kRegionFrames));
    for (int r = 0; r < regions; ++r) {
        for (int64_t f = 0; f < kRegionFrames; ++f) {
            buf[static_cast<std::size_t>(f)] =
                smooth_source()
                    ? 0.14f * std::sin(6.2831853f * 220.0f *
                                       static_cast<float>((r * kRegionFrames + f) % kRate) / kRate)
                    : 0.25f * static_cast<float>((f * 7 + r * 13 + track * 5) % 101) / 101.0f - 0.1f;
        }
        if (!w.write(buf.data(), buf.size())) return false;
    }
    return w.close();
}

// The placed file's one region on each track cut into `regions` that butt.
inline sonora::model::Snapshot cut(const sonora::model::Snapshot& placed, int regions) {
    using namespace sonora::model;
    Snapshot s = placed;
    auto edit = std::make_shared<EditState>(*s.edit);
    for (auto& tp : edit->tracks) {
        auto t = std::make_shared<TrackEdit>(*tp);
        for (auto& pp : t->playlists) {
            if (pp->id != t->active_playlist || pp->regions.empty()) continue;
            auto pl = std::make_shared<Playlist>(*pp);
            const Region base = pl->regions.front();
            pl->regions.clear();
            for (int k = 0; k < regions; ++k) {
                Region r = base;
                r.id = s.next_id++;
                r.position = base.position + k * kRegionFrames;
                r.source_offset = base.source_offset + k * kRegionFrames;
                r.length = kRegionFrames;
                pl->regions.push_back(r);
            }
            pp = pl;
        }
        tp = t;
    }
    s.edit = edit;
    return s;
}

struct Rig {
    fs::path dir;
    sonora::Session session;
    sonora::FakeBackend audio;
    std::unique_ptr<sonora::InProcessEngine> engine;
    sonora::api::Inbox inbox;
    sonora::model::Snapshot start;   // the document the server began with
    bool ok = false;

    // `max_sources` 0: the session's default source table.
    static sonora::SessionConfig config(const fs::path& d, int tracks, uint32_t max_sources = 0) {
        sonora::SessionConfig cfg;
        if (max_sources != 0) cfg.playback.max_sources = max_sources;
        cfg.dir = d.string();
        cfg.track_count = static_cast<std::size_t>(tracks);
        cfg.sample_rate = kRate;
        cfg.format = sonora::WavWriter::Format::Float32;
        cfg.ring_seconds = 0.5;
        cfg.playback.chunk_frames = 4096;
        cfg.playback.window_seconds = 0.1;
        cfg.playback.max_block_frames = 256;
        return cfg;
    }
    static sonora::FakeBackend::Config fake() {
        sonora::FakeBackend::Config c;
        c.quantum = kQuantum;
        c.output_capture_frames = 4 * kRate;
        return c;
    }

    // `edit` turns the cut document into the one the server starts from;
    // `opts` is the server's own, the document apart (a plug-in host, say).
    template <typename Edit>
    Rig(const fs::path& d, int tracks, int regions, Edit edit, uint32_t max_sources = 0,
        sonora::EngineControlServer::Options opts = {})
        : dir(d), session(config(d, tracks, max_sources)), audio(fake()) {
        std::string error;
        const auto fail = [&error](const char* what) {
            std::fprintf(stderr, "rig: %s: %s\n", what, error.c_str());
        };
        if (!session.create_dirs()) { fail("dirs"); return; }
        for (int t = 0; t < tracks; ++t) {
            if (!write_source(dir, regions, t)) {
                fail("source");
                return;
            }
        }
        if (!audio.open({"sonora", static_cast<uint32_t>(tracks), 2, kRate, ""}, session, error) ||
            !audio.activate(error)) {
            fail("fake backend");
            return;
        }
        session.disk().start();
        session.reader().start();
        sonora::model::Document doc(sonora::engine_document(session));
        std::vector<sonora::model::ReplicationUpdate> placed;
        for (int t = 0; t < tracks; ++t) {
            if (!sonora::place_file(doc, dir.string(), source_path(t), static_cast<std::size_t>(t), placed,
                                    error)) {
                fail("place");
                return;
            }
        }
        start = cut(doc.current(), regions);
        edit(start);
        opts.initial_document = std::make_shared<sonora::model::Snapshot>(start);
        engine = std::make_unique<sonora::InProcessEngine>(session, &audio, opts);
        ok = engine->connect(error);
        if (!ok) fail("connect");
    }
    Rig(const fs::path& d, int tracks, int regions)
        : Rig(d, tracks, regions, [](sonora::model::Snapshot&) {}) {}
    ~Rig() {
        if (engine) engine->shutdown();
        audio.deactivate();
        session.stop();
        if (engine) engine->server().after_deactivate();
        engine.reset();
        session.reader().stop();
    }

    const sonora::api::CommandReply* find(uint64_t seq) {
        engine->poll(inbox);
        for (const auto& r : inbox.replies) {
            if (r.seq == seq) return &r;
        }
        return nullptr;
    }
    // Progress-bounded: the control thread answers in order, so a reply
    // that never comes is a hang, reported after a minute.
    const sonora::api::CommandReply* await(uint64_t seq) {
        for (int i = 0; i < 600000; ++i) {
            if (const auto* r = find(seq)) return r;
            std::this_thread::sleep_for(std::chrono::microseconds(100));
        }
        return nullptr;
    }
    uint64_t submit(const sonora::model::Operation& op) {
        sonora::api::ModelRequest m;
        m.action = sonora::api::ModelAction::Apply;
        std::string why;
        if (!sonora::model::encode_operation(op, m.op, why)) return 0;
        return engine->submit(m);
    }
    bool apply(const sonora::model::Operation& op) {
        const auto* r = await(submit(op));
        if (r && r->result != sonora::DispatchResult::Ok) {
            std::fprintf(stderr, "  apply refused: %s\n", r->message.c_str());
        }
        return r && r->result == sonora::DispatchResult::Ok;
    }
    bool run(const char* id) {
        sonora::api::CommandRequest c;
        c.command = id;
        const auto* r = await(engine->send(c));
        return r && r->result == sonora::DispatchResult::Ok;
    }
    // Everything sent before has been handled, its plan built or not: the
    // control thread takes requests in order and answers this one after.
    bool sync() {
        sonora::api::CommandRequest c;
        c.command = "test.sync";
        return await(engine->send(c)) != nullptr;
    }
    // Plans asked of the builder so far, built or failed. Read after
    // sync(): the reply orders it after the control thread's writes.
    uint64_t plans() { return session.plans().last_epoch(); }

    // A whole reader pass begun after the call, so the window at the
    // playhead is linked.
    bool reader_turn() {
        const uint64_t before = session.reader().passes();
        session.reader().wake();
        for (int i = 0; i < 20000; ++i) {
            if (session.reader().passes() >= before + 2) return true;
            std::this_thread::sleep_for(std::chrono::microseconds(100));
        }
        return false;
    }
    bool roll() {
        if (!run("transport.play")) return false;
        for (int i = 0; i < 4000; ++i) {
            if (session.transport().state() == sonora::TransportState::Rolling) return true;
            if (audio.run_blocks(1) != 1) return false;
            reader_turn();
        }
        return false;
    }
    std::size_t drain(uint32_t index, std::vector<float>* into = nullptr) {
        float buf[4096];
        std::size_t total = 0;
        for (;;) {
            const std::size_t n = audio.read_output(index, buf, 4096);
            if (into) into->insert(into->end(), buf, buf + n);
            total += n;
            if (n < 4096) return total;
        }
    }
};

inline sonora::model::SetMix set_mix(const sonora::model::Snapshot& doc, std::size_t track,
                                     float gain_db, float pan) {
    sonora::model::SetMix op;
    op.mix = *doc.mix.find(doc.edit->tracks[track]->id);
    op.mix.gain_db = gain_db;
    op.mix.pan = pan;
    return op;
}

}  // namespace mix_move
