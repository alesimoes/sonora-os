// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Stereo Lock's editor hints and telemetry (ADR-0383, ADR-0388).
#include "descriptor.h"

namespace sonora::native::stereo_lock {

namespace {

// Levels in slots 0 and 1; the per-band readings are curves, one unit each,
// their series one after the other (stereo_lock.h curve_point), since the
// contract has eight meter slots and four curves for 60 readings.
const MeterDecl kMeters[] = {kInputMeter, kOutputMeter};
const CurveDecl kCurves[kCurveCount] = {
    {"balance", "Balance (R - L): in, out, shift applied", "band", "dB", 3 * kBands, false, 0.0f, 17.0f, -6.0f, 6.0f},
    {"correlation", "Correlation: in, out", "band", "", 2 * kBands, false, 0.0f, 11.0f, -1.0f, 1.0f},
    {"width", "Width (side / mid): in, out, narrowing applied", "band", "dB", 3 * kBands, false, 0.0f, 17.0f, -60.0f, 60.0f},
    {"reduction", "Compression: mid, side", "band", "dB", 2 * kBands, false, 0.0f, 11.0f, 0.0f, 24.0f},
};

#define SONORA_SL_HINTS(P, S)                      \
    {P "_balance", S, Widget::Switch, nullptr},    \
    {P "_max", S, Widget::Knob, nullptr},          \
    {P "_target", S, Widget::Knob, nullptr},       \
    {P "_amount", S, Widget::Knob, nullptr},       \
    {P "_bal_depth", S, Widget::Knob, nullptr},    \
    {P "_depth", S, Widget::Knob, nullptr},        \
    {P "_range", S, Widget::Knob, nullptr},        \
    {P "_attack", S, Widget::Knob, nullptr},       \
    {P "_release", S, Widget::Knob, nullptr},      \
    {P "_solo", S, Widget::Switch, nullptr},       \
    {P "_comp", S, Widget::Choice, nullptr},       \
    {P "_comp_thr", S, Widget::Knob, nullptr},     \
    {P "_comp_ratio", S, Widget::Knob, nullptr},   \
    {P "_comp_att", S, Widget::Knob, nullptr},     \
    {P "_comp_rel", S, Widget::Knob, nullptr},     \
    {P "_comp_gain", S, Widget::Knob, nullptr},
const ParamHint kHints[] = {
    {"strength", "Correction", Widget::Knob, nullptr},
    {"mix", "Output", Widget::Knob, nullptr},
    {"output", "Output", Widget::Knob, nullptr},
    {"monitor", "Output", Widget::Choice, nullptr},
    {"threshold", "Correction", Widget::Knob, nullptr},
    {"window", "Correction", Widget::Knob, nullptr},
    {"law", "Correction", Widget::Choice, nullptr},
    {"attack", "Correction", Widget::Knob, nullptr},
    {"release", "Correction", Widget::Knob, nullptr},
    {"x1", "Crossovers", Widget::Knob, nullptr},
    {"x2", "Crossovers", Widget::Knob, nullptr},
    {"x3", "Crossovers", Widget::Knob, nullptr},
    {"x4", "Crossovers", Widget::Knob, nullptr},
    {"x5", "Crossovers", Widget::Knob, nullptr},
    SONORA_SL_HINTS("b1", "Band 1")
    SONORA_SL_HINTS("b2", "Band 2")
    SONORA_SL_HINTS("b3", "Band 3")
    SONORA_SL_HINTS("b4", "Band 4")
    SONORA_SL_HINTS("b5", "Band 5")
    SONORA_SL_HINTS("b6", "Band 6")
};
#undef SONORA_SL_HINTS

const UiHints kUi = {kHints, sizeof kHints / sizeof kHints[0], kMeters, sizeof kMeters / sizeof kMeters[0],
                     kCurves, kCurveCount};

}  // namespace

const UiHints& ui_hints() noexcept { return kUi; }

}  // namespace sonora::native::stereo_lock
