// SPDX-License-Identifier: GPL-3.0-or-later
//
// The POSIX side of the phone helper's policy (ADR-0361 section 5): the
// interface list phone/core chooses from, and the random bytes of the token.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "sonora/phone/net_policy.h"

namespace sonora::phone {

// Every IPv4 address of every interface, with the default route marked
// (read from /proc/net/route).
std::vector<InterfaceInfo> list_interfaces();

// getrandom(2), the whole request or false.
bool system_random(uint8_t* out, std::size_t size);

}  // namespace sonora::phone
