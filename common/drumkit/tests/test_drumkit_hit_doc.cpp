// SPDX-License-Identifier: GPL-3.0-or-later
//
// `sonora.drum_hits/1` (ADR-0400 section 7): it survives the round trip, one
// chosen hit is what a new document proposes, and a choice that names a hit
// that is not there, of the other drum, or rejected is refused.
#include <functional>
#include <string>

#include "check.h"
#include "sonora/drumkit/fakes.h"

using namespace sonora::drumkit;

int main() {
    const HitDoc doc = fake_hit_doc();
    std::string text, again, error;
    CHECK(hit_doc_to_json(doc, text, error));
    HitDoc back;
    CHECK(hit_doc_from_json(text, back, error));
    CHECK(hit_doc_to_json(back, again, error) && again == text);
    CHECK(back.hits.size() == 5 && back.hits[4].reasons.size() == 2);
    CHECK(back.hits[4].reasons[0].code == ReasonCode::NextHit && back.hits[4].reasons[0].value == 68.0f);
    CHECK(back.hits[4].state == HitState::Rejected && back.source.kind == SourceKind::Drums);

    // One hit each, the best kept one, although a composite is there.
    CHECK(back.kick.mode == PieceMode::SingleHit && back.kick.hit_id == 1);
    CHECK(back.snare.mode == PieceMode::SingleHit && back.snare.hit_id == 2);
    CHECK(default_choice(HitDoc(), Drum::Kick).mode == PieceMode::None);

    const std::function<void(HitDoc&)> spoils[] = {
        [](HitDoc& d) { d.kick.hit_id = 99; },
        [](HitDoc& d) { d.kick.hit_id = 2; },  // a snare
        [](HitDoc& d) { d.kick.hit_id = 5; },  // rejected
        [](HitDoc& d) { d.snare.mode = PieceMode::Composite; },
        [](HitDoc& d) { d.composites[0].hit_ids = {1}; },
        [](HitDoc& d) { d.composites[0].hit_ids = {1, 1}; },
        [](HitDoc& d) { d.composites.push_back(d.composites[0]); },
        [](HitDoc& d) { d.hits[1].id = d.hits[0].id; },
        [](HitDoc& d) { d.hits[0].onset_frame = d.source.region_end; },
        [](HitDoc& d) { d.source.region_end = 0; },
    };
    for (const auto& spoil : spoils) {
        HitDoc d = fake_hit_doc();
        spoil(d);
        error.clear();
        CHECK(!hit_doc_to_json(d, again, error) && !error.empty());
    }
    HitDoc set = fake_hit_doc();
    set.kick = {PieceMode::Set, 0};
    set.snare = {PieceMode::None, 0};
    CHECK(hit_doc_to_json(set, again, error));

    // A floor tom's own track.
    HitDoc tom;
    tom.source = {"/tmp/test-tom.wav", SourceKind::FloorTom, 48000, 0, 48000 * 60};
    tom.hits = {fake_hit(1, Drum::FloorTom, 80.0f, HitState::Suggested)};
    tom.floor_tom = default_choice(tom, Drum::FloorTom);
    CHECK(hit_doc_to_json(tom, again, error) && hit_doc_from_json(again, back, error));
    CHECK(back.source.kind == SourceKind::FloorTom && back.choice(Drum::FloorTom).hit_id == 1);
    CHECK(back.kick.mode == PieceMode::None && back.mid_tom.mode == PieceMode::None);
    CHECK(searched_for(SourceKind::FloorTom, Drum::FloorTom) && !searched_for(SourceKind::FloorTom, Drum::MidTom));
    CHECK(searched_for(SourceKind::Mix, Drum::Snare) && !searched_for(SourceKind::Mix, Drum::HighTom));
    tom.mid_tom = {PieceMode::SingleHit, 1};
    CHECK(!hit_doc_to_json(tom, again, error));

    for (const char* bad : {"", "{}", "[]", "{\"schema\": \"sonora.drum_hits/2\"}"}) {
        error.clear();
        CHECK(!hit_doc_from_json(bad, back, error) && !error.empty());
    }
    std::string extra = text;
    extra.insert(extra.find("\"source\""), "\"surprise\": 1, ");
    CHECK(!hit_doc_from_json(extra, back, error));
    std::printf("dsp_drumkit_hit_doc: ok\n");
    return 0;
}
