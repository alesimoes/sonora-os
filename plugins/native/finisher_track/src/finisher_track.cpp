// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/native/finisher_track.h"

#include "sonora/finisher/processor.h"

namespace sonora::native {

std::unique_ptr<Processor> make_finisher_track() { return finisher::make_processor(finisher::Variant::Track); }

}  // namespace sonora::native
