#pragma once

// LTC sync on the wire (ADR-0124, amendment of 2026-11-15; protocol 79).
//
//   Command  sync.ltc.set, the argument one of
//              "off"
//              "chase <rate> in=<n>"       follow LTC arriving on in_<n>
//              "generate <rate> out=<n>"   write LTC to out_<n>
//            <rate> is 24, 25, 29.97df or 30; channel numbers count from 1.
//   Event    EventKind::LtcSync, standing, replaced at every change of the
//            settings or the status and, while the timecode moves, at most
//            a few times a second:
//              flags   status | mode << 8 | rate << 16 | kLtc* trouble bits
//              insert  input | output << 16 (0: none)
//              frame   kLtcTimeKnown | h << 24 | m << 16 | s << 8 | frame,
//                      the last timecode heard (chase) or sent (generate);
//                      0 when there is none
//              text    why the last request was refused or why the sync
//                      stopped; empty when nothing is wrong. Held: a
//                      refusal stays until the next accepted request.
//
// One parser for the engine, the fake and the interface, so all three refuse
// with the same words. Not on the audio thread: everything here allocates.

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>

#include "sonora/api/messages.h"

namespace sonora::api {

inline constexpr const char* kLtcSyncCommand = "sync.ltc.set";

// Append-only enums: the event carries their numbers.
enum class LtcSyncMode : uint32_t { Off = 0, Chase = 1, Generate = 2 };
enum class LtcSyncRate : uint32_t { Fps24 = 0, Fps25 = 1, Fps2997Drop = 2, Fps30 = 3 };
enum class LtcSyncStatus : uint32_t {
    Off = 0,
    NoSignal = 1,    // chase: no good frame within the silence budget
    Searching = 2,   // chase: frames arrive but two in step have not yet
    Locked = 3,      // chase: in step, the transport follows
    FreeWheel = 4,   // chase: lock held through a short dropout
    Generating = 5,  // generate: the transport rolls and LTC goes out
    Idle = 6,        // generate: the transport is stopped, nothing goes out
};
inline constexpr uint32_t kLastLtcSyncMode = static_cast<uint32_t>(LtcSyncMode::Generate);
inline constexpr uint32_t kLastLtcSyncRate = static_cast<uint32_t>(LtcSyncRate::Fps30);
inline constexpr uint32_t kLastLtcSyncStatus = static_cast<uint32_t>(LtcSyncStatus::Idle);
// A channel number fits the event's 16 bits; no interface comes near it.
inline constexpr uint32_t kMaxLtcChannel = 0xFFFF;
inline constexpr uint64_t kLtcTimeKnown = 1ull << 32;
// Trouble the audio-thread tap saw lately, in the event's flags: the chased
// input was not in the backend's block, the input ring overflowed (the
// control thread fell behind), the output ring ran dry while rolling.
inline constexpr uint32_t kLtcInputAbsent = 1u << 24;
inline constexpr uint32_t kLtcInputOverrun = 1u << 25;
inline constexpr uint32_t kLtcOutputUnderrun = 1u << 26;
inline constexpr uint32_t kLtcTroubleBits = kLtcInputAbsent | kLtcInputOverrun | kLtcOutputUnderrun;

struct LtcSyncSettings {
    LtcSyncMode mode = LtcSyncMode::Off;
    LtcSyncRate rate = LtcSyncRate::Fps25;
    uint32_t input = 0;   // chase: in_<input>, from 1
    uint32_t output = 0;  // generate: out_<output>, from 1

