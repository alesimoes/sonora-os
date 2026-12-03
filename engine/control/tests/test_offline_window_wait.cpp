// SPDX-License-Identifier: GPL-3.0-or-later
//
// The offline render's wait for the window (ADR-0271, amendment of
// 2026-12-03). Thirty stereo tracks cut into short crossfaded pieces, each
// a few frames off the last in its source, as Sync Tracks leaves a session,
// rolled by a caller that runs every block itself and paces on the window
// as the offline bounce with inserts does. The reader takes no pass while
// blocks run, the worst case of the race the bounce used to win: once the
// pool is full, every buffer the reader unlinks during the wait waits for a
// block that never comes. Waiting without telling the reader so never makes
// the window resident; wait_window_idle() makes every one resident and no
// block misses a chunk.
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "sonora/closed_take.h"
#include "sonora/playback_controller.h"
#include "sonora/session.h"
#include "sonora/wav_writer.h"

#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
            return 1;                                                                  \
        }                                                                              \
    } while (0)

namespace {

using namespace sonora;
namespace fs = std::filesystem;
using Wait = PlaybackController::WindowWait;

constexpr uint32_t kRate = 48000;
constexpr uint32_t kBlock = 128;
constexpr int kTracks = 30;
constexpr int64_t kSourceFrames = 48000;
constexpr int64_t kPiece = 600;
constexpr int64_t kFade = 64;
constexpr int64_t kSessionFrames = 40000;
// Enough for a window read a run at a time; a wait still short after it
// never ends.
constexpr uint32_t kPassBound = 200;
const char* kDir = "offline_window_wait";

SessionConfig config(uint32_t pool_chunks) {
    SessionConfig cfg;
    cfg.dir = kDir;
    cfg.track_count = kTracks;
    cfg.channels_per_track = 2;
    cfg.ring_seconds = 0.1;
    cfg.sample_rate = kRate;
    cfg.playback.chunk_frames = 256;
    cfg.playback.window_seconds = 0.04;
    cfg.playback.max_block_frames = kBlock;
    cfg.playback.pool_chunks = pool_chunks;
    return cfg;
}

std::string source_path(int i) { return "Audio Files/s" + std::to_string(i) + ".wav"; }

bool write_sources() {
    std::vector<float> data(static_cast<std::size_t>(kSourceFrames));
    for (int i = 0; i < 2 * kTracks; ++i) {
        for (int64_t f = 0; f < kSourceFrames; ++f) {
            data[static_cast<std::size_t>(f)] = 0.001f * static_cast<float>((f + i) % 97);
        }
        WavWriter w;
        if (!w.open(std::string(kDir) + "/" + source_path(i), kRate, 1, WavWriter::Format::Float32, 0) ||
            !w.write(data.data(), data.size()) || !w.close()) {
            return false;
        }
    }
    return true;
}

// Each track's two sources cut every kPiece frames, each piece a little
// off the one before in its source, joined by a pre-aligned S-curve
// crossfade drawn on the next piece's handle.
model::Snapshot document(const Session& session) {
    model::Snapshot doc = engine_document(session);
    auto pool = std::make_shared<model::SourcePool>(*doc.sources);
    auto edit = std::make_shared<model::EditState>(*doc.edit);
    model::Id id = doc.next_id;
    for (int t = 0; t < kTracks; ++t) {
        model::Id src[2];
        for (int c = 0; c < 2; ++c) {
            model::Source s;
            s.id = src[c] = id++;
            s.path = source_path(2 * t + c);
            s.length = kSourceFrames;
            s.format = model::AudioFormat::Float32;
            s.kind = model::SourceKind::Imported;
            pool->sources.push_back(s);
        }
        auto track = std::make_shared<model::TrackEdit>(*edit->tracks[static_cast<std::size_t>(t)]);
        track->channels = 2;
        auto playlist = std::make_shared<model::Playlist>(*track->playlists[0]);
        playlist->regions.clear();
        playlist->crossfades.clear();
        for (int64_t pos = 0, k = 0; pos < kSessionFrames; pos += kPiece, ++k) {
            model::Region r;
            r.id = id++;
            r.name = "piece";
            r.position = pos;
            r.length = kPiece;
            r.source_offset = 1000 + pos + (k % 5) * 37;
            r.channels = {{src[0], 0}, {src[1], 0}};
            if (!playlist->regions.empty()) {
                model::Crossfade x;
                x.left = playlist->regions.back().id;
                x.right = r.id;
                x.length = kFade;
                x.align = model::Align::Pre;
                x.shape = model::FadeShape::SCurve;
                playlist->crossfades.push_back(x);
            }
            playlist->regions.push_back(r);
        }
        track->active_playlist = playlist->id;
        track->playlists[0] = playlist;
        edit->tracks[static_cast<std::size_t>(t)] = track;
    }
    doc.sources = pool;
    doc.edit = edit;
    doc.next_id = id;
    return doc;
}

struct Outcome {
    int waits = 0;
    int resident = 0;
    Wait first_failure = Wait::Resident;
    uint64_t misses = 0;
    bool rolled = false;
};

// The window as the bounce used to wait for it: the reader's passes alone.
Wait wait_passes_only(PlaybackController& ctl, Session& s) {
    const uint64_t gen = ctl.request_window();
    for (uint32_t i = 0; i < kPassBound && !ctl.window_resident(gen); ++i) {
        ctl.pump();
        s.reader().run_pass();
    }
    return ctl.window_resident(gen) ? Wait::Resident : Wait::NotRead;
}

// Rolls the session through, pacing every half window as
// bounce_offline_loop.cpp does. No reader thread: the reader passes only
// while the caller waits.
int roll(bool idle_wait, uint32_t pool_chunks, Outcome& out) {
    Session session(config(pool_chunks));
    PlaybackController ctl(session);
    std::string why;
    CHECK(ctl.show(document(session), why));
    CHECK(ctl.settle(10.0));
    std::vector<float> left(kBlock), right(kBlock);
    float* outs[2] = {left.data(), right.data()};
    backend::AudioBlock block{};
    block.outputs = outs;
    block.output_count = 2;
    block.nframes = kBlock;
    CHECK(ctl.locate(0, why));
    ctl.play();
    const uint64_t pace = static_cast<uint64_t>(0.04 * kRate / 2.0) / kBlock;
    uint64_t rolled = 0;
    for (int n = 0; n < 4000 && session.transport().playhead() < uint64_t(kSessionFrames); ++n) {
        ctl.pump();
        if (session.transport().state() == TransportState::Stopped) {
            // Not rolling yet: the locate and the roll land at a block.
            block.frame_time += kBlock;
            session.process(block);
            session.reader().run_pass();
            continue;
        }
        out.rolled = true;
        if (rolled++ % pace == 0) {
            ++out.waits;
            const Wait w = idle_wait ? ctl.wait_window_idle(kPassBound, nullptr)
                                     : wait_passes_only(ctl, session);
            if (w != Wait::Resident) {
                out.first_failure = w;
                break;
            }
            ++out.resident;
        }
        block.frame_time += kBlock;
        session.process(block);
    }
    out.misses = session.playback_misses();
    ctl.stop();
    ctl.after_deactivate();
    return 0;
}

int waiting_on_passes_alone_never_frees_a_full_pool() {
    Outcome o;
    CHECK(roll(false, 0, o) == 0);
    CHECK(o.rolled);
    // The scenario reaches the full pool: the old wait stops there.
    CHECK(o.first_failure == Wait::NotRead);
    CHECK(o.resident > 0);
    return 0;
}

int the_idle_wait_makes_every_window_resident() {
    Outcome o;
    CHECK(roll(true, 0, o) == 0);
    CHECK(o.rolled);
    CHECK(o.first_failure == Wait::Resident);
    CHECK(o.waits == o.resident);
    // The whole session, every half window, was waited for.
    CHECK(o.waits > static_cast<int>(kSessionFrames / (0.04 * kRate)));
    CHECK(o.misses == 0);
    return 0;
}

}  // namespace

int main() {
    fs::remove_all(kDir);
    fs::create_directories(std::string(kDir) + "/Audio Files");
    if (!write_sources()) {
        std::fprintf(stderr, "FAIL: cannot write the sources\n");
        return 1;
    }
    int rc = waiting_on_passes_alone_never_frees_a_full_pool();
    if (rc == 0) rc = the_idle_wait_makes_every_window_resident();
    fs::remove_all(kDir);
    if (rc == 0) std::printf("offline_window_wait: ok\n");
    return rc;
}
