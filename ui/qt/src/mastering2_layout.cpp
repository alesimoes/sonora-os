// SPDX-License-Identifier: GPL-3.0-or-later
#include "mastering2_layout.h"

namespace sonora::ui {

const std::vector<std::string>& mastering2_keys() {
    static const std::vector<std::string> keys = {
        "quality", "m_bass", "m_bright", "m_width", "m_loud", "destination", "target_lufs", "ceiling_dbtp",
        "dither", "ab", "delta", "check", "s01_on", "s01_manual", "s02_on", "s02_manual", "s03_on", "s03_manual",
        "s04_on", "s04_manual", "s05_on", "s05_manual", "s06_on", "s06_manual", "s07_on", "s07_manual", "s08_on",
        "s08_manual", "s09_on", "s09_manual", "s10_on", "s10_manual", "s11_on", "s11_manual", "s12_on",
        "s12_manual", "s13_on", "s13_manual", "s14_on", "s14_manual", "s01_trim", "s01_balance", "s01_polarity_l",
        "s01_polarity_r", "s01_swap", "s01_dc_block", "s03_hpf_on", "s03_hpf_freq", "s03_hpf_slope", "s03_lpf_on",
        "s03_lpf_freq", "s03_lpf_slope", "s03_low_freq", "s03_low_gain", "s03_high_freq", "s03_high_gain",
        "s03_bell1_freq", "s03_bell1_gain", "s03_bell1_q", "s03_bell2_freq", "s03_bell2_gain", "s03_bell2_q",
        "s03_bell3_freq", "s03_bell3_gain", "s03_bell3_q", "s03_bell4_freq", "s03_bell4_gain", "s03_bell4_q",
        "s04_freq", "s04_q", "s04_threshold", "s04_ratio", "s04_knee", "s04_range", "s04_attack", "s04_release",
        "s05_level", "s05_hit", "s05_harmonics", "s05_mono_freq", "s05_mono_slope", "s05_mono_width",
        "s06_lf_boost", "s06_lf_cut", "s06_lf_freq", "s06_hf_boost", "s06_hf_q", "s06_hf_freq", "s06_hf_cut",
        "s06_hf_cut_freq", "s06_output", "s07_threshold", "s07_ratio", "s07_knee", "s07_attack", "s07_release",
        "s07_auto_release", "s07_hpf_on", "s07_hpf_freq", "s07_makeup", "s07_auto", "s07_mix", "s08_knee",
        "s08_link", "s08_b1_threshold", "s08_b1_ratio", "s08_b1_attack", "s08_b1_release", "s08_b1_makeup",
        "s08_b2_threshold", "s08_b2_ratio", "s08_b2_attack", "s08_b2_release", "s08_b2_makeup", "s08_b3_threshold",
        "s08_b3_ratio", "s08_b3_attack", "s08_b3_release", "s08_b3_makeup", "s08_b4_threshold", "s08_b4_ratio",
        "s08_b4_attack", "s08_b4_release", "s08_b4_makeup", "s09_drive", "s09_shape", "s09_mode", "s09_focus",
        "s09_tone", "s09_mix", "s09_output", "s10_attack", "s10_sustain", "s10_speed", "s10_gain", "s11_low_xover",
        "s11_high_xover", "s11_width_low", "s11_width_mid", "s11_width_high", "s12_drive", "s12_ceiling",
        "s12_softness", "s12_output", "s13_drive", "s13_release", "s13_low_first"};
    return keys;
}

}  // namespace sonora::ui
