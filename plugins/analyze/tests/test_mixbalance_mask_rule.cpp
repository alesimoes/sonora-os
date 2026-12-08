// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which clashes Mix Balance cuts for, and which curve Auto may pick (ADR-0315,
// amendment 2026-12-08, the owner's defaults). Regressions from a real
// 34-track session, where every overlapping pair was cut (two guitars on the
// guitar bus carved each other thin) and a band whose spectrum sat near a
// voice was matched to the speech curve.
//   - the rule: cut only for the lead, plus kick against bass, never within
//     one sub-bus, never the lead;
//   - the search on synthetic audio: the same contested pair is cut for the
//     lead, left alone with no lead, left alone on one sub-bus, and cut as
//     kick against bass with no lead;
//   - Auto never resolves to speech for a multi-instrument mix; speech asked
//     by name, or a mix of voices, still gets it.
// Run with SONORA_DSP_QUICK=1 as CI does.
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "mb_manifest.h"
#include "mb_targets.h"
#include "mixbalance_run.h"
#include "sonora/analyze/mix_balance_mask_rule.h"

using namespace sonora::analyze;
using namespace sonora::analyze::test;
namespace mb = sonora::analyze::mixbalance;

namespace {

MaskRule rule_of(const std::string& leader, std::vector<std::pair<std::string, MaskTag>> tags) {
    MaskRule r;
    r.leader = leader;
    for (auto& t : tags) r.tags[t.first] = t.second;
    return r;
}

void the_rule() {
    const MaskRule r = rule_of("vox", {{"vox", {"vocal", ""}},
                                       {"gtr1", {"guitar", "gtrbus"}},
                                       {"gtr2", {"guitar", "gtrbus"}},
                                       {"keys", {"keys", ""}},
                                       {"kick", {"kick", "drums"}},
                                       {"bass", {"bass", ""}},
                                       {"bv", {"vocal", "vox"}}});
    check(r.may_cut("gtr1", "vox"), "a guitar is cut to make room for the lead");
    check(r.may_cut("keys", "vox"), "keys are cut to make room for the lead");
    check(!r.may_cut("vox", "gtr1"), "the lead is never cut");
    check(!r.may_cut("gtr1", "gtr2") && !r.may_cut("gtr2", "gtr1"), "two guitars are not cut for each other");
    check(!r.may_cut("keys", "gtr1"), "keys are not cut for a guitar");
    check(r.may_cut("kick", "bass") && r.may_cut("bass", "kick"), "kick against bass, either way");
    check(!r.may_cut("kick", "keys"), "the kick is not cut for the keys");

    // One sub-bus wins over the lead and over kick against bass.
    const MaskRule same = rule_of("vox", {{"vox", {"vocal", "vocals"}},
                                          {"bv", {"vocal", "vocals"}},
                                          {"kick", {"kick", "rhythm"}},
                                          {"bass", {"bass", "rhythm"}}});
    check(!same.may_cut("bv", "vox"), "a backing vocal on the lead's sub-bus is not cut for it");
    check(!same.may_cut("kick", "bass"), "kick and bass on one sub-bus are not cut for each other");

    const MaskRule none = rule_of("", {{"a", {"guitar", ""}}, {"b", {"keys", ""}}});
    check(!none.may_cut("a", "b"), "no lead: two instruments are not cut for each other");
    check(!none.may_cut("a", ""), "no lead: an empty id is not a lead");
    check(!MaskRule{}.may_cut("x", "y"), "untagged tracks on the Master: nothing is cut");
}

// The bass and the pad of test_mixbalance_search (ii): a partial each in ERB
// bands 4 to 6, the pad's 3 dB under the bass's.
std::vector<MixTrackInput> contested_pair() {
    std::vector<MixTrackInput> t = standard_tracks({});
    t[0].audio = sine_comb({60, 90, 120, 175, 225, 275}, 0.10, kMixSeconds, 11);
    t[1].audio = sine_comb({190, 240, 295, 400, 500}, 0.10 * std::pow(10.0, -3.0 / 20.0), kMixSeconds, 12);
    return t;
}

bool pad_cut(const MixSearchResult& r) {
    for (const auto& tc : r.proposal.tracks)
        if (tc.track_id == "pad")
            for (const auto& s : tc.chain.steps)
                for (const auto& p : s.params)
                    if (p.id.find("_gain") != std::string::npos && p.value < 0.0) return true;
    return false;
}

bool pad_masking_residual(const MixSearchResult& r) {
    for (const auto& x : r.proposal.residuals)
        if (x.family == "masking" && x.value == "pad") return true;
    return false;
}

void the_search() {
    const auto t = contested_pair();
    MixTarget target;
    check(target_of_tracks(t, target), "measurable");

    const SearchRun lead = search_mix(t, target, "bass", 60.0, nullptr,
                                      rule_of("", {{"bass", {"vocal", ""}}, {"pad", {"keys", ""}}}));
    check(lead.ok && pad_cut(lead.result), "the pad is cut for the lead: " + lead.error);

    const SearchRun no_lead = search_mix(t, target, "", 60.0, nullptr,
                                         rule_of("", {{"bass", {"guitar", ""}}, {"pad", {"keys", ""}}}));
    check(no_lead.ok && !pad_cut(no_lead.result), "no lead: two instruments are left as they are");
    check(no_lead.ok && !pad_masking_residual(no_lead.result),
          "no lead: a clash it may not touch is not reported as left uncleared");

    const SearchRun one_bus = search_mix(t, target, "bass", 60.0, nullptr,
                                         rule_of("", {{"bass", {"vocal", "vocals"}}, {"pad", {"vocal", "vocals"}}}));
    check(one_bus.ok && !pad_cut(one_bus.result), "one sub-bus: the pad is not cut even for the lead");

    const SearchRun kick_bass = search_mix(t, target, "", 60.0, nullptr,
                                           rule_of("", {{"bass", {"bass", ""}}, {"pad", {"kick", "drums"}}}));
    check(kick_bass.ok && pad_cut(kick_bass.result), "no lead: the kick is cut against the bass");
}

std::string manifest_of(const char* tracks) { return std::string("{\"tracks\": [") + tracks + "]}"; }

void band_or_voices() {
    mb::Manifest band, voices, floor;
    std::string err;
    check(mb::parse_manifest(manifest_of(R"({"id": "1", "file": "a.wav", "name": "Voz"},
                                            {"id": "2", "file": "b.wav", "name": "Baixo"})"),
                             band, err),
          "a band's manifest parses: " + err);
    check(mb::multi_instrument(band), "a voice and a bass are a band");
    check(mb::parse_manifest(manifest_of(R"({"id": "1", "file": "a.wav", "name": "Host"},
                                            {"id": "2", "file": "b.wav", "name": "Guest"})"),
                             voices, err),
          "a podcast's manifest parses: " + err);
    check(!mb::multi_instrument(voices), "two unnamed voices are not a band");
    // A bass pulled to the floor is not heard: one voice is left.
    check(mb::parse_manifest(manifest_of(R"({"id": "1", "file": "a.wav", "name": "Voz"},
                                            {"id": "2", "file": "b.wav", "name": "Baixo", "gain_db": -140})"),
                             floor, err),
          "a floor fader parses: " + err);
    check(!mb::multi_instrument(floor), "a track at the floor does not make a band");

    mb::Manifest bused;
    check(mb::parse_manifest(manifest_of(R"({"id": "1", "file": "a.wav", "name": "Gtr L", "bus": "40"},
                                            {"id": "2", "file": "b.wav", "name": "Gtr R", "bus": "40"},
                                            {"id": "3", "file": "c.wav", "name": "Lead Vox"})"),
                             bused, err),
          "a manifest with sub-buses parses: " + err);
    const MaskRule r = mb::mask_rule(bused, "3");
    check(!r.may_cut("1", "2") && r.may_cut("1", "3"), "the manifest's buses and lead reach the rule");
}

void no_speech_for_a_band() {
    MixTargetTable table;
    std::string err;
    check(mb::load_mix_targets_file(MIXBALANCE_TARGETS, table, err), "the shipped table loads: " + err);
    const MixTargetCurve* speech = table.find(MixGenre::Speech);
    check(speech != nullptr, "the table has a speech curve");
    if (!speech) return;
    MixTarget t;
    check(resolve_mix_target(table, MixGenre::Auto, speech->spectrum_db, t, err) && t.curve.genre == MixGenre::Speech,
          "voices alone may still be matched to speech");
    check(resolve_mix_target(table, MixGenre::Auto, speech->spectrum_db, t, err, true) &&
              t.curve.genre != MixGenre::Speech,
          "a multi-instrument mix is never matched to speech");
    check(resolve_mix_target(table, MixGenre::Speech, speech->spectrum_db, t, err, true) &&
              t.curve.genre == MixGenre::Speech,
          "speech asked by name is given");
}

}  // namespace

int main() {
    the_rule();
    band_or_voices();
    no_speech_for_a_band();
    the_search();
    if (failures() == 0) std::puts("test_analyze_mixbalance_mask_rule: ok");
    return failures() == 0 ? 0 : 1;
}
