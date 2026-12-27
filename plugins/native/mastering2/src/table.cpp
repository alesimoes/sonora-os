// SPDX-License-Identifier: GPL-3.0-or-later
//
// The console's parameter table and editor hints, built once from the routes.
// Not real-time: the first use allocates; a processor takes references in its
// constructor and never asks again.
#include <cmath>
#include <limits>
#include <vector>

#include "low_end.h"
#include "routes.h"
#include "sonora/native/processor_base.h"
#include "withhold.h"

namespace sonora::native::mastering2 {

namespace {

const char* const kOffOn[] = {"off", "on"};
const char* const kQualities[] = {"live", "high"};
const char* const kDestinations[] = {"streaming (-14 LUFS, -1 dBTP)", "loud (-9 LUFS, -1 dBTP)",
                                     "CD (-9 LUFS, -0.3 dBTP)", "custom"};
const char* const kDithers[] = {"none", "16 bit"};
const char* const kChecks[] = {"off", "mono", "phone"};

constexpr ParamInfo toggle(const char* id, const char* name, float def) {
    return {id, name, Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, def, 0.0f, false, false, false, "%.0f", kOffOn, 2};
}
constexpr ParamInfo choice(const char* id, const char* name, const char* const* names, std::uint32_t n, bool reconf) {
    return {id,    name,   Unit::Choice, Taper::Stepped, 0.0f, static_cast<float>(n - 1), 0.0f, 0.0f, false,
            reconf, false, "%.0f",       names,          n};
}
constexpr ParamInfo macro(const char* id, const char* name) {
    return {id,   name,  Unit::Percent, Taper::Linear, -100.0f, 100.0f, 0.0f, 20.0f, true,
            false, false, "%+.0f %%",   nullptr,       0};
}

const char* const kOnIds[kStages] = {"s01_on", "s02_on", "s03_on", "s04_on", "s05_on", "s06_on", "s07_on",
                                     "s08_on", "s09_on", "s10_on", "s11_on", "s12_on", "s13_on", "s14_on"};
const char* const kOnNames[kStages] = {"Input on",     "Analysis on", "Corrective EQ on", "De-ess on", "Low end on",
                                       "Tonal EQ on",  "Glue on",     "Multiband on",     "Colour on", "Transient on",
                                       "Image on",     "Clip on",     "Limiter on",       "Output on"};
const char* const kManualIds[kStages] = {"s01_manual", "s02_manual", "s03_manual", "s04_manual", "s05_manual",
                                         "s06_manual", "s07_manual", "s08_manual", "s09_manual", "s10_manual",
                                         "s11_manual", "s12_manual", "s13_manual", "s14_manual"};
const char* const kManualNames[kStages] = {
    "Input manual",    "Analysis manual", "Corrective EQ manual", "De-ess manual", "Low end manual",
    "Tonal EQ manual", "Glue manual",     "Multiband manual",     "Colour manual", "Transient manual",
    "Image manual",    "Clip manual",     "Limiter manual",       "Output manual"};

// On in a new console: what measures, and the ceiling. Everything that would
// change the sound waits for a reason.
bool on_by_default(std::uint32_t stage) {
    return stage == kStageInput || stage == kStageAnalysis || stage == kStageLimiter || stage == kStageOutput;
}

// Slot order is mastering2.h's.
const MeterDecl kMeters[kMeterCount] = {
    kGainReductionMeter,
    kInputMeter,
    kOutputMeter,
    {"lufs_i", "Integrated loudness", "LUFS", MeterKind::Other, -60.0f, 0.0f},
    {"lufs_s", "Short-term loudness", "LUFS", MeterKind::Other, -60.0f, 0.0f},
    {"true_peak", "True peak", "dBTP", MeterKind::Other, -60.0f, 6.0f},
    {"to_target", "To the target", "LU", MeterKind::Other, -24.0f, 24.0f},
    {"input_state", "Input: 0 fine, 1 already limited, 2 clipped", "", MeterKind::Other, 0.0f, 2.0f},
};
const CurveDecl kCurves[kCurveCount] = {
    {"stage_change", "Level change per stage", "", "dB", kStages, false, 1.0f, 14.0f, -12.0f, 12.0f},
    {"stage_gr", "Gain reduction per stage", "", "dB", kStages, false, 1.0f, 14.0f, 0.0f, 24.0f},
    {"stage_level", "Level after each stage", "", "dB", kStages, false, 1.0f, 14.0f, -60.0f, 6.0f},
    {"low_end", "Low end correction", "Hz", "dB", low_end::kBands, true, 40.0f, 250.0f, -4.0f, 4.0f},
};

Widget widget_of(const ParamInfo& p) {
    if (p.unit == Unit::Toggle) return Widget::Switch;
    if (p.unit == Unit::Choice) return Widget::Choice;
    return Widget::Knob;
}

struct Table {
    std::vector<ParamInfo> params;
    std::vector<ParamHint> hints;
    Descriptor desc;
    UiHints ui;

