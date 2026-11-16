// SPDX-License-Identifier: GPL-3.0-or-later
//
// An output path's sink (ADR-0060, ADR-0273): adds a path's return into the
// device outputs. Several paths and the Master may share a channel, so the
// sink adds and never assigns; Session::mix() clears every output at the top
// of the block. Runs on the audio thread: no allocation, lock or throw.
#pragma once

#include <cstdint>

#include "sonora/rt.h"

namespace sonora {

// Stereo adds L at `first` and R at `first + 1`; mono (`width` 1) adds the
// fold (L + R) x 0.7071 at `first`. A channel at or past `output_count` is
// skipped, so a stereo path straddling the device's end plays its left only.
void add_path_out(float* const* outputs, uint32_t output_count, uint32_t offset, uint16_t first,
                  uint8_t width, const float* L, const float* R, uint32_t n) noexcept SONORA_RT;

// A mono path on one side of Main (ADR-0265 amendment): the same fold as a
// mono PathOut, (L + R) x 0.7071, onto the left (`side` 1) or the right (2),
// the other side silent, so it reaches the Master on that side only.
void fold_to_side(uint8_t side, float* L, float* R, uint32_t n) noexcept SONORA_RT;

}  // namespace sonora
