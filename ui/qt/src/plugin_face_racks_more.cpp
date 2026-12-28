// SPDX-License-Identifier: GPL-3.0-or-later
//
// The second table of rack faceplates (see plugin_face_racks.cpp): the
// modulation, tone, dynamics and utility processors that had only the generic
// panel. Same rules: our own names, each taking after a kind of hardware in
// panel colour, finish and knob style, drawn from the shared parts. A
// knob with no marks here is printed with its parameter's own values
// (plugin_face_marks.h).
#include "plugin_face_rack_parts.h"

namespace sonora::ui {

using namespace rackparts;

std::vector<FaceRack> more_racks() {
    const Marks db12 = {"-12", "-6", "0", "+6", "+12"};
    const Marks out24 = {"-24", "-12", "0", "+12"};
    const Marks pct200 = {"0", "50", "100", "150", "200"};
    return {
        // A string chorus: deep teal, pointers, a switch for the voices.
        {"chorus", "AS Chorus", "AS Chorus", "STRING CHORUS", 0xff2f6f73, 0xff245558, 0xffeef6f6, "paint", 2,
         "pointer", false,
         {big("rate", "RATE"), big("depth", "DEPTH", {"0", "2.5", "5", "7.5", "10"}), big("delay", "DELAY", {"1", "8", "15", "22", "30"}),
          big("mix", "MIX"), small("spread", "SPREAD"), small("feedback", "FEEDBACK"),
          only_when(small("low_cut", "LOW CUT"), "voicing", 1),
          select("voices", "VOICES", {"1", "2", "3", "4"}), select("shape", "WAVE", {"SINE", "TRI"}),
          select("voicing", "VOICING", {"CLASSIC", "WIDE"})}},
        // A dual detune: a studio rack's midnight blue. The two voices are the big knobs, the
        // stereo and tone work under them.
        {"micro_pitch", "AS Micro Pitch", "AS Micro Pitch", "DUAL DETUNE", 0xff27304a, 0xff1b2236, 0xffdfe6f4, "brushed", 3,
         "knurled", false,
         {big("detune_a", "UP CENTS", {"0", "10", "20", "30", "40", "50"}),
          big("detune_b", "DOWN CENTS", {"0", "10", "20", "30", "40", "50"}),
          big("delay_a", "DELAY UP", {"10", "20", "30", "40", "50", "60"}),
          big("delay_b", "DELAY DOWN", {"10", "20", "30", "40", "50", "60"}), big("mix", "MIX"),
          small("width", "WIDTH"), small("mono_safety", "MONO SAFE"),
          toggle("low_cut_on", "CUT IN"), only_when(small("low_cut", "LOW CUT"), "low_cut_on", 1),
          select("mode", "MODE", {"DETUNE", "DOUBLER"})}},
        // A rotating-speaker cabinet: dark walnut, the rotor switch first under the knobs.
        {"rotary", "AS Rotary", "AS Rotary", "ROTATING SPEAKER", 0xff5a3a22, 0xff432a18, 0xfff2e4c4, "grain", 3,
         "fluted", false,
         {big("balance", "HORN / DRUM", db12), big("distance", "MIC DISTANCE"), big("width", "MIC WIDTH"),
          big("mix", "MIX"), select("speed", "ROTOR", {"SLOW", "FAST", "BRAKE"}), small("ramp", "RAMP TIME"),
          small("output", "OUTPUT")}},
        // A phase shifter: stomp-box orange, the sweep first.
        {"phaser", "AS Phaser", "AS Phaser", "PHASE SHIFTER", 0xffc9741f, 0xffa85d14, 0xff2a1a0a, "hammer", 2,
         "knurled", false,
         {big("rate", "RATE"), big("depth", "DEPTH"), big("freq", "CENTRE"), big("mix", "MIX"),
          small("delay", "DELAY"), small("spread", "SPREAD"), small("feedback", "FEEDBACK"),
          select("mode", "MODE", {"PHASER", "FLANGER"}), select("stages", "STAGES", {"2", "4", "6", "8", "12"}),
          select("shape", "WAVE", {"SINE", "TRI"})}},
        // An amplifier's tremolo: tweed, two big pointers.
        {"tremolo", "AS Tremolo", "AS Tremolo", "TREMOLO / AUTO-PAN", 0xffc3a566, 0xffa88b4f, 0xff2a2113, "grain", 3,
         "pointer", false,
         {only_when(big("rate", "SPEED"), "sync", 0), big("depth", "INTENSITY"), small("spread", "SPREAD"),
          select("mode", "MODE", {"TREM", "PAN"}), select("shape", "WAVE", {"SINE", "TRI", "SQUARE"}),
          toggle("sync", "SYNC"), only_when(small("tempo", "BPM"), "sync", 1),
          // The note dial stands where SPEED was: one or the other is live.
          under(0, only_when(notes("note", "NOTE"), "sync", 1))}},
        // A synthesiser's filter module: black with cream lettering, the cutoff first.
        {"filter", "AS Filter", "AS Filter", "LADDER FILTER", 0xff2a2724, 0xff1a1816, 0xfff1e6c8, "brushed", 2,
         "fluted", false,
         {big("cutoff", "CUTOFF"), big("resonance", "RESONANCE"), big("env_amount", "ENV OCTAVES", {"-5", "-2.5", "0", "+2.5", "+5"}),
          small("env_sens", "SENS"), small("drive", "DRIVE"), small("mix", "MIX"), small("output", "OUTPUT"),
          select("poles", "POLES", {"2", "4"}), select("response", "RESPONSE", {"SMOOTH", "FAST"})}},
        // A line transformer: steel blue, drive into the iron.
        {"transformer", "AS Transformer", "AS Transformer", "IRON TRANSFORMER", 0xff4b5f7a, 0xff3a4b61, 0xffeef1f6, "brushed", 2,
         "knurled", false,
         {big("drive", "DRIVE", {"0", "6", "12", "18", "24"}), big("output", "OUTPUT", db12),
          big("mix", "MIX"), select("core", "CORE", {"SMALL", "LINE", "LARGE"}),
          select("knee", "SATURATION", {"HARD", "SOFT"})}},
        // A transient designer: black with a red sustain.
        {"transient", "AS Transient", "AS Transient", "TRANSIENT SHAPER", 0xff2b2b2e, 0xff1b1b1d, 0xfff0d9d4, "paint", 2,
         "knurled", false,
         {big("attack", "ATTACK", {"-15", "-10", "-5", "0", "+5", "+10", "+15"}),
          big("sustain", "SUSTAIN", {"-15", "-10", "-5", "0", "+5", "+10", "+15"}), big("gain", "OUTPUT", db12),
          small("speed", "SPEED"), small("link", "LINK"),
          toggle("level_match", "LEVEL MATCH")}},
        // A tube drive: amber, the glass's own noises on small knobs.
        {"tube", "AS Tube", "AS Tube", "TUBE DRIVE", 0xffb0722a, 0xff8f5b1f, 0xff1f1408, "hammer", 3,
         "pointer", false,
         {big("drive", "DRIVE", {"-12", "0", "+12", "+24", "+36"}), big("output", "OUTPUT", out24), big("mix", "MIX"),
          // Sag is the output stage's supply sag: with IRON at 0 that stage is not run
          // (tube.cpp, level_active(kTransformer)) and the knob moves nothing, so it is
          // drawn only once IRON is off its stop.
          only_from(small("sag", "SAG"), "transformer", 0.0001), small("transformer", "IRON"), small("noise", "NOISE"), small("hum", "HUM"),
          toggle("level_match", "LEVEL MATCH"), toggle("auto_level", "AUTO LEVEL"), select("mains", "MAINS", {"50 Hz", "60 Hz"})}},
        // A digitally controlled compressor: black, four large white knobs in a row, the curve
        // switch and the colour switch under them, a meter.
        {"punch", "AS Punch", "AS Punch", "PUNCH COMPRESSOR", 0xff222224, 0xff121214, 0xffeceae4, "paint", 4,
         "knurled", true,
         {big("input", "INPUT", {"-12", "0", "+12", "+24", "+36"}), big("attack", "ATTACK"), big("release", "RELEASE"),
          big("output", "OUTPUT", {"-24", "-12", "0", "+12", "+24"}),
          wheel("ratio", "RATIO", {"1", "2", "3", "4", "6", "10 OPT", "20", "LIM", "ALL"}, 1),
          select("distortion", "DISTORTION", {"CLEAN", "EVEN", "ODD"}),
          toggle("sc_hpf", "HPF 100 Hz", 2), toggle("link", "LINK", 2), toggle("external_sc", "EXT KEY", 2),
          small("mix", "MIX", 2)}},
        // A variable-mu compressor: cream, a meter, the time constants on a switch.
        {"varimu", "AS-436", "AS-436", "VARI-MU COMPRESSOR", 0xffd8d2bd, 0xffbcb6a1, 0xff26282a, "grain", 3,
         "knurled", true,
         {big("input", "INPUT", {"-12", "0", "+12", "+24"}), big("threshold", "THRESHOLD", {"-50", "-40", "-30", "-20", "-10", "0"}),
          big("output", "OUTPUT", {"-12", "0", "+12", "+24"}),
          wheel("time_constant", "RECOVERY", {"1", "2", "3", "4", "5 PGM", "6 PGM"}),
          small("link", "LINK"), small("iron", "IRON"),
          small("mix", "MIX"), small("sc_hpf_freq", "SC HPF"), toggle("sc_hpf_on", "SC HPF"),
          toggle("external_sc", "EXT KEY")}},
        // A stereo imager: slate, one width a band, the crossovers below.
        {"imager", "AS Imager", "AS Imager", "BAND IMAGER", 0xff3c4650, 0xff2c343c, 0xffe6e8ea, "paint", 2,
         "knurled", false,
         {big("width_low", "LOW WIDTH", pct200), big("width_mid", "MID WIDTH", pct200),
          big("width_high", "HIGH WIDTH", pct200), small("low_xover", "LOW X-OVER"),
          small("high_xover", "HIGH X-OVER"), toggle("mono_safe", "MONO SAFE")},
         "", "", "imager"},
        // A bass-mono strip: dark graphite, the crossover on a big pointer, the curve it draws on the right.
        // IN is the unit's bypass (the panel's own switch), so no toggle of its own.
        {"bass_mono", "AS Bass Mono", "AS Bass Mono", "BASS MONO", 0xff34373a, 0xff232527, 0xffefe4c2, "brushed", 3,
         "pointer", false,
         {big("freq", "MONO BELOW", {"20", "50", "100", "200", "500"}),
          wheel("slope", "FOLD dB/OCT", {"6", "12", "18", "24", "CLEAN"}),
          only_when(toggle("clean_law", "CLEAN ON DIAL", 0), "slope", 4), small("width_low", "LOW WIDTH"),
          small("width_high", "HIGH WIDTH"), toggle("monitor", "LISTEN REMOVED")},
         "", "", "bass_mono"},
        // A utility strip: plain grey, gain and balance, switches for the rest.
        {"utility", "AS Utility", "AS Utility", "GAIN & POLARITY", 0xff8d9094, 0xff777a7e, 0xff1d1f21, "brushed", 2,
         "knurled", false,
         {big("gain", "GAIN", {"-72", "-48", "-24", "0", "+24"}), big("balance", "BALANCE", {"-100", "-50", "0", "+50", "+100"}),
          big("width", "WIDTH", pct200), toggle("polarity_l", "INV L"), toggle("polarity_r", "INV R"),
          toggle("swap", "SWAP"), toggle("mono", "MONO"), toggle("dc_block", "DC BLOCK")}},
        // A resonance suppressor: deep slate blue with ice lettering, the cuts drawn on the right.
        // Three rows: how much, how fast and where, then what is heard.
        {"resonance", "AS Resonance", "AS Resonance", "RESONANCE SUPPRESSOR", 0xff2c4154, 0xff1f2f3e, 0xffe4eef4, "brushed", 4,
         "knurled", false,
         {big("depth", "DEPTH"), big("sharpness", "SHARPNESS"), big("detect", "DETECT", {"0", "3", "6", "9", "12"}),
          big("max_cut", "MAX CUT", {"0", "6", "12", "18", "24"}),
          small("attack", "ATTACK"), small("release", "RELEASE"), small("low", "LOW LIMIT"), small("high", "HIGH LIMIT"),
          select("mode", "STEREO", {"LINK", "M/S", "MID", "SIDE"}, 2), select("listen", "LISTEN", {"OFF", "DELTA"}, 2),
          small("mix", "MIX", 2), small("output", "OUTPUT", 2)},
         "", "", "resonance"},
        // A root booster: deep green with cream lettering, a readout of the note it raises.
        // Three rows: the boost, how it moves and is held back, then what is made and heard.
        {"root", "AS Root", "AS Root", "ROOT NOTE BOOST", 0xff24382c, 0xff1a2a21, 0xffece6d0, "paint", 4,
         "knurled", false,
         {big("note", "NOTE", {"0", "125", "250", "375", "500"}),
          only_when(big("boost", "BOOST", {"0", "3", "6", "9", "12"}), "mode", 0), only_when(big("focus", "FOCUS"), "mode", 0),
          only_when(big("level", "TONE", {"-36", "-24", "-12", "0"}), "mode", 1),
          only_when(small("tail", "TAIL"), "tail_mode", 1), only_when(small("tail_amount", "TAIL AMOUNT"), "tail_mode", 1),
          small("limit", "LIMIT"), small("duck", "DUCK"), small("duck_threshold", "DUCK AT"),
          select("tail_mode", "BOOST MODE", {"NO TAIL", "TAIL"}, 2), select("mode", "MODE", {"ENHANCE", "GENERATE"}, 2),
          small("glide", "GLIDE", 2), select("listen", "LISTEN", {"OFF", "ADDED"}, 2)},
         "note_hz", "added"},
        // A discrete four-band equalizer: black, metal-capped knobs, a column a band with its
        // gain over its stepped frequency; under the outer columns their shape and Q switches.
        {"stepped_eq", "AS Stepped EQ", "AS Stepped EQ", "DISCRETE EQUALIZER", 0xff232428, 0xff151619, 0xffe8e6e0, "paint", 4,
         "knurled", false,
         {banded(1, big("low_gain", "LOW", db12)), banded(2, big("lowmid_gain", "LOW MID", db12)),
          banded(3, big("highmid_gain", "HIGH MID", db12)), banded(4, big("high_gain", "HIGH", db12)),
          banded(1, wheel("low_freq", "FREQ", {"30", "40", "60", "100", "200", "300", "400"}, 1)),
          banded(2, wheel("lowmid_freq", "FREQ", {"80", "150", "200", "300", "500", "700", "1k"}, 1)),
          banded(3, wheel("highmid_freq", "FREQ", {"800", "1.5k", "2.5k", "3.5k", "5k", "8k", "10k"}, 1)),
          banded(4, wheel("high_freq", "FREQ", {"2.5k", "5k", "7k", "10k", "12k", "15k", "20k"}, 1)),
          banded(1, toggle("low_shape", "PEAK", 2)), banded(1, select("low_q", "Q", {"AUTO", "0.5", "1", "2", "3"}, 2)),
          small("output", "OUTPUT", 2), banded(4, select("high_q", "Q", {"AUTO", "0.5", "1", "2", "3"}, 2)),
          banded(4, toggle("high_shape", "PEAK", 2))}},
        // A harmonic exciter: brushed aluminium with black lettering. The high side's three
        // knobs, then the low side's; below them the output and what is heard.
        {"exciter", "AS Exciter", "AS Exciter", "HARMONIC EXCITER", 0xffc9ccd0, 0xffaaaeb4, 0xff1c1e22, "brushed", 3,
         "knurled", false,
         {big("high_tune", "HIGH TUNE", {"600", "1k", "1.7k", "3k", "5k"}),
          big("high_drive", "HIGH DRIVE", {"0", "25", "50", "75", "100"}),
          big("high_mix", "HIGH MIX", {"0", "25", "50", "75", "100"}),
          big("low_tune", "LOW TUNE", {"50", "70", "100", "140", "200"}),
          big("low_drive", "LOW DRIVE", {"0", "25", "50", "75", "100"}),
          big("low_mix", "LOW MIX", {"0", "25", "50", "75", "100"}),
          small("output", "OUTPUT"), select("listen", "LISTEN", {"OFF", "ADDED"})}},
        // A vocal rider: putty grey with dark lettering, its own fader moving on the right.
        {"vocal_rider", "AS Vocal Rider", "AS Vocal Rider", "VOCAL LEVEL RIDER", 0xffcfccc2, 0xffb8b4a8, 0xff25272a, "grain", 3,
         "pointer", false,
         {big("target", "TARGET", {"-36", "-26", "-16", "-6"}), big("range_min", "RANGE DOWN", {"-12", "-9", "-6", "-3", "0"}),
          big("range_max", "RANGE UP", {"0", "3", "6", "9", "12"}),
          big("idle_level", "IDLE LEVEL", {"-70", "-60", "-50", "-40", "-30", "-20"}),
          select("attack", "ATTACK", {"SLOW", "FAST"}), small("output", "OUTPUT")},
         "", "", "rider"},
        // A vocal balancer: warm plum, depth and threshold, the bands on a switch.
        {"vocal_balance", "AS Vocal Balance", "AS Vocal Balance", "VOCAL BALANCE", 0xff6a4560, 0xff54364c, 0xfff3e8ef, "paint", 3,
         "pointer", false,
         {big("depth", "DEPTH"), big("threshold", "THRESHOLD", {"0", "6", "12", "18", "24"}), big("output", "OUTPUT", db12),
          small("sharpness", "SHARPNESS"), small("selectivity", "SELECTIVITY"), small("attack", "ATTACK"),
          small("release", "RELEASE"), small("mix", "MIX"), select("bands", "BANDS", {"3", "4", "5"}),
          select("listen", "LISTEN", {"OFF", "DELTA", "SOLO"})}},
        // The neural tube: dark walnut, three knobs.
        {"tubeneural", "AS Neural Tube", "AS Neural Tube", "NEURAL TUBE DRIVE", 0xff4a3a2c, 0xff382b20, 0xfff0e3c4, "grain", 2,
         "fluted", false,
         {big("input", "INPUT", {"-24", "-12", "0", "+12"}), big("output", "OUTPUT", out24), big("mix", "MIX")}},
    };
}

}  // namespace sonora::ui
