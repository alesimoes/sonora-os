// SPDX-License-Identifier: GPL-3.0-or-later
//
// What measure_control_latency's files share: the clock, the statistics, and
// blocks paced on a thread of their own.
#pragma once

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "heard_rig.h"
#include "sonora/api/state_block.h"


namespace model = sonora::model;
using heard::Player;
using mix_move::Rig;
using Clock = std::chrono::steady_clock;

inline double ms_since(Clock::time_point t0) {
    return std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
}

struct Stats {
    std::vector<double> v;
    void add(double x) { v.push_back(x); }
    double at(double q) {
        if (v.empty()) return 0.0;
        std::sort(v.begin(), v.end());
        return v[std::min(v.size() - 1, static_cast<std::size_t>(q * static_cast<double>(v.size())))];
    }
};

inline mix_move::fs::path temp(const std::string& name) {
    const auto d = mix_move::fs::temp_directory_path() / name;
    mix_move::fs::remove_all(d);
    return d;
}

inline bool fail(const char* what) {
    std::fprintf(stderr, "FAIL: %s\n", what);
    return false;
}

// --- mix -------------------------------------------------------------------

// Blocks run until one is all silence (`silent`) or holds a sample that is
// not: the frames from the first of them to where the sound ended or began.
inline int frames_until(Player& play, bool silent) {
    int frames = 0;
    for (int n = 0; n < 64; ++n) {
        if (!play.block()) return -1;
        const std::vector<float>& b = play.left;
        std::size_t first = b.size(), last = b.size();
        for (std::size_t i = 0; i < b.size(); ++i) {
            if (b[i] == 0.0f) continue;
            if (first == b.size()) first = i;
            last = i;
        }
        if (!silent && first != b.size()) return frames + static_cast<int>(first);
        if (silent && first == b.size()) return frames;
        if (silent) frames = static_cast<int>((n + 1) * b.size()) - static_cast<int>(b.size() - 1 - last);
        else frames += static_cast<int>(b.size());
    }
    return -1;
}

// Blocks at the quantum's pace on a thread of its own, so the control
// thread's publish gate sees a session that plays while the caller times
// requests. Nothing here reads the output.
struct Pacer {
    Rig& rig;
    std::atomic<bool> stop{false};
    std::thread thread;
    explicit Pacer(Rig& r) : rig(r) {
        thread = std::thread([this] {
            Player play(rig, true);
            while (!stop.load()) play.block();
        });
    }
    ~Pacer() {
        stop.store(true);
        thread.join();
    }
};

// measure_control_hosted.cpp: a bypass, a value and chain edits on a real host.
bool measure_hosted(const std::string& host, const std::vector<std::string>& bundles,
                    const std::string& plugin);
