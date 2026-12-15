// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdio>
#include <string>

#include "sonora/api/fake_guitar_rebuild.h"
#include "sonora/ui_guitar_rebuild/rebuild_fakes.h"
#include "sonora/ui_guitar_rebuild/rebuild_model.h"

#define CHECK(c)                                                             \
    do {                                                                     \
        if (!(c)) {                                                          \
            std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            return 1;                                                        \
        }                                                                    \
    } while (0)

#define CHECK_EQ_STR(a, b)                                                                   \
    do {                                                                                     \
        const std::string a_ = (a), b_ = (b);                                                \
        if (a_ != b_) {                                                                      \
            std::fprintf(stderr, "FAIL %s:%d\n  got:  %s\n  want: %s\n", __FILE__, __LINE__, \
                         a_.c_str(), b_.c_str());                                            \
            return 1;                                                                        \
        }                                                                                    \
    } while (0)

namespace sonora::ui_guitar_rebuild::test {

inline ui_tone_match::ReferenceInfo reference(double length_s = 40.0, bool ok = true, double energy = 0.01) {
    ui_tone_match::ReferenceInfo r;
    r.path = "/refs/my-reference.wav";
    r.name = "my-reference.wav";
    r.ok = ok;
    r.length_s = length_s;
    r.sample_rate = 48000.0;
    r.block_energy.assign(static_cast<std::size_t>(length_s / ui_tone_match::kBlockSeconds), energy);
    return r;
}

inline Config config(int preselect = 0) {
    Config c;
    c.buses = {{"21", "Guitars"}, {"22", "Drums"}};
    if (preselect >= 0) c.preselected_bus = c.buses[static_cast<std::size_t>(preselect)].id;
    return c;
}

inline RunOutcome proposal_outcome(const api::RebuildProposal& p) {
    RunOutcome o;
    o.kind = RunOutcome::Kind::Proposal;
    o.proposal_json = api::encode_rebuild_proposal(p);
    return o;
}

// A model with a reference, a confirmed region and a bus: ready to analyse.
inline RebuildModel ready_model(Lang lang = Lang::En) {
    Config c = config();
    c.lang = lang;
    RebuildModel m(c);
    m.load_reference(reference());
    m.use_region();
    return m;
}

// Runs the fake analyser to its outcome through the model, as the controller does.
inline void run(RebuildModel& m, FakeRebuildRunner& r) {
    RebuildRequest req;
    std::string err;
    if (!m.make_request(req) || !r.start(req, err)) return;
    m.begin_run();
    for (;;) {
        RunProgress p;
        RunOutcome o;
        if (r.poll(p, o)) {
            m.finish(o);
            return;
        }
        m.on_progress(p);
    }
}

}  // namespace sonora::ui_guitar_rebuild::test
