// SPDX-License-Identifier: GPL-3.0-or-later
//
// Consolidate on several tracks (ADR-0288): one job renders the tracks in
// turn and ONE Compound commits them, so one revision and one undo step; a
// cancel, a track that fails, a refused commit or a refusal up front leaves
// the document as it was and no file of the batch on disk, naming the
// track. Through the server: the capability is announced and a Record is
// refused while the job runs.
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "sonora/api/consolidate_argument.h"
#include "sonora/closed_take.h"
#include "sonora/consolidate_batch.h"
#include "sonora/consolidate_job.h"
#include "sonora/engine_control_in_process.h"
#include "sonora/model/operations.h"
#include "sonora/session.h"
#include "sonora/wav_writer.h"

#define CHECK(cond)                                                                \
    do {                                                                           \
        if (!(cond)) {                                                             \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                              \
        }                                                                          \
    } while (0)

namespace {

using namespace sonora;
namespace fs = std::filesystem;

constexpr int kTracks = 3;

struct Rig {
    SessionConfig cfg;
    std::unique_ptr<Session> session;
    std::unique_ptr<model::Document> doc;
    std::vector<model::Id> tracks, playlists;
};

bool apply(Rig& r, const model::Operation& op) {
    model::ReplicationUpdate u;
    std::string err;
    const bool ok = r.doc->apply(op, u, err);
    if (!ok) std::fprintf(stderr, "  apply: %s\n", err.c_str());
    return ok;
}

// Each of `tracks` tracks plays its own 1000-frame source as two regions
// of 200 frames from 0.
bool make_rig(Rig& r, const char* dir, int tracks = kTracks) {
    constexpr int regions = 2;
    r.cfg.dir = (fs::temp_directory_path() / dir).string();
    fs::remove_all(r.cfg.dir);
    r.cfg.track_count = tracks;
    r.cfg.ring_seconds = 0.01;
    r.cfg.format = WavWriter::Format::Float32;
    r.session = std::make_unique<Session>(r.cfg);
    if (!r.session->create_dirs()) return false;
    r.doc = std::make_unique<model::Document>(engine_document(*r.session));
    const uint32_t rate = r.doc->current().settings.sample_rate;
    for (int i = 0; i < tracks; ++i) {
        const model::TrackEdit& t = *r.doc->current().edit->tracks[static_cast<std::size_t>(i)];
        r.tracks.push_back(t.id);
        r.playlists.push_back(t.active_playlist);
        const uint16_t ch = t.channels;
        const std::string name = "src" + std::to_string(i) + ".wav";
        WavWriter w;
        if (!w.open(r.cfg.dir + "/Audio Files/" + name, rate, ch, WavWriter::Format::Float32, 0)) {
            return false;
        }
        const std::vector<float> block(1000u * ch, 0.25f * static_cast<float>(i + 1));
        if (!w.write(block.data(), 1000) || !w.close()) return false;
        model::AddSource add;
        add.source.id = r.doc->current().next_id;
        add.source.path = "Audio Files/" + name;
        add.source.channels = ch;
        add.source.length = 1000;
        add.source.format = model::AudioFormat::Float32;
        if (!apply(r, add)) return false;
        const model::Frames len = 400 / regions;
        for (int k = 0; k < regions; ++k) {
            model::PlaceRegion p;
            p.playlist = t.active_playlist;
            p.region.id = r.doc->current().next_id;
            p.region.name = "r";
            p.region.position = k * len;
            p.region.length = len;
            p.region.source_offset = k * len;
            for (uint16_t c = 0; c < ch; ++c) p.region.channels.push_back({add.source.id, c});
            p.split_right_id = p.region.id + 1;
            if (!apply(r, p)) return false;
        }
    }
    return true;
}

std::vector<ConsolidateRequest> all_tracks(const Rig& r, const std::string& name = "") {
    std::vector<ConsolidateRequest> out;
    for (const model::Id t : r.tracks) {
        ConsolidateRequest rq;
        rq.track = t;
        rq.start = 0;
        rq.end = 400;
        rq.name = name;
        out.push_back(rq);
    }
    return out;
}

const ConsolidateFreeBytes kPlenty = [](const std::string&, uint64_t& out) {
    out = uint64_t{1} << 40;
    return true;
};

const model::Playlist* playlist_of(const model::Snapshot& s, model::Id id) {
    for (const auto& t : s.edit->tracks) {
        for (const auto& p : t->playlists) {
            if (p->id == id) return p.get();
        }
    }
    return nullptr;
}

int consolidated_files(const Rig& r) {
    int n = 0;
    for (const auto& e : fs::directory_iterator(r.cfg.dir + "/Audio Files")) {
        if (e.path().filename().string().find("_cons_") != std::string::npos) ++n;
    }
    return n;
}

// The job's worker sets finished(); nothing here waits on a clock.
ConsolidateJob::Result run(ConsolidateJob& job, const Rig& r,
                           const std::vector<ConsolidateRequest>& resolved) {
    job.start(r.doc->current(), r.cfg.dir, resolved);
    while (!job.finished()) std::this_thread::yield();
    return job.collect();
}

bool every_playlist_has(const Rig& r, std::size_t regions) {
    for (const model::Id p : r.playlists) {
        const model::Playlist* pl = playlist_of(r.doc->current(), p);
        if (pl == nullptr || pl->regions.size() != regions) return false;
    }
    return true;
}

int test_three_tracks_one_undo_step() {
    Rig r;
    CHECK(make_rig(r, "sonora_consolidate_batch_one_step"));
    std::vector<ConsolidateRequest> resolved;
    std::string err;
    CHECK(consolidate_check_batch(r.doc->current(), all_tracks(r, "Mix"), r.cfg.dir, kPlenty,
                                  resolved, err));
    CHECK(resolved.size() == 3 && resolved[1].playlist == r.playlists[1]);
    CHECK(resolved[1].name == "Mix " + r.doc->current().edit->tracks[1]->name);

    ConsolidateJob job;
    ConsolidateJob::Result done = run(job, r, resolved);
    CHECK(done.ok && !done.cancelled && done.items.size() == 3 && job.permille() == 1000);
    CHECK(consolidated_files(r) == 3);

    const uint64_t rev = r.doc->current().revision;
    const std::size_t depth = r.doc->history().undo_depth();
    const std::size_t pool = r.doc->current().sources->sources.size();
    std::vector<model::ReplicationUpdate> updates;
    CHECK(consolidate_commit_batch(*r.doc, r.cfg.dir, done.items, updates, err));
    CHECK(updates.size() == 1 && r.doc->current().revision == rev + 1);
    CHECK(r.doc->history().undo_depth() == depth + 1);
    CHECK(r.doc->current().sources->sources.size() == pool + 3);
    CHECK(every_playlist_has(r, 1));
    const model::Playlist* p1 = playlist_of(r.doc->current(), r.playlists[1]);
    CHECK(p1->regions[0].length == 400 && p1->regions[0].name == resolved[1].name);

    model::ReplicationUpdate u;
    CHECK(r.doc->undo(u, err));
    CHECK(every_playlist_has(r, 2));
    CHECK(r.doc->redo(u, err));
    CHECK(every_playlist_has(r, 1));
    return 0;
}

// A render that, on its `when`-th call, does `what` and then renders.
ConsolidateJob::RenderFn on_call(int when, std::function<bool(std::string&)> what) {
    auto calls = std::make_shared<int>(0);
    return [=](const model::Snapshot& s, const std::string& dir, const ConsolidateRequest& rq,
               const ConsolidateHooks& hooks, RenderedRange& out, std::string& error) {
        if (++*calls == when && !what(error)) return false;
        return render_range(s, dir, rq, hooks, out, error);
    };
}

int test_cancel_and_failure_leave_nothing() {
    Rig r;
    CHECK(make_rig(r, "sonora_consolidate_batch_cancel"));
    std::vector<ConsolidateRequest> resolved;
    std::string err;
    CHECK(consolidate_check_batch(r.doc->current(), all_tracks(r), r.cfg.dir, kPlenty, resolved,
                                  err));
    const uint64_t rev = r.doc->current().revision;

    // Cancel while track 2 renders: track 1's file goes too.
    ConsolidateJob* self = nullptr;
    ConsolidateJob cancelled(on_call(2, [&self](std::string&) {
        self->cancel();
        return true;
    }));
    self = &cancelled;
    ConsolidateJob::Result c = run(cancelled, r, resolved);
    CHECK(!c.ok && c.cancelled && c.failed_track == r.tracks[1]);
    CHECK(consolidated_files(r) == 0 && r.doc->current().revision == rev);

    // Track 2 fails (the disk is full): track 1's file goes, track 2 is named.
    ConsolidateJob failing(on_call(2, [](std::string& error) {
        error = "the disk is full";
        return false;
    }));
    ConsolidateJob::Result f = run(failing, r, resolved);
    CHECK(!f.ok && !f.cancelled && f.failed_track == r.tracks[1] && f.items.size() == 1);
    CHECK(consolidated_files(r) == 0 && r.doc->current().revision == rev);
    const std::string named = consolidate_name_track(r.doc->current(), f.failed_track, f.error);
    CHECK(named == r.doc->current().edit->tracks[1]->name + ": the disk is full");
    return 0;
}

int test_refused_up_front() {
    Rig r;
    CHECK(make_rig(r, "sonora_consolidate_batch_refused"));
    std::vector<ConsolidateRequest> resolved;
    std::string err;

    // Not enough space: needed and free are both named, nothing rendered.
    const ConsolidateFreeBytes tight = [](const std::string&, uint64_t& out) {
        out = uint64_t{10} << 20;
        return true;
    };
    CHECK(!consolidate_check_batch(r.doc->current(), all_tracks(r), r.cfg.dir, tight, resolved,
                                   err));
    CHECK(err.find("65 MB") != std::string::npos && err.find("10 MB are free") != std::string::npos);
    CHECK(err.find("Nothing was consolidated.") != std::string::npos);
    std::string why;
    CHECK(consolidate_space_ok(1000, (uint64_t{64} << 20) + 1100, why));
    CHECK(!consolidate_space_ok(1000, (uint64_t{64} << 20) + 1099, why));

    // A track that is not there is named by its id.
    std::vector<ConsolidateRequest> rqs = all_tracks(r);
    rqs[1].track = 999999;
    CHECK(!consolidate_check_batch(r.doc->current(), rqs, r.cfg.dir, kPlenty, resolved, err));
    CHECK(err.rfind("track 999999: ", 0) == 0);

    // A range the model refuses (no region there) names its track.
    rqs = all_tracks(r);
    rqs[2].start = 600;
    rqs[2].end = 700;
    CHECK(!consolidate_check_batch(r.doc->current(), rqs, r.cfg.dir, kPlenty, resolved, err));
    CHECK(err.rfind(r.doc->current().edit->tracks[2]->name + ": ", 0) == 0);
    CHECK(consolidated_files(r) == 0);
    return 0;
}

int test_member_count_refused_whole() {
    Rig r;
    // Each track is an AddSource and a placement: 129 tracks are 258
    // members, past one compound's 256.
    CHECK(make_rig(r, "sonora_consolidate_batch_members", 129));
    std::vector<ConsolidateRequest> resolved;
    std::string err;
    CHECK(!consolidate_check_batch(r.doc->current(), all_tracks(r), r.cfg.dir, kPlenty, resolved,
                                   err));
    if (err.find("at most 256") == std::string::npos) std::fprintf(stderr, "  %s\n", err.c_str());
    CHECK(err.find("on 129 tracks") != std::string::npos && err.find("at most 256") != std::string::npos);
    return 0;
}

int test_commit_refused_when_a_track_went() {
    Rig r;
    CHECK(make_rig(r, "sonora_consolidate_batch_gone"));
    std::vector<ConsolidateRequest> resolved;
    std::string err;
    CHECK(consolidate_check_batch(r.doc->current(), all_tracks(r), r.cfg.dir, kPlenty, resolved,
                                  err));
    ConsolidateJob job;
    ConsolidateJob::Result done = run(job, r, resolved);
    CHECK(done.ok && consolidated_files(r) == 3);
    CHECK(apply(r, model::RemoveTrack{r.tracks[1]}));
    const uint64_t rev = r.doc->current().revision;
    std::vector<model::ReplicationUpdate> updates;
    CHECK(!consolidate_commit_batch(*r.doc, r.cfg.dir, done.items, updates, err));
    CHECK(err.rfind("track " + std::to_string(r.tracks[1]) + ": ", 0) == 0);
    CHECK(updates.empty() && r.doc->current().revision == rev && consolidated_files(r) == 0);
    return 0;
}

// --- through the server ------------------------------------------------------

const api::CommandReply* reply(const api::Inbox& in, uint64_t seq) {
    for (const api::CommandReply& rp : in.replies) {
        if (rp.seq == seq) return &rp;
    }
    return nullptr;
}

int last_state(const api::Inbox& in) {
    int state = -1;
    for (const auto& e : in.events) {
        if (e.kind == api::EventKind::Consolidate) state = static_cast<int>(e.flags);
    }
    return state;
}

template <typename Done>
void until(InProcessEngine& engine, api::Inbox& in, Done done) {
    // Bounded by the engine's own events; a hang is ctest's timeout.
    while (!done()) {
        engine.poll(in);
        std::this_thread::yield();
    }
}

int test_record_refused_while_running() {
    Rig r;
    CHECK(make_rig(r, "sonora_consolidate_batch_server"));
    std::atomic<bool> release{false};
    EngineControlServer::Options opts;
    opts.initial_document = std::make_shared<model::Snapshot>(r.doc->current());
    // The render waits for the test, so the job is surely running when
    // Record arrives.
    opts.consolidate_render = [&release](const model::Snapshot& s, const std::string& dir,
                                         const ConsolidateRequest& rq,
                                         const ConsolidateHooks& hooks, RenderedRange& out,
                                         std::string& error) {
        while (!release.load() && !(hooks.cancel != nullptr && hooks.cancel->load())) {
            std::this_thread::yield();
        }
        return render_range(s, dir, rq, hooks, out, error);
    };
    InProcessEngine engine(*r.session, nullptr, opts);
    std::string error;
    CHECK(engine.connect(error));
    const auto& caps = engine.hello().capabilities;
    CHECK(std::find(caps.begin(), caps.end(), api::kCapabilityConsolidateBatch) != caps.end());

    api::Inbox in;
    api::ConsolidateArgument a;
    a.track = r.tracks[0];
    a.extra = {{r.tracks[1], 0}, {r.tracks[2], 0}};
    a.start = 0;
    a.end = 400;
    api::CommandRequest c;
    c.command = "session.consolidate";
    c.argument = api::format_consolidate_argument(a);
    uint64_t seq = engine.send(c);
    until(engine, in, [&] { return reply(in, seq) != nullptr; });
    CHECK(reply(in, seq)->result == DispatchResult::Ok);

    api::CommandRequest rec;
    rec.command = "transport.record";
    seq = engine.send(rec);
    until(engine, in, [&] { return reply(in, seq) != nullptr; });
    CHECK(reply(in, seq)->result == DispatchResult::Failed);
    CHECK(reply(in, seq)->message == kConsolidateRecordRefusal);

    release.store(true);
    until(engine, in, [&] {
        const int s = last_state(in);
        return s == static_cast<int>(api::kConsolidateDone) ||
               s == static_cast<int>(api::kConsolidateFailed);
    });
    CHECK(last_state(in) == static_cast<int>(api::kConsolidateDone));
    CHECK(std::count_if(in.model.begin(), in.model.end(), [](const api::ModelUpdate& m) {
              return m.kind == api::ModelUpdateKind::Op;
          }) == 1);
    CHECK(consolidated_files(r) == 3);
    engine.shutdown();
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_three_tracks_one_undo_step();
    failed += test_cancel_and_failure_leave_nothing();
    failed += test_refused_up_front();
    failed += test_member_count_refused_whole();
    failed += test_commit_refused_when_a_track_went();
    failed += test_record_refused_while_running();
    if (failed == 0) std::printf("consolidate_batch: ok\n");
    return failed == 0 ? 0 : 1;
}
