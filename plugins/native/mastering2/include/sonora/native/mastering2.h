// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Mastering (org.sonora.mastering2, ADR-0389): the whole mastering flow
// as one console of fourteen stages, in the order an engineer works:
//
//   1 input check   2 analysis    3 corrective EQ  4 de-ess     5 low end
//   6 tonal EQ      7 glue        8 multiband      9 colour    10 transient
//   11 image       12 clip       13 limiter       14 output
//
// Each stage is one of our processors behind mastering2::Stage
// (sonora/mastering2/stage.h): its own bypass, its own meters, its own
// parameters in this console's table, and a delay that does not move when it
// is bypassed. The console's latency is one figure per `quality`, whatever is
// on, and `quality` is the only parameter that needs a re-activation.
//
// The older org.sonora.mastering is another processor and keeps loading.
#pragma once

#include <memory>

#include "sonora/native/processor.h"

namespace sonora::native {

std::unique_ptr<Processor> make_mastering2();
const Descriptor& mastering2_descriptor();

namespace mastering2 {

constexpr std::uint32_t kStages = 14;

// Stages by place in the chain, from 0. The operator sees them from 1.
enum StageId : std::uint32_t {
    kStageInput = 0,
    kStageAnalysis,
    kStageEq,
    kStageDeess,
    kStageLowEnd,
    kStageTonal,
    kStageGlue,
    kStageMultiband,
    kStageColour,
    kStageTransient,
    kStageImage,
    kStageClip,
    kStageLimiter,
    kStageOutput,
};

// Indices of the parameters that are the console's own. The table is
// append-only (param.h): the stages' parameters follow from kRouteBase, in the
// order of src/routes.cpp, and new ones go at its end.
enum : std::uint32_t {
    kBypass = 0,
    kQuality,      // reconfigures: 0 live, 1 high
    kMacroBass,    // the four macros, -100..100 %, around what the stages hold
    kMacroBright,
    kMacroWidth,
    kMacroLoud,
    kDestination,  // Destination below
    kTargetLufs,   // used with kDestCustom
    kCeilingDbtp,  // used with kDestCustom
    kDither,       // handed to the bounce; the console itself never dithers
    kAb,           // 1: the console's input, delayed and level matched
    kDelta,        // 1: only what the console changed
    kCheck,        // Check below
    kStageSwitches,  // s01_on, s01_manual, s02_on, ... two per stage
    kGlueAuto = kStageSwitches + 2 * kStages,
    kRouteBase,
};
constexpr std::uint32_t stage_on(std::uint32_t stage) { return kStageSwitches + 2 * stage; }
constexpr std::uint32_t stage_manual(std::uint32_t stage) { return kStageSwitches + 2 * stage + 1; }

enum Destination : std::uint32_t { kDestStreaming = 0, kDestLoud, kDestCd, kDestCustom };
struct Preset {
    float target_lufs;
    float ceiling_dbtp;
};
// By Destination, but for kDestCustom, which reads the two parameters.
constexpr Preset kPresets[] = {{-14.0f, -1.0f}, {-9.0f, -1.0f}, {-9.0f, -0.3f}};

enum Check : std::uint32_t { kCheckOff = 0, kCheckMono, kCheckPhone };

// Telemetry meters (ui_hints.h), by slot.
enum : std::uint32_t {
    kMeterGr = 0,       // the limiter's deepest reduction, dB
    kMeterIn,
    kMeterOut,
    kMeterIntegrated,   // LUFS since the last reset
    kMeterShortTerm,    // LUFS, 3 s
    kMeterTruePeak,     // dBTP since the last reset
    kMeterToTarget,     // LU still to go: target - integrated
    kMeterInputState,   // InputState below
    kMeterCount,
};
enum InputState : std::uint32_t { kInputOk = 0, kInputLimited, kInputClipped };

// Telemetry curves: one point per stage; the last, one per leveller band.
enum : std::uint32_t { kCurveChange = 0, kCurveReduction, kCurveLevel, kCurveLowEnd, kCurveCount };

}  // namespace mastering2

}  // namespace sonora::native