    bool operator==(const LtcSyncSettings& o) const {
        return mode == o.mode && rate == o.rate && input == o.input && output == o.output;
    }
    bool operator!=(const LtcSyncSettings& o) const { return !(*this == o); }
};

struct LtcSyncTime {
    uint8_t h = 0, m = 0, s = 0, frame = 0;
    bool operator==(const LtcSyncTime& o) const {
        return h == o.h && m == o.m && s == o.s && frame == o.frame;
    }
};

struct LtcSyncReport {
    LtcSyncSettings settings;
    LtcSyncStatus status = LtcSyncStatus::Off;
    bool has_time = false;
    LtcSyncTime time;
    uint32_t trouble = 0;  // kLtc* bits
    std::string reason;
};

inline const char* ltc_rate_text(LtcSyncRate rate) {
    switch (rate) {
        case LtcSyncRate::Fps24: return "24";
        case LtcSyncRate::Fps25: return "25";
        case LtcSyncRate::Fps2997Drop: return "29.97df";
        case LtcSyncRate::Fps30: return "30";
    }
    return "25";
}

inline const char* ltc_status_text(LtcSyncStatus status) {
    switch (status) {
        case LtcSyncStatus::Off: return "off";
        case LtcSyncStatus::NoSignal: return "no signal";
        case LtcSyncStatus::Searching: return "signal, not locked";
        case LtcSyncStatus::Locked: return "locked";
        case LtcSyncStatus::FreeWheel: return "free-wheel";
        case LtcSyncStatus::Generating: return "generating";
        case LtcSyncStatus::Idle: return "stopped";
    }
    return "off";
}

// The canonical argument, which parse_ltc_sync() reads back to the same
// settings.
// The trouble bits in words, "" for none.
inline std::string ltc_trouble_text(uint32_t trouble) {
    std::string out;
    const auto add = [&out](const char* words) {
        if (!out.empty()) out += "; ";
        out += words;
    };
    if (trouble & kLtcInputAbsent) add("the chased input is not connected");
    if (trouble & kLtcInputOverrun) add("LTC input samples were dropped");
    if (trouble & kLtcOutputUnderrun) add("the LTC output ran dry");
    return out;
}

inline std::string format_ltc_sync(const LtcSyncSettings& s) {
    switch (s.mode) {
        case LtcSyncMode::Off: return "off";
        case LtcSyncMode::Chase:
            return std::string("chase ") + ltc_rate_text(s.rate) + " in=" + std::to_string(s.input);
        case LtcSyncMode::Generate:
            return std::string("generate ") + ltc_rate_text(s.rate) +
                   " out=" + std::to_string(s.output);
    }
    return "off";
}

namespace ltc_sync_detail {

inline bool channel(const std::string& word, const char* key, uint32_t& out) {
    const std::string prefix = std::string(key) + "=";
    if (word.compare(0, prefix.size(), prefix) != 0 || word.size() == prefix.size()) return false;
    if (word.size() - prefix.size() > 5) return false;
    uint32_t n = 0;
    for (std::size_t i = prefix.size(); i < word.size(); ++i) {
        if (word[i] < '0' || word[i] > '9') return false;
        n = n * 10 + static_cast<uint32_t>(word[i] - '0');
    }
    if (n == 0 || n > kMaxLtcChannel) return false;
    out = n;
    return true;
}

inline bool rate(const std::string& word, LtcSyncRate& out) {
    for (uint32_t r = 0; r <= kLastLtcSyncRate; ++r) {
        if (word == ltc_rate_text(static_cast<LtcSyncRate>(r))) {
            out = static_cast<LtcSyncRate>(r);
            return true;
        }
    }
    return false;
}

}  // namespace ltc_sync_detail

// Words split on single spaces, by hand: no locale, no stream. Never throws;
// `out` is untouched on refusal.
inline bool parse_ltc_sync(const std::string& text, LtcSyncSettings& out, std::string& why) {
    std::string words[4];
    std::size_t count = 0;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t end = text.find(' ', start);
        const std::size_t stop = end == std::string::npos ? text.size() : end;
        if (count == 4) {
            count = 5;
            break;
        }
        words[count++] = text.substr(start, stop - start);
        if (end == std::string::npos) break;
        start = end + 1;
    }
    const std::string usage =
        "\"" + text + "\" is not an LTC setting: off, chase <rate> in=<n> or "
        "generate <rate> out=<n>, the rate 24, 25, 29.97df or 30";
    LtcSyncSettings s;
    if (count == 1 && words[0] == "off") {
        out = s;
        return true;
    }
    if (count != 3) {
        why = usage;
        return false;
    }
    if (words[0] == "chase") {
        s.mode = LtcSyncMode::Chase;
    } else if (words[0] == "generate") {
        s.mode = LtcSyncMode::Generate;
    } else {
        why = usage;
        return false;
    }
    if (!ltc_sync_detail::rate(words[1], s.rate)) {
        why = "LTC runs at 24, 25, 29.97df or 30 frames a second, not \"" + words[1] + "\"";
        return false;
    }
    const bool chase = s.mode == LtcSyncMode::Chase;
    if (!ltc_sync_detail::channel(words[2], chase ? "in" : "out", chase ? s.input : s.output)) {
        why = std::string(chase ? "chase reads one input, in=1 to in=" : "generate writes one output, out=1 to out=") +
              std::to_string(kMaxLtcChannel) + "; \"" + words[2] + "\" is not one";
        return false;
    }
    out = s;
    return true;
}

