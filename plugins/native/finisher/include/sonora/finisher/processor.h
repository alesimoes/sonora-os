// SPDX-License-Identifier: GPL-3.0-or-later
//
// The one SDK processor class behind both Finisher bundles. make_finisher()
// (sonora/native/finisher.h) and make_finisher_track()
// (sonora/native/finisher_track.h) are this with a variant.
#pragma once

#include <memory>

#include "sonora/finisher/config.h"
#include "sonora/native/processor.h"

namespace sonora::finisher {

std::unique_ptr<native::Processor> make_processor(Variant variant);

// The profile ids in the order of the variant's `profile` choice: choice n
// is profile n of the data file (test_profiles holds the two together).
const char* const* profile_choice_ids(Variant variant, std::uint32_t& count) noexcept;

}  // namespace sonora::finisher
