// SPDX-License-Identifier: GPL-3.0-or-later
//
// Whether any amp capture is installed (ADR-0309 §3: with none, the chain
// has no amp slot and the report says so). Reads the capture manifest and the
// cards of the entries; an IR card is not a capture. A missing or unreadable
// manifest or card counts as "not installed": the probe never fails the pass,
// it only decides the chain's shape. Offline only.
#pragma once

#include <string>

namespace sonora::analyze::tonematch {

bool amp_captures_installed(const std::string& captures_dir, const std::string& cards_dir);

}  // namespace sonora::analyze::tonematch
