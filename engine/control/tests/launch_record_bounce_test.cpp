// SPDX-License-Identifier: GPL-3.0-or-later
//
// The engine's LaunchController (ADR-0224 sections 3 and 4) over a real
// document and a real session: a played sequence bounces into arrangement
// regions at the transitions' frames, in phase, as one undo step; a take
// recorded into a cell goes through the disk thread, survives a crash as an
// orphan the next open offers, and closed normally lands on the track's
// "Launcher" playlist and plays from its cell. The audio side is a port
// over the real StateMachineLauncher and rings, run in Session::process()'s
// order. No wall-clock wait: every wait is a bounded count of blocks.
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "sonora/closed_take.h"
#include "sonora/launch/state_machine_launcher.h"
#include "sonora/launch_controller_impl.h"
#include "sonora/orphan_offer.h"
#include "sonora/ringbuffer.h"
#include "sonora/session.h"
#include "sonora/track.h"

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

namespace fs = std::filesystem;
using namespace sonora;

// 120 BPM in 4/4 at 48 kHz: a beat is 24000 frames, a bar 96000.
launch::TransportSnapshot transport() {
    launch::TransportSnapshot t;
    t.sample_rate = 48000.0;
    t.tempo_bpm = 120.0;
    t.beats_per_bar = 4;
    return t;
}
constexpr std::int64_t kBar = 96000;
// Not a divisor of the bar, so every transition lands inside a block.
constexpr std::uint32_t kBlock = 700;

struct SilentVoices final : LaunchVoiceSource {
    void start(std::uint32_t, const ResolvedClip&, std::uint32_t) override { ++starts; }
    void stop(std::uint32_t, std::uint32_t) override {}
    int starts = 0;
};

struct PendingClip {
    std::uint32_t track;
    std::uint32_t scene;
    ResolvedClip clip;
};

// The audio side as Session::process() runs it (ADR-0224 section 1): drain
// the clip ring into the table, advance, drive the voices, push the events.
class RingPort final : public LaunchAudioPort {
public:
    RingPort(std::uint32_t tracks, std::uint32_t scenes, std::size_t events)
        : launcher_(config(tracks, scenes)), table_(tracks, scenes), clips_(64),
          events_(events) {}

    launch::Launcher& launcher() override { return launcher_; }
    bool push_clip(std::uint32_t track, std::uint32_t scene, const ResolvedClip& clip) override {
        const PendingClip p{track, scene, clip};
        return clips_.write(&p, 1) == 1;
    }
    bool pop_event(LaunchEvent& out) override { return events_.read(&out, 1) == 1; }
    std::uint64_t events_lost() const override { return lost_; }

    void run_block(std::int64_t start, std::uint32_t frames) {
        PendingClip p{};
        while (clips_.read(&p, 1) == 1) table_.set(p.track, p.scene, p.clip);
        launcher_.set_transport(transport());
        const launch::TransitionList list = launcher_.advance(start, frames);
        drive_voices(list, table_, voices, counts);
        for (std::uint32_t i = 0; i < list.count; ++i) {
            const LaunchEvent e = to_event(list[i], start);
            if (events_.write(&e, 1) != 1) ++lost_;
        }
    }

    SilentVoices voices;
    DriveCounts counts;

private:
    static launch::LauncherConfig config(std::uint32_t tracks, std::uint32_t scenes) {
        launch::LauncherConfig c;
        c.tracks = tracks;
        c.scenes = scenes;
        return c;
    }

    launch::StateMachineLauncher launcher_;
    ClipTable table_;
    RingBuffer<PendingClip> clips_;
    RingBuffer<LaunchEvent> events_;
    std::uint64_t lost_ = 0;
};

struct Rig {
    fs::path dir;
    std::unique_ptr<Session> session;
    std::unique_ptr<model::Document> doc;
    std::unique_ptr<RingPort> port;
    std::unique_ptr<LaunchControllerImpl> ctl;
    std::int64_t frame = 0;
    std::vector<float> input = std::vector<float>(kBlock, 0.25f);

    explicit Rig(const char* name, std::size_t events = 256) {
        dir = fs::temp_directory_path() / name;
        std::error_code ec;
        fs::remove_all(dir, ec);
        SessionConfig cfg;
        cfg.dir = dir.string();
        cfg.track_count = 2;
        session = std::make_unique<Session>(cfg);
        session->create_dirs();
        doc = std::make_unique<model::Document>(engine_document(*session));
        port = std::make_unique<RingPort>(2, 2, events);
        LaunchControllerConfig lc;
        lc.tracks = 2;
        lc.scenes = 2;
        ctl = std::make_unique<LaunchControllerImpl>(lc);
        ctl->set_transport(transport());
        ctl->attach(doc.get(), session.get(), port.get());
    }
    ~Rig() {
        ctl.reset();
        session.reset();
        std::error_code ec;
        fs::remove_all(dir, ec);
    }

