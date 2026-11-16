// SPDX-License-Identifier: GPL-3.0-or-later
//
// The loop preview's argument and event (ADR-0260, protocol 88). Its own file
// so wire.cpp does not grow; wire.cpp only asks loop_preview_event_problem().
#include "sonora/api/loop_preview.h"

#include <cstdint>
#include <string>
#include <utility>

namespace sonora::api {

namespace {

bool has_control_byte(const std::string& s) {
    for (const char c : s) {
        const auto u = static_cast<unsigned char>(c);
        if (u < 0x20 || u == 0x7F) return true;
    }
    return false;
}

// Decimal digits only, by hand: no sign, no locale, at most nine digits.
bool parse_u32(const std::string& s, uint32_t& out) {
    if (s.empty() || s.size() > 9) return false;
    uint32_t v = 0;
    for (const char c : s) {
        if (c < '0' || c > '9') return false;
        v = v * 10 + static_cast<uint32_t>(c - '0');
    }
    out = v;
    return true;
}

std::string path_problem(const std::string& path) {
    if (path.empty()) return "a loop preview names no file";
    if (path.size() > kLoopPreviewMaxPath) {
        return "a loop preview path of " + std::to_string(path.size()) + " bytes, past " +
               std::to_string(kLoopPreviewMaxPath);
    }
    if (path[0] != '/') return "a loop preview path that is not absolute: " + path;
    if (has_control_byte(path)) return "a loop preview path with a control character";
    return {};
}

}  // namespace

std::string encode_loop_preview_argument(const LoopPreviewRequest& r) {
    return std::to_string(r.gain_milli) + '\t' + std::to_string(r.ratio_micro) + '\t' + r.path;
}

bool parse_loop_preview_argument(const std::string& argument, LoopPreviewRequest& out,
                                 std::string& why) {
    const std::size_t a = argument.find('\t');
    const std::size_t b = a == std::string::npos ? a : argument.find('\t', a + 1);
    if (b == std::string::npos) {
        why = "a loop preview argument is gain, tempo ratio and file, tab-separated";
        return false;
    }
    uint32_t gain = 0;
    uint32_t ratio = 0;
    if (!parse_u32(argument.substr(0, a), gain) || gain > kLoopPreviewMaxGain) {
        why = "a loop preview gain that is not 0 to " + std::to_string(kLoopPreviewMaxGain) +
              " thousandths";
        return false;
    }
    if (!parse_u32(argument.substr(a + 1, b - a - 1), ratio) || ratio < kLoopPreviewMinRatio ||
        ratio > kLoopPreviewMaxRatio) {
        why = "a loop preview tempo ratio that is not " + std::to_string(kLoopPreviewMinRatio) +
              " to " + std::to_string(kLoopPreviewMaxRatio) + " millionths";
        return false;
    }
    std::string path = argument.substr(b + 1);
    why = path_problem(path);
    if (!why.empty()) return false;
    out.path = std::move(path);
    out.gain_milli = gain;
    out.ratio_micro = ratio;
    return true;
}

std::string loop_preview_recording_refusal() {
    return "a take is recording; a loop is not auditioned over a take";
}

std::string loop_preview_too_long_refusal(uint32_t seconds) {
    return "the loop lasts " + std::to_string(seconds) +
           " s at the session tempo; a preview holds at most " +
           std::to_string(kLoopPreviewMaxSeconds) + " s";
}

std::string loop_preview_undecodable_refusal(const std::string& path, const std::string& cause) {
    return "\"" + path + "\" could not be read as audio: " + cause;
}

EngineEvent to_event(const LoopPreviewEnded& ended) {
    EngineEvent e;
    e.kind = EventKind::LoopPreviewEnded;
    e.flags = static_cast<uint32_t>(ended.why);
    e.text = ended.path;
    return e;
}

std::string loop_preview_event_problem(const EngineEvent& e) {
    if (e.flags > kLastLoopPreviewEnd) {
        return "a loop preview that ended for reason " + std::to_string(e.flags) +
               ", which this version does not define";
    }
    return path_problem(e.text);
}

bool from_event(const EngineEvent& e, LoopPreviewEnded& out, std::string& why) {
    if (e.kind != EventKind::LoopPreviewEnded) {
        why = "not a loop preview event";
        return false;
    }
    why = loop_preview_event_problem(e);
    if (!why.empty()) return false;
    out.why = static_cast<LoopPreviewEnd>(e.flags);
    out.path = e.text;
    return true;
}

}  // namespace sonora::api
