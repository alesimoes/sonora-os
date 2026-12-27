// SPDX-License-Identifier: GPL-3.0-or-later
//
// What a finished bounce reports (ADR-0306, protocol 109): where the file is,
// and every dropout a real-time bounce met while it recorded the live master.
//
// The Bounce event's `text` keeps its first line as before: the file's path
// relative to the session folder once Done or FinishedWithDropouts, the
// reason once Failed or Cancelled. An engine that speaks
// kCapabilityBounceDropouts may add a second line of "key=value" words:
//   "dropouts=<count> [dropout_at=<f1,f2,...> dropout_kind=<k1,k2,...>]
//    [lufs=<n> true_peak=<n> gain=<n> [short_by=<n>]]
//    [path=<absolute path>]"
// The four measures of the file as mixed down, in whole hundredths of a dB (no
// decimal point, so no locale can move it): integrated loudness, true peak,
// the gain Normalise applied (0 when off) and how far below its target the
// file was left so that its peak stayed under the ceiling; the last only when
// it was. `dropouts` is the exact total; the lists hold at most kBounceMaxDropouts
// entries, the first ones, in order, and have the same length. A position is
// a frame in the bounced file (range start excluded), so the interface can
// format it in the session's time format. `path` is last and the rest of the
// line: a path may hold spaces and '='. A bounce name never holds a line
// break (the engine refuses one), so the first '\n' splits the two lines.
// Text with no second line, as an engine without the capability sends, reads
// as zero dropouts and no absolute path.
//
// FinishedWithDropouts (BounceState 4) is Done with gaps: the file was kept
// and is never shown as OK. With stop_on_dropout=1 in the argument the engine
// abandons the file at the first dropout instead and says Failed, its report
// naming that dropout and no path.
#pragma once

#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

#include "sonora/api/bounce.h"

