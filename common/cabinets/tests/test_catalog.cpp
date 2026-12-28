// SPDX-License-Identifier: GPL-3.0-or-later
//
// The cabinet catalogue: numbered as the choices are, every speaker inside
// its front and clear of its neighbours, a drag snapping to the place it is
// on, and every partner of a head a cabinet with a speaker to name.
#include <cmath>
#include <cstdio>

#include "sonora/cabinets/catalog.h"

using namespace sonora::cabinets;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

int main() {
    CHECK(cabinet(0) == nullptr && cabinet(kCabinetCount + 1) == nullptr);
    for (std::uint32_t n = 1; n <= kCabinetCount; ++n) {
        const CabinetInfo& c = *cabinet(n);
        CHECK(c.choice == n && c.speaker_count >= 1 && c.speaker_count <= kMaxSpeakers);
        CHECK((c.matched != 0) == (n >= kFirstShape) && c.matched <= kSpeakerCount);
        CHECK((speaker(n, 0) != nullptr) == (n >= kFirstShape));
        for (std::uint32_t a = 0; a < c.speaker_count; ++a) {
            const SpeakerPlace& p = c.place[a];
            const double tall = p.radius * c.width / c.height;
            CHECK(p.x - p.radius > 0 && p.x + p.radius < 1 && p.y - tall > 0 && p.y + tall < 1);
            for (std::uint32_t b = 0; b < a; ++b) {
                const double dx = (p.x - c.place[b].x) * c.width, dy = (p.y - c.place[b].y) * c.height;
                CHECK(std::hypot(dx, dy) > (p.radius + c.place[b].radius) * c.width);
            }
        }
    }
    CHECK(speaker(kFirstShape, 0) == &kSpeakers[0] && speaker(kFirstShape, 5) == &kSpeakers[4]);
    for (const Partner& p : kPartners)
        CHECK(speaker(p.cabinet, p.speaker) != nullptr && p.speaker >= 1 && p.mic < kMicCount);
    for (std::uint32_t i = 0; i < kSpotCount; ++i) CHECK(nearest_spot(kSpots[i].radius) == i);
    CHECK(nearest_spot(2.0) == 4);
    std::puts("ok");
    return 0;
}
