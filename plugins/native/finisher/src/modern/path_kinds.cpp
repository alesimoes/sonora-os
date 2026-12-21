// SPDX-License-Identifier: GPL-3.0-or-later
//
// Every value below is the hand mix's, read from
// brain/research/2026-12-20-uofend-mix-architecture.md (bus gain plus send
// level = the path level). Keys the session stored that the kernel does
// not have (the saturator's "x1" on the guitar sub bus) are left out: the
// kernel ignored them there too. Two deliberate departures, both measured
// by test_native_finisher_path_kinds:
//   - the multiband stages run minimum phase, not the session's linear
//     phase: the linear-phase crossover adds 1024 samples at 48 kHz, four
//     times the Track Finisher's whole latency (256), and a path may not
//     exceed the base's latency without moving Classic's (path_runner.h).
//     The sum with the base is checked for a notch at 50-400 Hz instead;
//   - the guitar sub's narrow EQ moves are the profile's taste layer
//     (path_kinds.h), not the kind's, and its band ends at 150 Hz (below).
// Minimum phase stays for the multiband stages of bass_sub and
// guitar_presence too (ADR-0356 section 11.3): both are band-limited or
// stay inside the budget, and the summed result with the dry path is
// measured at 50-400 Hz by test_native_finisher_path_kinds.
#include "sonora/finisher/modern/path_kinds.h"

#include <algorithm>
#include <array>

