// SPDX-License-Identifier: GPL-3.0-or-later
//
// The one place the vendored minimp3 is configured, included by both the
// translation unit that compiles it and the one that calls it, so the two
// agree on mp3d_sample_t (float) and neither pulls in minimp3's platform file
// mapping (ADR-0008 §1: this module takes no platform header; ADR-0378).
#pragma once

#define MINIMP3_NO_STDIO
#define MINIMP3_FLOAT_OUTPUT
#include "minimp3_ex.h"
