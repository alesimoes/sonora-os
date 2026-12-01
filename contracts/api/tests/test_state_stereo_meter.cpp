// SPDX-License-Identifier: GPL-3.0-or-later
//
// The meters' stereo readings (layout 12): correlation, L/R balance and
// mid/side balance start at their "none yet" values and round-trip from
// the writer to every reader, for the master and for a track.
#include <cstdio>
#include <string>

#include "sonora/api/state_block.h"
#include "sonora/api/state_view.h"

using namespace sonora::api;

static int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

namespace {

void defaults_are_none_yet() {
    CHECK(kStateLayoutVersion >= 12);
    const MeterFields f;
    CHECK(f.correlation == 2.0f);
    CHECK(f.balance_lr_db == 0.0f);
    CHECK(f.balance_ms_db == -200.0f);

    StateBlockMemory mem(2);
    StateWriter w;
    CHECK(w.init(mem.data(), mem.bytes(), 2, 2, 10'000'000));
    StateView v;
    std::string error;
    CHECK(v.attach(mem.data(), mem.bytes(), error));
    CHECK(v.master_meter().correlation == 2.0f);
    CHECK(v.master_meter().balance_lr_db == 0.0f);
    CHECK(v.master_meter().balance_ms_db == -200.0f);
    CHECK(v.track_meter(1).correlation == 2.0f);
    StateView none;
    CHECK(none.master_meter().correlation == 2.0f);
    CHECK(none.master_meter().balance_ms_db == -200.0f);
}

void stereo_readings_round_trip() {
    StateBlockMemory mem(2);
    StateWriter w;
    CHECK(w.init(mem.data(), mem.bytes(), 2, 2, 10'000'000));
    StateView a, b;
    std::string error;
    CHECK(a.attach(mem.data(), mem.bytes(), error));
    CHECK(b.attach(mem.data(), mem.bytes(), error));

    MeterFields master;
    master.momentary = -14.0f;
    master.correlation = -0.25f;
    master.balance_lr_db = 3.5f;
    master.balance_ms_db = -12.75f;
    MeterFields tracks[2];
    tracks[0].correlation = 0.5f;
    tracks[0].balance_lr_db = -40.0f;
    tracks[0].balance_ms_db = 6.0f;
    w.publish_meters(&master, tracks);

    CHECK(a.master_meter().correlation == -0.25f);
    CHECK(a.master_meter().balance_lr_db == 3.5f);
    CHECK(a.master_meter().balance_ms_db == -12.75f);
    CHECK(a.master_meter().momentary == -14.0f);
    CHECK(b.master_meter().correlation == -0.25f);
    CHECK(a.track_meter(0).correlation == 0.5f);
    CHECK(a.track_meter(0).balance_lr_db == -40.0f);
    CHECK(a.track_meter(0).balance_ms_db == 6.0f);
    CHECK(a.track_meter(1).correlation == 2.0f);
}

}  // namespace

int main() {
    defaults_are_none_yet();
    stereo_readings_round_trip();
    if (failures != 0) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::printf("state stereo meter: ok\n");
    return 0;
}
