// SPDX-License-Identifier: GPL-3.0-or-later
//
// The automation tests' rig (ADR-0027, ADR-0373): one session playing a
// known source on engine track 0 hard left, so out[0] is the source times
// the applied gain, with lanes put straight into the plan.
#pragma once

#define PLAYBACK_TEST_COUNT_HEAP 1
#include "playback_test.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "sonora/session.h"

namespace {


namespace fs = std::filesystem;
using namespace playback_test;
using sonora::kAutoGridFrames;
using sonora::kAutoPan;
using sonora::kAutoVolume;
using sonora::PlanAutoPoint;
using sonora::Session;
using sonora::Track;

constexpr uint32_t kChunk = 256;
constexpr uint32_t kMaxBlock = 256;
constexpr uint32_t kBlock = 97;
constexpr int64_t kSourceFrames = 40 * kChunk;

// 0 dB at 0 down to -40 dB at 4000, then a step back to -6 dB at 6000.
const std::vector<PlanAutoPoint> kRide = {{0, 0.0f}, {4000, -40.0f}, {6000, -40.0f},
                                          {6000, -6.0f}};

float gain_of_db(float db) { return std::pow(10.0f, db / 20.0f); }

// What the engine should apply at frame t for a volume lane, by the grid
// rule: exact at multiples of 32, linear between.
float expected_gain(const std::vector<PlanAutoPoint>& lane, int64_t t) {
    const auto n = static_cast<uint32_t>(lane.size());
    const int64_t g0 = t - t % kAutoGridFrames;
    const float c0 = gain_of_db(sonora::auto_lane_value(lane.data(), n, g0));
    const float c1 = gain_of_db(sonora::auto_lane_value(lane.data(), n, g0 + kAutoGridFrames));
    return c0 + (c1 - c0) * (static_cast<float>(t - g0) / static_cast<float>(kAutoGridFrames));
}

bool near(float a, float b, float tol = 2e-5f) {
    const float scale = std::fabs(b) > 1.0f ? std::fabs(b) : 1.0f;
    return std::fabs(a - b) <= tol * scale;
}

struct Rig {
    fs::path dir;
    std::unique_ptr<Session> session;
    std::vector<float> in;
    const float* in_ptrs[1];
    std::vector<float> out[2];
    float* out_ptrs[2];
    uint32_t slot = 0;
    // A Touch return at 250 ms outlasts kSourceFrames.
    int64_t source_frames = kSourceFrames;
    // Plan tracks playing the source, row r on engine track r; row 0 hard
    // left (out[0]), row 1 hard right (out[1]). Lanes are row 0's.
    uint32_t rows = 1;
    // Planned after `rows`, with no segment: empty tracks.
    uint32_t empty_rows = 0;
    // Row 0's mute lane, and the Master's volume lane (ADR-0027 §10): with
    // one, the plan carries a strip table of one row, the Master's.
    std::vector<PlanAutoPoint> track_mute;
    std::vector<PlanAutoPoint> master_volume;
    // Run on each plan before it is published (a pending mix, say).
    std::function<void(sonora::PlaybackPlan&)> shape;

    explicit Rig(const std::string& name, int tracks = 1, uint32_t automatch_ms = 250,
                 int64_t frames = kSourceFrames)
        : source_frames(frames) {
        dir = fs::temp_directory_path() / ("sonora_test_automation_" + name);
        fs::remove_all(dir);
        sonora::SessionConfig cfg;
        cfg.dir = dir.string();
        cfg.track_count = tracks;
        cfg.touch_return_ms = automatch_ms;
        cfg.format = sonora::WavWriter::Format::Float32;
        cfg.ring_seconds = 1.0;
        cfg.playback.chunk_frames = kChunk;
        cfg.playback.window_seconds = 0.02;
        cfg.playback.pool_chunks = 96;
        cfg.playback.max_block_frames = kMaxBlock;
        session = std::make_unique<Session>(cfg);
        session->create_dirs();
        in.assign(kMaxBlock, 0.0f);
        in_ptrs[0] = in.data();
        for (int o = 0; o < 2; ++o) {
            out[o].assign(kMaxBlock, 0.0f);
            out_ptrs[o] = out[o].data();
        }
        for (const auto& t : session->tracks()) t->set_rec_armed(false);
        // Mono, hard left: out[0] is the signal times the volume, exactly.
        session->tracks()[0]->set_pan(-1.0f);
    }
    ~Rig() {
        session.reset();
        std::error_code ec;
        fs::remove_all(dir, ec);
    }

