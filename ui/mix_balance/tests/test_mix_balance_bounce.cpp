// SPDX-License-Identifier: GPL-3.0-or-later
//
// Mix Balance's pre-fader renders on the engine's offline bounce (ADR-0315,
// amendment 2026-12-08), against a fake link that records what was sent and
// plays the engine's replies and Bounce events: one track at a time with
// tap=prefader, the files collected by track, progress, the engine's refusal
// (recording) and failure held as the run's message, cancel through
// mix.bounce_cancel, an operator's bounce left alone, and every scratch file
// removed with the renderer.
#include <map>
#include <string>
#include <vector>

#include "mix_balance_test_support.h"
#include "sonora/api/bounce.h"
#include "sonora/ui_mix_balance/mix_balance_bounce.h"

using namespace sonora;
using namespace sonora::ui_mix_balance;

namespace {

struct FakeEngine {
    std::vector<std::string> sent;
    int cancels = 0;
    bool busy = false;
    std::vector<std::string> removed;
    std::uint64_t seq = 100;

    BounceLink link() {
        BounceLink l;
        l.send = [this](const std::string& arg, std::uint64_t& s, std::string&) {
            sent.push_back(arg);
            s = ++seq;
            return true;
        };
        l.cancel = [this] { ++cancels; };
        l.session_folder = [] { return std::string("/sessions/Song"); };
        l.export_running = [this] { return busy; };
        l.remove = [this](const std::string& p) {
            removed.push_back(p);
            return true;
        };
        return l;
    }
};

TrackRenderer::Status status(BounceTrackRenderer& r, std::map<std::string, std::string>& files, std::string& error) {
    files.clear();
    error.clear();
    return r.poll(files, error);
}

int test_the_argument_is_one_track_before_its_fader() {
    api::BounceOptions o;
    std::string why;
    CHECK(api::parse_bounce_argument(prefader_argument("42"), o, why));
    CHECK(o.pre_fader && o.source.kind == api::BounceSourceKind::Tracks);
    CHECK(o.source.ids == std::vector<std::uint64_t>{42});
    CHECK(o.mode == api::BounceMode::Offline && o.file == api::BounceFile::Wav);
    CHECK(o.format == api::BounceFormat::Float32 && !o.normalise && !o.each);
    CHECK_EQ_STR(o.name, "Mix Balance 42");
    return 0;
}

int test_each_track_in_turn_then_done() {
    FakeEngine e;
    std::map<std::string, std::string> files;
    std::string error;
    {
        BounceTrackRenderer r(e.link());
        CHECK(r.start({"3", "7"}, error));
        CHECK(e.sent.size() == 1 && e.sent[0] == prefader_argument("3"));
        int done = -1, total = -1;
        r.progress(done, total);
        CHECK(done == 0 && total == 2);
        CHECK(status(r, files, error) == TrackRenderer::Status::Running);

        // The engine posts Running inside the handler, before its reply.
        CHECK(r.on_bounce(api::BounceState::Running, ""));
        CHECK(r.on_reply(101, true, ""));
        CHECK(!r.on_reply(101, true, ""));  // answered once
        // A relative path is the session's; an absolute one in the report wins.
        CHECK(r.on_bounce(api::BounceState::Done, "Bounced Files/Mix Balance 3.wav"));
        // The next one is sent from poll(), never from inside the event read.
        CHECK(e.sent.size() == 1);
        CHECK(status(r, files, error) == TrackRenderer::Status::Running);
        CHECK(e.sent.size() == 2 && e.sent[1] == prefader_argument("7"));
        r.progress(done, total);
        CHECK(done == 1 && total == 2);
        CHECK(r.on_reply(102, true, ""));
        CHECK(r.on_bounce(api::BounceState::Done,
                          "Bounced Files/Mix Balance 7.wav\ndropouts=0 path=/elsewhere/Mix Balance 7.wav"));
        CHECK(status(r, files, error) == TrackRenderer::Status::Done);
        CHECK(files.size() == 2);
        CHECK_EQ_STR(files["3"], "/sessions/Song/Bounced Files/Mix Balance 3.wav");
        CHECK_EQ_STR(files["7"], "/elsewhere/Mix Balance 7.wav");
        // Ended: a later bounce is the operator's, for the Bounce window.
        CHECK(!r.on_bounce(api::BounceState::Running, ""));
        CHECK(e.removed.empty());
    }
    // The scratch files go with the renderer.
    CHECK(e.removed.size() == 2 && e.removed[1] == "/elsewhere/Mix Balance 7.wav");
    CHECK(e.cancels == 0);
    return 0;
}

int test_a_refusal_ends_the_run_with_its_words() {
    FakeEngine e;
    BounceTrackRenderer r(e.link());
    std::map<std::string, std::string> files;
    std::string error;
    CHECK(r.start({"3"}, error));
    CHECK(!r.on_reply(999, false, "not ours"));
    CHECK(r.on_reply(101, false, "stop recording before bouncing"));
    CHECK(status(r, files, error) == TrackRenderer::Status::Failed);
    CHECK(error.find("stop recording before bouncing") != std::string::npos);
    CHECK(e.sent.size() == 1);
    return 0;
}

int test_a_failed_render_ends_the_run() {
    FakeEngine e;
    BounceTrackRenderer r(e.link());
    std::map<std::string, std::string> files;
    std::string error;
    CHECK(r.start({"3", "7"}, error));
    CHECK(r.on_reply(101, true, ""));
    CHECK(r.on_bounce(api::BounceState::Failed, "the disk is full"));
    CHECK(status(r, files, error) == TrackRenderer::Status::Failed);
    CHECK(error.find("the disk is full") != std::string::npos);
    CHECK(e.sent.size() == 1);
    return 0;
}

int test_cancel_goes_through_the_engine() {
    FakeEngine e;
    std::map<std::string, std::string> files;
    std::string error;
    {
        BounceTrackRenderer r(e.link());
        CHECK(r.start({"3", "7"}, error));
        CHECK(r.on_reply(101, true, ""));
        CHECK(r.on_bounce(api::BounceState::Done, "Bounced Files/Mix Balance 3.wav"));
        CHECK(status(r, files, error) == TrackRenderer::Status::Running);  // sends track 7
        r.cancel();
        CHECK(e.cancels == 1);
        CHECK(status(r, files, error) == TrackRenderer::Status::Running);  // until the engine says so
        CHECK(r.on_bounce(api::BounceState::Cancelled, "the bounce was cancelled; no file was kept"));
        CHECK(status(r, files, error) == TrackRenderer::Status::Cancelled);
        CHECK(e.sent.size() == 2);
    }
    CHECK(e.removed.size() == 1);  // the one file that was made

    // Between two renders nothing runs in the engine: cancelled at once.
    FakeEngine f;
    BounceTrackRenderer r(f.link());
    CHECK(r.start({"3", "7"}, error));
    CHECK(r.on_bounce(api::BounceState::Done, "Bounced Files/Mix Balance 3.wav"));
    r.cancel();
    CHECK(f.cancels == 0 && status(r, files, error) == TrackRenderer::Status::Cancelled);
    CHECK(f.sent.size() == 1);
    return 0;
}

int test_an_operators_bounce_is_left_alone() {
    FakeEngine e;
    e.busy = true;
    BounceTrackRenderer r(e.link());
    std::string error;
    CHECK(!r.start({"3"}, error));
    CHECK(error.find("already running") != std::string::npos);
    CHECK(e.sent.empty());
    CHECK(!r.on_bounce(api::BounceState::Done, "Bounced Files/Song Bounce.wav"));
    CHECK(!r.start({}, error));
    e.busy = false;
    CHECK(!r.start({"x3"}, error));
    return 0;
}

int test_gone_mid_render_stops_the_engine() {
    FakeEngine e;
    std::string error;
    {
        BounceTrackRenderer r(e.link());
        CHECK(r.start({"3"}, error));
    }
    CHECK(e.cancels == 1 && e.removed.empty());
    return 0;
}

int test_the_window_counts_the_tracks() {
    MixBalanceModel m(sonora::ui_mix_balance::test::config());
    m.begin_run();
    CHECK_EQ_STR(m.view().progress_text, "Rendering tracks");
    m.on_render_progress(1, 3);
    CHECK_EQ_STR(m.view().progress_text, "Rendering track 2 of 3");
    m.on_render_progress(3, 3);
    CHECK_EQ_STR(m.view().progress_text, "Rendering track 3 of 3");
    return 0;
}

// An engine that goes quiet mid-render does not hold the window for ever:
// every word from it restarts the count; silence past the bound fails the run
// and asks the engine to stop.
int test_a_silent_engine_ends_the_run() {
    FakeEngine e;
    BounceLink l = e.link();
    l.max_silent_polls = 3;
    BounceTrackRenderer r(l);
    std::map<std::string, std::string> files;
    std::string error;
    CHECK(r.start({"3"}, error) && r.busy());
    CHECK(r.on_reply(101, true, ""));
    for (int i = 0; i < 3; ++i) CHECK(status(r, files, error) == TrackRenderer::Status::Running);
    CHECK(r.on_bounce(api::BounceState::Running, ""));   // progress: the count starts again
    for (int i = 0; i < 3; ++i) CHECK(status(r, files, error) == TrackRenderer::Status::Running);
    CHECK(status(r, files, error) == TrackRenderer::Status::Failed);
    CHECK(error.find("stopped reporting") != std::string::npos && e.cancels == 1 && !r.busy());
    return 0;
}

}  // namespace

int main() {
    if (test_a_silent_engine_ends_the_run()) return 1;
    if (test_the_argument_is_one_track_before_its_fader()) return 1;
    if (test_each_track_in_turn_then_done()) return 1;
    if (test_a_refusal_ends_the_run_with_its_words()) return 1;
    if (test_a_failed_render_ends_the_run()) return 1;
    if (test_cancel_goes_through_the_engine()) return 1;
    if (test_an_operators_bounce_is_left_alone()) return 1;
    if (test_gone_mid_render_stops_the_engine()) return 1;
    if (test_the_window_counts_the_tracks()) return 1;
    std::puts("test_ui_mix_balance_bounce: ok");
    return 0;
}
