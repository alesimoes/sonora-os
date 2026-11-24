// SPDX-License-Identifier: GPL-3.0-or-later
//
// The lossy_v1 grade policy (ADR-0350 §5): a lossy or online source caps
// reverb, delay and dynamics at Approximate, puts saturation at Not reached,
// keeps width at Matched at most, drops EQ terms above the codec cut-off,
// never raises a grade, and leaves a local lossless report untouched. The
// result round-trips through the report's own contract.
#include <cstdio>
#include <string>

#include "sonora/analyze/refx_lossy_policy.h"
#include "sonora/analyze/refx_report_json.h"

using namespace sonora::analyze;

namespace {

int g_failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++g_failures;
    }
}

RefxEffect effect(RefxKind k, RefxGrade g) {
    RefxEffect e;
    e.kind = k;
    e.grade = g;
    e.params = {{"wet_db", -12.0}};
    e.reason = "measured";
    return e;
}

RefxReport report_with_all_kinds(RefxGrade g) {
    RefxReport r;
    r.reference.sha256 = std::string(64, 'a');
    r.reference.duration_s = 10.0;
    r.reference.sample_rate = 48000.0;
    RefxStem s;
    s.role = RefxRole::Vocal;
    for (RefxKind k : {RefxKind::Reverb, RefxKind::Delay, RefxKind::Modulation, RefxKind::Width,
                       RefxKind::Dynamics, RefxKind::Saturation, RefxKind::Eq, RefxKind::Density})
        s.effects.push_back(effect(k, g));
    r.stems.push_back(s);
    return r;
}

const RefxEffect& find(const RefxReport& r, RefxKind k) {
    for (const RefxEffect& e : r.stems[0].effects)
        if (e.kind == k) return e;
    return r.stems[0].effects[0];
}

RefxSource online() {
    RefxSource s;
    s.kind = RefxSourceKind::OnlineLossy;
    s.codec_class = RefxCodecClass::Lossy;
    s.grade_policy = RefxGradePolicy::LossyV1;
    return s;
}

void test_ceilings_from_matched() {
    RefxReport r = report_with_all_kinds(RefxGrade::Matched);
    r.source = online();
    check(apply_refx_lossy_policy(r), "an online report gets lossy_v1");
    check(find(r, RefxKind::Reverb).grade == RefxGrade::Approximate, "reverb at most Approximate");
    check(find(r, RefxKind::Delay).grade == RefxGrade::Approximate, "delay at most Approximate");
    check(find(r, RefxKind::Dynamics).grade == RefxGrade::Approximate, "dynamics at most Approximate");
    check(find(r, RefxKind::Saturation).grade == RefxGrade::NotReached, "saturation Not reached");
    check(find(r, RefxKind::Width).grade == RefxGrade::Matched, "width keeps Matched");
    check(find(r, RefxKind::Reverb).reason.find(kLossyReasonPrefix) != std::string::npos,
          "a lowered row says why");
    check(find(r, RefxKind::Width).reason == "measured", "an untouched row keeps its reason");
}

void test_exact_never_survives() {
    RefxReport r = report_with_all_kinds(RefxGrade::Exact);
    r.source = online();
    apply_refx_lossy_policy(r);
    for (const RefxEffect& e : r.stems[0].effects) check(e.grade != RefxGrade::Exact, "Exact never exists");
    check(find(r, RefxKind::Width).grade == RefxGrade::Matched, "width Exact lowered to Matched");
}

void test_never_raises() {
    RefxReport r = report_with_all_kinds(RefxGrade::NotReached);
    r.source = online();
    apply_refx_lossy_policy(r);
    for (const RefxEffect& e : r.stems[0].effects)
        check(e.grade == RefxGrade::NotReached, "no grade goes up because of the policy");
}

void test_band_above_cutoff_dropped() {
    RefxReport r = report_with_all_kinds(RefxGrade::Approximate);
    RefxEffect& eq = r.stems[0].effects[6];
    eq.params = {{"shelf_hz", 18000.0}, {"bell_hz", 3000.0}, {"gain_db", 2.0}};
    RefxChainStep step;
    step.plugin_id = "eq";
    step.params = {{"air_hz", 17000.0}, {"low_hz", 80.0}};
    r.chain.push_back(step);
    r.source = online();
    apply_refx_lossy_policy(r);
    const RefxEffect& after = find(r, RefxKind::Eq);
    check(after.params.size() == 2, "the 18 kHz term leaves the fit");
    for (const RefxParam& p : after.params) check(p.value <= kLossyCutoffHz || p.id == "gain_db", "no term above");
    check(r.chain[0].params.size() == 1 && r.chain[0].params[0].id == "low_hz", "the chain loses it too");
    check(after.reason.find("16 kHz") != std::string::npos, "the row says the band was dropped");
}

void test_local_unchanged() {
    RefxReport r = report_with_all_kinds(RefxGrade::Matched);
    check(!apply_refx_lossy_policy(r), "no source: local, nothing applied");
    for (const RefxEffect& e : r.stems[0].effects) check(e.grade == RefxGrade::Matched, "local keeps its grades");
    r.source = RefxSource{};
    check(!apply_refx_lossy_policy(r), "local lossless: nothing applied");
    check(find(r, RefxKind::Reverb).grade == RefxGrade::Matched, "local lossless keeps reverb Matched");
}

void test_lossy_local_and_unknown_codec() {
    for (RefxCodecClass c : {RefxCodecClass::Lossy, RefxCodecClass::Unknown}) {
        RefxReport r = report_with_all_kinds(RefxGrade::Matched);
        RefxSource s;
        s.codec_class = c;
        r.source = s;
        check(apply_refx_lossy_policy(r), "a lossy or unknown codec gets lossy_v1");
        check(r.source->grade_policy == RefxGradePolicy::LossyV1, "the policy is named in source");
        check(refx_source_consistent(*r.source), "the source is consistent afterwards");
        check(find(r, RefxKind::Reverb).grade == RefxGrade::Approximate, "and its ceilings apply");
    }
}

void test_idempotent_and_round_trip() {
    RefxReport r = report_with_all_kinds(RefxGrade::Matched);
    r.source = online();
    apply_refx_lossy_policy(r);
    const std::string reason = find(r, RefxKind::Reverb).reason;
    apply_refx_lossy_policy(r);
    check(find(r, RefxKind::Reverb).reason == reason, "a second pass adds nothing");
    std::string text, error;
    check(write_refx_report(r, text, error), "the graded report passes its own contract");
    RefxReport back;
    check(parse_refx_report(text, back, error), "and parses back");
    check(back.source && back.source->grade_policy == RefxGradePolicy::LossyV1, "with lossy_v1");
    check(text.find("\"url\"") == std::string::npos, "and no url");
}

}  // namespace

int main() {
    test_ceilings_from_matched();
    test_exact_never_survives();
    test_never_raises();
    test_band_above_cutoff_dropped();
    test_local_unchanged();
    test_lossy_local_and_unknown_codec();
    test_idempotent_and_round_trip();
    if (g_failures) {
        std::fprintf(stderr, "%d failure(s)\n", g_failures);
        return 1;
    }
    std::puts("refx lossy policy: ok");
    return 0;
}
