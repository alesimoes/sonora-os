// SPDX-License-Identifier: GPL-3.0-or-later
//
// The static tables of the two Finisher processors: parameters, editor
// hints, meters, curves and the trim layout (ADR-0345), per variant.
#pragma once

#include "sonora/finisher/config.h"
#include "sonora/native/processor.h"
#include "sonora/native/ui_hints.h"

namespace sonora::native::finisher_tables {

const Descriptor& descriptor(finisher::Variant variant) noexcept;
const UiHints& ui_hints(finisher::Variant variant) noexcept;
// The data-file ids behind the `profile` choice, in choice order.
const char* const* profile_ids(finisher::Variant variant, std::uint32_t& count) noexcept;

}  // namespace sonora::native::finisher_tables
