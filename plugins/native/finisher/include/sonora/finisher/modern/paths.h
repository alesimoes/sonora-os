// SPDX-License-Identifier: GPL-3.0-or-later
//
// What a Modern parallel path is, as data (ADR-0356 section 11; plan
// finisher.role_rack A.1-A.3): a short chain of existing native kernels,
// each named by its plug-in id and set by its parameter ids, with a level
// and the macro that scales it. The hand mix built these as send buses
// (Voz Smash, Baixo Sub...); the Modern Finisher runs them inside the
// strip's insert, so the buses disappear (plan C3).
//
// Control-thread data: specs allocate. The runner (path_runner.h) turns a
// set of them into prepared processors at prepare() and never touches the
// specs on the audio thread.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace sonora::finisher::modern {

// Fixed maxima (ADR-0356 section 11): what prepare() sizes for.
inline constexpr std::size_t kMaxPaths = 6;
inline constexpr std::size_t kMaxStages = 6;

// The four macros of plan A.8. A path answers to at most one of them.
enum class Macro : std::uint8_t { None, Body, Bite, Smash, Space };
inline constexpr std::size_t kMacroCount = 4;

// Plan 0b: the order the work was done in, and the fresh-instance default.
enum class Priority : std::uint8_t { Essential, Medium, Cosmetic };

struct StageSpec {
    std::string kind;  // a native plug-in id: "org.sonora.compressor"
    // Plain values by parameter id. An id the kernel does not have fails
    // prepare(): a silently dropped setting is a path that sounds wrong.
    std::vector<std::pair<std::string, float>> params;
};

struct PathSpec {
    std::string id;  // "voice_smash": ours, never a bus name from a session
    std::vector<StageSpec> stages;
    // The bus fader of the hand mix plus its send: the path's level into
    // the sum, before the macro.
    double level_db = 0.0;
    Macro macro = Macro::None;
    Priority priority = Priority::Essential;
};

struct PathSet {
    std::vector<PathSpec> paths;
};

}  // namespace sonora::finisher::modern
