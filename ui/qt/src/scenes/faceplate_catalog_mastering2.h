// SPDX-License-Identifier: GPL-3.0-or-later
//
// The catalog entry of AS Mastering as its processor describes it
// (plugins/native/mastering2/src/table.cpp and routes.cpp: ids, names, ranges,
// defaults), with its meters and per-stage curves. A fixture: the faceplate's
// tests and the Master button's share it; it makes no sound.
#pragma once

#include "faceplate_catalog.h"

namespace sonora::ui::facecat {

inline api::PluginInfo mastering2() {
    const auto k = [](const char* key, const char* name, float lo, float hi, float def, const char* unit) {
        return knob(key, name, lo, hi, def, unit, "");
    };
    const auto l = [&k](const char* key, const char* name, float lo, float hi, float def, const char* unit) {
        api::PluginParam p = k(key, name, lo, hi, def, unit);
        p.flags |= api::kParamLogarithmic;
        return p;
    };
    const auto t = [](const char* key, const char* name, float def) { return toggle(key, name, def, ""); };
    const auto c = [](const char* key, const char* name, std::vector<std::string> labels, float def) {
        api::PluginParam p = choice(key, name, std::move(labels), "");
        p.default_value = def;
        return p;
    };
    std::vector<api::PluginParam> params = {
        t("bypass", "Bypass", 0.0f),
        c("quality", "Quality", {"live", "high"}, 0.0f),
        k("m_bass", "Bass", -100.0f, 100.0f, 0.0f, "%"),
        k("m_bright", "Brightness", -100.0f, 100.0f, 0.0f, "%"),
        k("m_width", "Width", -100.0f, 100.0f, 0.0f, "%"),
        k("m_loud", "Loudness", -100.0f, 100.0f, 0.0f, "%"),
        c("destination", "Destination", {"streaming (-14 LUFS, -1 dBTP)", "loud (-9 LUFS, -1 dBTP)", "CD (-9 LUFS, -0.3 dBTP)", "custom"}, 0.0f),
        k("target_lufs", "Target (custom)", -24.0f, -6.0f, -14.0f, "dB"),
        k("ceiling_dbtp", "Ceiling (custom)", -6.0f, 0.0f, -1.0f, "dB"),
        c("dither", "Dither for the bounce", {"none", "16 bit"}, 0.0f),
        t("ab", "A/B at matched level", 0.0f),
        t("delta", "Delta", 0.0f),
        c("check", "Check", {"off", "mono", "phone"}, 0.0f),
        t("s01_on", "Input on", 1.0f),
        t("s01_manual", "Input manual", 0.0f),
        t("s02_on", "Analysis on", 1.0f),
        t("s02_manual", "Analysis manual", 0.0f),
        t("s03_on", "Corrective EQ on", 0.0f),
        t("s03_manual", "Corrective EQ manual", 0.0f),
        t("s04_on", "De-ess on", 0.0f),
        t("s04_manual", "De-ess manual", 0.0f),
        t("s05_on", "Low end on", 0.0f),
        t("s05_manual", "Low end manual", 0.0f),
        t("s06_on", "Tonal EQ on", 0.0f),
        t("s06_manual", "Tonal EQ manual", 0.0f),
        t("s07_on", "Glue on", 0.0f),
        t("s07_manual", "Glue manual", 0.0f),
        t("s08_on", "Multiband on", 0.0f),
        t("s08_manual", "Multiband manual", 0.0f),
        t("s09_on", "Colour on", 0.0f),
        t("s09_manual", "Colour manual", 0.0f),
        t("s10_on", "Transient on", 0.0f),
        t("s10_manual", "Transient manual", 0.0f),
        t("s11_on", "Image on", 0.0f),
        t("s11_manual", "Image manual", 0.0f),
        t("s12_on", "Clip on", 0.0f),
        t("s12_manual", "Clip manual", 0.0f),
        t("s13_on", "Limiter on", 1.0f),
        t("s13_manual", "Limiter manual", 0.0f),
        t("s14_on", "Output on", 1.0f),
        t("s14_manual", "Output manual", 0.0f),
        k("s01_trim", "Input trim", -72.0f, 24.0f, 0.0f, "dB"),
        k("s01_balance", "Input balance", -100.0f, 100.0f, 0.0f, "%"),
        t("s01_polarity_l", "Invert left", 0.0f),
        t("s01_polarity_r", "Invert right", 0.0f),
        t("s01_swap", "Swap left and right", 0.0f),
        t("s01_dc_block", "DC blocker", 0.0f),
        t("s03_hpf_on", "EQ high-pass", 0.0f),
        l("s03_hpf_freq", "EQ high-pass frequency", 10.0f, 2000.0f, 25.0f, "Hz"),
        c("s03_hpf_slope", "EQ high-pass slope", {"6 dB/oct", "12 dB/oct", "18 dB/oct", "24 dB/oct", "36 dB/oct", "48 dB/oct"}, 1.0f),
        t("s03_lpf_on", "EQ low-pass", 0.0f),
        l("s03_lpf_freq", "EQ low-pass frequency", 1000.0f, 22000.0f, 18000.0f, "Hz"),
        c("s03_lpf_slope", "EQ low-pass slope", {"6 dB/oct", "12 dB/oct", "18 dB/oct", "24 dB/oct", "36 dB/oct", "48 dB/oct"}, 1.0f),
        l("s03_low_freq", "EQ low shelf frequency", 20.0f, 2000.0f, 100.0f, "Hz"),
        k("s03_low_gain", "EQ low shelf", -24.0f, 24.0f, 0.0f, "dB"),
        l("s03_high_freq", "EQ high shelf frequency", 1000.0f, 20000.0f, 10000.0f, "Hz"),
        k("s03_high_gain", "EQ high shelf", -24.0f, 24.0f, 0.0f, "dB"),
        l("s03_bell1_freq", "EQ bell 1 frequency", 20.0f, 20000.0f, 250.0f, "Hz"),
        k("s03_bell1_gain", "EQ bell 1", -24.0f, 24.0f, 0.0f, "dB"),
        l("s03_bell1_q", "EQ bell 1 Q", 0.1f, 18.0f, 1.0f, ""),
        l("s03_bell2_freq", "EQ bell 2 frequency", 20.0f, 20000.0f, 1000.0f, "Hz"),
        k("s03_bell2_gain", "EQ bell 2", -24.0f, 24.0f, 0.0f, "dB"),
        l("s03_bell2_q", "EQ bell 2 Q", 0.1f, 18.0f, 1.0f, ""),
        l("s03_bell3_freq", "EQ bell 3 frequency", 20.0f, 20000.0f, 3000.0f, "Hz"),
        k("s03_bell3_gain", "EQ bell 3", -24.0f, 24.0f, 0.0f, "dB"),
        l("s03_bell3_q", "EQ bell 3 Q", 0.1f, 18.0f, 1.0f, ""),
        l("s03_bell4_freq", "EQ bell 4 frequency", 20.0f, 20000.0f, 8000.0f, "Hz"),
        k("s03_bell4_gain", "EQ bell 4", -24.0f, 24.0f, 0.0f, "dB"),
        l("s03_bell4_q", "EQ bell 4 Q", 0.1f, 18.0f, 1.0f, ""),
        l("s04_freq", "De-ess frequency", 2000.0f, 16000.0f, 7500.0f, "Hz"),
        l("s04_q", "De-ess width (Q)", 0.5f, 4.0f, 1.4f, ""),
        k("s04_threshold", "De-ess threshold", -60.0f, 0.0f, -30.0f, "dB"),
        l("s04_ratio", "De-ess ratio", 1.0f, 20.0f, 4.0f, ":1"),
        k("s04_knee", "De-ess knee", 0.0f, 24.0f, 6.0f, "dB"),
        k("s04_range", "De-ess range", 0.0f, 40.0f, 6.0f, "dB"),
        l("s04_attack", "De-ess attack", 0.05f, 50.0f, 0.5f, "ms"),
        l("s04_release", "De-ess release", 5.0f, 1000.0f, 60.0f, "ms"),
        k("s05_level", "Low end even out", 0.0f, 100.0f, 60.0f, "%"),
        k("s05_hit", "Kick and tom weight", -4.0f, 4.0f, 0.0f, "dB"),
        k("s05_harmonics", "Low harmonics", 0.0f, 100.0f, 0.0f, "%"),
        l("s05_mono_freq", "Low end mono below", 20.0f, 500.0f, 90.0f, "Hz"),
        c("s05_mono_slope", "Low end mono slope", {"6 dB/oct", "12 dB/oct", "18 dB/oct", "24 dB/oct", "Clean"}, 1.0f),
        k("s05_mono_width", "Low end width below", 0.0f, 100.0f, 0.0f, "%"),
        k("s06_lf_boost", "Tonal low boost", 0.0f, 14.0f, 0.0f, "dB"),
        k("s06_lf_cut", "Tonal low cut", 0.0f, 16.0f, 0.0f, "dB"),
        c("s06_lf_freq", "Tonal low frequency", {"20 Hz", "30 Hz", "60 Hz", "100 Hz"}, 2.0f),
        k("s06_hf_boost", "Tonal high boost", 0.0f, 16.0f, 0.0f, "dB"),
        l("s06_hf_q", "Tonal high bandwidth (Q)", 0.3f, 3.0f, 0.8f, ""),
        c("s06_hf_freq", "Tonal high boost frequency", {"3 kHz", "4 kHz", "5 kHz", "8 kHz", "10 kHz", "12 kHz", "16 kHz"}, 0.0f),
        k("s06_hf_cut", "Tonal high cut", 0.0f, 20.0f, 0.0f, "dB"),
        c("s06_hf_cut_freq", "Tonal high cut frequency", {"5 kHz", "10 kHz", "20 kHz"}, 0.0f),
        k("s06_output", "Tonal output", -12.0f, 12.0f, 0.0f, "dB"),
        k("s07_threshold", "Glue threshold", -40.0f, 0.0f, -12.0f, "dB"),
        c("s07_ratio", "Glue ratio", {"1.5:1", "2:1", "4:1", "10:1"}, 0.0f),
        k("s07_knee", "Glue knee", 0.0f, 12.0f, 6.0f, "dB"),
        l("s07_attack", "Glue attack", 0.1f, 30.0f, 30.0f, "ms"),
        l("s07_release", "Glue release", 50.0f, 1200.0f, 300.0f, "ms"),
        t("s07_auto_release", "Glue auto release", 1.0f),
        t("s07_hpf_on", "Glue side-chain high-pass", 1.0f),
        l("s07_hpf_freq", "Glue side-chain frequency", 20.0f, 300.0f, 90.0f, "Hz"),
        k("s07_makeup", "Glue make-up", -6.0f, 18.0f, 0.0f, "dB"),
        t("s07_auto", "Glue auto make-up", 1.0f),
        k("s07_mix", "Glue mix", 0.0f, 100.0f, 100.0f, "%"),
        k("s08_knee", "Multiband knee", 0.0f, 24.0f, 6.0f, "dB"),
        k("s08_link", "Multiband stereo link", 0.0f, 100.0f, 100.0f, "%"),
        k("s08_b1_threshold", "Multiband low threshold", -60.0f, 0.0f, -18.0f, "dB"),
        l("s08_b1_ratio", "Multiband low ratio", 1.0f, 20.0f, 2.0f, ":1"),
        l("s08_b1_attack", "Multiband low attack", 0.05f, 300.0f, 30.0f, "ms"),
        l("s08_b1_release", "Multiband low release", 5.0f, 3000.0f, 300.0f, "ms"),
        k("s08_b1_makeup", "Multiband low make-up", -12.0f, 24.0f, 0.0f, "dB"),
        k("s08_b2_threshold", "Multiband low-mid threshold", -60.0f, 0.0f, -18.0f, "dB"),
        l("s08_b2_ratio", "Multiband low-mid ratio", 1.0f, 20.0f, 2.0f, ":1"),
        l("s08_b2_attack", "Multiband low-mid attack", 0.05f, 300.0f, 20.0f, "ms"),
        l("s08_b2_release", "Multiband low-mid release", 5.0f, 3000.0f, 200.0f, "ms"),
        k("s08_b2_makeup", "Multiband low-mid make-up", -12.0f, 24.0f, 0.0f, "dB"),
        k("s08_b3_threshold", "Multiband high-mid threshold", -60.0f, 0.0f, -18.0f, "dB"),
        l("s08_b3_ratio", "Multiband high-mid ratio", 1.0f, 20.0f, 2.0f, ":1"),
        l("s08_b3_attack", "Multiband high-mid attack", 0.05f, 300.0f, 10.0f, "ms"),
        l("s08_b3_release", "Multiband high-mid release", 5.0f, 3000.0f, 150.0f, "ms"),
        k("s08_b3_makeup", "Multiband high-mid make-up", -12.0f, 24.0f, 0.0f, "dB"),
        k("s08_b4_threshold", "Multiband high threshold", -60.0f, 0.0f, -18.0f, "dB"),
        l("s08_b4_ratio", "Multiband high ratio", 1.0f, 20.0f, 2.0f, ":1"),
        l("s08_b4_attack", "Multiband high attack", 0.05f, 300.0f, 5.0f, "ms"),
        l("s08_b4_release", "Multiband high release", 5.0f, 3000.0f, 100.0f, "ms"),
        k("s08_b4_makeup", "Multiband high make-up", -12.0f, 24.0f, 0.0f, "dB"),
        k("s09_drive", "Colour drive", 0.0f, 36.0f, 6.0f, "dB"),
        c("s09_shape", "Colour shape", {"soft", "warm", "hard"}, 0.0f),
        c("s09_mode", "Colour mode", {"saturate", "exciter"}, 0.0f),
        l("s09_focus", "Colour focus", 500.0f, 8000.0f, 3000.0f, "Hz"),
        k("s09_tone", "Colour tone", -12.0f, 12.0f, 0.0f, "dB"),
        k("s09_mix", "Colour mix", 0.0f, 100.0f, 30.0f, "%"),
        k("s09_output", "Colour output", -24.0f, 12.0f, 0.0f, "dB"),
        k("s10_attack", "Transient attack", -15.0f, 15.0f, 0.0f, "dB"),
        k("s10_sustain", "Transient sustain", -15.0f, 15.0f, 0.0f, "dB"),
        l("s10_speed", "Transient speed", 0.25f, 4.0f, 1.0f, "x"),
        k("s10_gain", "Transient output", -12.0f, 12.0f, 0.0f, "dB"),
        l("s11_low_xover", "Image low crossover", 40.0f, 500.0f, 150.0f, "Hz"),
        l("s11_high_xover", "Image high crossover", 1000.0f, 12000.0f, 4000.0f, "Hz"),
        k("s11_width_low", "Image low width", 0.0f, 200.0f, 100.0f, "%"),
        k("s11_width_mid", "Image mid width", 0.0f, 200.0f, 100.0f, "%"),
        k("s11_width_high", "Image high width", 0.0f, 200.0f, 100.0f, "%"),
        k("s12_drive", "Clip drive", 0.0f, 18.0f, 0.0f, "dB"),
        k("s12_ceiling", "Clip ceiling", -12.0f, 0.0f, -1.0f, "dB"),
        k("s12_softness", "Clip softness", 0.0f, 100.0f, 40.0f, "%"),
        k("s12_output", "Clip output", -12.0f, 6.0f, 0.0f, "dB"),
        k("s13_drive", "Limiter drive", 0.0f, 24.0f, 0.0f, "dB"),
        l("s13_release", "Limiter release", 1.0f, 1000.0f, 100.0f, "ms"),
        k("s13_low_first", "Limiter lows give way first", 0.0f, 6.0f, 3.0f, "dB"),
    };
    api::PluginInfo info = entry("mastering2", "AS Mastering", std::move(params), false);
    // The processor's order (table.cpp, kMeters and kCurves).
    using Kind = api::PluginMeterKind;
    info.meters = {meter("gr", "Gain reduction", Kind::GainReduction, 0.0f, 24.0f),
                   meter("in", "Input", Kind::InputLevel, -60.0f, 6.0f),
                   meter("out", "Output", Kind::OutputLevel, -60.0f, 6.0f),
                   meter("lufs_i", "Integrated loudness", Kind::Other, -60.0f, 0.0f),
                   meter("lufs_s", "Short-term loudness", Kind::Other, -60.0f, 0.0f),
                   meter("true_peak", "True peak", Kind::Other, -60.0f, 6.0f),
                   meter("to_target", "To the target", Kind::Other, -24.0f, 24.0f),
                   meter("input_state", "Input state", Kind::Other, 0.0f, 2.0f)};
    for (uint32_t i = 0; i < info.meters.size(); ++i) info.meters[i].slot = i;
    const char* const curves[] = {"stage_change", "stage_gr", "stage_level", "low_end"};
    for (uint32_t i = 0; i < 4; ++i) {
        api::PluginCurveInfo curve;
        curve.slot = i;
        curve.id = curves[i];
        curve.name = curves[i];
        curve.points = i == 3 ? 8 : 14;
        curve.x_log = i == 3;
        curve.x_min = i == 3 ? 40.0f : 1.0f;
        curve.x_max = i == 3 ? 250.0f : 14.0f;
        curve.y_min = i == 3 ? -4.0f : -60.0f;
        curve.y_max = i == 3 ? 4.0f : 24.0f;
        info.curves.push_back(curve);
    }
    return info;
}

}  // namespace sonora::ui::facecat
