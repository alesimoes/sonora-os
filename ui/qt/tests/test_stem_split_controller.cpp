// SPDX-License-Identifier: GPL-3.0-or-later
//
// Split into stems (ADR-0223), Qt layer: a split adds N tracks and leaves the
// source clip as it was; cancel and failure add none; a refusal is a held
// notice; the real StemTrackImporter places the stems as one undo step.
#include <cstdio>
#include <functional>
#include <memory>

#include "edit_controller.h"
#include "stem_split_controller.h"
#include "stem_track_importer.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::model;
using ui_stems::Method;
using ui_stems::Phase;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace {

struct FakeTracks final : ui_stems::TrackImporter {
    std::vector<stems::RenderedStem>* sink;
    explicit FakeTracks(std::vector<stems::RenderedStem>* s) : sink(s) {}
    bool import_stems(const std::vector<stems::RenderedStem>& s, std::string*) override {
        sink->insert(sink->end(), s.begin(), s.end());
        return true;
    }
};

ui_stems::SourceAudio audio(int channels) {
    ui_stems::SourceAudio a;
    a.sample_rate = 48000;
    a.name = "Mix";
    for (int c = 0; c < channels; ++c) a.channels.emplace_back(4800, 0.25f);
    return a;
}

StemSplitController::Capture capture(std::vector<stems::RenderedStem>* sink, int channels = 2) {
    return [sink, channels](StemCapture& c, std::string&) {
        c.audio = audio(channels);
        c.dest_dir = "/stems";
        c.importer = std::make_unique<FakeTracks>(sink);
        return true;
    };
}

ui_stems::SeparatorFactory fake_factory() {
    return [](Method, int) { return std::make_unique<stems::FakeSeparator>(); };
}

class CancelSelf final : public stems::StemSeparator {
public:
    explicit CancelSelf(std::function<void()> cancel) : cancel_(std::move(cancel)) {}
    const char* name() const override { return "cancel"; }
    bool supports(stems::StemKind k) const override { return inner_.supports(k); }
    bool separate(const stems::StemRequest& r, stems::StemResult& o, stems::ProgressSink* p,
                  std::string* e) override {
        cancel_();
        return inner_.separate(r, o, p, e);
    }

private:
    stems::FakeSeparator inner_;
    std::function<void()> cancel_;
};

int test_success_adds_stems() {
    stems::FakeStemWriter w;
    std::vector<stems::RenderedStem> added;
    StemSplitController c(w, fake_factory(), capture(&added));
    int announced = -1;
    QObject::connect(&c, &StemSplitController::split, [&](int n) { announced = n; });
    CHECK(c.start());
    CHECK(c.finishNow() == Phase::Done);
    CHECK(added.size() == 4 && announced == 4);
    CHECK(c.notice().isEmpty());
    return 0;
}

int test_cancel_adds_nothing() {
    stems::FakeStemWriter w;
    std::vector<stems::RenderedStem> added;
    StemSplitController* self = nullptr;
    StemSplitController c(
        w, [&self](Method, int) { return std::make_unique<CancelSelf>([&self] { self->cancel(); }); },
        capture(&added));
    self = &c;
    CHECK(c.start());
    CHECK(c.finishNow() == Phase::Cancelled);
    CHECK(added.empty() && w.files.empty());
    return 0;
}

int test_failure_adds_nothing_and_is_held() {
    stems::FakeStemWriter w;
    w.fail_on_write = 1;
    std::vector<stems::RenderedStem> added;
    StemSplitController c(w, fake_factory(), capture(&added));
    CHECK(c.start());
    CHECK(c.finishNow() == Phase::Failed);
    CHECK(added.empty() && w.files.empty());
    CHECK(!c.notice().isEmpty());
    c.dismissNotice();
    CHECK(c.notice().isEmpty());
    return 0;
}

int test_refusals_are_held_and_reset_on_open() {
    stems::FakeStemWriter w;
    std::vector<stems::RenderedStem> added;
    StemSplitController none(w, fake_factory(),
                             [](StemCapture&, std::string& why) {
                                 why = "Select a region";
                                 return false;
                             });
    CHECK(!none.start());
    CHECK(none.notice() == "Select a region");
    none.open();
    CHECK(none.notice().isEmpty());

    StemSplitController mono(w, fake_factory(), capture(&added, 1));
    mono.setMethod(1);  // vocal / centre
    CHECK(!mono.start());
    CHECK(!mono.notice().isEmpty() && added.empty());
    mono.open();
    CHECK(mono.notice().isEmpty());
    return 0;
}

Snapshot one_clip_session() {
    Snapshot s = make_empty_session(2, 48000);
    auto edit = std::make_shared<EditState>(*s.edit);
    auto t = std::make_shared<TrackEdit>(*edit->tracks[0]);
    auto p = std::make_shared<Playlist>(*t->playlists[0]);
    auto pool = std::make_shared<SourcePool>();
    Source src;
    src.id = 100;
    src.path = "Audio Files/Mix.wav";
    src.length = 4800;
    pool->sources.push_back(src);
    s.sources = pool;
    s.next_id = 1000;
    Region r;
    r.id = 10;
    r.name = "Mix";
    r.position = 960;
    r.length = 4800;
    r.channels = {{100, 0}};
    p->regions = {r};
    t->playlists[0] = p;
    edit->tracks[0] = t;
    s.edit = edit;
    return s;
}

int test_real_importer_adds_tracks_beside_source() {
    ModelDocument doc(one_clip_session());
    EditController ctl(doc);
    const std::size_t tracks_before = doc.snapshot().edit->tracks.size();
    const auto& src_lane = *active_playlist(doc.snapshot().edit->tracks[0].get());
    const Region before = src_lane.regions[0];

    StemTrackImporter imp(ctl, StemPlacement{960, 4800, 1});
    std::string err;
    CHECK(imp.import_stems({{"Mix Vocals", "/s/Audio Files/Mix_vocals.wav"},
                            {"Mix Drums", "/s/Audio Files/Mix_drums.wav"}},
                           &err));
    CHECK(doc.snapshot().edit->tracks.size() == tracks_before + 2);
    const auto& lane = *active_playlist(doc.snapshot().edit->tracks[0].get());
    CHECK(lane.regions.size() == 1 && lane.regions[0].id == before.id &&
          lane.regions[0].position == before.position && lane.regions[0].length == before.length);
    const auto& added = *active_playlist(doc.snapshot().edit->tracks.back().get());
    CHECK(added.regions.size() == 1 && added.regions[0].position == 960);
    CHECK(doc.history().undo_depth() == 1);
    std::string why;
    CHECK(ctl.undo(why));
    CHECK(doc.snapshot().edit->tracks.size() == tracks_before);

    CHECK(!imp.import_stems({}, &err) && !err.empty());
    CHECK(doc.snapshot().edit->tracks.size() == tracks_before);
    return 0;
}

int test_session_capture_open_for_region_and_refusal() {
    ModelDocument doc(one_clip_session());
    EditController ctl(doc);
    stems::FakeStemWriter w;
    StemSplitController c(w, fake_factory(), session_stem_capture(ctl, [] { return std::string(); }));
    c.setHasRegion([&ctl] { return session_has_region(ctl); });
    CHECK(!c.hasRegion());
    // No region selected: refused, held, and cleared when the dialog reopens.
    CHECK(!c.start());
    CHECK(c.notice() == "Select a region to split into stems");
    c.open();
    CHECK(c.notice().isEmpty());
    // A region is selected but the session has no folder to read it from.
    ctl.select_track(0);
    CHECK(ctl.select_region(10));
    CHECK(c.hasRegion());
    CHECK(!c.start());
    CHECK(c.notice() == "Open a session with recorded audio to split");
    return 0;
}

}  // namespace

int main() {
    if (int r = test_session_capture_open_for_region_and_refusal()) return r;
    if (int r = test_success_adds_stems()) return r;
    if (int r = test_cancel_adds_nothing()) return r;
    if (int r = test_failure_adds_nothing_and_is_held()) return r;
    if (int r = test_refusals_are_held_and_reset_on_open()) return r;
    if (int r = test_real_importer_adds_tracks_beside_source()) return r;
    std::puts("ok");
    return 0;
}
