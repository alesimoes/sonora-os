// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>
#include <vector>

#include "sonora/interchange/interchange.h"
#include "sonora/interchange/ptx_document.h"

namespace sonora::interchange {

// True when libptformat is built in (SONORA_WITH_LIBPTFORMAT).
bool ptx_reader_built();

// Names of the audio files the .ptx refers to that are nowhere to be found
// (see locate_ptx_source); the import skips them and reports it.
bool ptx_missing_media(const std::string& in, std::vector<std::string>& missing,
                       std::string& error);
bool ptx_missing_media_with(PtxReader* reader, const std::string& in,
                            std::vector<std::string>& missing, std::string& error);

// .ptx to a session at `dest`; media copied into <dest folder>/Audio Files/.
bool ptx_import(const std::string& in, const std::string& dest, model::Snapshot& snap,
                ConversionReport& report, std::string& error);

// Same, with the reader injected (null: this build cannot decode .ptx).
bool ptx_import_with(PtxReader* reader, const std::string& in, const std::string& dest,
                     model::Snapshot& snap, ConversionReport& report, std::string& error);

}  // namespace sonora::interchange
