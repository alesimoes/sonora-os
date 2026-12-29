// SPDX-License-Identifier: GPL-3.0-or-later
#include "loading_progress.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <vector>

namespace sonora::ui {

namespace {

using Cells = std::array<InsertSlotSnapshot, kInsertSlotCount>;

void count_chain(const std::vector<model::Insert>& inserts, const Cells& cells, PluginLoad& out) {
    constexpr uint32_t kAnswered = kSlotRunning | kSlotFaulted | kSlotMissing;
    for (const model::Insert& in : inserts) {
        if (!in.active || in.slot >= kInsertSlotCount) continue;
        ++out.total;
        if ((cells[in.slot].flags & kAnswered) != 0) {
            ++out.done;
        } else if (out.waiting.empty()) {
            out.waiting = in.plugin.name;
        }
    }
}

// Where the bar stands when a stage begins, out of 1. The plug-ins take the
// rest of it, by how many have answered.
double position(LoadingProgress::Reason reason, LoadingProgress::Stage stage) {
    const bool startup = reason == LoadingProgress::Reason::Startup;
    switch (stage) {
        case LoadingProgress::Stage::Session: return startup ? 0.25 : 0.05;
        case LoadingProgress::Stage::Scan: return startup ? 0.35 : 0.10;
        case LoadingProgress::Stage::Rate: return startup ? 0.40 : 0.10;
        case LoadingProgress::Stage::Read: return startup ? 0.45 : 0.15;
        case LoadingProgress::Stage::Plugins: return startup ? 0.50 : 0.20;
    }
    return 0.0;
}

}  // namespace

PluginLoad count_plugin_load(const model::EditState& edit, const EngineFrame& frame) {
    PluginLoad out;
    // A strip the state block has no row for is never waited for.
    const std::size_t tracks = std::min(edit.tracks.size(), frame.tracks.size());
    for (std::size_t i = 0; i < tracks; ++i) {
        count_chain(edit.tracks[i]->inserts, frame.tracks[i].inserts, out);
    }
    const std::size_t buses = std::min(edit.buses.size(), frame.buses.size());
    for (std::size_t b = 0; b < buses; ++b) {
        count_chain(edit.buses[b].inserts, frame.buses[b].inserts, out);
    }
    count_chain(edit.master_inserts, frame.master.inserts, out);
    return out;
}

void LoadingProgress::begin(Reason reason) {
    if (active_) return;
    active_ = true;
    reason_ = reason;
    frames_ = settled_ = dead_ = 0;
    stage_ = Stage::Session;
    fraction_ = position(reason, stage_);
    text_ = "Waiting for the engine's session";
}

bool LoadingProgress::shown() const {
    return active_ && (reason_ == Reason::Startup || frames_ >= kOpenShownAfterFrames);
}

void LoadingProgress::step(const LoadFacts& facts, bool alive) {
    if (!active_) return;
    if (!alive) {
        // The shell's banner says what happened; get out of its way.
        if (++dead_ >= kDeadFrames) active_ = false;
        return;
    }
    dead_ = 0;
    ++frames_;
    const bool done = facts.synced && !facts.deciding && !facts.scanning && !facts.rate_pending &&
                      !facts.opening && facts.plugins.done >= facts.plugins.total;
    settled_ = done ? settled_ + 1 : 0;
    if (settled_ >= kSettledFrames) {
        active_ = false;
        return;
    }
    if (!done) describe(facts);
}

void LoadingProgress::describe(const LoadFacts& facts) {
    const PluginLoad& p = facts.plugins;
    if (!facts.synced) {
        stage_ = Stage::Session;
        text_ = "Waiting for the engine's session";
    } else if (facts.rate_pending) {
        stage_ = Stage::Rate;
        text_ = "Changing the sample rate";
    } else if (facts.opening) {
        stage_ = Stage::Read;
        text_ = "Reading the session";
    } else if (facts.scanning) {
        stage_ = Stage::Scan;
        text_ = "Scanning plug-ins";
    } else if (facts.deciding) {
        stage_ = Stage::Read;
        text_ = "Opening the session";
    } else {
        stage_ = Stage::Plugins;
        const int current = std::min(p.done + 1, p.total);
        text_ = "Loading plug-ins " + std::to_string(current) + " of " + std::to_string(p.total);
        if (!p.waiting.empty()) text_ += ": " + p.waiting;
    }
    double at = position(reason_, stage_);
    if (stage_ == Stage::Plugins && p.total > 0) {
        at += (1.0 - at) * static_cast<double>(p.done) / static_cast<double>(p.total);
    }
    // A bar that goes back reads as something having failed.
    fraction_ = std::max(fraction_, at);
}

}  // namespace sonora::ui
