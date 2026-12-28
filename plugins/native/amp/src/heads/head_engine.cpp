// SPDX-License-Identifier: GPL-3.0-or-later
//
// Slice A3 of planning/plans/native-classic-heads.md writes this file. Until
// then prepare() refuses, so AS Amp says the voice cannot run and plays the
// capture: a head that is not there is never silence.
#include "head_engine.h"

namespace sonora::native::amp {

struct HeadEngine::State {};

HeadEngine::HeadEngine() = default;
HeadEngine::~HeadEngine() = default;

bool HeadEngine::prepare(const HeadSpec& spec, HeadQuality, double, std::uint32_t) {
    error_ = spec.cells == 0 ? "this head has no circuit yet" : "the head engine is not written yet";
    return false;
}
std::uint32_t HeadEngine::latency() const noexcept { return 0; }
double HeadEngine::level() const noexcept { return 1.0; }
void HeadEngine::reset() noexcept SONORA_RT {}
void HeadEngine::set_knobs(const HeadKnobs&, bool) noexcept SONORA_RT {}
void HeadEngine::process(float* const*, std::uint32_t) noexcept SONORA_RT {}
std::uint64_t HeadEngine::restarts() const noexcept { return 0; }
std::uint64_t HeadEngine::loop_misses() const noexcept { return 0; }
std::uint32_t HeadEngine::max_loop_passes() const noexcept { return 0; }

}  // namespace sonora::native::amp