namespace sonora::finisher::modern {

namespace {

constexpr const char* kCompressor = "org.sonora.compressor";
constexpr const char* kEq = "org.sonora.eq";
constexpr const char* kSaturator = "org.sonora.saturator";
constexpr const char* kTransient = "org.sonora.transient";
constexpr const char* kBassMono = "org.sonora.bass_mono";
constexpr const char* kMultiband = "org.sonora.multiband";
constexpr const char* kTube = "org.sonora.tubeneural";
constexpr const char* kUtility = "org.sonora.utility";
constexpr const char* kReverb = "org.sonora.reverb";

constexpr std::array<const char*, kPathKindCount> kIds = {
    "voice_smash", "bass_sub",   "guitar_sub", "guitar_punch",    "bass_grit",
    "snare_punch", "drum_smash", "guitar_presence", "snare_verb", "guitar_body",
};

using Params = std::vector<std::pair<std::string, float>>;

StageSpec stage(const char* kind, Params params) { return StageSpec{kind, std::move(params)}; }

PathSpec path(PathKind k, double level_db, Macro macro, Priority priority, std::vector<StageSpec> stages) {
    return PathSpec{std::string(kIds[static_cast<std::size_t>(k)]), std::move(stages), level_db, macro, priority};
}

// Voz Smash: crushed parallel compression under the lead vocal. Measured
// -3.1 LU on the lead and -5.6 LU on the backs without it.
PathSpec voice_smash() {
    return path(PathKind::VoiceSmash, -8.0, Macro::Smash, Priority::Essential,
                {stage(kCompressor, {{"threshold", -34.0f}, {"ratio", 8.0f}, {"attack", 5.0f},
                                     {"release", 90.0f}, {"makeup", 8.0f}}),
                 stage(kEq, {{"hpf_on", 1.0f}, {"hpf_freq", 180.0f}, {"bell3_freq", 3200.0f},
                             {"bell3_gain", 2.0f}, {"bell3_q", 1.0f}})});
}

// Baixo Sub: mono, the band under 140 Hz compressed alone, warmed.
PathSpec bass_sub() {
    return path(PathKind::BassSub, -7.5, Macro::Body, Priority::Essential,
                {stage(kUtility, {{"mono", 1.0f}}),
                 stage(kMultiband, {{"x1", 140.0f}, {"b1_solo", 1.0f}, {"phase", 0.0f},
                                    {"b1_threshold", -30.0f}, {"b1_ratio", 3.0f}, {"b1_attack", 30.0f},
                                    {"b1_release", 300.0f}, {"b1_makeup", 4.0f}}),
                 stage(kSaturator, {{"drive", 4.0f}})});
}

// Gtr Sub: the guitar base's only low end (+9 dB at 20-60 Hz measured).
// Band-limited to 20-150 Hz BY CONSTRUCTION (owner finding, 2026-12-20,
// brain/research/2026-12-20-gtr-sub-delay.md): the hand mix's bus carried
// 150-800 Hz through a minimum-phase EQ whose group delay (186 samples at
// 100 Hz, 21 at 420 Hz) made it cancel part of the dry guitar (-1.0 to
// -1.4 dB at 300-420 Hz, 2-5 dB more mono loss at 159-317 Hz). The AS EQ's
// low-pass starts at 1 kHz, so the limit is two cascaded Linkwitz-Riley
// 4th-order low-passes (the multiband kernel's band 1 soloed, x1 130 Hz):
// 48 dB/oct, -33 dB at 200 Hz, -52 dB at 400 Hz (Linkwitz, 1976). The
// saturator comes first so the harmonics it makes land in the stop band;
// the 124.75 Hz bell and the low shelf are inside the band. The narrow
// moves of the hand EQ (364 Hz Q18 +9.3, 589 Hz Q7.4 +10.6, 527 Hz -19)
// are the profile's taste layer, not the kind's.
PathSpec guitar_sub() {
    return path(PathKind::GuitarSub, 1.9, Macro::Body, Priority::Essential,
                {stage(kSaturator, {{"drive", 7.0f}}),
                 stage(kMultiband, {{"x1", 130.0f}, {"b1_solo", 1.0f}, {"b1_ratio", 1.0f}, {"b1_makeup", 0.0f}, {"phase", 0.0f}}),
                 stage(kMultiband, {{"x1", 130.0f}, {"b1_solo", 1.0f}, {"b1_ratio", 1.0f}, {"b1_makeup", 0.0f}, {"phase", 0.0f}}),
                 stage(kEq, {{"low_shelf_gain", 5.58f}, {"low_shelf_freq", 94.48f}, {"bell1_freq", 124.75f},
                             {"bell1_gain", 8.34f}, {"bell1_q", 0.75f}, {"hpf_on", 1.0f}, {"hpf_slope", 0.0f},
                             {"hpf_freq", 81.24f}, {"bell3_freq", 161.58f}, {"bell3_gain", -3.82f}}),
                 stage(kCompressor, {{"threshold", -21.23f}, {"attack", 0.91f}, {"release", 121.54f},
                                     {"makeup", 4.07f}, {"ratio", 4.36f}, {"knee", 12.36f},
                                     {"sc_hpf_freq", 57.85f}}),
                 stage(kBassMono, {{"freq", 110.0f}, {"slope", 1.0f}, {"width_low", 15.0f},
                                   {"width_high", 100.0f}})});
}

PathSpec guitar_punch() {
    return path(PathKind::GuitarPunch, -8.0, Macro::Bite, Priority::Essential,
                {stage(kTube, {{"mix", 100.0f}, {"input", 0.13f}, {"output", -5.62f}}),
                 stage(kTransient, {{"attack", 9.0f}, {"sustain", -6.0f}})});
}

// Baixo Grit: the 0.4-2.5 kHz band driven (+7.6 dB at 0.4-2 k measured).
// The high-pass is 48 dB/oct, not the session's 12: at 12 dB/oct the path's
// 200-300 Hz leakage, phase-rotated by its own filter, cancelled the dry
// bass (-3.9 dB at 200 Hz at 0 dB path level, measured in S2; the hand mix
// had the same effect: plan 0b's "grit lowers the stem 0.3-0.5 LU").
PathSpec bass_grit() {
    return path(PathKind::BassGrit, 0.5, Macro::Bite, Priority::Essential,
                {stage(kEq, {{"hpf_on", 1.0f}, {"hpf_freq", 400.0f}, {"hpf_slope", 5.0f}, {"lpf_on", 1.0f},
                             {"lpf_freq", 2500.0f}, {"bell2_freq", 1000.0f}, {"bell2_gain", 3.0f}, {"bell2_q", 0.8f}}),
                 stage(kTube, {{"input", 9.0f}, {"output", -6.0f}, {"mix", 100.0f}}),
                 stage(kCompressor, {{"threshold", -28.0f}, {"ratio", 6.0f}, {"attack", 10.0f},
                                     {"release", 100.0f}, {"makeup", 6.0f}})});
}

PathSpec snare_punch() {
    return path(PathKind::SnarePunch, 0.0, Macro::Bite, Priority::Medium,
                {stage(kCompressor, {{"threshold", -32.0f}, {"ratio", 5.0f}, {"knee", 6.0f}, {"attack", 25.0f},
                                     {"release", 100.0f}, {"makeup", 8.0f}, {"mix", 100.0f}}),
                 stage(kEq, {{"bell1_on", 1.0f}, {"bell1_freq", 200.0f}, {"bell1_gain", 8.85f}, {"bell1_q", 1.0f},
                             {"low_shelf_gain", 7.41f}, {"hpf_freq", 63.73f}, {"hpf_slope", 5.0f},
                             {"hpf_on", 1.0f}})});
}

PathSpec drum_smash() {
    return path(PathKind::DrumSmash, -17.6, Macro::Smash, Priority::Medium,
                {stage(kCompressor, {{"threshold", -35.0f}, {"ratio", 10.0f}, {"attack", 15.0f},
                                     {"release", 80.0f}, {"makeup", 8.0f}}),
                 stage(kSaturator, {{"drive", 2.5f}}),
                 stage(kEq, {{"bell1_on", 1.0f}, {"bell1_freq", 103.41f}, {"bell1_gain", 2.13f}, {"bell1_q", 1.0f},
                             {"bell2_on", 1.0f}, {"bell2_freq", 3500.0f}, {"bell2_gain", 3.91f}, {"bell2_q", 1.0f},
                             {"hpf_on", 1.0f}, {"hpf_freq", 45.0f}}),
                 stage(kReverb, {{"predelay", 0.0f}, {"decay", 1.62f}, {"high_ratio", 0.44f}, {"low_cut", 247.54f},
                                 {"high_cut", 12842.62f}, {"mix", 39.86f}, {"high_freq", 16000.0f},
                                 {"low_ratio", 0.5f}, {"size", 0.0f}, {"diffusion", 24.74f}, {"width", 49.83f}})});
}

PathSpec guitar_presence() {
    return path(PathKind::GuitarPresence, -8.0, Macro::Bite, Priority::Medium,
                {stage(kMultiband, {{"x1", 90.0f}, {"b1_threshold", -41.08f}, {"b1_ratio", 3.0f},
                                    {"b1_attack", 30.0f}, {"b1_release", 300.0f}, {"b1_makeup", 4.0f},
                                    {"phase", 0.0f}, {"b3_threshold", -34.35f}, {"b4_threshold", -50.8f},
                                    {"b3_solo", 1.0f}, {"x3", 6447.54f}, {"x2", 821.36f}, {"b3_release", 197.9f}}),
                 stage(kEq, {{"hpf_on", 1.0f}, {"hpf_freq", 1600.0f}, {"lpf_on", 1.0f}, {"lpf_freq", 5200.0f},
                             {"bell1_on", 1.0f}, {"bell1_freq", 2554.0f}, {"bell1_gain", -3.15f}, {"bell1_q", 2.0f},
                             {"lpf_slope", 1.0f}, {"bell4_gain", 4.32f}, {"bell3_gain", -2.5f}}),
                 stage(kReverb, {{"predelay", 33.45f}, {"mix", 37.43f}, {"decay", 1.36f}, {"high_cut", 5894.45f}})});
}

PathSpec snare_verb() {
    return path(PathKind::SnareVerb, -9.6, Macro::Space, Priority::Cosmetic,
                {stage(kEq, {{"bell4_gain", 13.25f}, {"bell2_gain", 13.11f}, {"bell1_gain", 0.14f}, {"hpf_on", 1.0f},
                             {"hpf_slope", 4.0f}, {"bell2_freq", 1055.53f}, {"bell4_freq", 7590.54f},
                             {"bell1_freq", 393.03f}, {"high_shelf_gain", 0.68f}, {"high_shelf_freq", 4750.82f},
                             {"bell4_q", 2.16f}}),
                 stage(kCompressor, {{"attack", 0.06f}, {"release", 15.57f}, {"makeup", 16.72f}, {"ratio", 12.78f}}),
                 stage(kReverb, {{"predelay", 0.0f}, {"decay", 1.21f}, {"high_ratio", 0.44f}, {"low_cut", 247.54f},
                                 {"high_cut", 12842.62f}, {"mix", 100.0f}, {"high_freq", 16000.0f},
                                 {"low_ratio", 0.5f}, {"size", 0.0f}, {"diffusion", 42.33f}, {"width", 49.83f}})});
}

PathSpec guitar_body() {
    return path(PathKind::GuitarBody, -9.0, Macro::Body, Priority::Cosmetic,
                {stage(kEq, {{"hpf_on", 1.0f}, {"hpf_freq", 110.0f}, {"lpf_on", 1.0f}, {"lpf_freq", 1000.0f}})});
}

// Plan A.6's eco: the Saturator for the Neural Tube, at the tube's output
// level. The drive is ours (6 dB over the tube's input trim), an
// approximation not yet measured against the capture.
void make_eco(PathSpec& p) {
    for (StageSpec& s : p.stages) {
        if (s.kind != kTube) continue;
        float input = 0.0f, output = 0.0f;
        for (const auto& kv : s.params) {
            if (kv.first == "input") input = kv.second;
            if (kv.first == "output") output = kv.second;
        }
        s = stage(kSaturator, {{"drive", std::clamp(6.0f + input, 0.0f, 36.0f)}, {"output", output}});
    }
}

}  // namespace

std::string_view path_kind_id(PathKind kind) noexcept { return kIds[static_cast<std::size_t>(kind)]; }

bool find_path_kind(std::string_view id, PathKind& out) noexcept {
    for (std::size_t i = 0; i < kPathKindCount; ++i) {
        if (id == kIds[i]) {
            out = static_cast<PathKind>(i);
            return true;
        }
    }
    return false;
}

PathSpec make_path(PathKind kind, PathUse use, bool eco) {
    PathSpec p;
    switch (kind) {
    case PathKind::VoiceSmash: p = voice_smash(); break;
    case PathKind::BassSub: p = bass_sub(); break;
    case PathKind::GuitarSub: p = guitar_sub(); break;
    case PathKind::GuitarPunch: p = guitar_punch(); break;
    case PathKind::BassGrit: p = bass_grit(); break;
    case PathKind::SnarePunch: p = snare_punch(); break;
    case PathKind::DrumSmash: p = drum_smash(); break;
    case PathKind::GuitarPresence: p = guitar_presence(); break;
    case PathKind::SnareVerb: p = snare_verb(); break;
    case PathKind::GuitarBody: p = guitar_body(); break;
    }
    if (use == PathUse::Fresh && p.priority == Priority::Cosmetic) p.level_db += kCosmeticFreshDb;
    if (eco) make_eco(p);
    return p;
}

}  // namespace sonora::finisher::modern
