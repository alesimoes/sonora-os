// SPDX-License-Identifier: GPL-3.0-or-later
//
// Internal seam between capture_card*.cpp and card_training.cpp: the
// training block's read, policy and write, kept in its own file so the card
// reader stays one domain (ADR-0321). Not installed.
#pragma once

#include <string>
#include <vector>

#include "sonora/ampcab/card_training.h"
#include "sonora/json/json.h"

namespace sonora::ampcab::detail {

// Shape: missing, mistyped and unknown fields, unknown enum values.
void read_training(const json::Value& v, Training& out, std::vector<std::string>& r);
// Policy (ADR-0321 §4): appended to validate_card's refusals.
void validate_training(const CaptureCard& card, std::vector<std::string>& r);
json::Value training_value(const Training& t);
bool training_equal(const Training& a, const Training& b);

}  // namespace sonora::ampcab::detail