    model::Id track_id(std::size_t t) const { return doc->current().edit->tracks[t]->id; }

    const model::Playlist* active(std::size_t t) const {
        const model::TrackEdit& tr = *doc->current().edit->tracks[t];
        for (const auto& p : tr.playlists) {
            if (p->id == tr.active_playlist) return p.get();
        }
        return nullptr;
    }

    const model::Region* at(std::size_t t, std::int64_t position) const {
        for (const model::Region& r : active(t)->regions) {
            if (r.position == position) return &r;
        }
        return nullptr;
    }

    // A region of `length` on track t's active playlist, its source played
    // from `offset`; far from where the bounces write.
    model::Id add_region(std::size_t t, std::int64_t offset, std::int64_t length) {
        const model::Id src = doc->current().next_id;
        model::Compound c;
        model::Source s;
        s.id = src;
        s.path = "Audio Files/clip" + std::to_string(t) + ".wav";
        s.length = offset + length;
        c.ops.emplace_back(model::AddSource{s});
        model::PlaceRegion place;
        place.playlist = active(t)->id;
        place.region.id = src + 1;
        place.region.name = "clip" + std::to_string(t);
        place.region.position = 10 * kBar;
        place.region.length = length;
        place.region.source_offset = offset;
        place.region.channels.push_back({src, 0});
        place.split_right_id = src + 2;
        c.ops.emplace_back(place);
        model::ReplicationUpdate u;
        std::string why;
        if (!doc->apply(model::Operation{c}, u, why)) {
            std::fprintf(stderr, "  region refused: %s\n", why.c_str());
            return 0;
        }
        return src + 1;
    }

    // The launcher alone, as Session::process() would run it, to `to`.
    void play_to(std::int64_t to) {
        for (; frame < to; frame += kBlock) port->run_block(frame, kBlock);
    }

    // One recorded block: the session's callback, then the launcher on the
    // same frames, the disk thread's pass and the control loop's.
    void record_block() {
        const float* inputs[2] = {input.data(), input.data()};
        backend::AudioBlock block{};
        block.inputs = inputs;
        block.input_count = 2;
        block.nframes = kBlock;
        const auto start = static_cast<std::int64_t>(session->transport().playhead());
        session->process(block);
        port->run_block(start, kBlock);
        session->disk().drain_once();
        ctl->pump();
    }
};

// Track 0 loops a half-bar clip from bar 1 to bar 3, track 1 a one-bar clip
// from bar 2 to bar 4: the passes land on the transitions' frames, one per
// loop length, grouped, with the clip's source offset.
int test_bounce_lands_at_transition_frames() {
    Rig rig("sonora_launch_bounce_frames");
    const model::Id r0 = rig.add_region(0, 1000, kBar / 2);
    const model::Id r1 = rig.add_region(1, 0, kBar);
    CHECK(r0 != 0 && r1 != 0);
    CHECK(rig.ctl->assign_region(0, 0, r0).ok());
    CHECK(rig.ctl->assign_region(1, 0, r1).ok());

    rig.play_to(1400);
    CHECK(rig.ctl->trigger_cell(0, 0).ok());
    rig.play_to(100100);
    CHECK(rig.ctl->trigger_cell(1, 0).ok());
    rig.play_to(200200);
    CHECK(rig.ctl->stop_track(0).ok());
    rig.play_to(300300);
    CHECK(rig.ctl->stop_all().ok());
    rig.play_to(400000);
    rig.ctl->pump();
    CHECK(rig.ctl->cell(0, 0).clip == r0 && !rig.ctl->cell(0, 0).playing);
    CHECK(rig.port->counts.unresolved == 0 && rig.port->voices.starts == 2);

    const BounceResult b = rig.ctl->bounce_to_arrangement({0, 4 * kBar + 16000});
    CHECK(b.ok());
    CHECK(b.regions_placed == 6 && b.events_lost == 0);
    CHECK(rig.ctl->take_updates().size() == 1);
    // Track 0: [bar 1, bar 3) in half-bar passes.
    const model::Region* first = rig.at(0, kBar);
    CHECK(first != nullptr);
    for (std::uint16_t k = 0; k < 4; ++k) {
        const model::Region* r = rig.at(0, kBar + k * (kBar / 2));
        CHECK(r != nullptr);
        CHECK(r->length == kBar / 2 && r->source_offset == 1000);
        CHECK(r->loop == k && r->clip_group == first->id);
        CHECK(r->name == "clip0");
    }
    CHECK(rig.at(0, 3 * kBar) == nullptr);
    // Track 1: [bar 2, bar 4) in one-bar passes.
    const model::Region* t1 = rig.at(1, 2 * kBar);
    const model::Region* t1b = rig.at(1, 3 * kBar);
    CHECK(t1 != nullptr && t1b != nullptr);
    CHECK(t1->length == kBar && t1b->length == kBar && t1b->loop == 1);
    CHECK(t1b->clip_group == t1->id);

    // A window that starts mid-pass keeps the phase of what was heard: the
    // first region is the sounding pass's tail, its source moved on.
    const BounceResult cut = rig.ctl->bounce_to_arrangement({120000, 170000});
    CHECK(cut.ok() && cut.regions_placed == 2);
    const model::Region* tail = rig.at(0, 120000);
    CHECK(tail != nullptr && tail->length == 24000 && tail->source_offset == 1000 + 24000);
    CHECK(tail->loop == 0);
    const model::Region* next = rig.at(0, 144000);
    CHECK(next != nullptr && next->length == 26000 && next->source_offset == 1000);
    CHECK(next->loop == 1 && next->clip_group == tail->id);

    // "Launcher to Arrangement" is one undo step: the first bounce is back.
    model::ReplicationUpdate u;
    std::string why;
    CHECK(rig.doc->undo(u, why));
    CHECK(rig.at(0, 120000) == nullptr);
    CHECK(rig.at(0, 144000) != nullptr && rig.at(0, 144000)->length == kBar / 2);

    CHECK(rig.ctl->bounce_to_arrangement({0, kBar / 2}).refusal ==
          LaunchRefusal::NothingToBounce);
    CHECK(rig.ctl->bounce_to_arrangement({kBar, kBar}).refusal == LaunchRefusal::BadRange);
    return 0;
}

