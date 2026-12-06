// SPDX-License-Identifier: GPL-3.0-or-later
//
// What a processor tells an editor beyond its parameter table (ADR-0057,
// native.editors): which section each parameter sits in, how to draw it,
// which curve it shapes, and the meters and curves the processor publishes
// through native::Telemetry. Static data like the table itself. Generated
// into the bundle's descriptor.json, read by the engine's scan and sent to
// the interface in the catalog; a processor that declares nothing is drawn
// as before.
//
// Meter slot n is the n-th entry of `meters`, curve index n the n-th of
// `curves`: the slot a processor passes to Telemetry::meter() is the place
// in these tables.
#pragma once

#include <cstdint>

namespace sonora::native {

enum class Widget : std::uint8_t { Auto, Knob, Fader, Switch, Choice };
enum class MeterKind : std::uint8_t { Other, GainReduction, InputLevel, OutputLevel };
// Which channel a level meter shows (ADR-0298). A Left and a Right of one
// kind are drawn as one stereo meter. The shared in/out meters peak over all
// channels, so they stay Unspecified.
enum class MeterChannel : std::uint8_t { Unspecified, Mono, Left, Right };

// By ParamInfo::id.
struct ParamHint {
    const char* id;
    const char* section;       // null: none
    Widget widget;
    const char* curve_source;  // CurveDecl::id this parameter shapes, or null
};

struct MeterDecl {
    const char* id;
    const char* name;
    const char* unit;
    MeterKind kind;
    float min, max;
    MeterChannel channel = MeterChannel::Unspecified;
};

struct CurveDecl {
    const char* id;
    const char* name;
    const char* x_unit;
    const char* y_unit;
    std::uint32_t points;  // 2 .. 128
    bool x_log;
    float x_min, x_max, y_min, y_max;
};

// The banded panel (ADR-0308), written into descriptor.json as "layout" with
// kind "bands". Every list is lowest band first; gr_meters may be null.
struct BandNamesDecl {
    std::uint32_t count;       // the bands active when these names apply
    const char* const* names;  // `count` of them
};

struct BandLayoutDecl {
    const char* count_param;        // the band-count choice's ParamInfo::id, or null
    std::uint32_t count_base;       // bands active at its first choice
    const char* const* crossovers;  // band_count - 1 ParamInfo ids
    const char* const* prefixes;    // band_count id prefixes ("b1")
    const char* const* gr_meters;   // band_count MeterDecl ids, or null
    std::uint32_t band_count;
    const BandNamesDecl* names;
    std::uint32_t names_count;
    const char* curve;  // CurveDecl id behind the strip, or null
};

// The trim panel (ADR-0345), written into descriptor.json as "layout" with
// kind "trim". Every field names a ParamInfo::id, CurveDecl::id, MeterDecl::id
// or file slot id of the same processor; ceiling_param may be null. The
// engine's reader checks them against the catalog (PluginTrimLayout).
struct TrimLayoutDecl {
    const char* depth_param;
    const char* range_param;
    const char* low_param;
    const char* high_param;
    const char* ceiling_param;  // null: no ceiling control
    const char* applied_curve;
    const char* excess_curve;
    const char* sat_meter;  // null: the host counts the bands at Range from the applied curve (ADR-0356)
    const char* rms_meter;
    std::uint32_t bars;  // 1 .. 32
    const char* target_slot;
};

struct UiHints {
    const ParamHint* params;
    std::uint32_t param_count;
    const MeterDecl* meters;
    std::uint32_t meter_count;
    const CurveDecl* curves;
    std::uint32_t curve_count;
    const BandLayoutDecl* bands = nullptr;  // null: the generic panel
    const TrimLayoutDecl* trim = nullptr;   // at most one of bands and trim
};

// The meters most processors share, so their ids and ranges agree: put them
// in a table in this order and give publish_levels() the slots of the input
// and output entries.
inline constexpr MeterDecl kGainReductionMeter = {"gr", "Gain reduction", "dB",
                                                  MeterKind::GainReduction, 0.0f, 24.0f};
inline constexpr MeterDecl kInputMeter = {"in", "Input", "dB", MeterKind::InputLevel, -60.0f, 6.0f};
inline constexpr MeterDecl kOutputMeter = {"out", "Output", "dB", MeterKind::OutputLevel, -60.0f,
                                           6.0f};

}  // namespace sonora::native
