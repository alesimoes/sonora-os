// SPDX-License-Identifier: GPL-3.0-or-later
//
// Shared by the preset tests: a CHECK that names the line, a synthetic
// catalog and a synthetic valid preset. Every name here is invented; no
// product, artist or band appears in tests either (ADR-0011).
#pragma once

#include <cstdio>
#include <cstdlib>
#include <string>

#include "sonora/presets/fake_presets.h"
#include "sonora/presets/preset.h"
#include "sonora/presets/preset_codec.h"

#define CHECK(c)                                                    \
    do {                                                            \
        if (!(c)) {                                                 \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            std::exit(1);                                           \
        }                                                           \
    } while (0)

namespace presets_test {

sonora::presets::FakePluginCatalog catalog();
sonora::presets::Preset sample();
std::string bytes_of(const sonora::presets::Preset& p);
// True when some error's field equals `field` (or starts with it, for a
// field prefix ending in '.' or '[').
bool has_error(const sonora::presets::Errors& e, const std::string& field);

}  // namespace presets_test
