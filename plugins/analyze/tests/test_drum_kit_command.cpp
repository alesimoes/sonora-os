// SPDX-License-Identifier: GPL-3.0-or-later
//
// A drum track to a kit, end to end: analyze offers single hits first, what is
// auditioned is what is saved, the composite and the set build on request, and
// a separator and a piece separator are used through their seams.
#include <algorithm>
#include <atomic>

#include "analyze.h"
#include "build.h"
#include "drum_hits_synth.h"
#include "sonora/analyze/separation_fakes.h"

using namespace drum_hits_synth;
using namespace sonora::analyze::drumkit_extract;
using sonora::analyze::FakeSeparationBackend;
using sonora::drumkit::Drum;
using sonora::drumkit::DrumKit;
using sonora::drumkit::HitDoc;
using sonora::drumkit::HitState;
using sonora::drumkit::PieceMode;
using sonora::drumkit::Sample;
using sonora::drumkit::SourceKind;

int main() {
    const std::string dir = temp_dir("command");
    std::vector<float> x(at_s(9.0), 0.0f);
    for (int i = 0; i < 16; ++i) {
        if (i % 2 == 0) add_kick(x, at_s(0.5 + 0.5 * i));
        else add_snare(x, at_s(0.5 + 0.5 * i), 0.5, 7u + static_cast<std::uint32_t>(i));
    }
    AnalyzeRequest req;
    req.path = write_song(dir, "song.wav", x);
    req.kind = SourceKind::Drums;
    req.work_dir = dir + "/work";
    HitDoc doc;
    std::string error;
    if (!analyze_file(req, doc, error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    for (const Drum d : {Drum::Kick, Drum::Snare}) {
        const auto& choice = doc.choice(d);
        const auto* h = doc.hit(choice.hit_id);
        check(choice.mode == PieceMode::SingleHit && h && h->drum == d && h->state == HitState::Suggested,
              "the default is one suggested hit");
        for (const auto& other : doc.hits)
            check(!h || other.drum != d || other.score <= h->score, "and it is the best one");
    }

    DrumKit kit;
    check(build_kit(doc, "Test", kit, error), "build the default kit");
    check(kit.samples.size() == 2, "one sample per drum");
    Sample heard;
    check(render_audition(doc, std::to_string(doc.kick.hit_id), heard, error), "audition a hit");
    check(!kit.samples.empty() && heard.audio == kit.samples[0].audio, "what was heard is what is saved");
    check(render_audition(doc, "composite-kick", heard, error) && heard.composite && heard.hits_averaged >= 4,
          "the composite can be heard");
    check(!render_audition(doc, "nine", heard, error), "a bad id is refused");

    doc.kick.mode = PieceMode::Composite;
    doc.snare.mode = PieceMode::Set;
    check(build_kit(doc, "Test", kit, error), "build a composite and a set");
    check(!kit.samples.empty() && kit.samples[0].composite, "the kick is the composite");

    // A tom's own track: every hit is that tom, and only that tom.
    std::vector<float> toms(at_s(5.0), 0.0f);
    for (int i = 0; i < 6; ++i) add_kick(toms, at_s(0.5 + 0.7 * i));
    AnalyzeRequest one = req;
    one.path = write_song(dir, "floor.wav", toms);
    one.kind = SourceKind::FloorTom;
    HitDoc tom_doc;
    check(analyze_file(one, tom_doc, error), "analyze one tom's track");
    check(!tom_doc.hits.empty() && std::all_of(tom_doc.hits.begin(), tom_doc.hits.end(),
                                               [](const auto& h) { return h.drum == Drum::FloorTom; }),
          "every hit is the floor tom");
    check(tom_doc.floor_tom.mode == PieceMode::SingleHit && tom_doc.kick.mode == PieceMode::None, "and it is the choice");
    check(build_kit(tom_doc, "Tom", kit, error) && kit.samples.size() == 1 && kit.samples[0].drum == Drum::FloorTom,
          "a kit of one tom");
    check(render_audition(tom_doc, "composite-floor_tom", heard, error) == (tom_doc.composite(Drum::FloorTom) != nullptr),
          "its composite, when there is one");

    // A mix through a separator, then through a piece separator.
    FakeSeparationBackend model("model", "fake", true, {{"drums", 1.0f}, {"other", 0.0f}});
    FakeSeparationBackend piece_model("model", "fake-pieces", false, {{"kick", 1.0f}, {"snare", 1.0f}});
    BackendPieceSeparator pieces(piece_model);
    req.kind = SourceKind::Mix;
    req.separator = &model;
    req.pieces = &pieces;
    check(analyze_file(req, doc, error), "analyze through both separators");
    check(model.calls == 1 && piece_model.calls == 1, "each ran once");
    check(doc.separation.used && doc.separation.model == "fake + fake-pieces" &&
              !doc.separation.licence_label.empty(),
          "the document says what ran, and the NC label");
    check(build_kit(doc, "Test", kit, error), "build from the stems");

    std::atomic<bool> cancel{true};
    req.cancel = &cancel;
    check(!analyze_file(req, doc, error) && error == "cancelled", "cancel stops it");
    return failures == 0 ? 0 : 1;
}