// The checks the engine and the fake share, in the same words. `inputs` and
// `outputs` are the ports the engine registered; out_1 and out_2 are the
// monitor pair. `session_rate` is the open session's timecode rate, null
// when it has no LTC form (23.976, 29.97 non-drop), `session_rate_name` its
// name for the operator. Off always passes.
inline bool check_ltc_sync(const LtcSyncSettings& s, uint32_t inputs, uint32_t outputs,
                           const LtcSyncRate* session_rate, const std::string& session_rate_name,
                           std::string& why) {
    if (s.mode == LtcSyncMode::Off) return true;
    if (s.mode == LtcSyncMode::Chase && (s.input == 0 || s.input > inputs)) {
        why = "there is no in_" + std::to_string(s.input) + "; this engine records in_1 to in_" +
              std::to_string(inputs);
        return false;
    }
    if (s.mode == LtcSyncMode::Generate) {
        if (s.output == 0 || s.output > outputs) {
            why = "there is no out_" + std::to_string(s.output) +
                  "; this engine plays out_1 to out_" + std::to_string(outputs);
            return false;
        }
        if (s.output <= 2) {
            why = "out_1 and out_2 carry the monitor mix; LTC there would play timecode into "
                  "the speakers";
            return false;
        }
    }
    if (session_rate == nullptr) {
        why = "the session's timecode runs at " + session_rate_name +
              " fps, which LTC cannot carry; set the session to 24, 25, 29.97 drop or 30";
        return false;
    }
    if (*session_rate != s.rate) {
        why = std::string("LTC at ") + ltc_rate_text(s.rate) + " is refused: the session's timecode runs at " +
              ltc_rate_text(*session_rate);
        return false;
    }
    return true;
}

// "01:00:00:00"; drop frame separates the frames with ';', as a reader shows.
inline std::string format_ltc_time(const LtcSyncTime& t, LtcSyncRate rate) {
    char text[16];
    const auto two = [&text](std::size_t at, unsigned v) {
        text[at] = static_cast<char>('0' + (v / 10) % 10);
        text[at + 1] = static_cast<char>('0' + v % 10);
    };
    two(0, t.h);
    text[2] = ':';
    two(3, t.m);
    text[5] = ':';
    two(6, t.s);
    text[8] = rate == LtcSyncRate::Fps2997Drop ? ';' : ':';
    two(9, t.frame);
    return std::string(text, 11);
}

inline EngineEvent ltc_sync_event(const LtcSyncReport& r) {
    EngineEvent e;
    e.kind = EventKind::LtcSync;
    e.flags = static_cast<uint32_t>(r.status) | static_cast<uint32_t>(r.settings.mode) << 8 |
              static_cast<uint32_t>(r.settings.rate) << 16 | (r.trouble & kLtcTroubleBits);
    e.insert = uint64_t{r.settings.input} | uint64_t{r.settings.output} << 16;
    if (r.has_time) {
        e.frame = kLtcTimeKnown | uint64_t{r.time.h} << 24 | uint64_t{r.time.m} << 16 |
                  uint64_t{r.time.s} << 8 | r.time.frame;
    }
    e.text = r.reason;
    return e;
}

// Empty when `e` is a well-formed LtcSync event; the wire decoder refuses it
// with these words otherwise.
inline std::string ltc_sync_event_problem(const EngineEvent& e) {
    if (e.kind != EventKind::LtcSync) return "not an LTC sync event";
    const uint32_t status = e.flags & 0xFFu;
    const uint32_t mode = (e.flags >> 8) & 0xFFu;
    const uint32_t rate = (e.flags >> 16) & 0xFFu;
    if (((e.flags >> 24) << 24 & ~kLtcTroubleBits) != 0 || status > kLastLtcSyncStatus || mode > kLastLtcSyncMode ||
        rate > kLastLtcSyncRate) {
        return "an LTC sync event with flags " + std::to_string(e.flags) +
               " this version does not define";
    }
    if ((e.insert >> 32) != 0) return "an LTC sync event with channels past 16 bits";
    if (e.frame != 0) {
        const uint64_t f = e.frame;
        if ((f >> 32) != 1 || ((f >> 24) & 0xFFu) > 23 || ((f >> 16) & 0xFFu) > 59 ||
            ((f >> 8) & 0xFFu) > 59 || (f & 0xFFu) > 29) {
            return "an LTC sync event with a timecode out of range";
        }
    }
    if (e.track != -1) return "an LTC sync event names a track";
    return {};
}

inline bool read_ltc_sync_event(const EngineEvent& e, LtcSyncReport& out, std::string& why) {
    why = ltc_sync_event_problem(e);
    if (!why.empty()) return false;
    LtcSyncReport r;
    r.status = static_cast<LtcSyncStatus>(e.flags & 0xFFu);
    r.settings.mode = static_cast<LtcSyncMode>((e.flags >> 8) & 0xFFu);
    r.settings.rate = static_cast<LtcSyncRate>((e.flags >> 16) & 0xFFu);
    r.trouble = e.flags & kLtcTroubleBits;
    r.settings.input = static_cast<uint32_t>(e.insert & 0xFFFFu);
    r.settings.output = static_cast<uint32_t>((e.insert >> 16) & 0xFFFFu);
    r.has_time = e.frame != 0;
    if (r.has_time) {
        r.time.h = static_cast<uint8_t>(e.frame >> 24);
        r.time.m = static_cast<uint8_t>(e.frame >> 16);
        r.time.s = static_cast<uint8_t>(e.frame >> 8);
        r.time.frame = static_cast<uint8_t>(e.frame);
    }
    r.reason = e.text;
    out = std::move(r);
    return true;
}

}  // namespace sonora::api
