// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>

namespace sonora::phone {

// phone/web/, compiled in at configure time: the helper reads no web file at
// run time. The manifest and icon are what "Add to home screen" asks for.
const char* page_html();
const char* page_manifest();
std::string page_icon();

}  // namespace sonora::phone