namespace sonora::api {

inline constexpr const char* kCapabilityBounceDropouts = "mix.bounce.dropouts";
// The worker keeps this many positions; the count is always exact.
inline constexpr uint32_t kBounceMaxDropouts = 256;

// Append-only: an interface names a kind it does not know "audio".
enum class BounceDropoutKind : uint8_t {
    Disk = 0,          // the disk reader was late (playback misses)
    AudioDevice = 1,   // the backend counted an xrun
    Plugin = 2,        // a plug-in block came late, was refused or removed
    Tap = 3,           // the master tap's ring was full
    LateCallback = 4,  // only where the backend reports one
};
inline constexpr uint8_t kLastBounceDropoutKind = 4;

struct BounceDropout {
    uint64_t frame = 0;
    BounceDropoutKind kind = BounceDropoutKind::Disk;
};

// Hundredths of a dB. An interface shows them only when `present`: a stems
// export and an engine before them send none.
struct BounceMeasure {
    bool present = false;
    int32_t lufs = 0;
    int32_t true_peak = 0;
    int32_t gain = 0;
    int32_t short_by = 0;   // 0: the target was reached, or none was asked
};

struct BounceReport {
    std::string line;            // the first line: relative path or reason
    uint32_t dropout_count = 0;  // exact, may exceed dropouts.size()
    std::vector<BounceDropout> dropouts;
    std::string absolute_path;   // empty when not sent
    BounceMeasure measure{};
};

inline std::string format_bounce_report(const BounceReport& r) {
    std::string s = r.line;
    if (r.dropout_count == 0 && r.dropouts.empty() && r.absolute_path.empty() && !r.measure.present) {
        return s;
    }
    s += "\ndropouts=" + std::to_string(r.dropout_count);
    const std::size_t n = r.dropouts.size() < kBounceMaxDropouts ? r.dropouts.size()
                                                                  : kBounceMaxDropouts;
    if (n != 0) {
        std::string at = " dropout_at=";
        std::string kind = " dropout_kind=";
        for (std::size_t i = 0; i < n; ++i) {
            if (i != 0) {
                at += ',';
                kind += ',';
            }
            at += std::to_string(r.dropouts[i].frame);
            kind += std::to_string(static_cast<uint32_t>(r.dropouts[i].kind));
        }
        s += at + kind;
    }
    if (r.measure.present) {
        s += " lufs=" + std::to_string(r.measure.lufs) + " true_peak=" +
             std::to_string(r.measure.true_peak) + " gain=" + std::to_string(r.measure.gain);
        if (r.measure.short_by > 0) s += " short_by=" + std::to_string(r.measure.short_by);
    }
    if (!r.absolute_path.empty()) s += " path=" + r.absolute_path;
    return s;
}

namespace detail {

inline bool bounce_report_number(const std::string& v, uint64_t limit, uint64_t& out) {
    char* endp = nullptr;
    // 18 digits: strtoull cannot overflow, and no frame comes near it.
    if (v.empty() || v.size() > 18 || v[0] < '0' || v[0] > '9') return false;
    const unsigned long long n = std::strtoull(v.c_str(), &endp, 10);
    if (*endp != '\0' || n > limit) return false;
    out = n;
    return true;
}

// Up to +-1000 dB: past any level a file can have.
inline bool bounce_report_centibels(const std::string& v, int32_t& out) {
    const bool negative = !v.empty() && v[0] == '-';
    uint64_t n = 0;
    if (!bounce_report_number(negative ? v.substr(1) : v, 100000, n)) return false;
    out = negative ? -static_cast<int32_t>(n) : static_cast<int32_t>(n);
    return true;
}

inline bool bounce_report_list(const std::string& v, uint64_t limit, std::vector<uint64_t>& out) {
    std::size_t pos = 0;
    while (pos <= v.size()) {
        std::size_t comma = v.find(',', pos);
        if (comma == std::string::npos) comma = v.size();
        uint64_t n = 0;
        if (!bounce_report_number(v.substr(pos, comma - pos), limit, n)) return false;
        if (out.size() == kBounceMaxDropouts) return false;
        out.push_back(n);
        pos = comma + 1;
    }
    return true;
}

}  // namespace detail

// False, `why` set, for a second line this version cannot read: an unknown
// word, a list longer than the cap or than the count, lists of two lengths, an
// undefined kind. Unknown words are refused, not skipped: protocol 109 fixed
// the set, and a peer of another version is refused at Hello.
inline bool parse_bounce_report(const std::string& text, BounceReport& out, std::string& why) {
    BounceReport r;
    const std::size_t nl = text.find('\n');
    r.line = text.substr(0, nl);
    if (nl == std::string::npos) {
        out = r;
        return true;
    }
    const std::string words = text.substr(nl + 1);
    std::vector<uint64_t> at, kinds;
    bool have_count = false;
    // One bit each of lufs, true_peak, gain and short_by.
    uint32_t measured = 0;
    std::size_t pos = 0;
    while (pos < words.size()) {
        if (words[pos] == ' ') {
            ++pos;
            continue;
        }
        const std::size_t eq = words.find('=', pos);
        if (eq == std::string::npos) {
            why = "bounce report: \"" + words.substr(pos) + "\" is not key=value";
            return false;
        }
        const std::string key = words.substr(pos, eq - pos);
        if (key == "path") {
            r.absolute_path = words.substr(eq + 1);
            if (r.absolute_path.empty() || r.absolute_path[0] != '/') {
                why = "bounce report: path is absolute";
                return false;
            }
            break;
        }
        std::size_t stop = words.find(' ', eq);
        if (stop == std::string::npos) stop = words.size();
        const std::string v = words.substr(eq + 1, stop - eq - 1);
        pos = stop;
        uint64_t n = 0;
        if (key == "dropouts") {
            if (!detail::bounce_report_number(v, UINT32_MAX, n)) {
                why = "bounce report: dropouts is a count, not \"" + v + "\"";
                return false;
            }
            r.dropout_count = static_cast<uint32_t>(n);
            have_count = true;
        } else if (key == "dropout_at") {
            if (!at.empty() || !detail::bounce_report_list(v, UINT64_MAX, at)) {
                why = "bounce report: dropout_at is up to 256 frames, not \"" + v + "\"";
                return false;
            }
        } else if (key == "dropout_kind") {
            if (!kinds.empty() || !detail::bounce_report_list(v, kLastBounceDropoutKind, kinds)) {
                why = "bounce report: dropout_kind is up to 256 kinds 0-4, not \"" + v + "\"";
                return false;
            }
        } else if (key == "lufs" || key == "true_peak" || key == "gain" || key == "short_by") {
            const uint32_t bit = key == "lufs" ? 1u : key == "true_peak" ? 2u : key == "gain" ? 4u : 8u;
            int32_t& into = bit == 1u   ? r.measure.lufs
                            : bit == 2u ? r.measure.true_peak
                            : bit == 4u ? r.measure.gain
                                        : r.measure.short_by;
            if ((measured & bit) != 0 || !detail::bounce_report_centibels(v, into) ||
                (bit == 8u && into <= 0)) {
                why = "bounce report: " + key + " is once, in hundredths of a dB, not \"" + v + "\"";
                return false;
            }
            measured |= bit;
        } else {
            why = "bounce report: unknown word \"" + key + "\"";
            return false;
        }
    }
    if (!have_count) {
        why = "bounce report: the second line starts with dropouts=";
        return false;
    }
    if (at.size() != kinds.size() || at.size() > r.dropout_count) {
        why = "bounce report: " + std::to_string(at.size()) + " positions, " +
              std::to_string(kinds.size()) + " kinds and " + std::to_string(r.dropout_count) +
              " dropouts do not agree";
        return false;
    }
    if (measured != 0 && (measured & 7u) != 7u) {
        why = "bounce report: lufs, true_peak and gain come together";
        return false;
    }
    r.measure.present = measured != 0;
    for (std::size_t i = 0; i < at.size(); ++i) {
        r.dropouts.push_back({at[i], static_cast<BounceDropoutKind>(kinds[i])});
    }
    out = r;
    return true;
}

// The end of a bounce as the engine (and the fake) says it, from what the
// worker collected: the state and the event text. `stop_on_dropout` with a
// dropout is Failed with only the first one, no path and no measure.
inline BounceState bounce_finish(const std::string& relative_path, const std::string& absolute_path,
                                 uint32_t dropout_count,
                                 const std::vector<BounceDropout>& dropouts,
                                 bool stop_on_dropout, std::string& text,
                                 const BounceMeasure& measure = {}) {
    BounceReport r;
    r.dropout_count = dropout_count;
    if (dropout_count == 0) {
        r.measure = measure;
        r.line = relative_path;
        r.absolute_path = absolute_path;
        text = format_bounce_report(r);
        return BounceState::Done;
    }
    if (stop_on_dropout) {
        r.line = "the audio dropped out; the bounce was stopped and nothing was kept";
        if (!dropouts.empty()) r.dropouts.push_back(dropouts.front());
        text = format_bounce_report(r);
        return BounceState::Failed;
    }
    r.measure = measure;
    r.line = relative_path;
    r.absolute_path = absolute_path;
    r.dropouts.assign(dropouts.begin(),
                      dropouts.begin() + (dropouts.size() < kBounceMaxDropouts
                                              ? dropouts.size() : kBounceMaxDropouts));
    text = format_bounce_report(r);
    return BounceState::FinishedWithDropouts;
}

}  // namespace sonora::api
