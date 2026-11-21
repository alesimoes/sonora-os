// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdio>
#include <string>

#include "sonora/ui_master_assistant/master_assistant_fakes.h"

#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            return 1;                                                         \
        }                                                                     \
    } while (0)

#define CHECK_EQ_STR(a, b)                                                                                    \
    do {                                                                                                      \
        const std::string x_ = (a), y_ = (b);                                                                 \
        if (x_ != y_) {                                                                                       \
            std::fprintf(stderr, "FAIL %s:%d\n  got  : %s\n  want : %s\n", __FILE__, __LINE__, x_.c_str(),    \
                         y_.c_str());                                                                         \
            return 1;                                                                                         \
        }                                                                                                     \
    } while (0)

namespace sonora::ui_master::test {

using namespace sonora::ui_master;
using namespace sonora::ui_master::testing;
namespace analyze = sonora::analyze;
namespace ui_tone_match = sonora::ui_tone_match;

// A model with a 90 s mix chosen and a run in progress or done.
inline MasterModel ready_model(bool ab_preview = false, bool mix_balance = false) {
    Config c;
    c.ab_preview = ab_preview;
    c.mix_balance_available = mix_balance;
    MasterModel m(c);
    m.set_source(mix_file("mix.wav", 90.0));
    return m;
}

// Walks a run to its end with `outcome`.
inline void run_to(MasterModel& m, const RunOutcome& outcome, RunProgress last = {}) {
    m.begin_run();
    m.on_progress(last);
    m.finish(outcome);
}

}  // namespace sonora::ui_master::test
