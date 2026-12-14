// SPDX-License-Identifier: GPL-3.0-or-later
//
// Compiles the vendored minimp3 (CC0, third_party/minimp3/SONORA.md) in a
// unit of its own, so its warnings stay out of Sonora's code (ADR-0378).
#define MINIMP3_IMPLEMENTATION
#include "minimp3_config.h"
