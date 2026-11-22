// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0335: sub-roles by name and the hard limits of the ambience planner.

#include "sonora/mix_space.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

namespace sonora {

namespace {

std::vector<std::string> words_of(const std::string& name) {
    std::vector<std::string> words;
    std::string word;
    for (const char c : name) {
        const auto u = static_cast<unsigned char>(c);
        if (std::isalpha(u)) {
            word.push_back(static_cast<char>(std::tolower(u)));
        } else if (!word.empty()) {
            words.push_back(word);
            word.clear();
        }
    }
    if (!word.empty()) words.push_back(word);
    return words;
}

bool has(const std::vector<std::string>& words, std::initializer_list<const char*> keys) {
    for (const auto& w : words)
        for (const char* k : keys)
            if (w == k) return true;
    return false;
}

bool is_low_end(const SpaceSend& s) { return sub_role_keeps_dry(s.role, s.sub); }

std::string fmt(const char* format, double a, double b) {
    char buf[64];
    std::snprintf(buf, sizeof buf, format, a, b);
    return buf;
}

std::string fmt1(const char* format, double a) {
    char buf[64];
    std::snprintf(buf, sizeof buf, format, a);
    return buf;
}

void check_return(const SpaceReturn& r, const SpaceLimits& lim, const SpaceStyleSource* styles,
                  std::vector<SpaceViolation>& out) {
    const auto add = [&](SpaceRule rule, const std::string& track, const std::string& text) {
        out.push_back({rule, r.bus_name, track, r.bus_name + ": " + text});
    };
    if (!std::isfinite(r.decay_s) || !std::isfinite(r.predelay_ms) || !std::isfinite(r.width) ||
        !std::isfinite(r.low_cut_hz) || !std::isfinite(r.bus_gain_db))
        add(SpaceRule::NonFinite, "", "a setting is not a finite number");
    SpaceStyle style;
    SpaceKind kind = r.kind;
    if (styles && !styles->find(r.style_id, style)) {
        add(SpaceRule::UnknownStyle, "", "style \"" + r.style_id + "\" is not in the library");
    } else if (styles) {
        if (kind == SpaceKind::Unset) kind = style.kind;
        else if (style.kind != SpaceKind::Unset && style.kind != kind)
            add(SpaceRule::KindMismatch, "",
                std::string("kind ") + space_kind_name(kind) + " but style \"" + r.style_id +
                    "\" is " + space_kind_name(style.kind));
    }
    // Fail safe: only a return known to be Other takes the low end.
    const bool refuses_low_end = kind != SpaceKind::Other;
    if (!(r.bus_gain_db >= lim.min_bus_gain_db && r.bus_gain_db <= lim.max_bus_gain_db))
        add(SpaceRule::BusGainOutOfRange, "",
            fmt("bus gain %.1f dB outside [%.1f, ", r.bus_gain_db, lim.min_bus_gain_db) +
                fmt1("%.1f] dB", lim.max_bus_gain_db));
    bool low_end_fed = false;
    for (const auto& s : r.sends) {
        if (is_low_end(s)) {
            low_end_fed = true;
            if (refuses_low_end)
                add(SpaceRule::LowEndToReverb, s.track_name,
                    s.track_name + " (bass or kick) never feeds a plate, a big space or a return of unknown kind");
        }
        if (!std::isfinite(s.level_db))
            add(SpaceRule::NonFinite, s.track_name, s.track_name + " send is not a finite number");
        else if (s.level_db > lim.max_send_db)
            add(SpaceRule::SendTooWet, s.track_name,
                s.track_name + fmt(" send %.1f dB > %.1f dB", s.level_db, lim.max_send_db));
    }
    const double floor = low_end_fed ? lim.min_low_cut_low_end_hz : lim.min_low_cut_hz;
    if (!(r.low_cut_hz >= floor))
        add(SpaceRule::LowCutTooLow, "", fmt("low cut %.0f Hz < %.0f Hz", r.low_cut_hz, floor));
}

}  // namespace

const char* sub_role_name(SubRole role) {
    switch (role) {
    case SubRole::None: return "none";
    case SubRole::Kick: return "kick";
    case SubRole::Snare: return "snare";
    case SubRole::Tom: return "tom";
    case SubRole::Overhead: return "overhead";
    case SubRole::Room: return "room";
    case SubRole::LeadVocal: return "lead vocal";
    case SubRole::BackingVocal: return "backing vocal";
    case SubRole::RhythmGuitar: return "rhythm guitar";
    case SubRole::LeadGuitar: return "lead guitar";
    }
    return "none";
}

SubRole sub_role_of(const std::string& track_name) {
    const auto w = words_of(track_name);
    if (has(w, {"kick", "kik", "bd"})) return SubRole::Kick;
    if (has(w, {"snare", "snr", "sn"})) return SubRole::Snare;
    if (has(w, {"tom", "toms", "floor"})) return SubRole::Tom;
    if (has(w, {"oh", "overhead", "overheads", "cymbals"})) return SubRole::Overhead;
    if (has(w, {"room", "rooms", "amb", "ambience"})) return SubRole::Room;
    // Guitar words first: "Gtr Dbl" is a doubled guitar, not a backing vocal.
    const bool guitar = has(w, {"gtr", "guitar", "gt"});
    if (guitar && has(w, {"lead", "solo", "ld"})) return SubRole::LeadGuitar;
    if (guitar || has(w, {"rhythm", "rhy", "rtm"})) return SubRole::RhythmGuitar;
    if (has(w, {"bv", "bvs", "backing", "backs", "harmony", "harm", "choir", "double", "dbl"}))
        return SubRole::BackingVocal;
    if (has(w, {"vox", "vocal", "vocals", "voice", "lead"})) return SubRole::LeadVocal;
    return SubRole::None;
}

bool sub_role_keeps_dry(Role role, SubRole sub) {
    return role == Role::Bass || sub == SubRole::Kick;
}

const char* space_kind_name(SpaceKind kind) {
    switch (kind) {
    case SpaceKind::Unset: return "unset";
    case SpaceKind::Other: return "other";
    case SpaceKind::Plate: return "plate";
    case SpaceKind::BigSpace: return "big space";
    }
    return "unset";
}

const char* space_rule_name(SpaceRule rule) {
    switch (rule) {
    case SpaceRule::SendTooWet: return "send_too_wet";
    case SpaceRule::SourceSumTooWet: return "source_sum_too_wet";
    case SpaceRule::LowCutTooLow: return "low_cut_too_low";
    case SpaceRule::BusGainOutOfRange: return "bus_gain_out_of_range";
    case SpaceRule::LowEndToReverb: return "low_end_to_reverb";
    case SpaceRule::UnknownStyle: return "unknown_style";
    case SpaceRule::KindMismatch: return "kind_mismatch";
    case SpaceRule::NonFinite: return "non_finite";
    case SpaceRule::NoTrack: return "no_track";
    }
    return "unknown";
}

std::vector<SpaceViolation> validate_space(const SpaceProposal& proposal,
                                           const SpaceLimits& limits,
                                           const SpaceStyleSource* styles) {
    std::vector<SpaceViolation> out;
    // Per-source power sum, in the order sources first appear.
    std::vector<model::Id> order;
    std::map<model::Id, std::pair<std::string, double>> power;
    for (const auto& r : proposal.returns) {
        check_return(r, limits, styles, out);
        for (const auto& s : r.sends) {
            // Id 0 is no track: merging such sends would sum strangers.
            if (s.track == 0) {
                out.push_back({SpaceRule::NoTrack, r.bus_name, s.track_name,
                               r.bus_name + ": " + s.track_name + " send names no track"});
                continue;
            }
            if (!std::isfinite(s.level_db)) continue;
            auto it = power.find(s.track);
            if (it == power.end()) {
                order.push_back(s.track);
                it = power.emplace(s.track, std::make_pair(s.track_name, 0.0)).first;
            }
            it->second.second += std::pow(10.0, s.level_db / 10.0);
        }
    }
    for (const auto id : order) {
        const auto& p = power[id];
        const double sum_db = p.second > 0.0 ? 10.0 * std::log10(p.second) : -200.0;
        if (sum_db > limits.max_source_sum_db)
            out.push_back({SpaceRule::SourceSumTooWet, "", p.first,
                           p.first + fmt(": returns sum %.1f dB > %.1f dB", sum_db,
                                         limits.max_source_sum_db)});
    }
    return out;
}

}  // namespace sonora
