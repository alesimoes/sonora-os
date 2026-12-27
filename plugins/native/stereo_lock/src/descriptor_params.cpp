// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Stereo Lock's parameter table (ADR-0383, ADR-0388). Ids are append-only; the band defaults leave the low band to
// AS Bass Mono and aim the rest at a bus's usual faults (a louder side in
// the top octaves, a thin low-mid).
#include "descriptor.h"

namespace sonora::native::stereo_lock {

namespace {

const char* const kOffOn[] = {"off", "on"};
const char* const kLaws[kLawCount] = {"Old", "Proportional"};
const char* const kMonitors[kMonitorCount] = {"Stereo", "Mid", "Side", "Removed"};
const char* const kCompress[kCompressCount] = {"Off", "Mid", "Side", "Both"};

#define SONORA_SL_XOVER(ID, NAME, DEF) \
    {ID, NAME, Unit::Hertz, Taper::Log, 40.0f, 18000.0f, DEF, 50.0f, true, false, false, "%.0f Hz", nullptr, 0},
#define SONORA_SL_BAND(P, N, BAL, MAX, TARGET, AMOUNT)                                                              \
    {P "_balance", N " centre", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, BAL, 0.0f, true, false, false, "%.0f",  \
     kOffOn, 2},                                                                                                    \
    {P "_max", N " max shift", Unit::Decibel, Taper::Linear, 0.0f, 6.0f, MAX, 20.0f, true, false, false,       \
     "%.1f dB", nullptr, 0},                                                                                        \
    {P "_target", N " keep correlation above", Unit::None, Taper::Linear, 0.0f, 0.95f, TARGET, 20.0f, true, false,     \
     false, "%.2f", nullptr, 0},                                                                                    \
    {P "_amount", N " amount (old law)", Unit::Percent, Taper::Linear, 0.0f, 100.0f, AMOUNT, 20.0f, true, false, false,       \
     "%.0f %%", nullptr, 0},

// Every default here is what a session saved before the parameter existed was
// doing, or is read by kLawV2 only: the session stores the values that were
// moved and leaves the others at the port default (ADR-0388).
#define SONORA_SL_BAND_V2(P, N, DEPTH)                                                                              \
    {P "_bal_depth", N " centre depth", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 50.0f, 20.0f, true, false,      \
     false, "%.0f %%", nullptr, 0},                                                                                 \
    {P "_depth", N " narrow depth", Unit::Percent, Taper::Linear, 0.0f, 100.0f, DEPTH, 20.0f, true, false, false,   \
     "%.0f %%", nullptr, 0},                                                                                        \
    {P "_range", N " max narrow", Unit::Decibel, Taper::Linear, 0.0f, 18.0f, 6.0f, 20.0f, true, false, false,       \
     "%.1f dB", nullptr, 0},                                                                                        \
    {P "_attack", N " attack", Unit::Milliseconds, Taper::Log, 10.0f, 5000.0f, 300.0f, 20.0f, true, false, false,   \
     "%.0f ms", nullptr, 0},                                                                                        \
    {P "_release", N " release", Unit::Milliseconds, Taper::Log, 50.0f, 10000.0f, 2000.0f, 20.0f, true, false,      \
     false, "%.0f ms", nullptr, 0},                                                                                 \
    {P "_solo", N " solo", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, true, false, false, "%.0f",        \
     kOffOn, 2},                                                                                                    \
    {P "_comp", N " compress", Unit::Choice, Taper::Stepped, 0.0f, 3.0f, 0.0f, 0.0f, true, false, false, "%.0f",    \
     kCompress, kCompressCount},                                                                                    \
    {P "_comp_thr", N " comp threshold", Unit::Decibel, Taper::Linear, -60.0f, 0.0f, -24.0f, 20.0f, true, false,    \
     false, "%.1f dB", nullptr, 0},                                                                                 \
    {P "_comp_ratio", N " comp ratio", Unit::Ratio, Taper::Log, 1.0f, 10.0f, 2.0f, 20.0f, true, false, false,       \
     "%.1f:1", nullptr, 0},                                                                                         \
    {P "_comp_att", N " comp attack", Unit::Milliseconds, Taper::Log, 0.5f, 200.0f, 20.0f, 20.0f, true, false,      \
     false, "%.1f ms", nullptr, 0},                                                                                 \
    {P "_comp_rel", N " comp release", Unit::Milliseconds, Taper::Log, 20.0f, 2000.0f, 200.0f, 20.0f, true, false,  \
     false, "%.0f ms", nullptr, 0},                                                                                 \
    {P "_comp_gain", N " comp make-up", Unit::Decibel, Taper::Linear, 0.0f, 12.0f, 0.0f, 20.0f, true, false, false, \
     "%.1f dB", nullptr, 0},

const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    {"mix", "Mix", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 100.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"output", "Output", Unit::Decibel, Taper::Linear, -12.0f, 12.0f, 0.0f, 20.0f, true, false, false, "%+.1f dB", nullptr, 0},
    {"threshold", "Ignore below", Unit::Decibel, Taper::Linear, 0.0f, 3.0f, 0.5f, 20.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"window", "Listen time", Unit::Milliseconds, Taper::Log, 50.0f, 500.0f, 200.0f, 20.0f, true, false, false, "%.0f ms", nullptr, 0},
    {"attack", "Attack (old law)", Unit::Milliseconds, Taper::Log, 5.0f, 500.0f, 80.0f, 20.0f, true, false, false, "%.0f ms", nullptr, 0},
    {"release", "Release (old law)", Unit::Milliseconds, Taper::Log, 50.0f, 5000.0f, 800.0f, 20.0f, true, false, false, "%.0f ms", nullptr, 0},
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
    // Not automatable: the law is what the session was made with, changed
    // once by the operator (the panel's convert button), never a lane.
    {"law", "Law", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, false, false, "%.0f", kLaws, kLawCount, 0.0f},
    {"strength", "Strength", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 100.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"monitor", "Monitor", Unit::Choice, Taper::Stepped, 0.0f, 3.0f, 0.0f, 0.0f, true, false, false, "%.0f", kMonitors, kMonitorCount},
    SONORA_SL_BAND_V2("b1", "Band 1", 0.0f)
    SONORA_SL_BAND_V2("b2", "Band 2", 50.0f)
    SONORA_SL_BAND_V2("b3", "Band 3", 50.0f)
    SONORA_SL_BAND_V2("b4", "Band 4", 50.0f)
    SONORA_SL_BAND_V2("b5", "Band 5", 50.0f)
    SONORA_SL_BAND_V2("b6", "Band 6", 50.0f)
};
#undef SONORA_SL_BAND_V2
#undef SONORA_SL_XOVER
#undef SONORA_SL_BAND

// Category "Stereo", as AS Bass Mono: the bundle's LV2 SpatialPlugin class
// puts it in the chooser's Modulation group (ADR-0249).
const Descriptor kDesc = {"org.sonora.stereo_lock", "AS Stereo Lock", "Stereo", 2, kParams, kParamCount, 1, 2, false};

}  // namespace

const Descriptor& descriptor() noexcept { return kDesc; }

}  // namespace sonora::native::stereo_lock
