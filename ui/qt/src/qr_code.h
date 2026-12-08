// SPDX-License-Identifier: GPL-3.0-or-later
//
// A QR code for the Listen on Phone window's address (ADR-0361 section 4),
// written for that one job: byte mode, error correction level M, versions 1
// to 10 (up to 213 bytes, far more than a LAN URL). ISO/IEC 18004 is the
// reference; no Qt, so it is tested on its own.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace sonora::ui {

struct QrCode {
    int version = 0;
    int size = 0;   // modules per side, 17 + 4 * version
    int mask = 0;
    std::vector<bool> dark;   // row-major, size * size
    bool at(int x, int y) const { return dark[static_cast<std::size_t>(y * size + x)]; }
};

// False when `text` does not fit version 10-M.
bool qr_encode(const std::string& text, QrCode& out);

// The pieces, for the known-answer tests.
// Reed-Solomon remainder of `data` for `degree` error correction codewords
// (GF(256), polynomial 0x11D).
std::vector<uint8_t> qr_reed_solomon(const std::vector<uint8_t>& data, int degree);
// The 15 format bits for level M and `mask`, BCH-coded and masked.
uint32_t qr_format_bits_m(int mask);
// The 18 version bits, versions 7 and up.
uint32_t qr_version_bits(int version);

}  // namespace sonora::ui
