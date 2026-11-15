// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Preferences file against the command line (ADR-0204): the file fills
// what no flag set; a flag wins for its run and shows as what is running.
#include <cstdio>

#include "sonora/settings_flags.h"

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

using namespace sonora;

api::EngineSettings stored() {
    api::EngineSettings s;
    s.autosave_interval_s = 300;
    s.backup_count = 5;
    s.automatch_ms = 1200;
    s.device_id = "UMC1820";
    s.buffer_frames = 256;
    return s;
}

int the_file_fills_what_no_flag_set() {
    RunSettings run;
    run.alsa_period_frames = 128;
    const api::EngineSettings running = take_settings(stored(), GivenFlags{}, run);
    CHECK(running == stored());
    CHECK(run.autosave_period_ms == 300000);
    CHECK(run.backups == 5);
    CHECK(run.automatch_ms == 1200);
    CHECK(run.device == "UMC1820");
    CHECK(run.alsa_period_frames == 256);

    // A buffer of 0 leaves the backend's default alone.
    api::EngineSettings zero = stored();
    zero.buffer_frames = 0;
    run.alsa_period_frames = 128;
    take_settings(zero, GivenFlags{}, run);
    CHECK(run.alsa_period_frames == 128);
    return 0;
}

int a_flag_wins_for_its_run() {
    RunSettings run;
    run.autosave_period_ms = 0;
    run.backups = 1000;
    run.automatch_ms = 10;
    run.device = "hw:CARD=PCH";
    run.alsa_period_frames = 64;
    const GivenFlags all{true, true, true, true, true};
    const api::EngineSettings running = take_settings(stored(), all, run);
    CHECK(run.autosave_period_ms == 0 && run.backups == 1000 && run.automatch_ms == 10);
    CHECK(run.device == "hw:CARD=PCH" && run.alsa_period_frames == 64);
    CHECK(running.autosave_interval_s == 0);
    CHECK(running.backup_count == 1000);
    CHECK(running.automatch_ms == 10);
    CHECK(running.device_id == "hw:CARD=PCH");
    CHECK(running.buffer_frames == 64);
    return 0;
}

}  // namespace

int main() {
    if (the_file_fills_what_no_flag_set() != 0) return 1;
    if (a_flag_wins_for_its_run() != 0) return 1;
    std::printf("ok\n");
    return 0;
}
