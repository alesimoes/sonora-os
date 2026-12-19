// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Stereo Lock's parameter table and editor hints (ADR-0383, plan
// section 5). Ids are append-only; the band defaults leave the low band to
// AS Bass Mono and aim the rest at a bus's usual faults (a louder side in
// the top octaves, a thin low-mid).
#include "descriptor.h"

namespace sonora::native::stereo_lock {

namespace {

const char* const kOffOn[] = {"off", "on"};

#define SONORA_SL_XOVER(ID, NAME, DEF) \
    {ID, NAME, Unit::Hertz, Taper::Log, 40.0f, 18000.0f, DEF, 50.0f, true, false, false, "%.0f Hz", nullptr, 0},
#define SONORA_SL_BAND(P, N, BAL, MAX, TARGET, AMOUNT)                                                              \
    {P "_balance", N " balance", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, BAL, 0.0f, true, false, false, "%.0f",  \
     kOffOn, 2},                                                                                                    \
    {P "_max", N " max correction", Unit::Decibel, Taper::Linear, 0.0f, 6.0f, MAX, 20.0f, true, false, false,       \
     "%.1f dB", nullptr, 0},                                                                                        \
    {P "_target", N " correlation target", Unit::None, Taper::Linear, 0.0f, 0.95f, TARGET, 20.0f, true, false,     \
     false, "%.2f", nullptr, 0},                                                                                    \
    {P "_amount", N " amount", Unit::Percent, Taper::Linear, 0.0f, 100.0f, AMOUNT, 20.0f, true, false, false,       \
     "%.0f %%", nullptr, 0},

const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    {"mix", "Mix", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 100.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"output", "Output", Unit::Decibel, Taper::Linear, -12.0f, 12.0f, 0.0f, 20.0f, true, false, false, "%+.1f dB", nullptr, 0},
    {"threshold", "Threshold", Unit::Decibel, Taper::Linear, 0.0f, 3.0f, 0.5f, 20.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"window", "Window", Unit::Milliseconds, Taper::Log, 50.0f, 500.0f, 200.0f, 20.0f, true, false, false, "%.0f ms", nullptr, 0},
    {"attack", "Attack", Unit::Milliseconds, Taper::Log, 5.0f, 500.0f, 80.0f, 20.0f, true, false, false, "%.0f ms", nullptr, 0},
    {"release", "Release", Unit::Milliseconds, Taper::Log, 50.0f, 5000.0f, 800.0f, 20.0f, true, false, false, "%.0f ms", nullptr, 0},
    SONORA_SL_XOVER("x1", "Crossover 1", 150.0f)
    SONORA_SL_XOVER("x2", "Crossover 2", 400.0f)
    SONORA_SL_XOVER("x3", "Crossover 3", 2000.0f)
    SONORA_SL_XOVER("x4", "Crossover 4", 8000.0f)
    SONORA_SL_XOVER("x5", "Crossover 5", 12000.0f)
    SONORA_SL_BAND("b1", "Band 1", 0.0f, 3.0f, 0.80f, 0.0f)
    SONORA_SL_BAND("b2", "Band 2", 1.0f, 3.0f, 0.65f, 60.0f)
    SONORA_SL_BAND("b3", "Band 3", 1.0f, 3.0f, 0.50f, 0.0f)
    SONORA_SL_BAND("b4", "Band 4", 1.0f, 3.0f, 0.50f, 30.0f)
    SONORA_SL_BAND("b5", "Band 5", 1.0f, 4.0f, 0.50f, 60.0f)
    SONORA_SL_BAND("b6", "Band 6", 1.0f, 6.0f, 0.50f, 60.0f)
};
#undef SONORA_SL_XOVER
#undef SONORA_SL_BAND

// Levels in slots 0 and 1; the per-band readings are curves of six points
// (one per band), since the contract's eight meter slots cannot hold 24.
const MeterDecl kMeters[] = {kInputMeter, kOutputMeter};
const CurveDecl kCurves[kCurveCount] = {
    {"balance_in", "Balance in (R - L)", "band", "dB", kBands, false, 0.0f, 5.0f, -6.0f, 6.0f},
    {"balance_out", "Balance out (R - L)", "band", "dB", kBands, false, 0.0f, 5.0f, -6.0f, 6.0f},
    {"corr_in", "Correlation in", "band", "", kBands, false, 0.0f, 5.0f, -1.0f, 1.0f},
    {"corr_out", "Correlation out", "band", "", kBands, false, 0.0f, 5.0f, -1.0f, 1.0f},
};

#define SONORA_SL_HINTS(P, S)               \
    {P "_balance", S, Widget::Switch, nullptr}, \
    {P "_max", S, Widget::Knob, nullptr},       \
    {P "_target", S, Widget::Knob, nullptr},    \
    {P "_amount", S, Widget::Knob, nullptr},
const ParamHint kHints[] = {
    {"mix", "Output", Widget::Knob, nullptr},
    {"output", "Output", Widget::Knob, nullptr},
    {"threshold", "Speed", Widget::Knob, nullptr},
    {"window", "Speed", Widget::Knob, nullptr},
    {"attack", "Speed", Widget::Knob, nullptr},
    {"release", "Speed", Widget::Knob, nullptr},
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

// Category "Stereo", as AS Bass Mono: the bundle's LV2 SpatialPlugin class
// puts it in the chooser's Modulation group (ADR-0249).
const Descriptor kDesc = {"org.sonora.stereo_lock", "AS Stereo Lock", "Stereo", 1, kParams, kParamCount, 1, 2, false};

}  // namespace

const Descriptor& descriptor() noexcept { return kDesc; }
const UiHints& ui_hints() noexcept { return kUi; }

}  // namespace sonora::native::stereo_lock
