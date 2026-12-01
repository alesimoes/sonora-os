// SPDX-License-Identifier: GPL-3.0-or-later
//
// The second table of rack faceplates (see plugin_face_racks.cpp): the
// modulation, tone, dynamics and utility processors that had only the generic
// panel. Same rules: our own names, each taking after a kind of hardware in
// panel colour, finish and knob style, drawn from the shared parts. A
// parameter's printed scale is its own numbers only where it is linear.
#include "plugin_face_rack_parts.h"

namespace sonora::ui {

using namespace rackparts;

std::vector<FaceRack> more_racks() {
    const Marks db12 = {"-12", "-6", "0", "+6", "+12"};
    const Marks out24 = {"-24", "-12", "0", "+12"};
    const Marks pct200 = {"0", "50", "100", "150", "200"};
    return {
        // A string chorus: deep teal, pointers, a switch for the voices.
        {"chorus", "Sonora Chorus", "SN-CORO", "STRING CHORUS", 0xff2f6f73, 0xff245558, 0xffeef6f6, "paint", 2,
         "pointer", false,
         {big("rate", "RATE"), big("depth", "DEPTH", {"0", "1", "2", "3", "4"}), big("delay", "DELAY", {"1", "8", "15", "22", "30"}),
          big("mix", "MIX"), small("spread", "SPREAD"), small("feedback", "FEEDBACK"),
          select("voices", "VOICES", {"1", "2", "3", "4"}), select("shape", "WAVE", {"SINE", "TRI"})}},
        // A phase shifter: stomp-box orange, the sweep first.
        {"phaser", "Sonora Phaser", "SN-FASE", "PHASE SHIFTER", 0xffc9741f, 0xffa85d14, 0xff2a1a0a, "hammer", 2,
         "knurled", false,
         {big("rate", "RATE"), big("depth", "DEPTH"), big("freq", "CENTRE"), big("mix", "MIX"),
          small("delay", "DELAY"), small("spread", "SPREAD"), small("feedback", "FEEDBACK"),
          select("mode", "MODE", {"PHASER", "FLANGER"}), select("stages", "STAGES", {"2", "4", "6", "8", "12"}),
          select("shape", "WAVE", {"SINE", "TRI"})}},
        // An amplifier's tremolo: tweed, two big pointers.
        {"tremolo", "Sonora Tremolo", "SN-VIBRA", "TREMOLO / AUTO-PAN", 0xffc3a566, 0xffa88b4f, 0xff2a2113, "grain", 2,
         "pointer", false,
         {big("rate", "SPEED"), big("depth", "INTENSITY"), small("spread", "SPREAD"),
          select("mode", "MODE", {"TREM", "PAN"}), select("shape", "WAVE", {"SINE", "TRI", "SQUARE"})}},
        // A tape machine: olive grey, drive, output and head bump over the transport switches.
        {"tape", "Sonora Tape", "SN-FITA", "TAPE MACHINE", 0xff6b7364, 0xff565d50, 0xffe9ecdf, "brushed", 3,
         "knurled", false,
         {big("drive", "RECORD", {"-12", "0", "+12", "+24"}), big("output", "REPRO", out24), big("bump", "HEAD BUMP"),
          small("wow", "WOW"), small("flutter", "FLUTTER"), toggle("motion", "MOTION"),
          select("speed", "IPS", {"7.5", "15", "30"}), select("eq", "EQ", {"NAB", "IEC"})}},
        // A line transformer: steel blue, drive into the iron.
        {"transformer", "Sonora Transformer", "SN-NUCLEO", "IRON TRANSFORMER", 0xff4b5f7a, 0xff3a4b61, 0xffeef1f6, "brushed", 2,
         "knurled", false,
         {big("drive", "DRIVE", {"0", "6", "12", "18", "24"}), big("output", "OUTPUT", db12),
          select("core", "CORE", {"SMALL", "LINE", "LARGE"})}},
        // A transient designer: black with a red sustain.
        {"transient", "Sonora Transient", "SN-GOLPE", "TRANSIENT SHAPER", 0xff2b2b2e, 0xff1b1b1d, 0xfff0d9d4, "paint", 2,
         "knurled", false,
         {big("attack", "ATTACK", {"-15", "-10", "-5", "0", "+5", "+10", "+15"}),
          big("sustain", "SUSTAIN", {"-15", "-10", "-5", "0", "+5", "+10", "+15"}), big("gain", "OUTPUT", db12),
          small("speed", "SPEED"), small("link", "LINK")}},
        // A tube drive: amber, the glass's own noises on small knobs.
        {"tube", "Sonora Tube Drive", "SN-AMBAR", "TUBE DRIVE", 0xffb0722a, 0xff8f5b1f, 0xff1f1408, "hammer", 3,
         "pointer", false,
         {big("drive", "DRIVE", {"-12", "0", "+12", "+24", "+36"}), big("output", "OUTPUT", out24), big("mix", "MIX"),
          small("sag", "SAG"), small("transformer", "IRON"), small("noise", "NOISE"), small("hum", "HUM"),
          toggle("auto_level", "AUTO LEVEL"), select("mains", "MAINS", {"50 Hz", "60 Hz"})}},
        // A variable-mu compressor: cream, a meter, the time constants on a switch.
        {"varimu", "Sonora Vari-Mu", "SN-BRUMA", "VARI-MU COMPRESSOR", 0xffd8d2bd, 0xffbcb6a1, 0xff26282a, "grain", 3,
         "knurled", true,
         {big("input", "INPUT", {"-12", "0", "+12", "+24"}), big("threshold", "THRESHOLD", {"-50", "-40", "-30", "-20", "-10", "0"}),
          big("output", "OUTPUT", {"-12", "0", "+12", "+24"}),
          wheel("time_constant", "RECOVERY", {"1", "2", "3", "4", "5 PGM", "6 PGM"}),
          small("link", "LINK"), small("iron", "IRON"),
          small("mix", "MIX"), small("sc_hpf_freq", "SC HPF"), toggle("sc_hpf_on", "SC HPF"),
          toggle("external_sc", "EXT KEY")}},
        // A stereo imager: slate, one width a band, the crossovers below.
        {"imager", "Sonora Imager", "SN-LARGO", "BAND IMAGER", 0xff3c4650, 0xff2c343c, 0xffe6e8ea, "paint", 2,
         "knurled", false,
         {big("width_low", "LOW WIDTH", pct200), big("width_mid", "MID WIDTH", pct200),
          big("width_high", "HIGH WIDTH", pct200), small("low_xover", "LOW X-OVER"),
          small("high_xover", "HIGH X-OVER")}},
        // A utility strip: plain grey, gain and balance, switches for the rest.
        {"utility", "Sonora Utility", "SN-PASSO", "GAIN & POLARITY", 0xff8d9094, 0xff777a7e, 0xff1d1f21, "brushed", 2,
         "knurled", false,
         {big("gain", "GAIN", {"-72", "-48", "-24", "0", "+24"}), big("balance", "BALANCE", {"-100", "-50", "0", "+50", "+100"}),
          big("width", "WIDTH", pct200), toggle("polarity_l", "INV L"), toggle("polarity_r", "INV R"),
          toggle("swap", "SWAP"), toggle("mono", "MONO"), toggle("dc_block", "DC BLOCK")}},
        // A vocal balancer: warm plum, depth and threshold, the bands on a switch.
        {"vocal_balance", "Sonora Vocal Balance", "SN-VOZ", "VOCAL BALANCE", 0xff6a4560, 0xff54364c, 0xfff3e8ef, "paint", 3,
         "pointer", false,
         {big("depth", "DEPTH"), big("threshold", "THRESHOLD", {"0", "6", "12", "18", "24"}), big("output", "OUTPUT", db12),
          small("sharpness", "SHARPNESS"), small("selectivity", "SELECTIVITY"), small("attack", "ATTACK"),
          small("release", "RELEASE"), small("mix", "MIX"), select("bands", "BANDS", {"3", "4", "5"}),
          select("listen", "LISTEN", {"OFF", "DELTA", "SOLO"})}},
        // The neural tube: dark walnut, three knobs.
        {"tubeneural", "Sonora Tube Drive (neural)", "SN-NEURO", "NEURAL TUBE DRIVE", 0xff4a3a2c, 0xff382b20, 0xfff0e3c4, "grain", 2,
         "fluted", false,
         {big("input", "INPUT", {"-24", "-12", "0", "+12"}), big("output", "OUTPUT", out24), big("mix", "MIX")}},
    };
}

}  // namespace sonora::ui
