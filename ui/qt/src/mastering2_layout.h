// SPDX-License-Identifier: GPL-3.0-or-later
//
// The parameters the AS Mastering faceplate carries (FaceplateMastering2.qml):
// all of the console's but the bypass, which is the insert's own switch. In
// the order of qml/FaceMastering2.js, which places them.
#pragma once

#include <string>
#include <vector>

namespace sonora::ui {

const std::vector<std::string>& mastering2_keys();

}  // namespace sonora::ui
