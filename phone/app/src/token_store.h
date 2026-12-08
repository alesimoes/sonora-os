// SPDX-License-Identifier: GPL-3.0-or-later
//
// Where the page's secret is kept between switch-ons (ADR-0361 section 5, as
// amended): one file, mode 0600, in the user's configuration directory.
#pragma once

#include <string>

#include "sonora/phone/token.h"

namespace sonora::phone {

// $XDG_CONFIG_HOME/sonora/phone-token, else under $HOME/.config; empty when
// neither is set.
std::string default_token_path();

// The stored token. Empty when there is none, it is not a token, or anyone
// but this user could have read it: such a secret is not one any more.
std::string load_token(const std::string& path);

// Replaces the file. False if it could not; the old one is then removed where
// possible, so a replaced address never comes back.
bool store_token(const std::string& path, const std::string& token);

}  // namespace sonora::phone