// Two columns start on one boundary into an event ring with room for one:
// the lost start is counted against the bounce, and nothing waits.
int test_lost_event_is_reported() {
    Rig rig("sonora_launch_bounce_lost", 2);
    const model::Id r0 = rig.add_region(0, 0, kBar);
    const model::Id r1 = rig.add_region(1, 0, kBar);
    CHECK(rig.ctl->assign_region(0, 0, r0).ok() && rig.ctl->assign_region(1, 0, r1).ok());
    rig.play_to(1400);
    CHECK(rig.ctl->trigger_scene(0).ok());
    rig.play_to(kBar + 2 * kBlock);
    const BounceResult b = rig.ctl->bounce_to_arrangement({0, 2 * kBar});
    CHECK(b.ok() && b.events_lost == 1 && b.regions_placed == 1);
    // The hole closes at the next event logged: a window wholly after it
    // is clean.
    rig.play_to(2 * kBar + 2 * kBlock);
    CHECK(rig.ctl->stop_track(0).ok());
    rig.play_to(3 * kBar + 2 * kBlock);
    const BounceResult later = rig.ctl->bounce_to_arrangement({3 * kBar + 1, 4 * kBar});
    CHECK(later.events_lost == 0);
    return 0;
}

bool copy_audio(const fs::path& from, const fs::path& to) {
    std::error_code ec;
    fs::create_directories(to, ec);
    fs::copy(from / "Audio Files", to / "Audio Files", fs::copy_options::recursive, ec);
    return !ec;
}

