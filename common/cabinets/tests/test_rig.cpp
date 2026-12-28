// SPDX-License-Identifier: GPL-3.0-or-later
//
// What a head's cabinet choices stand for: nothing chosen is the partner, a
// shape brings its own speaker, a chosen part stays, and nothing out of range
// reaches past a table.
#include <cstdio>

#include "sonora/cabinets/rig.h"

using namespace sonora::cabinets;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

int main() {
    for (const Partner& p : kPartners) {
        const Rig r = rig(p.voice, {});
        CHECK(partner(p.voice) == &p);
        CHECK(r.cabinet == p.cabinet && r.speaker == p.speaker && r.mic == p.mic);
    }
    CHECK(partner(0) == nullptr && partner(4) == nullptr);
    for (std::uint32_t shape = 1; shape <= kShapeCount; ++shape) {
        const Rig own = rig(5, {shape, 0, 0});
        CHECK(own.cabinet == kFirstShape + shape - 1);
        CHECK(own.speaker == cabinet(own.cabinet)->matched && own.speaker >= 1);
        const Rig chosen = rig(5, {shape, 6, 4});
        CHECK(chosen.cabinet == own.cabinet && chosen.speaker == 6 && chosen.mic == 3);
    }
    const Rig other = rig(9, {0, 2, 0});
    CHECK(other.cabinet == partner(9)->cabinet && other.speaker == 2 && other.mic == partner(9)->mic);
    const Rig past = rig(99, {kShapeCount + 1, kSpeakerCount + 1, kMicCount + 1});
    CHECK(past.cabinet == kPartners[0].cabinet && past.speaker == kPartners[0].speaker && past.mic == kPartners[0].mic);
    std::puts("ok");
    return 0;
}
