// SPDX-License-Identifier: GPL-3.0-or-later
//
// The layer written into the session (ADR-0381 §4): under "Audio Files/", the
// layer as a mono 32-bit float WAV at the analysis's rate, carrying the
// bounce's time reference (where Apply places it), and the document with its
// render filled in as "<stem>.guitarlayer.json". The stem is "<source> Layer",
// numbered when taken: a render never overwrites a file, so a region that
// already plays an earlier render keeps its audio and its undo history.
//
// Atomic: both files are written under ".partial" names and renamed into
// place, the WAV first, the sidecar last; any failure removes what this run
// wrote and leaves `a` as it was. The file operations are a seam so a test
// can fail one (a full disk). Offline, writes files; never on an audio thread.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "sonora/api/guitar_layer.h"

namespace sonora::analyze::guitar_layer {

class LayerFileOps {
public:
    virtual ~LayerFileOps() = default;
    virtual bool exists(const std::string& path) = 0;
    virtual bool make_dir(const std::string& path, std::string& error) = 0;
    virtual bool write_wav(const std::string& path, const std::vector<float>& mono, std::uint32_t rate,
                           std::uint64_t time_reference, std::string& error) = 0;
    virtual bool write_text(const std::string& path, const std::string& bytes, std::string& error) = 0;
    // Moves from to to; fails, moving nothing, when to already exists.
    virtual bool publish(const std::string& from, const std::string& to, std::string& error) = 0;
    virtual void remove(const std::string& path) = 0;
};

// The real file system (WavWriter, std::ofstream, std::filesystem).
LayerFileOps& disk_file_ops();

// "Gtr Bus" -> "Gtr Bus"; characters a file name cannot hold become '_'.
std::string layer_stem(const std::string& source_name);

bool write_layer_files(const std::string& session_dir, api::LayerAnalysis& a, const std::vector<float>& mono,
                       std::uint64_t time_reference, std::string& error, LayerFileOps& ops = disk_file_ops());

}  // namespace sonora::analyze::guitar_layer
