// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Master strip's CPU budget and what each Sonora processor costs against
// it (ADR-0011 §3.5, ADR-0318 §8). The costs are the class limits of the
// processor's quality.json (p99.9 and max per block at quantum 128, 48 kHz,
// stereo), the figure the processor is held to; a test holds this table
// equal to those files, so it cannot drift.
//
// The budget is a decision of ADR-0318, not of ADR-0011 (which has a class
// for the whole console and none for a strip): 1.5 x class D, 600 us p99.9
// and 1200 us max. That is the console, the assistant's other three stages
// (eq, multiband, imager: 100 / 250 us together) and one more class B
// processor (a tape or a tube), and not a second reverb or limiter on top.
// A foreign Sonora insert on the Master counts at its class; a third-party
// plugin cannot be costed and is named as not counted.
// Offline planning only.
#pragma once

#include <cstddef>
#include <string>

namespace sonora::analyze {

struct CpuCost {
    double p999_us = 0.0;
    double max_us = 0.0;
};

// ADR-0011 §3.5 table.
inline CpuCost cpu_class_cost(char cls) noexcept {
    switch (cls) {
    case 'A': return {20.0, 50.0};
    case 'B': return {60.0, 150.0};
    case 'C': return {150.0, 300.0};
    case 'D': return {400.0, 800.0};
    case 'E': return {250.0, 500.0};
    default: return {0.0, 0.0};
    }
}

constexpr CpuCost kMasterChainBudget = {600.0, 1200.0};

struct CpuClassOf {
    const char* id;  // the native plugin's id, "urn:sonora:native:<id>"
    char cls;
};

// Every processor that has a quality.json (held equal by test_master_cpu).
constexpr CpuClassOf kNativeCpuClasses[] = {
    {"air", 'A'},       {"amp", 'E'},       {"bass_mono", 'A'}, {"cab", 'E'},        {"channel", 'A'}, {"chorus", 'A'},    {"clip", 'B'},  {"compressor", 'A'},    {"console_eq", 'B'}, {"deesser", 'A'}, {"dehum", 'B'},
    {"delay", 'A'},     {"drumtrigger", 'A'}, {"eq", 'A'},         {"exciter", 'B'}, {"fet", 'A'},       {"filter", 'B'},    {"finisher", 'D'},  {"finisher_track", 'C'},       {"gate", 'A'},          {"imager", 'A'},
    {"limiter", 'C'},   {"mastering", 'D'},  {"mastering2", 'D'},  {"micro_pitch", 'B'}, {"mixbus", 'B'},    {"multiband", 'B'},     {"opto", 'A'},
    {"passiveeq", 'A'}, {"phaser", 'A'},     {"punch", 'A'},     {"resonance", 'C'}, {"reverb", 'C'},    {"root", 'A'}, {"rotary", 'A'}, {"saturator", 'B'},  {"spring", 'C'},  {"stereo_lock", 'B'}, {"stepped_eq", 'A'}, {"sub", 'A'},   {"tape", 'B'},
    {"tonaltrim", 'C'}, {"tonematch", 'E'}, {"tonematch_drum", 'E'}, {"transformer", 'B'}, {"transient", 'A'}, {"tremolo", 'A'},      {"tube", 'B'},
    {"tubeneural", 'E'}, {"tuner", 'C'},     {"utility", 'A'},    {"varimu", 'A'},    {"vocal_balance", 'B'}, {"vocal_rider", 'A'}};

// 0 when `id` is not a Sonora processor with a class.
inline char native_cpu_class(const std::string& id) noexcept {
    for (const CpuClassOf& c : kNativeCpuClasses)
        if (id == c.id) return c.cls;
    return 0;
}

// "urn:sonora:native:eq" -> "eq"; empty when it is not a native id.
inline std::string native_short_id(const std::string& plugin_id) {
    static const char kPrefix[] = "urn:sonora:native:";
    const std::size_t n = sizeof kPrefix - 1;
    return plugin_id.compare(0, n, kPrefix) == 0 ? plugin_id.substr(n) : std::string();
}

}  // namespace sonora::analyze