    // The source and a plan whose track plays it with these lanes.
    bool load(const std::vector<PlanAutoPoint>& volume,
              const std::vector<PlanAutoPoint>& pan = {}) {
        Session& s = *session;
        const std::string path = (dir / "source.wav").string();
        if (!write_source(path, 5, 1, source_frames)) return false;
        std::string error;
        if (!s.reader().add_source(path, slot, error)) return false;
        return publish(volume, pan, {});
    }

    // With `owners`, the document track each engine track plays, as
    // PlaybackController fills them in every plan; none: 0 on each.
    bool publish(const std::vector<PlanAutoPoint>& volume,
                 const std::vector<PlanAutoPoint>& pan,
                 const std::vector<uint64_t>& owners = {}) {
        Session& s = *session;
        std::vector<SegmentSpec> specs;
        for (uint32_t r = 0; r < rows; ++r) {
            SegmentSpec sp;
            sp.track = r;
            sp.end = source_frames;
            sp.source_slot = slot;
            specs.push_back(sp);
        }
        const auto total = static_cast<uint32_t>(volume.size() + pan.size() + track_mute.size() +
                                                 master_volume.size());
        const auto mix = static_cast<uint32_t>(owners.size());
        const uint32_t strips = master_volume.empty() ? 0u : 1u;
        sonora::PlaybackPlan* p = make_plan(s.plans().next_epoch(), rows + empty_rows, specs,
                                            kChunk, 0, mix, total, strips);
        for (uint32_t e = 0; e < mix; ++e) p->track_mix[e].track = owners[e];
        uint32_t at = 0;
        p->tracks[0].auto_first[kAutoVolume] = at;
        p->tracks[0].auto_count[kAutoVolume] = static_cast<uint32_t>(volume.size());
        for (const PlanAutoPoint& v : volume) p->auto_points[at++] = v;
        p->tracks[0].auto_first[kAutoPan] = at;
        p->tracks[0].auto_count[kAutoPan] = static_cast<uint32_t>(pan.size());
        for (const PlanAutoPoint& v : pan) p->auto_points[at++] = v;
        p->tracks[0].auto_first[sonora::kAutoMute] = at;
        p->tracks[0].auto_count[sonora::kAutoMute] = static_cast<uint32_t>(track_mute.size());
        for (const PlanAutoPoint& v : track_mute) p->auto_points[at++] = v;
        if (strips != 0) {
            p->strips[0].first[sonora::kStripVolume] = at;
            p->strips[0].count[sonora::kStripVolume] = static_cast<uint32_t>(master_volume.size());
            for (const PlanAutoPoint& v : master_volume) p->auto_points[at++] = v;
        }
        if (shape) shape(*p);
        if (!publish_plan(s, p)) return false;
        s.reader().run_pass();
        return true;
    }

    bool loop(uint64_t a, uint64_t b) {
        Session& s = *session;
        std::string error;
        if (!s.set_loop(a, b, &error)) return false;
        for (int k = 0; k < 8 && s.loop_pending(); ++k) {
            s.reader().run_pass();
            s.pump_loop();
        }
        return !s.loop_pending();
    }

    // Stopped there, with a settled callback after the one that jumped.
    bool park(uint64_t frame) {
        Session& s = *session;
        if (!s.post_locate(frame)) return false;
        s.reader().run_pass();
        block();
        s.reader().run_pass();
        block();
        return s.transport().playhead() == frame;
    }

    void block(uint32_t n = kBlock) {
        sonora::backend::AudioBlock b{};
        b.inputs = in_ptrs;
        b.input_count = 1;
        b.outputs = out_ptrs;
        b.output_count = 2;
        b.nframes = n;
        sonora::backend::ProcessCallback& cb = *session;
        t_counting = true;
        cb.process(b);
        t_counting = false;
        session->reader().run_pass();
    }
};

}  // namespace