    void add(const ParamInfo& p, const char* section) {
        params.push_back(p);
        if (section != nullptr) hints.push_back({p.id, section, widget_of(p), nullptr});
    }

    Table() {
        const char* output = kStageNames[kStageOutput];
        add(kBypassParam, nullptr);
        add(choice("quality", "Quality", kQualities, 2, true), "Console");
        add(macro("m_bass", "Bass"), "Console");
        add(macro("m_bright", "Brightness"), "Console");
        add(macro("m_width", "Width"), "Console");
        add(macro("m_loud", "Loudness"), "Console");
        add(choice("destination", "Destination", kDestinations, 4, false), output);
        add({"target_lufs", "Target (custom)", Unit::Decibel, Taper::Linear, -24.0f, -6.0f, -14.0f, 0.0f, false,
             false, false, "%.1f LUFS", nullptr, 0},
            output);
        add({"ceiling_dbtp", "Ceiling (custom)", Unit::Decibel, Taper::Linear, -6.0f, 0.0f, -1.0f, 20.0f, true,
             false, false, "%.1f dBTP", nullptr, 0},
            output);
        add(choice("dither", "Dither for the bounce", kDithers, 2, false), output);
        add(toggle("ab", "A/B at matched level", 0.0f), output);
        add(toggle("delta", "Delta", 0.0f), output);
        add(choice("check", "Check", kChecks, 3, false), output);
        for (std::uint32_t s = 0; s < kStages; ++s) {
            add(toggle(kOnIds[s], kOnNames[s], on_by_default(s) ? 1.0f : 0.0f), kStageNames[s]);
            add(toggle(kManualIds[s], kManualNames[s], 0.0f), kStageNames[s]);
        }
        add(toggle("s07_auto", "Glue auto make-up", 1.0f), kStageNames[kStageGlue]);

        for (std::uint32_t s = 0; s < kStages; ++s) {
            subs_[s] = make_stage_processor(s);
            withhold(subs_[s].get());
        }
        for (std::uint32_t i = 0; i < kRouteCount; ++i) {
            const Route& r = kRoutes[i];
            // The processors' tables are static, so what is copied from them
            // (choices, formats) outlives the instances made to read them.
            ParamInfo p = subs_[r.stage]->descriptor().params[r.sub];
            p.id = r.id;
            p.name = r.name;
            if (!std::isnan(r.def)) p.def = r.def;
            // The stage fades its own structural switches; a second fade here
            // would mute the whole console for one stage.
            p.declick = false;
            p.reconfigures = false;
            p.absent_value = std::numeric_limits<float>::quiet_NaN();
            p.absent_from_id = nullptr;
            add(p, kStageNames[r.stage]);
        }
        for (auto& p : subs_) p.reset();

        desc = {"org.sonora.mastering2", "AS Mastering", "Dynamics", 1,
                params.data(), static_cast<std::uint32_t>(params.size()), 1, 2, false};
        ui = {hints.data(), static_cast<std::uint32_t>(hints.size()), kMeters, kMeterCount, kCurves, kCurveCount};
    }

private:
    std::unique_ptr<Processor> subs_[kStages];
};

const Table& table() {
    static const Table t;
    return t;
}

}  // namespace

const Descriptor& console_descriptor() { return table().desc; }
const UiHints& console_hints() { return table().ui; }

}  // namespace sonora::native::mastering2