// A one-bar take into cell (0, 1): halfway through, the engine dies (the
// folder is copied as it is on disk); the next open recovers the take and
// offers it. Run to its end instead, the take lands on the "Launcher"
// playlist, never the active one, and is assigned to the cell and launched.
int test_cell_take_survives_crash_and_lands_in_cell() {
    Rig rig("sonora_launch_record_cell");
    const fs::path crashed = fs::temp_directory_path() / "sonora_launch_record_crashed";
    std::error_code ec;
    fs::remove_all(crashed, ec);
    rig.session->tracks()[0]->set_rec_armed(true);

    CHECK(rig.ctl->record_to_cell({1, 0, 1}).refusal == LaunchRefusal::NotArmed);
    CHECK(rig.ctl->record_to_cell({0, 1, 1}).ok());
    CHECK(rig.ctl->cell(0, 1).recording);
    CHECK(rig.ctl->record_to_cell({0, 0, 0}).refusal == LaunchRefusal::CellRecording);
    CHECK(rig.session->recording_take() != 0);

    for (int i = 0; i < 200 && rig.session->transport().playhead() < kBar / 2; ++i) {
        rig.record_block();
    }
    CHECK(rig.session->transport().playhead() >= kBar / 2);
    rig.session->disk().checkpoint_all();
    CHECK(copy_audio(rig.dir, crashed));
    {
        SessionConfig cfg;
        cfg.dir = crashed.string();
        cfg.track_count = 2;
        Session reopened(cfg);
        recover_unclosed_takes(crashed.string(), 48000);
        const model::Snapshot fresh = engine_document(reopened);
        const OrphanOffer offer = find_orphan_takes(fresh, crashed.string());
        CHECK(offer.takes.size() == 1);
        CHECK(offer.takes[0].path.rfind("Audio Files/Audio 1_", 0) == 0);
        CHECK(offer.takes[0].said.punched);
        CHECK(offer.takes[0].said.from == 0 && offer.takes[0].said.to == kBar);
        CHECK(offer.takes[0].frames >= kBar / 2 - kBlock);
        CHECK(!offer.text.empty());
    }
    fs::remove_all(crashed, ec);

    // Bounded: the bar's end plus a few blocks for the close.
    CellTakePlaced placed;
    bool closed = false;
    for (int i = 0; i < 200 && !closed; ++i) {
        rig.record_block();
        for (const Session::ClosedTake& t : rig.session->closed_takes()) {
            if (rig.ctl->take_closed(t, placed)) closed = true;
        }
    }
    CHECK(closed);
    CHECK(placed.track == 0 && placed.scene == 1 && placed.region != 0);
    CHECK(placed.updates.size() == 1 && placed.launched.ok());
    const model::TrackEdit& t0 = *rig.doc->current().edit->tracks[0];
    CHECK(t0.playlists.size() == 2);
    CHECK(rig.active(0)->regions.empty());
    const model::Playlist* launcher = nullptr;
    for (const auto& p : t0.playlists) {
        if (p->name == LaunchControllerImpl::kLauncherPlaylist) launcher = p.get();
    }
    CHECK(launcher != nullptr && launcher->id != t0.active_playlist);
    CHECK(launcher->regions.size() == 1);
    CHECK(launcher->regions[0].position == 0 && launcher->regions[0].length == kBar);
    CHECK(rig.ctl->cell(0, 1).clip == placed.region && !rig.ctl->cell(0, 1).recording);
    // Named by a source now: no longer an orphan.
    CHECK(find_orphan_takes(rig.doc->current(), rig.dir.string()).takes.empty());
    // Launched: it starts on the next bar.
    rig.port->run_block(2 * kBar - kBlock / 2, kBlock);
    rig.ctl->pump();
    CHECK(rig.ctl->cell(0, 1).playing);
    rig.session->stop();
    return 0;
}

// Without a session nothing is asked of the engine; a linear take holds
// the launcher's record back.
int test_refusals_without_session_and_with_a_take() {
    LaunchControllerConfig lc;
    lc.tracks = 2;
    lc.scenes = 2;
    LaunchControllerImpl detached(lc);
    CHECK(detached.trigger_cell(0, 0).refusal == LaunchRefusal::NoSession);
    CHECK(detached.record_to_cell({0, 0, 1}).refusal == LaunchRefusal::NoSession);
    CHECK(detached.bounce_to_arrangement({0, 10}).refusal == LaunchRefusal::NoSession);

    Rig rig("sonora_launch_record_take_open");
    CHECK(rig.ctl->trigger_cell(2, 0).refusal == LaunchRefusal::OutOfGrid);
    CHECK(rig.ctl->assign_region(0, 0, 999999).refusal == LaunchRefusal::NoSuchRegion);
    const model::Id r1 = rig.add_region(1, 0, kBar);
    CHECK(rig.ctl->assign_region(0, 0, r1).refusal == LaunchRefusal::RegionOnOtherTrack);
    rig.session->tracks()[0]->set_rec_armed(true);
    CHECK(rig.session->start_recording(rig.session->next_free_take()));
    CHECK(rig.ctl->record_to_cell({0, 0, 1}).refusal == LaunchRefusal::TakeOpen);
    CHECK(rig.ctl->bounce_to_arrangement({0, kBar}).refusal == LaunchRefusal::TakeOpen);
    CHECK(rig.session->stop());
    return 0;
}

}  // namespace

int main() {
    int failures = 0;
    failures += test_bounce_lands_at_transition_frames();
    failures += test_lost_event_is_reported();
    failures += test_cell_take_survives_crash_and_lands_in_cell();
    failures += test_refusals_without_session_and_with_a_take();
    if (failures == 0) std::printf("launch_record_bounce: all passed\n");
    return failures == 0 ? 0 : 1;
}
