// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the loudness monitor (Sonora Loudness, ADR-0354) takes from the engine,
// in the interface's own terms. The adapter (control_adapter_monitor.cpp)
// is the only place that spells the contract's names; everything in
// ui/qt/src/loudness works on these, so a contract rename costs one file.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace sonora::ui {

// The strip the engine's one monitor tap listens to (SetLoudnessMonitorSource).
enum class MonitorKind : uint32_t { Off = 0, Master = 1, Bus = 2, Track = 3 };

struct ScopePair {
    float left = 0.0f;
    float right = 0.0f;
};

// The most pairs one frame draws (ADR-0354 section 2).
constexpr std::size_t kScopeMaxPairs = 2048;

// One read of the scope ring: its header and the latest pairs, oldest first.
// `write_count` counts every pair ever written, so the difference between two
// reads says how many are new and how many were overwritten unseen.
struct ScopeCopy {
    uint64_t write_count = 0;
    uint64_t generation = 0;   // changes when the engine switches source
    uint32_t decimation = 1;
    uint32_t sample_rate = 0;
    MonitorKind kind = MonitorKind::Off;
    uint64_t source_id = 0;
    std::vector<ScopePair> pairs;
};

}  // namespace sonora::ui
