// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0279 section 1: one stereo-pair rule for import and edit. Names, spans
// at 0, 32 and 33 samples, lone spans, non-adjacent partners, and the
// planner contract's fake.

#include <string>
#include <vector>

#include "model_test.h"
#include "sonora/model/stereo_combine.h"
#include "sonora/model/stereo_pair.h"

using namespace sonora::model;

namespace {

int names() {
    std::string stem;
    CHECK(stereo_names_pair("Gtr L", "Gtr R", stem) && stem == "Gtr");
    CHECK(stereo_names_pair("Kick.L", "Kick.R", stem) && stem == "Kick");
    CHECK(stereo_names_pair("Teclado distL.L", "Teclado Disto R.R", stem));
    CHECK(!stereo_names_pair("Gtr R", "Gtr L", stem));
    CHECK(!stereo_names_pair("X L", "Y R", stem));
    return 0;
}

int spans_at_tolerance() {
    CHECK(kStereoFoldTolerance == 32);
    const std::vector<StereoSpan> l{{1000, 4800, 0}};
    for (const std::int64_t d : {0, 32}) {
        const StereoMatch m = match_stereo_spans(l, {{1000 + d, 4800, d}});
        CHECK(m.pairs.size() == 1 && m.lone_left.empty() && m.lone_right.empty());
        CHECK(m.max_misplacement == 0);
        const StereoMatch slid = match_stereo_spans(l, {{1000, 4800 + d, d}});
        CHECK(slid.pairs.size() == 1 && slid.max_misplacement == d);
    }
    const StereoMatch late = match_stereo_spans(l, {{1033, 4800, 33}});
    CHECK(late.pairs.empty() && late.lone_left.size() == 1 && late.lone_right.size() == 1);
    const StereoMatch longer = match_stereo_spans(l, {{1000, 4833, 0}});
    CHECK(longer.pairs.empty());
    const StereoMatch slid = match_stereo_spans(l, {{1000, 4800, 33}});
    CHECK(slid.pairs.empty());
    return 0;
}

int lone_spans_and_order() {
    const std::vector<StereoSpan> l{{0, 100, 0}, {500, 100, 0}, {9000, 10, 0}};
    const std::vector<StereoSpan> r{{500, 100, 0}, {0, 100, 0}, {20000, 10, 0}};
    const StereoMatch m = match_stereo_spans(l, r);
    CHECK(m.pairs.size() == 2);
    CHECK(m.pairs[0].first == 0 && m.pairs[0].second == 1);
    CHECK(m.pairs[1].first == 1 && m.pairs[1].second == 0);
    CHECK(m.lone_left.size() == 1 && m.lone_left[0] == 2);
    CHECK(m.lone_right.size() == 1 && m.lone_right[0] == 2);
    return 0;
}

int partners_anywhere() {
    const std::vector<std::string> n{"Gtr L", "Bass", "Vox", "Gtr R", "Keys L", "Keys L", "Keys R"};
    const std::vector<StereoPartner> p = find_stereo_partners(n);
    CHECK(p.size() == 2);
    CHECK(p[0].left == 0 && p[0].right == 3 && p[0].stem == "Gtr");
    // The nearer of two "Keys L" takes the one "Keys R".
    CHECK(p[1].left == 4 && p[1].right == 6 && p[1].stem == "Keys");
    CHECK(find_stereo_partners({"Gtr R", "Gtr L"}).size() == 1);
    CHECK(find_stereo_partners({"Same", "Same"}).empty());
    return 0;
}

int fake_planner_refuses() {
    const FakeStereoPlanner fake;
    const StereoPlanner& planner = fake;
    const Snapshot s;
    const StereoPlan c = planner.plan_combine(s, 1, 2);
    CHECK(c.refused && c.refusal.cause == StereoRefusalCause::NotImplemented);
    CHECK(!c.refusal.text.empty() && c.compound.ops.empty() && c.dropped.empty());
    const StereoPlan sp = planner.plan_split(s, 1);
    CHECK(sp.refused && sp.compound.ops.empty());
    return 0;
}

}  // namespace

int main() {
    if (names() || spans_at_tolerance() || lone_spans_and_order() || partners_anywhere() ||
        fake_planner_refuses()) {
        return 1;
    }
    std::puts("stereo_pair: ok");
    return 0;
}
