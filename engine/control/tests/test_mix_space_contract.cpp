// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0335 contract: sub-roles by name, the fake style table, and the hard
// limits rejecting an over-wet, low-end-fed or out-of-range proposal.

#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

#include "mix_space_fakes.h"
#include "model_test.h"
#include "sonora/mix_space.h"

using namespace sonora;

namespace {

bool has_rule(const std::vector<SpaceViolation>& v, SpaceRule rule) {
    for (const auto& x : v)
        if (x.rule == rule) return true;
    return false;
}

SpaceSend send(model::Id id, const char* name, Role role, SubRole sub, double db) {
    return {id, name, role, sub, db};
}

SpaceReturn guitar_space(double send_db) {
    SpaceReturn r;
    r.bus_name = "Guitar Space";
    r.style_id = "warm_plate";
    r.decay_s = 1.6;
    r.predelay_ms = 25.0;
    r.low_cut_hz = 200.0;
    r.bus_gain_db = -3.0;
    r.sends = {send(10, "Gtr L", Role::Guitars, SubRole::RhythmGuitar, send_db),
               send(11, "Gtr R", Role::Guitars, SubRole::RhythmGuitar, send_db)};
    return r;
}

int test_sub_roles() {
    CHECK(sub_role_of("Kick In") == SubRole::Kick);
    CHECK(sub_role_of("SNARE top") == SubRole::Snare);
    CHECK(sub_role_of("Floor Tom") == SubRole::Tom);
    CHECK(sub_role_of("OH L") == SubRole::Overhead);
    CHECK(sub_role_of("Room") == SubRole::Room);
    CHECK(sub_role_of("BV 2") == SubRole::BackingVocal);
    CHECK(sub_role_of("Gtr Solo") == SubRole::LeadGuitar);
    CHECK(sub_role_of("Rhythm Gtr L") == SubRole::RhythmGuitar);
    CHECK(sub_role_of("Lead Vox") == SubRole::LeadVocal);
    CHECK(sub_role_of("Teclado") == SubRole::None);
    // Whole words only: "Smoke" holds no "oh", "Bassoon" no kick.
    CHECK(sub_role_of("Smoke") == SubRole::None);
    CHECK(sub_role_keeps_dry(Role::Bass, SubRole::None));
    CHECK(sub_role_keeps_dry(Role::Drums, SubRole::Kick));
    CHECK(!sub_role_keeps_dry(Role::Drums, SubRole::Snare));
    return 0;
}

int test_fake_styles() {
    const mix_space_fake::TableStyleSource src;
    CHECK(src.styles().size() == 5);
    SpaceStyle s;
    CHECK(src.find("wide_hall", s) && s.name == "Wide Hall");
    CHECK(!src.find("nope", s));
    return 0;
}

int test_clean_proposal_passes() {
    const mix_space_fake::TableStyleSource src;
    SpaceProposal p;
    p.returns = {guitar_space(-16.0)};
    const auto v = validate_space(p, SpaceLimits{}, &src);
    CHECK(v.empty());
    return 0;
}

int test_over_wet_rejected() {
    SpaceProposal p;
    p.returns = {guitar_space(-6.0)};
    const auto v = validate_space(p, SpaceLimits{}, nullptr);
    CHECK(has_rule(v, SpaceRule::SendTooWet));
    // Two returns at -11 dB each: each send passes, their power sum
    // (-11 + 3.01 = -7.99 dB) breaks the -8 dB source limit.
    SpaceProposal sum;
    sum.returns = {guitar_space(-11.0), guitar_space(-11.0)};
    sum.returns[1].bus_name = "Keys Space";
    const auto w = validate_space(sum, SpaceLimits{}, nullptr);
    CHECK(!has_rule(w, SpaceRule::SendTooWet));
    CHECK(has_rule(w, SpaceRule::SourceSumTooWet));
    return 0;
}

int test_low_end_and_ranges_rejected() {
    const mix_space_fake::TableStyleSource src;
    SpaceReturn r = guitar_space(-16.0);
    r.bus_name = "Drum Big Space";
    r.kind = SpaceKind::BigSpace;
    r.style_id = "unknown_style";
    r.low_cut_hz = 200.0;   // fine alone, too low once a kick feeds it
    r.bus_gain_db = 3.0;
    r.sends.push_back(send(20, "Kick In", Role::Drums, SubRole::Kick, -20.0));
    SpaceProposal p;
    p.returns = {r};
    const auto v = validate_space(p, SpaceLimits{}, &src);
    CHECK(has_rule(v, SpaceRule::LowEndToReverb));
    CHECK(has_rule(v, SpaceRule::LowCutTooLow));
    CHECK(has_rule(v, SpaceRule::BusGainOutOfRange));
    CHECK(has_rule(v, SpaceRule::UnknownStyle));
    return 0;
}

// Bass is kept dry or short: a short room takes it above the 250 Hz floor,
// a plate or a big space never does.
int test_bass_into_short_room() {
    SpaceReturn room;
    room.bus_name = "Bass Room";
    room.style_id = "tight_room";
    room.kind = SpaceKind::Other;
    room.low_cut_hz = 250.0;
    room.bus_gain_db = -6.0;
    room.sends = {send(30, "Bass DI", Role::Bass, SubRole::None, -20.0)};
    SpaceProposal p;
    p.returns = {room};
    CHECK(validate_space(p, SpaceLimits{}, nullptr).empty());
    p.returns[0].low_cut_hz = 200.0;
    const auto low = validate_space(p, SpaceLimits{}, nullptr);
    CHECK(has_rule(low, SpaceRule::LowCutTooLow));
    CHECK(!has_rule(low, SpaceRule::LowEndToReverb));
    for (const SpaceKind kind : {SpaceKind::Plate, SpaceKind::BigSpace}) {
        p.returns[0].low_cut_hz = 250.0;
        p.returns[0].kind = kind;
        CHECK(has_rule(validate_space(p, SpaceLimits{}, nullptr), SpaceRule::LowEndToReverb));
    }
    return 0;
}

// The kind is fail-safe: left at its default it refuses the kick with no
// style source, takes the style's kind with one, and must agree with it.
int test_kind_is_fail_safe() {
    const mix_space_fake::TableStyleSource src;
    SpaceReturn big;
    big.bus_name = "Drum Big Space";
    big.style_id = "wide_hall";
    big.low_cut_hz = 250.0;
    big.bus_gain_db = -6.0;
    big.sends = {send(20, "Kick In", Role::Drums, SubRole::Kick, -14.0)};
    SpaceProposal p;
    p.returns = {big};
    CHECK(has_rule(validate_space(p, SpaceLimits{}, nullptr), SpaceRule::LowEndToReverb));
    CHECK(has_rule(validate_space(p, SpaceLimits{}, &src), SpaceRule::LowEndToReverb));
    p.returns[0].kind = SpaceKind::Other;
    const auto mismatch = validate_space(p, SpaceLimits{}, &src);
    CHECK(has_rule(mismatch, SpaceRule::KindMismatch));
    p.returns[0].style_id = "warm_plate";
    CHECK(has_rule(validate_space(p, SpaceLimits{}, &src), SpaceRule::KindMismatch));
    // A Tight Room left Unset takes Other from its style and accepts the bass.
    SpaceReturn room = big;
    room.bus_name = "Bass Room";
    room.style_id = "tight_room";
    room.kind = SpaceKind::Unset;
    room.sends = {send(30, "Bass DI", Role::Bass, SubRole::None, -20.0)};
    p.returns = {room};
    CHECK(validate_space(p, SpaceLimits{}, &src).empty());
    return 0;
}

int test_non_finite_rejected() {
    SpaceProposal p;
    p.returns = {guitar_space(std::numeric_limits<double>::quiet_NaN())};
    p.returns[0].decay_s = std::numeric_limits<double>::infinity();
    p.returns[0].bus_gain_db = std::numeric_limits<double>::quiet_NaN();
    const auto v = validate_space(p, SpaceLimits{}, nullptr);
    CHECK(has_rule(v, SpaceRule::NonFinite));
    CHECK(has_rule(v, SpaceRule::BusGainOutOfRange));
    return 0;
}

}  // namespace

int main() {
    if (test_sub_roles() != 0) return 1;
    if (test_fake_styles() != 0) return 1;
    if (test_clean_proposal_passes() != 0) return 1;
    if (test_over_wet_rejected() != 0) return 1;
    if (test_low_end_and_ranges_rejected() != 0) return 1;
    if (test_bass_into_short_room() != 0) return 1;
    if (test_kind_is_fail_safe() != 0) return 1;
    if (test_non_finite_rejected() != 0) return 1;
    std::printf("test_mix_space_contract OK (contract v%d)\n", kMixSpaceContractVersion);
    return 0;
}
