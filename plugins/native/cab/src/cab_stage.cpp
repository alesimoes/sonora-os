// SPDX-License-Identifier: GPL-3.0-or-later
//
// Slice L2 of planning/plans/native-classic-heads.md writes this file, over the
// rate conversion it moves out of cab.cpp. Until then prepare() refuses.
#include "cab_stage.h"

namespace sonora::native::cab {

struct CabStage::State {};

CabStage::CabStage() = default;
CabStage::~CabStage() = default;

bool CabStage::prepare(const CabSetup&, double, std::uint32_t) {
    error_ = "the cabinet stage is not written yet";
    return false;
}
void CabStage::reset() noexcept SONORA_RT {}
void CabStage::process(float* const*, std::uint32_t) noexcept SONORA_RT {}

}  // namespace sonora::native::cab
