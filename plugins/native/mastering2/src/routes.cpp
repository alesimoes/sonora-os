// SPDX-License-Identifier: GPL-3.0-or-later
#include "routes.h"

#include <limits>

#include "low_end.h"
#include "sonora/native/clip.h"
#include "sonora/native/deesser.h"
#include "sonora/native/eq.h"
#include "sonora/native/imager.h"
#include "sonora/native/limiter.h"
#include "sonora/native/mixbus.h"
#include "sonora/native/multiband.h"
#include "sonora/native/passiveeq.h"
#include "sonora/native/saturator.h"
#include "sonora/native/transient.h"
#include "sonora/native/utility.h"

namespace sonora::native::mastering2 {

namespace {
constexpr float kAuto = std::numeric_limits<float>::quiet_NaN();
constexpr float kKeep = std::numeric_limits<float>::quiet_NaN();
}  // namespace

const Route kRoutes[] = {
    {"s01_trim", "Input trim", kStageInput, utility::kGain, kAuto, kKeep},
    {"s01_balance", "Input balance", kStageInput, utility::kBalance, kAuto, kKeep},
    {"s01_polarity_l", "Invert left", kStageInput, utility::kPolarityL, kAuto, kKeep},
    {"s01_polarity_r", "Invert right", kStageInput, utility::kPolarityR, kAuto, kKeep},
    {"s01_swap", "Swap left and right", kStageInput, utility::kSwap, kAuto, kKeep},
    {"s01_dc_block", "DC blocker", kStageInput, utility::kDcBlock, kAuto, kKeep},
    {"s03_hpf_on", "EQ high-pass", kStageEq, eq::kHpfOn, kAuto, 0.0f},
    {"s03_hpf_freq", "EQ high-pass frequency", kStageEq, eq::kHpfFreq, 25.0f, kKeep},
    {"s03_hpf_slope", "EQ high-pass slope", kStageEq, eq::kHpfSlope, kAuto, kKeep},
    {"s03_lpf_on", "EQ low-pass", kStageEq, eq::kLpfOn, kAuto, 0.0f},
    {"s03_lpf_freq", "EQ low-pass frequency", kStageEq, eq::kLpfFreq, kAuto, kKeep},
    {"s03_lpf_slope", "EQ low-pass slope", kStageEq, eq::kLpfSlope, kAuto, kKeep},
    {"s03_low_freq", "EQ low shelf frequency", kStageEq, eq::kLowShelfFreq, kAuto, kKeep},
    {"s03_low_gain", "EQ low shelf", kStageEq, eq::kLowShelfGain, kAuto, 0.0f},
    {"s03_high_freq", "EQ high shelf frequency", kStageEq, eq::kHighShelfFreq, kAuto, kKeep},
    {"s03_high_gain", "EQ high shelf", kStageEq, eq::kHighShelfGain, kAuto, 0.0f, kMacroBright, 4.0f},
    {"s03_bell1_freq", "EQ bell 1 frequency", kStageEq, eq::bell(0, 1), kAuto, kKeep},
    {"s03_bell1_gain", "EQ bell 1", kStageEq, eq::bell(0, 2), kAuto, 0.0f},
    {"s03_bell1_q", "EQ bell 1 Q", kStageEq, eq::bell(0, 3), kAuto, kKeep},
    {"s03_bell2_freq", "EQ bell 2 frequency", kStageEq, eq::bell(1, 1), kAuto, kKeep},
    {"s03_bell2_gain", "EQ bell 2", kStageEq, eq::bell(1, 2), kAuto, 0.0f},
    {"s03_bell2_q", "EQ bell 2 Q", kStageEq, eq::bell(1, 3), kAuto, kKeep},
    {"s03_bell3_freq", "EQ bell 3 frequency", kStageEq, eq::bell(2, 1), kAuto, kKeep},
    {"s03_bell3_gain", "EQ bell 3", kStageEq, eq::bell(2, 2), kAuto, 0.0f},
    {"s03_bell3_q", "EQ bell 3 Q", kStageEq, eq::bell(2, 3), kAuto, kKeep},
    {"s03_bell4_freq", "EQ bell 4 frequency", kStageEq, eq::bell(3, 1), kAuto, kKeep},
    {"s03_bell4_gain", "EQ bell 4", kStageEq, eq::bell(3, 2), kAuto, 0.0f},
    {"s03_bell4_q", "EQ bell 4 Q", kStageEq, eq::bell(3, 3), kAuto, kKeep},
    {"s04_freq", "De-ess frequency", kStageDeess, deesser::kFrequency, 7500.0f, kKeep},
    {"s04_q", "De-ess width (Q)", kStageDeess, deesser::kQ, kAuto, kKeep},
    {"s04_threshold", "De-ess threshold", kStageDeess, deesser::kThreshold, kAuto, kKeep},
    {"s04_ratio", "De-ess ratio", kStageDeess, deesser::kRatio, kAuto, kKeep},
    {"s04_knee", "De-ess knee", kStageDeess, deesser::kKnee, kAuto, kKeep},
    {"s04_range", "De-ess range", kStageDeess, deesser::kRange, 6.0f, kKeep},
    {"s04_attack", "De-ess attack", kStageDeess, deesser::kAttack, kAuto, kKeep},
    {"s04_release", "De-ess release", kStageDeess, deesser::kRelease, kAuto, kKeep},
    {"s05_level", "Low end even out", kStageLowEnd, low_end::kLevel, kAuto, 0.0f},
    {"s05_hit", "Kick and tom weight", kStageLowEnd, low_end::kHit, kAuto, 0.0f, kMacroBass, 4.0f},
    {"s05_harmonics", "Low harmonics", kStageLowEnd, low_end::kHarmonics, kAuto, 0.0f},
    {"s05_mono_freq", "Low end mono below", kStageLowEnd, low_end::kMonoFreq, kAuto, kKeep},
    {"s05_mono_slope", "Low end mono slope", kStageLowEnd, low_end::kMonoSlope, kAuto, kKeep},
    {"s05_mono_width", "Low end width below", kStageLowEnd, low_end::kMonoWidth, kAuto, 100.0f},
    {"s06_lf_boost", "Tonal low boost", kStageTonal, passiveeq::kLfBoost, kAuto, kKeep},
    {"s06_lf_cut", "Tonal low cut", kStageTonal, passiveeq::kLfAtten, kAuto, kKeep},
    {"s06_lf_freq", "Tonal low frequency", kStageTonal, passiveeq::kLfFreq, 2.0f, kKeep},
    {"s06_hf_boost", "Tonal high boost", kStageTonal, passiveeq::kHfBoost, kAuto, kKeep},
    {"s06_hf_q", "Tonal high bandwidth (Q)", kStageTonal, passiveeq::kHfQ, kAuto, kKeep},
    {"s06_hf_freq", "Tonal high boost frequency", kStageTonal, passiveeq::kHfFreq, kAuto, kKeep},
    {"s06_hf_cut", "Tonal high cut", kStageTonal, passiveeq::kHfAtten, kAuto, kKeep},
    {"s06_hf_cut_freq", "Tonal high cut frequency", kStageTonal, passiveeq::kHfAttenFreq, kAuto, kKeep},
    {"s06_output", "Tonal output", kStageTonal, passiveeq::kOutput, kAuto, kKeep},
    {"s07_threshold", "Glue threshold", kStageGlue, mixbus::kThreshold, kAuto, kKeep},
    {"s07_ratio", "Glue ratio", kStageGlue, mixbus::kRatio, 0.0f, kKeep},
    {"s07_knee", "Glue knee", kStageGlue, mixbus::kKnee, 6.0f, kKeep},
    {"s07_attack", "Glue attack", kStageGlue, mixbus::kAttack, 30.0f, kKeep},
    {"s07_release", "Glue release", kStageGlue, mixbus::kRelease, kAuto, kKeep},
    {"s07_auto_release", "Glue auto release", kStageGlue, mixbus::kAutoRelease, 1.0f, kKeep},
    {"s07_hpf_on", "Glue side-chain high-pass", kStageGlue, mixbus::kScHpfOn, 1.0f, kKeep},
    {"s07_hpf_freq", "Glue side-chain frequency", kStageGlue, mixbus::kScHpfFreq, kAuto, kKeep},
    {"s07_makeup", "Glue make-up", kStageGlue, mixbus::kMakeup, kAuto, kKeep},
    {"s07_mix", "Glue mix", kStageGlue, mixbus::kMix, kAuto, kKeep},
    {"s08_knee", "Multiband knee", kStageMultiband, multiband::kKnee, kAuto, kKeep},
    {"s08_link", "Multiband stereo link", kStageMultiband, multiband::kLink, kAuto, kKeep},
    {"s08_b1_threshold", "Multiband low threshold", kStageMultiband, multiband::band_param(0, multiband::kThreshold), kAuto, kKeep},
    {"s08_b1_ratio", "Multiband low ratio", kStageMultiband, multiband::band_param(0, multiband::kRatio), kAuto, kKeep},
    {"s08_b1_attack", "Multiband low attack", kStageMultiband, multiband::band_param(0, multiband::kAttack), kAuto, kKeep},
    {"s08_b1_release", "Multiband low release", kStageMultiband, multiband::band_param(0, multiband::kRelease), kAuto, kKeep},
    {"s08_b1_makeup", "Multiband low make-up", kStageMultiband, multiband::band_param(0, multiband::kMakeup), kAuto, kKeep},
    {"s08_b2_threshold", "Multiband low-mid threshold", kStageMultiband, multiband::band_param(1, multiband::kThreshold), kAuto, kKeep},
    {"s08_b2_ratio", "Multiband low-mid ratio", kStageMultiband, multiband::band_param(1, multiband::kRatio), kAuto, kKeep},
    {"s08_b2_attack", "Multiband low-mid attack", kStageMultiband, multiband::band_param(1, multiband::kAttack), kAuto, kKeep},
    {"s08_b2_release", "Multiband low-mid release", kStageMultiband, multiband::band_param(1, multiband::kRelease), kAuto, kKeep},
    {"s08_b2_makeup", "Multiband low-mid make-up", kStageMultiband, multiband::band_param(1, multiband::kMakeup), kAuto, kKeep},
    {"s08_b3_threshold", "Multiband high-mid threshold", kStageMultiband, multiband::band_param(2, multiband::kThreshold), kAuto, kKeep},
    {"s08_b3_ratio", "Multiband high-mid ratio", kStageMultiband, multiband::band_param(2, multiband::kRatio), kAuto, kKeep},
    {"s08_b3_attack", "Multiband high-mid attack", kStageMultiband, multiband::band_param(2, multiband::kAttack), kAuto, kKeep},
    {"s08_b3_release", "Multiband high-mid release", kStageMultiband, multiband::band_param(2, multiband::kRelease), kAuto, kKeep},
    {"s08_b3_makeup", "Multiband high-mid make-up", kStageMultiband, multiband::band_param(2, multiband::kMakeup), kAuto, kKeep},
    {"s08_b4_threshold", "Multiband high threshold", kStageMultiband, multiband::band_param(3, multiband::kThreshold), kAuto, kKeep},
    {"s08_b4_ratio", "Multiband high ratio", kStageMultiband, multiband::band_param(3, multiband::kRatio), kAuto, kKeep},
    {"s08_b4_attack", "Multiband high attack", kStageMultiband, multiband::band_param(3, multiband::kAttack), kAuto, kKeep},
    {"s08_b4_release", "Multiband high release", kStageMultiband, multiband::band_param(3, multiband::kRelease), kAuto, kKeep},
    {"s08_b4_makeup", "Multiband high make-up", kStageMultiband, multiband::band_param(3, multiband::kMakeup), kAuto, kKeep},
    {"s09_drive", "Colour drive", kStageColour, saturator::kDrive, 6.0f, kKeep},
    {"s09_shape", "Colour shape", kStageColour, saturator::kShape, kAuto, kKeep},
    {"s09_mode", "Colour mode", kStageColour, saturator::kMode, kAuto, kKeep},
    {"s09_focus", "Colour focus", kStageColour, saturator::kFocus, kAuto, kKeep},
    {"s09_tone", "Colour tone", kStageColour, saturator::kTone, kAuto, kKeep},
    {"s09_mix", "Colour mix", kStageColour, saturator::kMix, 30.0f, kKeep},
    {"s09_output", "Colour output", kStageColour, saturator::kOutput, kAuto, kKeep},
    {"s10_attack", "Transient attack", kStageTransient, transient::kAttack, kAuto, kKeep},
    {"s10_sustain", "Transient sustain", kStageTransient, transient::kSustain, kAuto, kKeep},
    {"s10_speed", "Transient speed", kStageTransient, transient::kSpeed, kAuto, kKeep},
    {"s10_gain", "Transient output", kStageTransient, transient::kGain, kAuto, kKeep},
    {"s11_low_xover", "Image low crossover", kStageImage, imager::kLowXover, kAuto, kKeep},
    {"s11_high_xover", "Image high crossover", kStageImage, imager::kHighXover, kAuto, kKeep},
    {"s11_width_low", "Image low width", kStageImage, imager::kWidthLow, kAuto, 100.0f},
    {"s11_width_mid", "Image mid width", kStageImage, imager::kWidthMid, kAuto, 100.0f, kMacroWidth, 50.0f},
    {"s11_width_high", "Image high width", kStageImage, imager::kWidthHigh, kAuto, 100.0f, kMacroWidth, 50.0f},
    {"s12_drive", "Clip drive", kStageClip, clip::kInput, kAuto, kKeep},
    {"s12_ceiling", "Clip ceiling", kStageClip, clip::kCeiling, kAuto, kKeep},
    {"s12_softness", "Clip softness", kStageClip, clip::kSoftness, kAuto, kKeep},
    {"s12_output", "Clip output", kStageClip, clip::kOutput, kAuto, kKeep},
    {"s13_drive", "Limiter drive", kStageLimiter, limiter::kInput, kAuto, 0.0f, kMacroLoud, 6.0f},
    {"s13_release", "Limiter release", kStageLimiter, limiter::kRelease, 100.0f, kKeep},
};
const std::uint32_t kRouteCount = sizeof kRoutes / sizeof kRoutes[0];

const char* const kStageNames[kStages] = {
    "1 Input",     "2 Analysis",  "3 Corrective EQ", "4 De-ess",     "5 Low end",
    "6 Tonal EQ",  "7 Glue",      "8 Multiband",     "9 Colour",     "10 Transient",
    "11 Image",    "12 Clip",     "13 Limiter",      "14 Output",
};

std::unique_ptr<Processor> make_stage_processor(std::uint32_t stage) {
    switch (stage) {
        case kStageInput: return make_utility();
        case kStageEq: return make_eq();
        case kStageDeess: return make_deesser();
        case kStageLowEnd: return make_low_end();
        case kStageTonal: return make_passiveeq();
        case kStageGlue: return make_mixbus();
        case kStageMultiband: return make_multiband();
        case kStageColour: return make_saturator();
        case kStageTransient: return make_transient();
        case kStageImage: return make_imager();
        case kStageClip: return make_clip();
        case kStageLimiter: return make_limiter();
        default: return nullptr;
    }
}

void configure_stage(std::uint32_t stage, Processor& p, bool high) {
    switch (stage) {
        case kStageEq:
            p.set_param(eq::kMode, 0.0f);  // the matched, zero-latency design
            break;
        case kStageMultiband:
            p.set_param(multiband::kBands, 1.0f);  // four bands
            // Linear phase costs 21 ms and most of the console's convolution:
            // it is what "high" is for.
            p.set_param(multiband::kPhase, high ? 1.0f : 0.0f);
            p.set_param(multiband::kLookahead, 0.0f);
            p.set_param(multiband::kAutoMakeup, 0.0f);
            break;
        case kStageGlue:
            p.set_param(mixbus::kQuality, 3.0f);  // no colour here, so no oversampler
            p.set_param(mixbus::kColour, 0.0f);
            break;
        case kStageColour:
            p.set_param(saturator::kQuality, high ? 1.0f : 0.0f);  // 4x, 2x
            break;
        case kStageClip:
            p.set_param(clip::kQuality, high ? 1.0f : 0.0f);
            p.set_param(clip::kLink, 1.0f);
            break;
        case kStageLimiter:
            p.set_param(limiter::kLookahead, 5.0f);
            p.set_param(limiter::kTruePeak, 1.0f);
            p.set_param(limiter::kLink, 1.0f);
            break;
        default: break;
    }
}

}  // namespace sonora::native::mastering2
