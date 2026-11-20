// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdio>
#include <string>

#include "sonora/ui_tone_match/tone_match_fakes.h"
#include "sonora/ui_tone_match/tone_match_model.h"

#define CHECK(c)                                                             \
    do {                                                                     \
        if (!(c)) {                                                          \
            std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            return 1;                                                        \
        }                                                                    \
    } while (0)

#define CHECK_EQ_STR(a, b)                                                                          \
    do {                                                                                            \
        const std::string a_ = (a), b_ = (b);                                                       \
        if (a_ != b_) {                                                                             \
            std::fprintf(stderr, "FAIL %s:%d\n  got:  %s\n  want: %s\n", __FILE__, __LINE__,        \
                         a_.c_str(), b_.c_str());                                                   \
            return 1;                                                                               \
        }                                                                                           \
    } while (0)

namespace sonora::ui_tone_match::test {

// A reference of `length_s` whose every 0.1 s block has `level` mean-square
// energy, except the blocks of [loud_from, loud_to) which have `loud`.
inline ReferenceInfo make_ref(double length_s = 60.0, double rate = 48000.0, double level = 0.01,
                              double loud_from = 0.0, double loud_to = 0.0, double loud = 0.25) {
    ReferenceInfo r;
    r.path = "/refs/my-reference-file.wav";
    r.name = "my-reference-file.wav";
    r.ok = true;
    r.length_s = length_s;
    r.sample_rate = rate;
    const auto blocks = static_cast<std::size_t>(length_s / kBlockSeconds);
    r.block_energy.assign(blocks, level);
    for (std::size_t i = static_cast<std::size_t>(loud_from / kBlockSeconds);
         i < static_cast<std::size_t>(loud_to / kBlockSeconds) && i < blocks; ++i)
        r.block_energy[i] = loud;
    return r;
}

inline Config config(int free_slots = 10) {
    Config c;
    c.free_slots = free_slots;
    c.preview_available = true;
    return c;
}

// A model that is Ready: reference, confirmed region, DI.
inline void make_ready(ToneMatchModel& m, ReferenceInfo ref = make_ref()) {
    m.load_reference(std::move(ref));
    m.use_region();
    m.set_di("/takes/Tone Match DI 3.wav", 20.0);
}

inline RunOutcome report_outcome(const analyze::TonematchReport& r) {
    RunOutcome o;
    o.kind = RunOutcome::Kind::Report;
    o.report = r;
    return o;
}

inline void run_to(ToneMatchModel& m, const RunOutcome& o) {
    m.begin_run();
    m.finish(o);
}

}  // namespace sonora::ui_tone_match::test
