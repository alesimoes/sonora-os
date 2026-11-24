// SPDX-License-Identifier: GPL-3.0-or-later
//
// mix.plan.ab's argument and reply (ADR-0347, protocol 114).
#include "sonora/api/mix_plan_ab.h"

#include <cstdint>
#include <cstdlib>
#include <string>
#include <utility>

namespace sonora::api {

namespace {

const char* side_name(MixAbSide side) { return side == MixAbSide::B ? "b" : "a"; }

bool parse_side(const std::string& s, MixAbSide& out) {
    if (s == "a") out = MixAbSide::A;
    else if (s == "b") out = MixAbSide::B;
    else return false;
    return true;
}

// Splits off the first line; false when there is no line feed.
bool first_line(const std::string& text, std::size_t from, std::string& line, std::size_t& next) {
    const std::size_t at = text.find('\n', from);
    if (at == std::string::npos) return false;
    line = text.substr(from, at - from);
    next = at + 1;
    return true;
}

bool tagged(const std::string& line, const char* tag, std::string& value) {
    const std::string prefix = std::string(tag) + "\t";
    if (line.compare(0, prefix.size(), prefix) != 0) return false;
    value = line.substr(prefix.size());
    return true;
}

// An optional '-' and 1 to 5 digits, by hand: no locale.
bool parse_cdb(const std::string& s, int32_t& out) {
    std::size_t i = (!s.empty() && s[0] == '-') ? 1 : 0;
    if (s.size() == i || s.size() - i > 5) return false;
    int32_t v = 0;
    for (; i < s.size(); ++i) {
        if (s[i] < '0' || s[i] > '9') return false;
        v = v * 10 + (s[i] - '0');
    }
    out = s[0] == '-' ? -v : v;
    return true;
}

}  // namespace

std::string encode_mix_plan_ab(const MixPlanAb& ab) {
    return std::string("side\t") + side_name(ab.side) + "\n" + encode_mix_plan_apply(ab.plan);
}

bool decode_mix_plan_ab(const std::string& text, MixPlanAb& out, std::string& why) {
    std::string line, value;
    std::size_t next = 0;
    MixPlanAb ab;
    if (!first_line(text, 0, line, next) || !tagged(line, "side", value) ||
        !parse_side(value, ab.side)) {
        why = "a mix plan A/B without side a or b";
        return false;
    }
    const std::string rest = text.substr(next);
    // Side A may carry no member: decode_mix_plan_apply refuses that, so
    // the revision line is read on its own here.
    const bool bare_revision =
        ab.side == MixAbSide::A && rest.find('\n') + 1 == rest.size() &&
        tagged(rest.substr(0, rest.size() - 1), "revision", value);
    if (bare_revision) {
        if (value.empty() || value.size() > 19 ||
            value.find_first_not_of("0123456789") != std::string::npos) {
            why = "a mix plan A/B with a bad revision";
            return false;
        }
        ab.plan.base_revision = std::strtoull(value.c_str(), nullptr, 10);
    } else if (!decode_mix_plan_apply(rest, ab.plan, why)) {
        return false;
    }
    out = std::move(ab);
    return true;
}

std::string encode_mix_plan_ab_reply(const MixPlanAbReply& reply) {
    return std::string("side\t") + side_name(reply.side) + "\ntrim_cdb\t" +
           std::to_string(reply.trim_cdb) + "\nmatched\t" + (reply.matched ? "1" : "0") + "\n";
}

bool decode_mix_plan_ab_reply(const std::string& text, MixPlanAbReply& out, std::string& why) {
    std::string side, trim, matched, line;
    std::size_t at = 0;
    MixPlanAbReply r;
    const bool shaped = first_line(text, at, line, at) && tagged(line, "side", side) &&
                        first_line(text, at, line, at) && tagged(line, "trim_cdb", trim) &&
                        first_line(text, at, line, at) && tagged(line, "matched", matched) &&
                        at == text.size() && parse_side(side, r.side) &&
                        parse_cdb(trim, r.trim_cdb) && (matched == "0" || matched == "1");
    if (!shaped) {
        why = "a mix plan A/B reply this version does not write";
        return false;
    }
    r.matched = matched == "1";
    const bool sane = r.trim_cdb <= kMaxMixAbTrimCentiDb && r.trim_cdb >= -kMaxMixAbTrimCentiDb &&
                      (r.trim_cdb == 0 || (r.side == MixAbSide::B && r.matched));
    if (!sane) {
        why = "a mix plan A/B trim out of range, or on side A, or unmatched";
        return false;
    }
    out = r;
    return true;
}

}  // namespace sonora::api
