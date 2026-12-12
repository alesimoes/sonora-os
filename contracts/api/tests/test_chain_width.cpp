// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0367: the insert width rule (chain_width.h) as a table, and the
// catalog's widen flag on the wire (protocol 122).
#include <cstdio>
#include <string>
#include <vector>

#include "sonora/api/chain_width.h"
#include "sonora/api/messages.h"
#include "sonora/api/state_block.h"
#include "sonora/api/wire.h"

using namespace sonora::api;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

const InsertShape kMono{1, 1, false};
const InsertShape kStereo{2, 2, false};
const InsertShape kSpread{1, 2, false};         // 1 in, 2 out: widens by its ports
const InsertShape kHinted{2, 2, true};          // a stereo reverb that says "widen"
const InsertShape kUnknown{0, 0, false};        // not probed yet

void shapes() {
    CHECK(shape_widens(kSpread) && shape_widens(kHinted));
    CHECK(!shape_widens(kMono) && !shape_widens(kStereo));
    CHECK(widening_run_channels(kSpread) == 1 && widening_run_channels(kHinted) == 2);
}

void steps() {
    // A mono track: the first widening insert widens, a second is refused.
    CHECK(width_step(1, 1, false, kSpread) == WidthStep::Widen);
    CHECK(width_step(1, 1, false, kHinted) == WidthStep::Widen);
    CHECK(width_step(1, 2, true, kHinted) == WidthStep::Refuse);
    CHECK(width_step(1, 2, true, kSpread) == WidthStep::Refuse);
    // After it, a mono plug-in is replicated and a stereo one runs stereo.
    CHECK(width_step(1, 2, true, kMono) == WidthStep::Keep);
    CHECK(width_step(1, 2, true, kStereo) == WidthStep::Keep);
    // Before it, a stereo plug-in without the hint is the old refusal.
    CHECK(width_step(1, 1, false, kStereo) == WidthStep::Refuse);
    // A stereo track never widens: a 1-in/2-out plug-in has no place on it,
    // the hinted one runs as the stereo plug-in it is.
    CHECK(width_step(2, 2, false, kSpread) == WidthStep::Refuse);
    CHECK(width_step(2, 2, false, kHinted) == WidthStep::Keep);
    CHECK(width_step(1, 1, false, kUnknown) == WidthStep::Keep);
}

void chains() {
    ChainWidth c = chain_width(1, {kMono, kHinted, kStereo, kMono});
    CHECK(c.refused < 0 && c.widened_at == 1 && c.out_channels == 2);
    CHECK((c.widths == std::vector<uint16_t>{1, 2, 2, 2}));
    c = chain_width(1, {kSpread, kHinted, kMono});
    CHECK(c.refused == 1 && c.widened_at == 0 && c.out_channels == 2);
    c = chain_width(1, {kMono, kMono});
    CHECK(c.refused < 0 && c.widened_at < 0 && c.out_channels == 1);
    c = chain_width(1, {kStereo, kSpread});
    CHECK(c.refused == 0 && c.widened_at == 1 && c.out_channels == 2);
    c = chain_width(2, {kMono, kHinted});
    CHECK(c.refused < 0 && c.widened_at < 0 && c.out_channels == 2);
    c = chain_width(1, {});
    CHECK(c.out_channels == 1 && c.widths.empty());
}

void wire_flag() {
    PluginCatalog c;
    c.generation = 3;
    PluginInfo p;
    p.id = "urn:sonora:native:reverb";
    p.name = "AS Reverb";
    p.inputs = p.outputs = 2;
    p.usable = true;
    p.widen = true;
    c.plugins = {p, p};
    c.plugins[1].widen = false;
    std::string bytes, error;
    CHECK(wire::encode(c, bytes, error));
    PluginCatalog back;
    CHECK(wire::decode(bytes, back, error));
    CHECK(back.plugins.size() == 2 && back.plugins[0].widen && !back.plugins[1].widen);
    CHECK(kProtocolVersion >= 122);
    CHECK(kStateLayoutVersion >= 15 && kTrackStereoOut == (1u << 6));
}

}  // namespace

int main() {
    shapes();
    steps();
    chains();
    wire_flag();
    if (failures) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::puts("chain_width: ok");
    return 0;
}
