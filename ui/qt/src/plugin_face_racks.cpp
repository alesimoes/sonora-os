// SPDX-License-Identifier: GPL-3.0-or-later
//
// The faceplates that are a rack panel laid out from a table
// (FaceplateRack.qml): ten of our own processors that have no drawing of
// their own in docs/images/plugins/mockups. Each takes after a kind of
// hardware (a bus compressor, a console equalizer, a plate, a tape echo...)
// in its panel colour, finish, knob style and the order of its controls,
// drawn from scratch with the parts the three designed faceplates use. The
// names are ours; no brand, no model.
//
// A knob's printed scale is the parameter's own numbers only where the
// parameter is linear, so that what is printed is true at every mark; a
// parameter with a logarithmic taper gets the plain 0 to 10 of a hardware
// scale, and its value is the tooltip's and the generic view's.
#include "plugin_faceplate.h"

namespace sonora::ui {
namespace {

using Marks = std::vector<std::string>;

// Functions, not constants: a scene registers itself during static
// initialisation and asks for the table then, before this file's own
// constants would have been built (the scales came out empty on the panel).

const Marks& ten() {
    static const Marks marks = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10"};
    return marks;
}
const Marks& gain24() {
    static const Marks marks = {"-24", "-12", "0", "+12", "+24"};
    return marks;
}
const Marks& slopes() {
    static const Marks marks = {"6", "12", "18", "24", "36", "48"};
    return marks;
}
// The delay's note values, as its choice lists them (T triplet, D dotted).
const Marks& note_values() {
    static const Marks marks = {"1/64", "1/32T", "1/32", "1/16T", "1/32D", "1/16", "1/8T", "1/16D", "1/8",
                      "1/4T", "1/8D", "1/4", "1/2T", "1/4D", "1/2", "1/1T", "1/2D", "1/1"};
    return marks;
}

FaceControl big(const char* key, const char* label, Marks marks = ten()) {
    return {key, label, FaceControlKind::BigKnob, 0, std::move(marks)};
}
FaceControl small(const char* key, const char* label, int row = 1) {
    return {key, label, FaceControlKind::SmallKnob, row, {}};
}
FaceControl toggle(const char* key, const char* label, int row = 1) {
    return {key, label, FaceControlKind::Toggle, row, {}};
}
FaceControl select(const char* key, const char* label, Marks positions, int row = 1) {
    return {key, label, FaceControlKind::Selector, row, std::move(positions)};
}
// A rotary switch of many positions, its values printed along the radius.
FaceControl notes(const char* key, const char* label, int row = 0) {
    return {key, label, FaceControlKind::Dial, row, note_values()};
}

}  // namespace

const std::vector<FaceRack>& face_racks() {
    static const std::vector<FaceRack> all = {
        // A bus compressor: charcoal panel, a meter, a row of stepped-looking knobs.
        {"compressor", "Sonora Compressor", "SN-VERO", "BUS COMPRESSOR", 0xff3a3d42, 0xff2a2c30, 0xffe6e8ea, "brushed",
         2, "knurled", true,
         {big("threshold", "THRESHOLD", {"-60", "-40", "-20", "0"}), big("ratio", "RATIO"), big("attack", "ATTACK"),
          big("release", "RELEASE"), big("makeup", "MAKE-UP", {"-12", "0", "+12", "+24"}),
          small("knee", "KNEE"), small("mix", "MIX"), small("sc_hpf_freq", "SC HPF"), small("link", "LINK"),
          toggle("auto_makeup", "AUTO"), toggle("sc_hpf_on", "SC HPF"), toggle("external_sc", "EXT KEY"),
          select("detector", "DETECTOR", {"PEAK", "RMS"})}},
        // A console equalizer, four units high: a column a band, gain over
        // frequency over Q over its switch, the two filters in the outer
        // columns with their slope switches, output and mode in the Q row's ends.
        {"eq", "Sonora EQ", "SN-QUADRA", "PARAMETRIC EQUALIZER", 0xff2f3a48, 0xff232c38, 0xffe6e8ea, "paint", 4,
         "pointer", false,
         {big("hpf_freq", "HIGH-PASS"), big("low_shelf_gain", "LOW", gain24()), big("bell1_gain", "BELL 1", gain24()),
          big("bell2_gain", "BELL 2", gain24()), big("bell3_gain", "BELL 3", gain24()), big("bell4_gain", "BELL 4", gain24()),
          big("high_shelf_gain", "HIGH", gain24()), big("lpf_freq", "LOW-PASS"),
          select("hpf_slope", "dB / OCT", slopes()), small("low_shelf_freq", "FREQ"), small("bell1_freq", "FREQ"),
          small("bell2_freq", "FREQ"), small("bell3_freq", "FREQ"), small("bell4_freq", "FREQ"),
          small("high_shelf_freq", "FREQ"), select("lpf_slope", "dB / OCT", slopes()),
          small("output", "OUTPUT", 2), small("low_shelf_q", "Q", 2), small("bell1_q", "Q", 2), small("bell2_q", "Q", 2),
          small("bell3_q", "Q", 2), small("bell4_q", "Q", 2), small("high_shelf_q", "Q", 2),
          select("mode", "MODE", {"ZERO LAT", "ANALOG"}, 2),
          toggle("hpf_on", "IN", 3), toggle("low_shelf_on", "IN", 3), toggle("bell1_on", "IN", 3),
          toggle("bell2_on", "IN", 3), toggle("bell3_on", "IN", 3), toggle("bell4_on", "IN", 3),
          toggle("high_shelf_on", "IN", 3), toggle("lpf_on", "IN", 3)}},
        // A plate: a pale cream panel, big decay, the colour of the tail below.
        {"reverb", "Sonora Reverb", "SN-AULA", "PLATE & CHAMBER", 0xffd9d3c2, 0xffc7c0ad, 0xff2a2c2e, "grain", 3,
         "fluted", false,
         {big("predelay", "PRE-DELAY"), big("decay", "DECAY"), big("size", "SIZE"), big("diffusion", "DIFFUSION"),
          big("mix", "MIX"), small("low_ratio", "LOW DECAY"), small("low_freq", "LOW X-OVER"),
          small("high_ratio", "HIGH DECAY"), small("high_freq", "HIGH X-OVER"), small("low_cut", "LOW CUT"),
          small("high_cut", "HIGH CUT"), small("width", "WIDTH"), toggle("freeze", "FREEZE")}},
        // A valve line stage: wrinkle black, cream pointers, two rotary switches.
        {"saturator", "Sonora Saturator", "SN-BRASA", "VALVE SATURATOR", 0xff2b2523, 0xff1d1918, 0xfff0e3c4, "hammer",
         2, "pointer", false,
         {big("drive", "DRIVE"), big("tone", "TONE", {"-12", "-6", "0", "+6", "+12"}), big("mix", "MIX"),
          big("output", "OUTPUT", {"-24", "-12", "0", "+12"}), small("focus", "FOCUS"),
          select("shape", "SHAPE", {"SOFT", "WARM", "HARD"}), select("mode", "MODE", {"SAT", "EXC"})}},
        // A mastering limiter: silver, a meter, three knobs.
        {"limiter", "Sonora Limiter", "SN-TETO", "PEAK LIMITER", 0xffd2d4d7, 0xffb9bcc0, 0xff26282a, "brushed", 2,
         "knurled", true,
         {big("input", "INPUT", {"0", "+6", "+12", "+18", "+24"}), big("ceiling", "CEILING", {"-12", "-9", "-6", "-3", "0"}),
          big("release", "RELEASE"), small("lookahead", "LOOK-AHEAD"), toggle("true_peak", "TRUE PEAK"),
          select("link", "CHANNELS", {"DUAL", "LINK"})}},
        // A tape echo: sage green, chicken-head pointers, a note dial a side.
        {"delay", "Sonora Delay", "SN-ECO", "TAPE ECHO", 0xff8fa08c, 0xff7a8b78, 0xff1f2420, "grain", 4, "pointer",
         false,
         {notes("note_l", "NOTE LEFT"), big("time_l", "TIME LEFT"), big("feedback", "REPEATS"), big("mix", "MIX"),
          big("time_r", "TIME RIGHT"), notes("note_r", "NOTE RIGHT"),
          small("tempo", "TEMPO", 2), small("hpf", "LOW CUT", 2), small("lpf", "HIGH CUT", 2), toggle("sync", "SYNC", 2),
          toggle("link", "LINK", 2), toggle("pingpong", "PING-PONG", 2)}},
        // A console gate: black, a meter, timing below.
        {"gate", "Sonora Gate", "SN-PORTA", "NOISE GATE", 0xff24272b, 0xff17191c, 0xffe6e8ea, "paint", 3, "knurled",
         true,
         {big("threshold", "THRESHOLD", {"-80", "-60", "-40", "-20", "0"}), big("range", "RANGE", {"-80", "-60", "-40", "-20", "0"}),
          big("attack", "ATTACK"), big("hold", "HOLD"), big("release", "RELEASE"), small("ratio", "RATIO"),
          small("knee", "KNEE"), small("hysteresis", "HYST"), small("key_hpf_freq", "KEY HPF"),
          small("key_lpf_freq", "KEY LPF"), small("link", "LINK"),
          toggle("key_hpf_on", "HPF", 2), toggle("key_lpf_on", "LPF", 2), toggle("external_sc", "EXT KEY", 2),
          toggle("listen", "LISTEN", 2), select("mode", "MODE", {"GATE", "EXP"}, 2)}},
        // A de-esser: blue-grey, frequency first.
        {"deesser", "Sonora De-esser", "SN-SIBILA", "DE-ESSER", 0xff4a5a6b, 0xff3b4958, 0xffeef1f4, "paint", 2,
         "knurled", true,
         {big("frequency", "FREQUENCY"), big("threshold", "THRESHOLD", {"-60", "-40", "-20", "0"}),
          big("range", "RANGE", {"0", "10", "20", "30", "40"}), small("q", "WIDTH"), small("ratio", "RATIO"),
          small("knee", "KNEE"), small("attack", "ATTACK"), small("release", "RELEASE"), small("link", "LINK"),
          small("output", "OUTPUT"), toggle("listen", "LISTEN"),
          select("mode", "MODE", {"BAND", "WIDE"})}},
        // An amplifier head: tolex black with a gold strip, chicken heads.
        {"amp", "Sonora Amp", "SN-CHAMA", "AMPLIFIER", 0xff8c7440, 0xff735e31, 0xff17130c, "brushed", 2, "pointer",
         false,
         {big("input", "INPUT", {"-24", "-12", "0", "+12", "+24"}), big("output", "OUTPUT", {"-24", "-12", "0", "+12"}),
          small("mix", "MIX"), toggle("normalise", "NORMALISE")}},
        // A cabinet's panel: oxblood, two controls and two switches.
        {"cab", "Sonora Cabinet", "SN-CAIXA", "SPEAKER CABINET", 0xff5a2a2a, 0xff431f1f, 0xfff0e3c4, "hammer", 2,
         "fluted", false,
         {big("output", "OUTPUT", {"-24", "-12", "0", "+12"}), small("mix", "MIX"), toggle("trim", "TRIM"),
          toggle("normalise", "NORMALISE")}},
    };
    return all;
}

}  // namespace sonora::ui
