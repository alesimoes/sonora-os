// SPDX-License-Identifier: GPL-3.0-or-later
//
// The strip's top (trim, phase, filters) follows its track to another
// engine row (ADR-0023 §4, ADR-0371, ADR-0387). Before, the atomics of a
// moved plan never took the word: track 2 played track 1's filters until
// the next mix edit.
#include <cstdio>

#include "mix_move_rig.h"
#include "sonora/dsp/track_input_stage.h"

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace {

namespace model = sonora::model;

int run() {
    const auto dir = mix_move::fs::temp_directory_path() / "strip_top_moves";
    mix_move::fs::remove_all(dir);
    mix_move::Rig rig(dir, 2, 4);
    CHECK(rig.ok);
    const model::Id first = rig.start.edit->tracks[0]->id;
    const model::Id second = rig.start.edit->tracks[1]->id;
    model::SetMix op = mix_move::set_mix(rig.start, 0, 0.0f, 0.0f);
    op.mix.input_stage = {6.0f, true};
    op.mix.filters.hp.enabled = true;
    CHECK(rig.apply(op) && rig.sync());
    const uint64_t word = rig.session.tracks()[0]->filters();
    CHECK(sonora::dsp::unpack_track_input(word).invert);
    CHECK(!sonora::dsp::unpack_track_input(rig.session.tracks()[1]->filters()).invert);

    CHECK(rig.apply(model::ReorderTracks{{second, first}}));
    // The atomics follow the plan two blocks after it is published; each
    // turn plays one block and lets the control thread pump.
    bool moved = false;
    for (int i = 0; i < 4000 && !moved; ++i) {
        CHECK(rig.audio.run_blocks(1) == 1);
        CHECK(rig.reader_turn() && rig.sync());
        moved = rig.session.tracks()[1]->filters() == word;
    }
    CHECK(moved);
    CHECK(!sonora::dsp::unpack_track_input(rig.session.tracks()[0]->filters()).invert);
    return 0;
}

}  // namespace

int main() {
    if (run() != 0) return 1;
    std::printf("strip top moves: ok\n");
    return 0;
}
