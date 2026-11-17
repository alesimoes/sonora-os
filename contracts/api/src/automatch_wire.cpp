// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/api/automatch.h"

namespace sonora::api {

std::string automatch_range_error(uint32_t ms) {
    if (automatch_ms_in_range(ms)) return {};
    return "AutoMatch time is " + std::to_string(kAutomatchMinMs) + " to " +
           std::to_string(kAutomatchMaxMs) + " ms, not " + std::to_string(ms);
}

namespace wire {

bool encode(const SetAutomatchMs& m, std::string& out, std::string& error) {
    error = automatch_range_error(m.ms);
    if (!error.empty()) return false;
    out.clear();
    out.push_back(static_cast<char>(kSetAutomatchMsType));
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<char>((m.ms >> (8 * i)) & 0xFF));
    return true;
}

bool decode(std::string_view bytes, SetAutomatchMs& out, std::string& error) {
    if (bytes.empty()) {
        error = "empty message";
        return false;
    }
    if (static_cast<uint8_t>(bytes[0]) != kSetAutomatchMsType) {
        error = "message type " + std::to_string(static_cast<uint8_t>(bytes[0])) +
                " where type " + std::to_string(kSetAutomatchMsType) + " was expected";
        return false;
    }
    if (bytes.size() != kSetAutomatchMsBytes) {
        error = "SetAutomatchMs is " + std::to_string(kSetAutomatchMsBytes) + " bytes, not " +
                std::to_string(bytes.size());
        return false;
    }
    uint32_t ms = 0;
    for (int i = 0; i < 4; ++i) {
        ms |= static_cast<uint32_t>(static_cast<uint8_t>(bytes[1 + i])) << (8 * i);
    }
    error = automatch_range_error(ms);
    if (!error.empty()) return false;
    out.ms = ms;
    return true;
}

}  // namespace wire

}  // namespace sonora::api
