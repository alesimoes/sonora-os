// SPDX-License-Identifier: GPL-3.0-or-later
//
// The real PathFactory: the existing native kernels by plug-in id, through
// their public make_*() functions (plan finisher.role_rack A, option 1: no
// new DSP). The only file that links the kernel libraries; tests of the
// runner use tests/fake_path_factory.h instead.
#pragma once

#include <memory>

#include "sonora/finisher/path_factory.h"

namespace sonora::finisher::modern {

std::unique_ptr<PathFactory> make_native_path_factory();

}  // namespace sonora::finisher::modern
