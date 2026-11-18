// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>

namespace sonora::interchange {

// Reads an MXF OP-Atom file whose essence is uncompressed PCM (what Avid
// media files carry) and writes it as a WAV. Walks the KLV triples, checking
// every length against the file's end; never throws. Anything else (a
// compressed codec, no sound descriptor, zero channels, a length past the
// end, a block layout that is not plain interleaved PCM) returns false with
// `error` naming the cause, and `wav` is removed: never partial audio.
// `wav` must not exist.
bool mxf_to_wav(const std::string& mxf, const std::string& wav, std::string& error);

}  // namespace sonora::interchange
