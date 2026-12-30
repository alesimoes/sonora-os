// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/dropout_log.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <utility>

namespace sonora {

namespace {

uint64_t steady_ns() {
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                     std::chrono::steady_clock::now().time_since_epoch())
                                     .count());
}

std::string fixed1(double v) {
    char text[32];
    std::snprintf(text, sizeof text, "%.1f", v);
    return text;
}

struct Counter {
    uint64_t DropoutCounts::*field;
    const char* name;
};

constexpr Counter kCounters[] = {
    {&DropoutCounts::xruns, "xrun"},
    {&DropoutCounts::clock_steps, "clock step"},
    {&DropoutCounts::capture_overruns, "disk capture overrun"},
    {&DropoutCounts::boundary_overruns, "take boundary overrun"},
    {&DropoutCounts::playback_misses, "disk playback miss"},
};

}  // namespace

DropoutLogger::DropoutLogger(BlockStampTap& tap, DropoutLogSources sources)
    : tap_(tap), sources_(std::move(sources)) {}

DropoutLogger::~DropoutLogger() { stop(); }

void DropoutLogger::start() {
    if (thread_.joinable()) return;
    opened_ns_ = steady_ns();
    thread_ = std::thread([this]() {
        std::unique_lock<std::mutex> lock(mutex_);
        while (!quit_) {
            poll(steady_ns());
            wake_.wait_for(lock, std::chrono::milliseconds(kPollMs), [this]() { return quit_; });
        }
    });
}

void DropoutLogger::stop() {
    if (!thread_.joinable()) return;
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        quit_ = true;
    }
    wake_.notify_all();
    thread_.join();
    poll(steady_ns(), true);
}

void DropoutLogger::drain(uint64_t now_ns) {
    BlockStamp s;
    uint64_t worst = 0;
    while (tap_.pop(s)) {
        if (s.callback_ns != 0 && last_stamp_ns_ != 0 && s.callback_ns > last_stamp_ns_) {
            worst = std::max(worst, s.callback_ns - last_stamp_ns_);
        }
        last_stamp_ns_ = s.callback_ns;
        block_ = s.nframes;
    }
    const uint64_t slot = now_ns / kSlotNs;
    Gap& g = gaps_[slot % kSlots];
    if (g.slot != slot) g = Gap{slot, 0};
    g.ns = std::max(g.ns, worst);
}

uint64_t DropoutLogger::worst_gap_ns(uint64_t now_ns) const {
    const uint64_t slot = now_ns / kSlotNs;
    uint64_t worst = 0;
    for (const Gap& g : gaps_) {
        if (g.slot <= slot && slot - g.slot < kSlots) worst = std::max(worst, g.ns);
    }
    return worst;
}

void DropoutLogger::follow_session(uint64_t now_ns) {
    if (sources_.activity == nullptr) return;
    const uint32_t opened = sources_.activity->opened();
    if (opened == opened_seen_) return;
    // The first is the session the engine started on, timed from start().
    if (opened_seen_ != 0) opened_ns_ = now_ns;
    opened_seen_ = opened;
}

void DropoutLogger::collect(uint64_t now_ns) {
    const DropoutCounts now = sources_.counts();
    for (const Counter& c : kCounters) {
        const uint64_t value = now.*c.field;
        // A counter that went back (the device closed, another opened) starts
        // over from there; what had risen before is still held.
        if (value > sampled_.*c.field) {
            held_.*c.field += value - sampled_.*c.field;
            totals_.*c.field = value;
            if (!holding_) {
                holding_ = true;
                held_since_ns_ = now_ns;
                held_at_ = sources_.wall_time ? " at " + sources_.wall_time() : std::string();
                held_context_ = context(now_ns);
            }
        }
        sampled_.*c.field = value;
    }
}

std::string DropoutLogger::context(uint64_t now_ns) const {
    std::string out = " " + fixed1((now_ns - opened_ns_) / 1e9) + " s after the session was opened;";
    if (const SessionActivity* a = sources_.activity; a != nullptr && a->tick_ns() != 0) {
        const uint64_t tick = a->tick_ns();
        out += " " + std::to_string(a->plugins_loading()) + " plug-ins loading;";
        out += " control thread last ran " +
               fixed1(now_ns > tick ? (now_ns - tick) / 1e6 : 0.0) + " ms ago;";
    }
    if (sources_.system_load) out += " system load " + sources_.system_load() + ";";
    return out;
}

std::string DropoutLogger::line(uint64_t now_ns) const {
    std::string out = "sonora: dropout" + held_at_ + ":";
    for (const Counter& c : kCounters) {
        if (held_.*c.field == 0) continue;
        out += " +" + std::to_string(held_.*c.field) + " " + c.name + " (" +
               std::to_string(totals_.*c.field) + " total);";
    }
    if (block_ != 0 && sources_.sample_rate != 0) {
        out += " block " + std::to_string(block_) + " frames at " +
               std::to_string(sources_.sample_rate) + " Hz (" +
               fixed1(block_ * 1e3 / sources_.sample_rate) + " ms);";
        out += " worst callback gap " + fixed1(worst_gap_ns(now_ns) / 1e6) +
               " ms in the last second;";
    } else {
        out += " no audio block yet;";
    }
    out += held_context_;
    if (const uint64_t lost = tap_.untraced(); lost != 0) {
        out += " " + std::to_string(lost) + " blocks untraced;";
    }
    out.pop_back();
    return out;
}

void DropoutLogger::poll(uint64_t now_ns, bool flush) {
    drain(now_ns);
    follow_session(now_ns);
    if (!sources_.counts) return;
    collect(now_ns);
    if (!holding_) return;
    if (!flush && (now_ns - held_since_ns_ < kHoldNs ||
                   (said_ns_ != 0 && now_ns - said_ns_ < kLineEveryNs))) {
        return;
    }
    if (sources_.write) sources_.write(line(now_ns));
    held_ = DropoutCounts{};
    holding_ = false;
    said_ns_ = now_ns;
}

}  // namespace sonora
