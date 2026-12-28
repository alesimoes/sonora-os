// SPDX-License-Identifier: GPL-3.0-or-later
//
// The words and the memory of the trim panel (ADR-0345, docs/design/
// faceplate-tonaltrim.md): the dB text of a bar, the readout lines, and the
// saturation warning, which is decided from the history of what the trim
// applied and not from one frame, so a band that touches its ceiling for a
// moment does not light it. No Qt, so a test feeds it a fake telemetry and
// checks every rule without a window.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace sonora::ui {

// How near the Range a band counts as held at it (dB): the same margin the
// processor uses for its own saturation meter.
constexpr double kTrimPinMargin = 0.05;
// Frames kept: about one second at the 30 Hz telemetry rate.
constexpr std::size_t kTrimHistoryFrames = 30;
// A band is sustained when it was held in at least this share of a full window.
constexpr double kTrimSustainShare = 0.8;
// The warning needs this many sustained bands; fewer is the trim working.
constexpr std::size_t kTrimWarnBands = 3;

class TrimSatHistory {
public:
    // One frame of what the trim applied, in dB per bar (at most 32), and the
    // Range in force. A range of 0 or less pins nothing.
    void push(const std::vector<float>& applied, double range_db);
    void reset();

    std::size_t frames() const { return count_; }
    // Bars held at the Range in most of the window; 0 until the window is full,
    // so the first frames after a session opens never warn.
    std::size_t sustained() const;
    bool warning() const { return sustained() >= kTrimWarnBands; }
    // Bar `i` is sustained (for the bar's own mark).
    bool bar_sustained(std::size_t i) const;

private:
    std::uint32_t frames_[kTrimHistoryFrames] = {};
    std::size_t next_ = 0;
    std::size_t count_ = 0;
};

// Bars whose applied correction sits at the Range (the old `sat` meter, now
// derived by the host: ADR-0356 decision 4). At most `bars` of the first
// 32 values; a Range of 0 or less pins nothing.
std::size_t trim_bars_at_range(const std::vector<float>& applied, double range_db, std::size_t bars);
// "at range 5/24".
std::string trim_at_range_text(std::size_t count, std::size_t bars);
// "+1.2 dB", "-0.4 dB", "0.0 dB": ASCII, one decimal, never "-0.0".
std::string trim_db_text(double db);
// "held at the Range: 5 of 24 bands" ; with `can_raise` the way out is named.
std::string trim_warning_text(std::size_t sustained, std::size_t bars, bool can_raise, bool match = false);
// "trim 0.8 dB" for the readout.
std::string trim_rms_text(double db);
// "A/B -1.2 dB" while the level match is working, else empty.
std::string trim_ab_text(double db);
// What to say of a reference that does not cover the band the plug-in matches
// (its ref_low and ref_high): empty when it does (both 0); both the same, it
// shares too little of the band to match anything.
std::string trim_cover_text(double low_hz, double high_hz);

}  // namespace sonora::ui
