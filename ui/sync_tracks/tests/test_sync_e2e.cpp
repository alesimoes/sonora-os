// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks end to end (ADR-0353): a session written to disk with its
// WAV files, the real `sonora-analyze sync-tracks` child run through the
// window's process runner (progress lines, the strict report reader), the
// planner's Compound applied to the model, and the result checked on the
// timeline: the tracks recorded late or early by a known amount land on
// the reference within the Tight tolerance, the apply is one undo step,
// and undo puts every playlist back as it was.
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "model_test.h"
#include "sonora/model/session_file.h"
#include "sonora/ui_sync_tracks/sync_job.h"
#include "sonora/ui_sync_tracks/sync_plan.h"
#include "sonora/wav_writer.h"
#include "sync_synth.h"

using namespace model_test;
using namespace sonora::ui_sync_tracks;
namespace ss = sync_synth;
namespace analyze = sonora::analyze;
namespace fs = std::filesystem;

namespace {

constexpr double kSeconds = 20.0;
constexpr Frames kLead = 48000;          // region start: room to move earlier
constexpr double kToleranceFrames = 72;  // 1.5 ms, the Tight preset

struct Track {
    const char* name;
    double late_ms;  // how late it was played against the reference
    Id id = 0, playlist = 0;
};

bool write_wav(const std::string& path, const std::vector<float>& x) {
    sonora::WavWriter w;
    if (!w.open(path, 48000u, 1, sonora::WavWriter::Format::Float32, 0)) return false;
    return w.write(x.data(), x.size()) && w.close();
}

std::vector<float> render(int k, const std::vector<double>& beats, double late_ms) {
    std::vector<float> x = ss::silence(kSeconds);
    if (k == 0) {
        ss::kit_signal(x, ss::kit(beats), 1);
        return x;
    }
    // The same attack as the kit, so the only distance to it is the one
    // put in here (an attack-shape bias would blur the check).
    ss::Notes n = k == 1 ? ss::quarters(beats) : ss::bassline(beats, 7);
    ss::offset(n, late_ms);
    ss::burst(x, n, std::uint64_t(10 + k));
    return x;
}

int add_audio(History& h, const fs::path& dir, Track& t, const std::vector<float>& x) {
    Ids ids(h.current());
    const AddTrack at = add_track(ids, t.name);
    CHECK_APPLY(h, at);
    AddSource s;
    s.source.id = h.current().next_id;
    s.source.path = std::string("Audio Files/") + t.name + ".wav";
    s.source.channels = 1;
    s.source.length = Frames(x.size());
    s.source.kind = SourceKind::Recorded;
    s.source.take = std::int64_t(s.source.id);
    s.source.recorded_on_track = at.track;
    CHECK(write_wav((dir / s.source.path).string(), x));
    CHECK_APPLY(h, s);
    PlaceRegion p;
    p.playlist = at.playlist;
    p.region.id = h.current().next_id;
    p.region.name = t.name;
    p.region.position = kLead;
    p.region.source_offset = kLead;
    p.region.length = Frames(x.size()) - kLead;
    p.region.channels = {{s.source.id, 0}};
    CHECK_APPLY(h, p);
    t.id = at.track;
    t.playlist = at.playlist;
    return 0;
}

const Playlist* active(const Snapshot& s, Id track) {
    for (const auto& t : s.edit->tracks)
        if (t->id == track)
            for (const auto& p : t->playlists)
                if (p->id == t->active_playlist) return p.get();
    return nullptr;
}

// Where source frame `src` plays on the timeline, from the region holding it.
bool timeline_of(const Playlist& p, Frames src, Frames& at) {
    for (const Region& r : p.regions)
        if (src >= r.source_offset && src < r.source_offset + r.length) {
            at = r.position + (src - r.source_offset);
            return true;
        }
    return false;
}

std::vector<Region> regions_of(const Snapshot& s, const std::vector<Track>& tracks) {
    std::vector<Region> v;
    for (const Track& t : tracks) {
        const Playlist* p = active(s, t.id);
        if (p) v.insert(v.end(), p->regions.begin(), p->regions.end());
    }
    return v;
}

int run_analysis(const std::string& session, const std::string& ref, analyze::SyncReport& report) {
    std::string why;
    auto runner = make_sync_process_runner(SONORA_ANALYZE_EXE, why);
    CHECK(runner != nullptr);
    SyncJobRequest q;
    q.session_path = session;
    q.reference = ref;
    // The assertions below are Tight's; the window's default is Natural.
    q.tolerance_ms = 1.5;
    q.strength = 1.0;
    CHECK(runner->start(q, why));
    SyncJobProgress last;
    SyncJobOutcome out;
    // Ends when the child does; the runner never blocks.
    while (!runner->poll(last, out)) {
    }
    if (out.kind != SyncJobOutcome::Kind::Done) std::fprintf(stderr, "analysis: %s\n", out.message.c_str());
    CHECK(out.kind == SyncJobOutcome::Kind::Done);
    CHECK(last.known && last.step == last.steps && last.steps > 0);
    report = out.report;
    return 0;
}

}  // namespace

