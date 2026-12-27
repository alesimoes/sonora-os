// SPDX-License-Identifier: GPL-3.0-or-later
//
// Where the controls of AS Mastering stand on its faceplate
// (FaceplateMastering2.qml): the fourteen stages, and for each the controls of
// its panel, eleven to a row, with the word printed over each. `unit` is what
// the value is read in where the format's own unit is only "dB".
.pragma library

const consoleKeys = ["quality", "m_bass", "m_bright", "m_width", "m_loud", "destination", "ab", "delta", "check"]

const stages = [
    { name: "Input", tile: "INPUT", what: "Trim, balance and polarity before anything else, so every stage works at the level it was made for.",
      cells: [
        { key: "s01_trim", label: "TRIM" },
        { key: "s01_balance", label: "BALANCE" },
        { key: "s01_polarity_l", label: "INV L" },
        { key: "s01_polarity_r", label: "INV R" },
        { key: "s01_swap", label: "SWAP" },
        { key: "s01_dc_block", label: "DC BLOCK" } ] },
    { name: "Analysis", tile: "ANALYSIS", what: "What Master measured in the mix. This stage has no controls and never changes the sound.",
      cells: [] },
    { name: "Corrective EQ", tile: "EQ", what: "Clean cuts for faults: rumble, mud, one resonance. Not for taste.",
      cells: [
        { key: "s03_hpf_on", label: "HPF" },
        { key: "s03_hpf_freq", label: "HPF FREQ" },
        { key: "s03_hpf_slope", label: "HPF SLOPE" },
        { key: "s03_low_freq", label: "LOW FREQ" },
        { key: "s03_low_gain", label: "LOW" },
        { key: "s03_bell1_freq", label: "B1 FREQ" },
        { key: "s03_bell1_gain", label: "B1 GAIN" },
        { key: "s03_bell1_q", label: "B1 Q" },
        { key: "s03_bell2_freq", label: "B2 FREQ" },
        { key: "s03_bell2_gain", label: "B2 GAIN" },
        { key: "s03_bell2_q", label: "B2 Q" },
        { key: "s03_lpf_on", label: "LPF" },
        { key: "s03_lpf_freq", label: "LPF FREQ" },
        { key: "s03_lpf_slope", label: "LPF SLOPE" },
        { key: "s03_high_freq", label: "HIGH FREQ" },
        { key: "s03_high_gain", label: "HIGH" },
        { key: "s03_bell3_freq", label: "B3 FREQ" },
        { key: "s03_bell3_gain", label: "B3 GAIN" },
        { key: "s03_bell3_q", label: "B3 Q" },
        { key: "s03_bell4_freq", label: "B4 FREQ" },
        { key: "s03_bell4_gain", label: "B4 GAIN" },
        { key: "s03_bell4_q", label: "B4 Q" } ] },
    { name: "De-ess", tile: "DE-ESS", what: "Turns down one harsh or sibilant band only while it is too loud.",
      cells: [
        { key: "s04_freq", label: "FREQ" },
        { key: "s04_q", label: "Q" },
        { key: "s04_threshold", label: "THRESH" },
        { key: "s04_ratio", label: "RATIO" },
        { key: "s04_knee", label: "KNEE" },
        { key: "s04_range", label: "RANGE" },
        { key: "s04_attack", label: "ATTACK" },
        { key: "s04_release", label: "RELEASE" } ] },
    { name: "Low end", tile: "LOW END", what: "Makes the low end the same from song part to song part and note to note, and mono underneath.",
      cells: [
        { key: "s05_level", label: "EVEN OUT" },
        { key: "s05_hit", label: "HITS" },
        { key: "s05_harmonics", label: "HARMONICS" },
        { key: "s05_mono_freq", label: "MONO BELOW" },
        { key: "s05_mono_slope", label: "SLOPE" },
        { key: "s05_mono_width", label: "WIDTH BELOW" } ] },
    { name: "Tonal EQ", tile: "TONE", what: "Broad tube-style tone: weight at the bottom, air at the top.",
      cells: [
        { key: "s06_lf_boost", label: "LOW BOOST" },
        { key: "s06_lf_cut", label: "LOW CUT" },
        { key: "s06_lf_freq", label: "LOW FREQ" },
        { key: "s06_hf_boost", label: "HIGH BOOST" },
        { key: "s06_hf_q", label: "HIGH Q" },
        { key: "s06_hf_freq", label: "HIGH FREQ" },
        { key: "s06_hf_cut", label: "HIGH CUT" },
        { key: "s06_hf_cut_freq", label: "CUT FREQ" },
        { key: "s06_output", label: "OUTPUT" } ] },
    { name: "Glue", tile: "GLUE", what: "A slow bus compressor that makes the mix move as one.",
      cells: [
        { key: "s07_threshold", label: "THRESH" },
        { key: "s07_ratio", label: "RATIO" },
        { key: "s07_knee", label: "KNEE" },
        { key: "s07_attack", label: "ATTACK" },
        { key: "s07_release", label: "RELEASE" },
        { key: "s07_auto_release", label: "AUTO REL" },
        { key: "s07_hpf_on", label: "SC HPF" },
        { key: "s07_hpf_freq", label: "SC FREQ" },
        { key: "s07_makeup", label: "MAKE-UP" },
        { key: "s07_auto", label: "AUTO GAIN" },
        { key: "s07_mix", label: "MIX" } ] },
    { name: "Multiband", tile: "MULTI", what: "Four bands, each held on its own, for a mix whose balance moves.",
      cells: [
        { key: "s08_knee", label: "KNEE" },
        { key: "s08_b1_threshold", label: "LO THR" },
        { key: "s08_b1_ratio", label: "LO RATIO" },
        { key: "s08_b1_attack", label: "LO ATK" },
        { key: "s08_b1_release", label: "LO REL" },
        { key: "s08_b1_makeup", label: "LO GAIN" },
        { key: "s08_b2_threshold", label: "LM THR" },
        { key: "s08_b2_ratio", label: "LM RATIO" },
        { key: "s08_b2_attack", label: "LM ATK" },
        { key: "s08_b2_release", label: "LM REL" },
        { key: "s08_b2_makeup", label: "LM GAIN" },
        { key: "s08_link", label: "LINK" },
        { key: "s08_b3_threshold", label: "HM THR" },
        { key: "s08_b3_ratio", label: "HM RATIO" },
        { key: "s08_b3_attack", label: "HM ATK" },
        { key: "s08_b3_release", label: "HM REL" },
        { key: "s08_b3_makeup", label: "HM GAIN" },
        { key: "s08_b4_threshold", label: "HI THR" },
        { key: "s08_b4_ratio", label: "HI RATIO" },
        { key: "s08_b4_attack", label: "HI ATK" },
        { key: "s08_b4_release", label: "HI REL" },
        { key: "s08_b4_makeup", label: "HI GAIN" } ] },
    { name: "Colour", tile: "COLOUR", what: "A little saturation: density without more peak level.",
      cells: [
        { key: "s09_drive", label: "DRIVE" },
        { key: "s09_shape", label: "SHAPE" },
        { key: "s09_mode", label: "MODE" },
        { key: "s09_focus", label: "FOCUS" },
        { key: "s09_tone", label: "TONE" },
        { key: "s09_mix", label: "MIX" },
        { key: "s09_output", label: "OUTPUT" } ] },
    { name: "Transient", tile: "ATTACK", what: "Brings back, or softens, the first instant of the hits.",
      cells: [
        { key: "s10_attack", label: "ATTACK" },
        { key: "s10_sustain", label: "SUSTAIN" },
        { key: "s10_speed", label: "SPEED" },
        { key: "s10_gain", label: "OUTPUT" } ] },
    { name: "Image", tile: "IMAGE", what: "Width per band. Widening is held back where the mix would fall apart in mono.",
      cells: [
        { key: "s11_low_xover", label: "LOW SPLIT" },
        { key: "s11_high_xover", label: "HIGH SPLIT" },
        { key: "s11_width_low", label: "LOW WIDTH" },
        { key: "s11_width_mid", label: "MID WIDTH" },
        { key: "s11_width_high", label: "HIGH WIDTH" } ] },
    { name: "Clip", tile: "CLIP", what: "Rounds the few tallest peaks, so the limiter has less to do.",
      cells: [
        { key: "s12_drive", label: "DRIVE" },
        { key: "s12_ceiling", label: "CEILING", unit: "dBFS" },
        { key: "s12_softness", label: "SOFTNESS" },
        { key: "s12_output", label: "OUTPUT" } ] },
    { name: "Limiter", tile: "LIMITER", what: "Two-band true-peak limiter: sets the loudness and never passes the ceiling.",
      cells: [
        { key: "s13_drive", label: "DRIVE" },
        { key: "s13_release", label: "RELEASE" },
        { key: "s13_low_first", label: "LOWS FIRST" } ] },
    { name: "Output", tile: "OUTPUT", what: "Where the master is going: loudness, ceiling, dither for the bounce.",
      cells: [
        { key: "target_lufs", label: "TARGET", unit: "LUFS" },
        { key: "ceiling_dbtp", label: "CEILING", unit: "dBTP" },
        { key: "dither", label: "DITHER" } ] }
]

function pad(stage) { return "s" + (stage < 9 ? "0" : "") + (stage + 1) }
function onKey(stage) { return pad(stage) + "_on" }
function manualKey(stage) { return pad(stage) + "_manual" }
// The stage a parameter belongs to, or -1; the two switches of a tile too.
function stageOf(key) {
    const m = /^s(\d\d)_/.exec(key)
    return m === null ? -1 : parseInt(m[1], 10) - 1
}

// Every parameter the faceplate has a control for.
function covered() {
    const out = consoleKeys.slice()
    for (let s = 0; s < stages.length; ++s) {
        out.push(onKey(s), manualKey(s))
        for (const c of stages[s].cells) out.push(c.key)
    }
    return out
}
