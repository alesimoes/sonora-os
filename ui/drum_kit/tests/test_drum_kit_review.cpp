// SPDX-License-Identifier: GPL-3.0-or-later
//
// The review of an analysed song against a fake analyser: analyze, reject,
// accept, choose, undo, build; no hits, a failure and a stop.
#include <filesystem>
#include <fstream>
#include <string>

#include "check.h"
#include "sonora/drumkit/fakes.h"
#include "sonora/ui_drum_kit/kit_process_runner.h"
#include "sonora/ui_drum_kit/review_model.h"

using namespace sonora;
namespace dk = sonora::ui_drum_kit;
namespace fs = std::filesystem;
using drumkit::Drum;
using drumkit::HitState;
using drumkit::PieceMode;

namespace {

std::string arg_after(const std::vector<std::string>& args, const std::string& name) {
    for (std::size_t i = 0; i + 1 < args.size(); ++i)
        if (args[i] == name) return args[i + 1];
    return {};
}

void writes(dk::FakeKitRunner& r, const drumkit::HitDoc& doc) {
    r.on_start = [doc](const std::vector<std::string>& args) {
        if (args[1] != "analyze") return;
        std::string text, why;
        CHECK(drumkit::hit_doc_to_json(doc, text, why));
        std::ofstream(arg_after(args, "--out"), std::ios::binary) << text;
    };
}

}  // namespace

int main() {
    const std::string work = (fs::temp_directory_path() / "sonora-ui-drum-kit-review").string();
    fs::remove_all(work);
    std::string why;

    dk::ReviewModel m;
    dk::FakeKitRunner runner;
    writes(runner, drumkit::fake_hit_doc());
    CHECK(!m.analyze(runner, work, why));  // no file
    m.set_source("/tmp/test-song.wav");
    m.set_kind(drumkit::SourceKind::Drums);
    m.set_region(10.0, 40.0);
    CHECK(m.analyze(runner, work, why) && m.busy());
    CHECK(arg_after(runner.last, "--region") == "10.000:40.000");
    CHECK(arg_after(runner.last, "--separate") == "none");
    CHECK(m.poll(runner) && m.state() == dk::ReviewState::Reviewed);
    CHECK(m.shown().size() == 3 && m.shown().front()->id == 1 && m.selected() == 1);
    CHECK(m.document().kick.mode == PieceMode::SingleHit && m.document().kick.hit_id == 1);
    CHECK(!m.dirty());

    // Rejecting the chosen hit moves the choice to another kept one.
    CHECK(m.reject() && m.document().hit(1)->state == HitState::Rejected);
    CHECK(m.document().kick.hit_id == 3 && m.selected() == 3 && m.dirty());
    CHECK(m.undo() && m.document().hit(1)->state == HitState::Suggested && m.document().kick.hit_id == 1);
    m.select(5);
    CHECK(m.use_selected() && m.document().kick.hit_id == 5 && m.document().hit(5)->state == HitState::Accepted);
    CHECK(m.reset() && m.document().hit(5)->state == HitState::Rejected && m.document().kick.hit_id != 5);
    CHECK(m.set_mode(Drum::Kick, PieceMode::Composite));
    CHECK(!m.set_mode(Drum::Snare, PieceMode::Composite));  // the document has none
    CHECK(m.set_mode(Drum::Snare, PieceMode::None) && m.has_choice());

    runner.on_start = nullptr;
    CHECK(m.build(runner, work, "Test", why) && m.state() == dk::ReviewState::Building);
    CHECK(runner.last[1] == "build" && arg_after(runner.last, "--name") == "Test");
    CHECK(!m.reject());  // nothing changes under a run
    CHECK(m.poll(runner) && m.built() && m.state() == dk::ReviewState::Reviewed);

    runner.outcome = {dk::RunOutcome::Kind::Failed, "not enough memory"};
    CHECK(m.analyze(runner, work, why) && m.poll(runner));
    CHECK(m.state() == dk::ReviewState::Failed && m.failure() == "not enough memory");

    runner.outcome = {dk::RunOutcome::Kind::Done, {}};
    runner.polls = 5;
    drumkit::HitDoc none = drumkit::fake_hit_doc();
    none.hits.clear();
    none.composites.clear();
    none.kick = none.snare = {};
    writes(runner, none);
    CHECK(m.analyze(runner, work, why));
    runner.cancel();
    CHECK(m.poll(runner) && !m.busy());
    runner.polls = 1;
    CHECK(m.analyze(runner, work, why) && m.poll(runner) && m.state() == dk::ReviewState::NoHits);

    // One tom's own track: that drum alone is reviewed.
    drumkit::HitDoc tom;
    tom.source = {"/tmp/test-tom.wav", drumkit::SourceKind::MidTom, 48000, 0, 48000 * 60};
    tom.hits = {drumkit::fake_hit(1, Drum::MidTom, 80.0f, HitState::Suggested)};
    tom.mid_tom = drumkit::default_choice(tom, Drum::MidTom);
    writes(runner, tom);
    m.set_kind(drumkit::SourceKind::MidTom);
    CHECK(m.analyze(runner, work, why) && arg_after(runner.last, "--kind") == "mid_tom");
    CHECK(m.poll(runner) && m.drum() == Drum::MidTom && m.selected() == 1 && m.has_choice());
    m.next_drum();
    CHECK(m.drum() == Drum::MidTom && m.drums().size() == 1);

    // The analyser's progress and its error share a stream: the error is last.
    CHECK(dk::failure_sentence("sonora-analyze: drum-kit analyze: finding hits\n"
                               "sonora-analyze: drum-kit analyze: song.wav: cannot read\r\n\n") ==
          "song.wav: cannot read");
    CHECK(dk::failure_sentence("Killed\n") == "Killed" && dk::failure_sentence("").empty());

    fs::remove_all(work);
    return failures == 0 ? 0 : 1;
}
