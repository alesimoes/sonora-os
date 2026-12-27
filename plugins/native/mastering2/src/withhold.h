// SPDX-License-Identifier: GPL-3.0-or-later
//
// A processor inside the console is not the insert, so the host must not bind
// it. Every one made here is withheld at once: Telemetry holds eight offers,
// and the console makes more processors than that before its own.
#pragma once

#include "sonora/native/processor_base.h"

namespace sonora::native::mastering2 {

inline void withhold(Processor* p) noexcept {
    if (auto* base = dynamic_cast<ProcessorBase*>(p)) base->telemetry().withhold();
}

}  // namespace sonora::native::mastering2
