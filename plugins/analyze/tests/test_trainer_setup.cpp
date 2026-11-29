// SPDX-License-Identifier: GPL-3.0-or-later
//
// The trainer that is not there, or was never set up, is said with the step
// that fixes it: a missing script names tools/train.sh setup and
// SONORA_TRAIN_SH; a trainer that exits "not set up" (78: no virtualenv, no
// neural-render) is that sentence, not "exited with status 78".
//
//   test_analyze_trainer_setup <trainer_not_set_up.sh>
#include <atomic>
#include <cstdio>
#include <string>

#include "trainer_posix.h"

namespace {

struct NoProgress final : sonora::analyze::neural::ProgressSink {
    void on_progress(const sonora::analyze::TrainerProgress&) override {}
};

bool has(const std::string& s, const char* what) { return s.find(what) != std::string::npos; }

int fail(const char* what, const std::string& got) {
    std::fprintf(stderr, "FAIL: %s; got: %s\n", what, got.c_str());
    return 1;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    using sonora::analyze::app::PosixTrainerRunner;

    std::string why;
    const PosixTrainerRunner missing("/nonexistent/tools/train.sh");
    if (missing.available(why)) return fail("a missing script is not available", why);
    if (!has(why, "is not installed here") || !has(why, "tools/train.sh setup") || !has(why, "SONORA_TRAIN_SH"))
        return fail("the missing trainer names the setup step and the variable", why);

    PosixTrainerRunner not_set_up(argv[1]);
    if (!not_set_up.available(why)) return fail("the stand-in script is executable", why);
    const std::atomic<bool> cancel{false};
    NoProgress sink;
    std::string error;
    if (not_set_up.run("/nonexistent/job.json", cancel, sink, error)) return fail("status 78 is a failed run", error);
    if (!has(error, "trainer is not installed here") || !has(error, "tools/train.sh setup") || has(error, "status 78"))
        return fail("status 78 is said as the step that fixes it", error);
    std::puts("analyze_trainer_setup: ok");
    return 0;
}
