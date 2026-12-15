// SPDX-License-Identifier: GPL-3.0-or-later
#include "gr_limits_report.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "sonora/api/guitar_rebuild.h"

namespace sonora::analyze::guitar_rebuild {
namespace {

constexpr double kJoinOctaves = 1.0 / 48.0;
constexpr std::size_t kMaxRunNotes = 4;

double past_limit(const spectral_match::CappedLine& c) {
    return c.requested_db > spectral_match::kMaxGainDb ? c.requested_db - spectral_match::kMaxGainDb
                                                        : spectral_match::kMinGainDb - c.requested_db;
}

void push(std::vector<std::string>& notes, const std::string& text) {
    if (notes.size() >= api::kMaxRebuildNotes) return;
    notes.push_back(text.size() > api::kMaxRebuildText ? text.substr(0, api::kMaxRebuildText) : text);
}

}  // namespace

HzRuns merge_runs(const HzRuns& a, const HzRuns& b) {
    HzRuns all = a;
    all.insert(all.end(), b.begin(), b.end());
    std::sort(all.begin(), all.end());
    HzRuns out;
    for (const auto& r : all) {
        if (!out.empty() && r.first <= out.back().second) out.back().second = std::max(out.back().second, r.second);
        else out.push_back(r);
    }
    return out;
}

std::vector<CappedRun> capped_runs(const std::vector<spectral_match::CappedLine>& lines) {
    std::vector<spectral_match::CappedLine> sorted = lines;
    std::sort(sorted.begin(), sorted.end(), [](const auto& x, const auto& y) { return x.hz < y.hz; });
    std::vector<CappedRun> runs;
    double worst_past = 0.0;
    for (const auto& c : sorted) {
        const bool same_side = !runs.empty() && ((c.requested_db > 0.0) == (runs.back().requested_db > 0.0));
        if (runs.empty() || !same_side || std::log2(c.hz / runs.back().high_hz) > kJoinOctaves) {
            runs.push_back({c.hz, c.hz, 0, c.hz, c.requested_db, c.achieved_db});
            worst_past = past_limit(c);
        }
        CappedRun& r = runs.back();
        r.high_hz = c.hz;
        ++r.lines;
        if (past_limit(c) >= worst_past) {
            worst_past = past_limit(c);
            r.worst_hz = c.hz, r.requested_db = c.requested_db, r.achieved_db = c.achieved_db;
        }
    }
    auto past = [](const CappedRun& r) {
        return r.requested_db > 0.0 ? r.requested_db - spectral_match::kMaxGainDb : spectral_match::kMinGainDb - r.requested_db;
    };
    std::stable_sort(runs.begin(), runs.end(), [&](const CappedRun& x, const CappedRun& y) { return past(x) > past(y); });
    return runs;
}

void add_limit_notes(const std::vector<spectral_match::CappedLine>& capped, const HzRuns& floor, std::vector<std::string>& notes) {
    const std::vector<CappedRun> runs = capped_runs(capped);
    char buf[api::kMaxRebuildText + 1];
    for (std::size_t i = 0; i < runs.size() && i < kMaxRunNotes; ++i) {
        const CappedRun& r = runs[i];
        std::snprintf(buf, sizeof buf, "%.0f-%.0f Hz: %zu lines ask up to %+.1f dB (at %.0f Hz) and are held at %+.1f dB, the filter's limit",
                      r.low_hz, r.high_hz, r.lines, r.requested_db, r.worst_hz, r.achieved_db);
        push(notes, buf);
    }
    if (runs.size() > kMaxRunNotes) {
        std::size_t more = 0;
        for (std::size_t i = kMaxRunNotes; i < runs.size(); ++i) more += runs[i].lines;
        std::snprintf(buf, sizeof buf, "%zu more runs (%zu lines) ask past -24..+12 dB; every line with its asked gain is in the sidecar",
                      runs.size() - kMaxRunNotes, more);
        push(notes, buf);
    }
    if (floor.empty()) return;
    std::string text = "left flat, no signal to match there:";
    for (std::size_t i = 0; i < floor.size(); ++i) {
        std::snprintf(buf, sizeof buf, "%s %.0f-%.0f Hz", i ? "," : "", floor[i].first, floor[i].second);
        if (text.size() + std::string(buf).size() + 12 > api::kMaxRebuildText) {
            std::snprintf(buf, sizeof buf, " and %zu more", floor.size() - i);
            text += buf;
            break;
        }
        text += buf;
    }
    push(notes, text);
}

}  // namespace sonora::analyze::guitar_rebuild
