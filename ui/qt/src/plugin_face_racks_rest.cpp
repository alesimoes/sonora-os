// SPDX-License-Identifier: GPL-3.0-or-later
//
// The third table of rack faceplates (see plugin_face_racks.cpp): the units
// that also have an editor of their own (mastering, multiband, tone match,
// finishers, tuner, tonal trim, mix bus). The faceplate carries the controls
// a hand reaches for; every other parameter stays in the generic list below
// it. Our own names, no brand.
#include "plugin_face_rack_parts.h"

namespace sonora::ui {

using namespace rackparts;

std::vector<FaceRack> rest_racks() {
    const Marks db24 = {"-24", "-12", "0", "+12", "+24"};
    const Marks db9 = {"-9", "-6", "-3", "0", "+3", "+6", "+9"};
    const Marks pct200 = {"0", "50", "100", "150", "200"};
    const Marks thr60 = {"-60", "-40", "-20", "0"};
    const Marks makeup36 = {"-12", "0", "+12", "+24"};
    const Marks profiles_master = {"BALANCED", "WARM", "BRIGHT", "ACOUSTIC", "ELECTRONIC", "ROCK"};
    return {
        // The mastering console: four units. A column a band: each tone band is named
        // with where it works (the shelves' fixed corners, the mids' sweep under
        // their own gain) and lettered in one colour, so no two knobs read alike.
        // The two mid frequencies used to be two knobs both called FREQ, spread
        // along a row that did not line up with the bands above it.
        {"mastering", "AS Mastering Console", "AS Mastering Console", "MASTERING CONSOLE", 0xff2c3138, 0xff1f2328, 0xffe6e8ea,
         "brushed", 4, "knurled", false,
         {banded(1, big("low_gain", "LOW 100 Hz", db9)), banded(2, big("lowmid_gain", "LOW-MID", db9)),
          banded(3, big("highmid_gain", "HIGH-MID", db9)), banded(4, big("high_gain", "HIGH 10 kHz", db9)),
          big("comp_threshold", "THRESHOLD", {"-40", "-30", "-20", "-10", "0"}),
          big("ceiling", "CEILING", {"-6", "-4", "-2", "0"}),
          under(1, banded(2, small("lowmid_freq", "80 Hz - 1 kHz"))),
          under(2, banded(3, small("highmid_freq", "1 - 8 kHz"))),
          under(4, small("comp_ratio", "RATIO")), under(5, small("limit_release", "LIM REL")),
          small("comp_attack", "ATTACK", 2), small("comp_release", "RELEASE", 2), small("comp_mix", "COMP MIX", 2),
          small("sat_drive", "DRIVE", 2), small("sat_mix", "SATURATION", 2),
          small("width", "WIDTH", 2), small("gain", "GAIN", 2), small("target_lufs", "TARGET", 2),
          toggle("auto_level", "AUTO LEVEL", 3), select("latency", "LATENCY", {"ZERO", "TRUE PEAK"}, 3)}},
        // A four-band dynamics unit: two columns a band, lettered in the band's
        // colour on the crossover strip. Threshold and make-up on top, the only
        // two in dB (both knobs were read as a gain while the threshold was
        // lettered BAND 1 and the make-up had no scale: its 0 is a third of the
        // way up, so straight up is +6 dB). Band 4 and its crossover answer with
        // 4 bands only.
        {"multiband", "AS Multiband", "AS Multiband", "MULTIBAND DYNAMICS", 0xff343b33, 0xff262c25, 0xffe6ece4,
         "paint", 4, "knurled", false,
         {banded(1, big("b1_threshold", "1 THRESH", thr60)),
          banded(1, big("b1_makeup", "1 MAKE-UP", makeup36)),
          banded(2, big("b2_threshold", "2 THRESH", thr60)),
          banded(2, big("b2_makeup", "2 MAKE-UP", makeup36)),
          banded(3, big("b3_threshold", "3 THRESH", thr60)),
          banded(3, big("b3_makeup", "3 MAKE-UP", makeup36)),
          banded(4, only_when(big("b4_threshold", "4 THRESH", thr60), "bands", 1)),
          banded(4, only_when(big("b4_makeup", "4 MAKE-UP", makeup36), "bands", 1)),
          banded(1, small("b1_ratio", "RATIO")),
          banded(1, small("b1_attack", "ATTACK")),
          banded(2, small("b2_ratio", "RATIO")),
          banded(2, small("b2_attack", "ATTACK")),
          banded(3, small("b3_ratio", "RATIO")),
          banded(3, small("b3_attack", "ATTACK")),
          banded(4, only_when(small("b4_ratio", "RATIO"), "bands", 1)),
          banded(4, only_when(small("b4_attack", "ATTACK"), "bands", 1)),
          banded(1, small("b1_release", "RELEASE", 2)),
          small("x1", "X-OVER 1", 2),
          banded(2, small("b2_release", "RELEASE", 2)),
          small("x2", "X-OVER 2", 2),
          banded(3, small("b3_release", "RELEASE", 2)),
          only_when(small("x3", "X-OVER 3", 2), "bands", 1),
          banded(4, only_when(small("b4_release", "RELEASE", 2), "bands", 1)),
          small("out_gain", "OUTPUT", 2),
          banded(1, toggle("b1_solo", "SOLO", 3)),
          banded(1, toggle("b1_bypass", "BYPASS", 3)),
          banded(2, toggle("b2_solo", "SOLO", 3)),
          banded(2, toggle("b2_bypass", "BYPASS", 3)),
          banded(3, toggle("b3_solo", "SOLO", 3)),
          banded(3, toggle("b3_bypass", "BYPASS", 3)),
          banded(4, only_when(toggle("b4_solo", "SOLO", 3), "bands", 1)),
          banded(4, only_when(toggle("b4_bypass", "BYPASS", 3), "bands", 1))}},
        // The mix bus compressor: glue grey, a meter, ratio on a switch.
        {"mixbus", "AS Bus Compressor", "AS Bus Compressor", "MIX BUS COMPRESSOR", 0xff5b6068, 0xff464a51, 0xffeceef0, "brushed", 3,
         "knurled", true,
         {big("threshold", "THRESHOLD", {"-40", "-30", "-20", "-10", "0"}), big("attack", "ATTACK"),
          big("release", "RELEASE"), big("makeup", "MAKE-UP", {"-6", "0", "+6", "+12", "+18"}),
          small("knee", "KNEE"), small("mix", "MIX"), small("width", "WIDTH"), small("colour", "COLOUR"),
          small("sag", "SAG"), small("sc_hpf_freq", "SC HPF"), toggle("auto_release", "AUTO REL"),
          toggle("sc_hpf_on", "SC HPF"), select("ratio", "RATIO", {"1.5", "2", "4", "10"})}},
        // Tone match for a guitar: ink blue, the four-band trim under the in and out.
        {"tonematch", "AS Tone Match", "AS Tone Match", "TONE MATCH", 0xff2f4252, 0xff233140, 0xffe6edf2, "paint", 3,
         "pointer", false,
         {big("input_db", "INPUT", db24), big("output_db", "OUTPUT", {"-24", "-12", "0", "+12"}), big("mix", "MIX"),
          small("eq_low_db", "LOW"), small("eq_low_mid_db", "LOW-MID"), small("eq_high_mid_db", "HIGH-MID"),
          small("eq_high_db", "HIGH"), small("gate_threshold_db", "GATE"), toggle("cab_ir", "CAB IR"),
          select("model_variant", "MODEL", {"AUTO", "MODEL", "ECO"})},
         "", "", "", {}, "", {}, {}, "no_model", "NO MODEL: open Tone Match to make one"},
        // Tone match for drums: a full channel strip, gate, shaper, compressor, equalizer, voice blend.
        {"tonematch_drum", "AS Drum Match", "AS Drum Match", "DRUM TONE MATCH", 0xff4b3a30, 0xff382b23, 0xfff0e3d4,
         "hammer", 4, "knurled", false,
         {big("input_db", "INPUT", db24), big("shape_amount", "SHAPE"), big("sat_drive_db", "DRIVE", {"0", "12", "24", "36"}),
          big("output_db", "OUTPUT", {"-24", "-12", "0", "+12"}), big("mix", "MIX"),
          small("gate_threshold_db", "GATE"), small("gate_range_db", "RANGE"), small("gate_release_ms", "G REL"),
          small("transient_attack_db", "ATTACK"), small("transient_sustain_db", "SUSTAIN"),
          small("comp_threshold_db", "THRESH"), small("comp_ratio", "RATIO"), small("comp_attack_ms", "C ATK"),
          small("comp_release_ms", "C REL", 2), small("eq1_gain_db", "EQ 1", 2), small("eq2_gain_db", "EQ 2", 2),
          small("eq3_gain_db", "EQ 3", 2), small("eq4_gain_db", "EQ 4", 2), small("voice_blend", "BLEND", 2),
          small("voice_sensitivity", "SENS", 2), small("voice_delay_ms", "DELAY", 2),
          small("eq1_freq_hz", "FREQ 1", 3), small("eq2_freq_hz", "FREQ 2", 3), small("eq3_freq_hz", "FREQ 3", 3),
          small("eq4_freq_hz", "FREQ 4", 3), toggle("voice_polarity", "POLARITY", 3), toggle("aligned", "ALIGNED", 3),
          select("timbre_variant", "TIMBRE", {"1", "2", "3", "4"}, 3)}},
        // A tonal trim: paper white. Two modes that read different controls
        // (processor.cpp, render() and render_match()), so each mode draws only
        // its own, on the same places: Match's knobs stand where the adaptive
        // ones do. MODE and LEVEL MATCH act in both. In Match only the File
        // target means anything and the reference box under the panel picks it,
        // so the TARGET wheel goes; the band is the role's unless MATCH BAND is
        // Mix, so ROLE goes with it.
        {"tonaltrim", "AS Tonal Trim", "AS Tonal Trim", "TONAL TRIM", 0xffdcd9cf, 0xffc4c1b7, 0xff25272a, "grain", 3,
         "fluted", false,
         {only_when(big("depth", "AMOUNT"), "mode", 0), only_when(big("low", "LOW CUT"), "mode", 0),
          only_when(big("high", "HIGH CUT"), "mode", 0), under(0, only_when(big("match_depth", "AMOUNT"), "mode", 1)),
          under(1, only_when(big("match_low", "LOW CUT"), "mode", 1)),
          under(2, only_when(big("match_high", "HIGH CUT"), "mode", 1)),
          adv(only_when(big("range", "RANGE"), "mode", 0)), adv(only_when(big("speed", "SPEED"), "mode", 0)),
          adv(only_when(big("tonal", "TONAL / PEAKS"), "mode", 0)),
          adv(only_when(wheel("target", "TARGET", {"NEUTRAL", "WARM", "OPEN", "FILE"}), "mode", 0)),
          adv(select("mode", "MODE", {"ADAPTIVE", "MATCH"})),
          adv(only_when(select("stereo", "STEREO", {"LINKED", "M/S"}), "mode", 0)),
          adv(toggle("match", "LEVEL MATCH")),
          adv(only_when(big("match_range", "MATCH RANGE"), "mode", 1)),
          adv(only_when(big("match_average", "MATCH AVERAGE"), "mode", 1)),
          adv(only_among(only_when(wheel("role", "ROLE", {"NONE", "GUITAR", "BASS", "KICK", "SNARE", "TOMS",
                                                          "OVERHEADS", "VOCAL", "KEYS", "MIX"}),
                                    "mode", 1),
                         "match_band", {0})),
          adv(only_when(select("match_band", "MATCH BAND", {"GUITAR", "MIX"}), "mode", 1)),
          adv(only_when(toggle("match_lock", "LOCK"), "mode", 1))},
         "", "", "",
         // How a session from before 2026-12-27 keeps its level, and the count of
         // Learn presses (the button is on the trim panel): state, not controls.
         {"match_level", "match_take"}},
        // A pitch corrector: deep green, the key and scale on rotary switches.
        {"tuner", "AS Tuner", "AS Tuner", "PITCH CORRECTOR", 0xff2f5a45, 0xff234434, 0xffe9f2ec, "paint", 3,
         "pointer", false,
         {big("speed", "RETUNE", {"0", "100", "200", "300", "400"}), big("amount", "AMOUNT"),
          wheel("key", "KEY", {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"}),
          wheel("scale", "SCALE", {"CHROM", "MAJOR", "MINOR", "HARM", "MAJ PENT", "MIN PENT"}),
          // Under RETUNE and AMOUNT: the right half of the row is the display's.
          under(0, small("reference", "A4 REF", 1)), under(1, select("range", "VOICE", {"LOW", "MID", "HIGH"}, 1))},
         "", "", "tuner"},
        // The master finisher: warm graphite, the profile on a switch, a ceiling.
        {"finisher", "AS Finisher", "AS Finisher", "MASTER FINISHER", 0xff3b3631, 0xff2b2723, 0xfff0e8dc, "brushed", 4,
         "knurled", false,
         {big("depth", "AMOUNT"), wheel("profile", "STYLE", profiles_master),
          select("target", "TARGET", {"PROFILE", "FILE"}),
          // The Loudness stage answers to Modern only (ADR-0356 section 16),
          // which Analyze sets on the master.
          only_when(big("loud", "LOUDNESS"), "engine", 1),
          adv(big("range", "RANGE")), adv(big("speed", "SPEED")), adv(big("open", "OPEN")),
          adv(big("dynamics", "DYNAMICS")), adv(small("low", "LOW LIMIT")), adv(small("high", "HIGH LIMIT")),
          adv(small("width", "WIDTH")), adv(small("ambience", "AMBIENCE")), adv(small("balance", "BALANCE")),
          // The input's high-pass, next to the balance (ADR-0356 section 10).
          adv(toggle("low_cut", "LOW CUT")), adv(small("low_cut_hz", "LOW CUT Hz")),
          // Two level matches, two names (ADR-0356 decision 7): the A/B button's
          // and the running one. The ceiling reads in dBTP, true peak.
          adv(toggle("match", "A/B MATCH", 2)), adv(toggle("level_match", "LEVEL MATCH", 2)),
          adv(toggle("guard", "CEILING", 2)), adv(small("ceiling_dbtp", "CEILING dBTP", 2)),
          adv(select("engine", "ENGINE", {"CLASSIC", "MODERN"}, 2)),
          // The broad tone tilt (signed, 0 at the top) and the level trim,
          // Modern only too (ADR-0356 section 17).
          adv(only_when(small("tilt", "TILT", 2), "engine", 1)),
          adv(only_when(small("trim", "LEVEL", 2), "engine", 1))},
         "", "", "",
         // The sample-peak ceiling CEILING dBTP replaced (ADR-0356 decision 12): the id
         // stays for old states and nothing reads it. "hold" is the count of Analyze
         // presses, the button on the trim panel.
         {"ceiling", "hold"}},
        // The track finisher: the same hand on a single track.
        {"finisher_track", "AS Track Finisher", "AS Track Finisher", "TRACK FINISHER", 0xff5c5348, 0xff47403a, 0xfff2ece2,
         "grain", 3, "knurled", false,
         {big("depth", "AMOUNT"),
          wheel("profile", "STYLE", {"VOCAL", "E-GUITAR", "A-GUITAR", "BASS", "DRUMS", "KEYS", "STRINGS"}),
          select("target", "TARGET", {"PROFILE", "FILE"}),
          adv(big("range", "RANGE")), adv(big("speed", "SPEED")), adv(big("open", "OPEN")),
          adv(big("dynamics", "DYNAMICS")), adv(small("low", "LOW LIMIT")), adv(small("high", "HIGH LIMIT")),
          adv(toggle("low_cut", "LOW CUT")), adv(small("low_cut_hz", "LOW CUT Hz")),
          adv(toggle("match", "A/B MATCH")), adv(toggle("level_match", "LEVEL MATCH")),
          // The engine: Classic is the frozen sound (an old session, the port
          // default), Modern the parallel paths. The four macros answer to Modern
          // only (0 to 200 %).
          adv(select("engine", "ENGINE", {"CLASSIC", "MODERN"}, 2)),
          // A macro scales the parallel paths of the role in use, so it is listed only
          // on a role that has a path for it (steps of `role`: 1 Vocal lead, 2 Vocal
          // backs, 3 Bass, 5 Snare, 7 Drum bus, 17 Vocal bus). The processor's own test
          // holds this table against its data (finisher/tests/test_controls_answer.cpp).
          adv(only_among(only_when(small("body", "BODY", 2), "engine", 1), "role", {3})),
          adv(only_among(only_when(small("bite", "BITE", 2), "engine", 1), "role", {3, 5})),
          adv(only_among(only_when(small("smash", "SMASH", 2), "engine", 1), "role", {1, 2, 7, 17})),
          adv(only_among(only_when(small("space", "SPACE", 2), "engine", 1), "role", {5}))},
         "", "", "", {"hold"}},
        // A sub-harmonic synthesiser: charcoal and violet, a readout of the note it follows.
        {"sub", "AS Sub", "AS Sub", "SUB HARMONIC SYNTH", 0xff23232a, 0xff191920, 0xffe9e2cf, "paint", 2, "knurled",
         false,
         {big("amount", "AMOUNT", {"-24", "-18", "-12", "-6", "0", "+6"}), big("lowpass", "LOW-PASS"),
          select("mode", "MODE", {"BASS", "KICK"}), only_when(select("range", "RANGE", {"TIGHT", "NORMAL", "WIDE"}), "mode", 0),
          only_when(small("kick_freq", "KICK TUNE"), "mode", 1), only_when(small("kick_decay", "DECAY"), "mode", 1),
          small("mix", "MIX"), toggle("listen", "LISTEN")},
         "track_hz", "sub_db"},
        // A peak clipper: black anodised, safety orange, the gain reduction on the needle.
        {"clip", "AS Clip", "AS Clip", "PEAK CLIPPER", 0xff141414, 0xff0d0d0d, 0xfff2f2f2, "brushed", 2, "knurled",
         true,
         {big("input", "INPUT", {"0", "+6", "+12", "+18"}), big("ceiling", "CEILING", {"-12", "-9", "-6", "-3", "0"}),
          big("softness", "SOFTNESS", {"0", "25", "50", "75", "100"}), small("output", "OUTPUT"),
          select("quality", "QUALITY", {"ECO 2X", "STD 4X", "HIGH 8X", "OFF"}), toggle("link", "LINK"),
          toggle("match", "MATCH"), toggle("delta", "DELTA")}},
        // A fixed-band equaliser with an air shelf: midnight blue, one knob a band
        // across the top, under them the two Q laws, the output and, under AIR,
        // the switch that picks its corner. A Q knob is drawn only on Manual.
        {"air", "AS Air", "AS Air", "AIR BAND EQUALISER", 0xff1f3158, 0xff15213d, 0xffeef2f8, "brushed", 3,
         "knurled", false,
         {big("g10", "10 Hz", {"-4.5", "0", "+5", "+10", "+15"}), big("g40", "40 Hz", {"-4.5", "0", "+5", "+10", "+15"}),
          big("g160", "160 Hz", {"-4.5", "0", "+5", "+10", "+15"}),
          big("g650", "650 Hz", {"-4.5", "0", "+5", "+10", "+15"}),
          big("g2k5", "2.5 kHz", {"-4.5", "0", "+5", "+10", "+15"}), big("g_air", "AIR", {"0", "+5", "+10", "+15"}),
          select("low_q_law", "LOW Q LAW", {"CLASSIC", "MANUAL"}), only_when(small("low_q", "LOW Q"), "low_q_law", 1),
          small("output", "OUTPUT"), select("high_q_law", "HIGH Q LAW", {"CLASSIC", "MANUAL"}),
          only_when(small("high_q", "HIGH Q"), "high_q_law", 1),
          wheel("air_freq", "AIR FREQ", {"2.5k", "5k", "10k", "15k", "20k", "40k"}, 1)}},
    };
}

}  // namespace sonora::ui
