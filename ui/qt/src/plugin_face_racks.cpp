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
// A knob's printed scale is the parameter's own numbers, true at every mark.
// A table writes the marks of a linear range; a knob it writes none for (every
// logarithmic one: attack, release, ratio, a frequency) gets the values its
// travel really passes through, worked out from the plug-in's own range and
// taper (plugin_face_marks.h). The value it stands at, with its unit, is
// printed beside every knob (FaceplateRack.qml, faceValue_).
#include "plugin_face_rack_parts.h"

namespace sonora::ui {
namespace {

using namespace rackparts;

// The equalizer's bands as its response graph numbers them: the order the
// processor's parameter table first names each (plugins/native/eq/src/eq.cpp).
constexpr int kEqHpf = 1, kEqLpf = 2, kEqLow = 3, kEqHigh = 4, kEqBell1 = 5;

// A control of AS Amp's circuit voices: the capture, VOICE's first position, has none of them.
FaceControl amp_voice(FaceControl c) { return only_among(std::move(c), "voice", {1, 2, 3, 4}); }
// A control of AS Cab's computed cabinets, which a loaded response does not have.
FaceControl cab_ours(FaceControl c) { return only_among(std::move(c), "cabinet", {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11}); }

// The equalizer's second unit (ADR-0396): what a band does besides its curve.
std::vector<FaceBandTab> eq_tabs() {
    return {{kEqHpf, "HP", "High-pass", ""},
            {kEqLow, "LS", "Low shelf", "low_shelf_dyn"},
            {kEqBell1, "B1", "Bell 1", "bell1_dyn"},
            {kEqBell1 + 1, "B2", "Bell 2", "bell2_dyn"},
            {kEqBell1 + 2, "B3", "Bell 3", "bell3_dyn"},
            {kEqBell1 + 3, "B4", "Bell 4", "bell4_dyn"},
            {kEqHigh, "HS", "High shelf", "high_shelf_dyn"},
            {kEqLpf, "LP", "Low-pass", ""}};
}

FaceControl eq_place(int band, const char* key) {
    return banded(band, under(1, select(key, "PLACE", {"ST", "MID", "SIDE"})));
}
FaceControl eq_listen(int band, const char* key) { return banded(band, under(6, toggle(key, "LISTEN"))); }

struct EqBandKeys {
    int band;
    const char *type, *place, *range, *threshold, *attack, *release, *listen;
};

std::vector<FaceControl> eq_detail() {
    // Whole keys, not a prefix and a suffix: FaceControl keeps the pointer.
    static const EqBandKeys bands[] = {
        {kEqLow, "low_shelf_type", "low_shelf_place", "low_shelf_range", "low_shelf_threshold", "low_shelf_attack",
         "low_shelf_release", "low_shelf_listen"},
        {kEqHigh, "high_shelf_type", "high_shelf_place", "high_shelf_range", "high_shelf_threshold",
         "high_shelf_attack", "high_shelf_release", "high_shelf_listen"},
        {kEqBell1, "bell1_type", "bell1_place", "bell1_range", "bell1_threshold", "bell1_attack", "bell1_release",
         "bell1_listen"},
        {kEqBell1 + 1, "bell2_type", "bell2_place", "bell2_range", "bell2_threshold", "bell2_attack", "bell2_release",
         "bell2_listen"},
        {kEqBell1 + 2, "bell3_type", "bell3_place", "bell3_range", "bell3_threshold", "bell3_attack", "bell3_release",
         "bell3_listen"},
        {kEqBell1 + 3, "bell4_type", "bell4_place", "bell4_range", "bell4_threshold", "bell4_attack", "bell4_release",
         "bell4_listen"}};
    std::vector<FaceControl> all = {eq_place(kEqHpf, "hpf_place"), eq_listen(kEqHpf, "hpf_listen"),
                                    eq_place(kEqLpf, "lpf_place"), eq_listen(kEqLpf, "lpf_listen")};
    for (const EqBandKeys& b : bands) {
        all.push_back(banded(b.band, under(0, select(b.type, "TYPE", {"BELL", "LOW", "HIGH", "NOTCH"}))));
        all.push_back(eq_place(b.band, b.place));
        all.push_back(banded(b.band, under(2, small(b.range, "RANGE"))));
        all.push_back(banded(b.band, under(3, small(b.threshold, "THRESHOLD"))));
        all.push_back(banded(b.band, under(4, small(b.attack, "ATTACK"))));
        all.push_back(banded(b.band, under(5, small(b.release, "RELEASE"))));
        all.push_back(eq_listen(b.band, b.listen));
    }
    return all;
}

std::vector<FaceRack> core_racks() {
    return {
        // A bus compressor: charcoal panel, a meter, a row of stepped-looking knobs.
        {"compressor", "AS Compressor", "AS Compressor", "COMPRESSOR", 0xff3a3d42, 0xff2a2c30, 0xffe6e8ea, "brushed",
         2, "knurled", true,
         {big("threshold", "THRESHOLD", {"-60", "-40", "-20", "0"}), big("ratio", "RATIO"), big("attack", "ATTACK"),
          big("release", "RELEASE"), big("makeup", "MAKE-UP", {"-12", "0", "+12", "+24"}),
          small("knee", "KNEE"), small("mix", "MIX"), small("sc_hpf_freq", "SC HPF"), small("link", "LINK"),
          toggle("auto_makeup", "AUTO"), toggle("sc_hpf_on", "SC HPF"), toggle("external_sc", "EXT KEY"),
          select("detector", "DETECTOR", {"PEAK", "RMS"})}},
        // A console equalizer, four units high: a column a band, gain over
        // frequency over Q over its switch, the two filters in the outer
        // columns with their slope switches, output and mode in the Q row's ends.
        {"eq", "AS EQ", "AS EQ", "PARAMETRIC EQUALIZER", 0xff2f3a48, 0xff232c38, 0xffe6e8ea, "paint", 4,
         "pointer", false,
         // Every control of a band is lettered in the colour of that band's node on
         // the response graph (kEq*: the node numbers, the order the processor lists
         // its bands in), so a column and its point on the curve read as one.
         {banded(kEqHpf, big("hpf_freq", "HIGH-PASS")), banded(kEqLow, big("low_shelf_gain", "LOW", gain24())),
          banded(kEqBell1, big("bell1_gain", "BELL 1", gain24())), banded(kEqBell1 + 1, big("bell2_gain", "BELL 2", gain24())),
          banded(kEqBell1 + 2, big("bell3_gain", "BELL 3", gain24())), banded(kEqBell1 + 3, big("bell4_gain", "BELL 4", gain24())),
          banded(kEqHigh, big("high_shelf_gain", "HIGH", gain24())), banded(kEqLpf, big("lpf_freq", "LOW-PASS")),
          banded(kEqHpf, select("hpf_slope", "dB / OCT", slopes())), banded(kEqLow, small("low_shelf_freq", "FREQ")),
          banded(kEqBell1, small("bell1_freq", "FREQ")), banded(kEqBell1 + 1, small("bell2_freq", "FREQ")),
          banded(kEqBell1 + 2, small("bell3_freq", "FREQ")), banded(kEqBell1 + 3, small("bell4_freq", "FREQ")),
          banded(kEqHigh, small("high_shelf_freq", "FREQ")), banded(kEqLpf, select("lpf_slope", "dB / OCT", slopes())),
          small("output", "OUTPUT", 2), banded(kEqLow, small("low_shelf_q", "Q", 2)),
          banded(kEqBell1, small("bell1_q", "Q", 2)), banded(kEqBell1 + 1, small("bell2_q", "Q", 2)),
          banded(kEqBell1 + 2, small("bell3_q", "Q", 2)), banded(kEqBell1 + 3, small("bell4_q", "Q", 2)),
          banded(kEqHigh, small("high_shelf_q", "Q", 2)),
          select("mode", "MODE", {"ZERO LAT", "ANALOG"}, 2),
          banded(kEqHpf, toggle("hpf_on", "IN", 3)), banded(kEqLow, toggle("low_shelf_on", "IN", 3)),
          banded(kEqBell1, toggle("bell1_on", "IN", 3)), banded(kEqBell1 + 1, toggle("bell2_on", "IN", 3)),
          banded(kEqBell1 + 2, toggle("bell3_on", "IN", 3)), banded(kEqBell1 + 3, toggle("bell4_on", "IN", 3)),
          banded(kEqHigh, toggle("high_shelf_on", "IN", 3)), banded(kEqLpf, toggle("lpf_on", "IN", 3))},
         "", "", "", {}, "", eq_tabs(), eq_detail()},
        // A plate: a pale cream panel, big decay, the colour of the tail below.
        {"reverb", "AS Reverb", "AS Reverb", "STUDIO REVERB", 0xffd9d3c2, 0xffc7c0ad, 0xff2a2c2e, "grain", 4,
         "fluted", false,
         {wheel("space", "SPACE", {"CLASSIC", "PLATE", "CHAMBER", "ROOM", "HALL"}),
          big("predelay", "PRE-DELAY"), big("decay", "DECAY"), big("size", "SIZE"), big("diffusion", "DIFFUSION"),
          big("mix", "MIX"), small("low_ratio", "LOW DECAY"), small("low_freq", "LOW X-OVER"),
          small("high_ratio", "HIGH DECAY"), small("high_freq", "HIGH X-OVER"), small("low_cut", "LOW CUT"),
          small("high_cut", "HIGH CUT"), small("width", "WIDTH", 2), small("spread", "SPREAD", 2),
          // Classic has the seven taps these two set; the spaces have their own.
          only_among(small("early", "EARLY", 2), "space", {0}),
          only_among(select("early_pattern", "EARLY TIMES", {"FIXED", "SIZE"}, 2), "space", {0}),
          // The lines of Classic stand still.
          only_among(small("motion", "MOTION", 2), "space", {1, 2, 3, 4}), toggle("freeze", "FREEZE", 2)}},
        // A spring tank: brown leatherette, cream lettering, chicken heads. The
        // amp tank has one pickup, so WIDTH is the studio pair's alone.
        {"spring", "AS Spring", "AS Spring", "SPRING REVERB", 0xff5b4632, 0xff443425, 0xfff2e6c9, "grain", 3,
         "pointer", true,
         {big("decay", "DECAY"), big("bass", "BASS", {"-12", "-6", "0", "+6", "+12"}),
          big("treble", "TREBLE", {"-12", "-6", "0", "+6", "+12"}), big("mix", "MIX"),
          select("tank", "TANK", {"STUDIO", "AMP"}), small("predelay", "PRE-DELAY"), small("low_cut", "LOW CUT"),
          only_among(small("width", "WIDTH"), "tank", {0}), toggle("limiter", "LIMITER")}},
        // A valve line stage: wrinkle black, cream pointers, two rotary switches.
        {"saturator", "AS Saturator", "AS Saturator", "SATURATOR / EXCITER", 0xff2b2523, 0xff1d1918, 0xfff0e3c4, "hammer",
         2, "pointer", false,
         {big("drive", "DRIVE"), big("tone", "TONE", {"-12", "-6", "0", "+6", "+12"}), big("mix", "MIX"),
          big("output", "OUTPUT", {"-24", "-12", "0", "+12"}),
          // The split frequency exists only in the exciter.
          only_when(small("focus", "FOCUS"), "mode", 1), toggle("level_match", "LEVEL MATCH"),
          select("shape", "SHAPE", {"SOFT", "WARM", "HARD"}), select("mode", "MODE", {"SAT", "EXC"})}},
        // A mastering limiter: silver, a meter, three knobs.
        {"limiter", "AS Limiter", "AS Limiter", "PEAK LIMITER", 0xffd2d4d7, 0xffb9bcc0, 0xff26282a, "brushed", 2,
         "knurled", true,
         {big("input", "INPUT", {"0", "+6", "+12", "+18", "+24"}), big("ceiling", "CEILING", {"-12", "-9", "-6", "-3", "0"}),
          big("release", "RELEASE"), small("lookahead", "LOOK-AHEAD"),
          // Acts with and without the look-ahead since the instant limiter listens
          // between the samples too (limiter_instant.h).
          toggle("true_peak", "TRUE PEAK"),
          select("link", "CHANNELS", {"DUAL", "LINK"})}},
        // A console gate: black, a meter, timing below.
        {"gate", "AS Gate", "AS Gate", "NOISE GATE", 0xff24272b, 0xff17191c, 0xffe6e8ea, "paint", 3, "knurled",
         true,
         {big("threshold", "THRESHOLD", {"-80", "-60", "-40", "-20", "0"}), big("range", "RANGE", {"-80", "-60", "-40", "-20", "0"}),
          big("attack", "ATTACK"),
          // Hold and hysteresis belong to the gate, ratio and knee to the expander
          // (gate.cpp): each pair is drawn only in the mode that reads it.
          only_when(big("hold", "HOLD"), "mode", 0), big("release", "RELEASE"),
          only_when(small("ratio", "RATIO"), "mode", 1), only_when(small("knee", "KNEE"), "mode", 1),
          only_when(small("hysteresis", "HYST"), "mode", 0), small("key_hpf_freq", "KEY HPF"),
          small("key_lpf_freq", "KEY LPF"), small("link", "LINK"),
          toggle("key_hpf_on", "HPF", 2), toggle("key_lpf_on", "LPF", 2), toggle("external_sc", "EXT KEY", 2),
          toggle("listen", "LISTEN", 2), select("mode", "MODE", {"GATE", "EXP"}, 2)}},
        // A de-esser: blue-grey, frequency first. SENSITIVITY and THRESHOLD share
        // a place: each is drawn with the detection it belongs to (ADR-0390).
        // Width, ratio, knee, attack and link are in the list beside the panel.
        {"deesser", "AS De-esser", "AS De-esser", "DE-ESSER", 0xff4a5a6b, 0xff3b4958, 0xffeef1f4, "paint", 2,
         "knurled", true,
         {big("frequency", "FREQUENCY"),
          only_when(inverted(big("sensitivity", "SENSITIVITY", {"0", "-10", "-20", "-30"})), "detect", 1),
          only_when(under(1, big("threshold", "THRESHOLD", {"-60", "-40", "-20", "0"})), "detect", 0),
          big("range", "RANGE", {"0", "10", "20", "30", "40"}), small("release", "RELEASE"), small("output", "OUTPUT"),
          select("detect", "DETECT", {"ABS", "REL"}), select("mode", "MODE", {"BAND", "WIDE"}),
          // Wide turns the whole signal down: there is no filter to choose.
          only_when(select("shape", "CUT", {"BELL", "SHELF"}), "mode", 0),
          toggle("listen", "LISTEN KEY"), toggle("listen_removed", "LISTEN CUT")},
         "", "", "", {}, "sibilance"},
        // An amplifier head: tolex black with a gold strip, chicken heads. With VOICE at
        // CAPTURE only what the capture has is drawn; its loudness trim is no voice's.
        {"amp", "AS Amp", "AS Amp", "AMPLIFIER", 0xff8c7440, 0xff735e31, 0xff17130c, "brushed", 4, "pointer",
         false,
         // VOICE is drawn as a list, not a dial (FaceHeadPartsVoiceList.qml).
         {wheel("voice", "VOICE", {"Capture", "Glass", "Tweed", "Crown", "Molten", "Razor", "Brass", "Crown head",
                                   "Anvil", "Chime", "Bulwark", "Forge", "Ember", "Apex"}), amp_voice(big("gain", "GAIN")),
          amp_voice(big("bass", "BASS")), amp_voice(big("middle", "MIDDLE")), amp_voice(big("treble", "TREBLE")),
          amp_voice(big("master", "MASTER")), small("input", "INPUT"), amp_voice(small("gate", "GATE")),
          amp_voice(small("tight", "TIGHT")), amp_voice(small("presence", "PRESENCE")),
          amp_voice(small("depth", "DEPTH")), amp_voice(small("sag", "SAG")), small("mix", "MIX"),
          small("output", "OUTPUT"), amp_voice(toggle("bright", "BRIGHT", 2)),
          only_when(toggle("normalise", "NORMALISE", 2), "voice", 0), toggle("head_on", "HEAD", 2)},
         "", "", "", {}, "", {}, {}, "", "",
         // From RAZOR on, the head's own panel; with HEAD off, for every voice.
         "heads", "voice", 5,
         {"channel", "gain_2", "bass_2", "middle_2", "treble_2", "presence_2", "master_2", "gain_3", "bass_3",
          "middle_3", "treble_3", "presence_3", "master_3", "cut", "crunch", "cascade", "boost", "notch", "mode",
          "rectifier", "tubes", "power", "cab", "cab_shape", "cab_speaker", "cab_mic", "cab_position",
          "cab_distance", "cab_mic_on", "cab_box", "cab_low_cut", "cab_high_cut", "cab_trim", "cab_normalise"}},
        // A cabinet's panel: oxblood. At OWN it plays the loaded response, or the built-in one.
        {"cab", "AS Cab", "AS Cab", "SPEAKER CABINET", 0xff5a2a2a, 0xff431f1f, 0xfff0e3c4, "hammer", 3,
         "fluted", false,
         {wheel("cabinet", "CABINET", {"OWN", "1X12", "2X12", "4X10", "4X12 V", "4X12 M", "8X10", "SLANT", "STRAIGHT", "OVERSIZE",
                                       "COMBO", "2X12 C"}),
          cab_ours(select("mic", "MICROPHONE", {"DYN", "RIB", "LARGE", "COND"}, 0)),
          cab_ours(select("position", "POSITION", {"CAP", "EDGE", "CONE", "MID", "SURR"}, 0)),
          big("output", "OUTPUT", {"-24", "-12", "0", "+12"}), small("low_cut", "LOW CUT"),
          small("high_cut", "HIGH CUT"), small("mix", "MIX"), only_when(toggle("trim", "TRIM"), "cabinet", 0),
          only_when(toggle("normalise", "NORMALISE"), "cabinet", 0)},
         "", "", "", {}, "", {}, {}, "", "",
         // With a cabinet, its front, speakers, microphone and curve.
         "cabs", "cabinet", 1, {"speaker", "distance"}},
    };
}
}  // namespace

const std::vector<FaceRack>& face_racks() {
    static const std::vector<FaceRack> all = [] {
        std::vector<FaceRack> v = core_racks();
        for (FaceRack& r : more_racks()) v.push_back(std::move(r));
        for (FaceRack& r : rest_racks()) v.push_back(std::move(r));
        return v;
    }();
    return all;
}

}  // namespace sonora::ui