int main() {
    const fs::path dir = fs::temp_directory_path() / "sonora_sync_e2e";
    fs::remove_all(dir);
    fs::create_directories(dir / "Audio Files");
    const std::vector<double> beats = ss::constant_beats(120.0, kSeconds, 1.5);

    std::vector<Track> tracks = {{"Drums", 0.0}, {"Clap", 10.0}, {"Perc", -8.0}};
    History h{new_session(settings())};
    for (std::size_t k = 0; k < tracks.size(); ++k)
        if (add_audio(h, dir, tracks[k], render(int(k), beats, tracks[k].late_ms))) return 1;
    std::string bytes, err;
    WriteInfo info;
    info.written_by = "sync e2e test";
    CHECK(serialize(h.current(), info, bytes, err));
    const std::string session = (dir / "Sync.sonora").string();
    std::ofstream(session, std::ios::binary) << bytes;

    analyze::SyncReport report;
    if (run_analysis(session, std::to_string(tracks[0].id), report)) return 1;
    std::printf("report: %zu units, bpm %.2f\n", report.units.size(), report.bpm);

    const Snapshot before = h.current();
    const std::vector<Region> regions_before = regions_of(before, tracks);
    const std::size_t depth = h.undo_depth();
    SyncPlan plan;
    std::string why;
    auto next = std::make_shared<Id>(before.next_id);
    if (!build_sync_plan(report, before, playlists_fingerprint(before, applied_tracks(report)),
                         [next] { return (*next)++; }, {}, plan, why)) {
        std::fprintf(stderr, "FAIL plan refused: %s\n", why.c_str());
        return 1;
    }
    CHECK_APPLY(h, plan.compound);
    CHECK(h.undo_depth() == depth + 1);

    for (const Track& t : tracks) {
        const Playlist* was = active(before, t.id);
        const Playlist* now = active(h.current(), t.id);
        CHECK(was && now);
        // Every quarter second of the source: where it plays now against
        // where it played, which must undo the lateness put in.
        const double want = -t.late_ms * 48.0;
        double worst = 0.0;
        for (Frames src = kLead + 24000; src < Frames(kSeconds * 48000) - 24000; src += 12000) {
            Frames a = 0, b = 0;
            CHECK(timeline_of(*was, src, a));
            if (!timeline_of(*now, src, b)) continue;  // inside a join's cut
            worst = std::max(worst, std::fabs(double(b - a) - want));
        }
        std::printf("%s: late %.1f ms, worst residual %.2f ms, %zu regions\n", t.name, t.late_ms, worst / 48.0,
                    now->regions.size());
        CHECK(worst <= kToleranceFrames);
    }

    CHECK(h.undo());
    CHECK(h.undo_depth() == depth);
    CHECK(regions_of(h.current(), tracks) == regions_before);
    CHECK(playlists_fingerprint(h.current(), applied_tracks(report)) ==
          playlists_fingerprint(before, applied_tracks(report)));
    std::string bytes_after;
    CHECK(serialize(h.current(), info, bytes_after, err));
    CHECK(bytes_after == bytes);
    fs::remove_all(dir);
    std::printf("ui_sync_tracks_e2e: all checks passed\n");
    return 0;
}
