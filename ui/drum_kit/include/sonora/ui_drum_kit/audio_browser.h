// SPDX-License-Identifier: GPL-3.0-or-later
//
// The window's own file list: the appliance has no desktop dialog. Folders
// and the audio files the decoder reads, in one folder at a time.
#pragma once

#include <string>
#include <vector>

namespace sonora::ui_drum_kit {

struct BrowserEntry {
    std::string name, path;
    bool folder = false;
};

struct Place {
    std::string name, path;
};

class AudioBrowser {
public:
    // Opens `path`, or the nearest folder above it that exists, or home.
    void go(const std::string& path);
    void up();

    const std::string& folder() const { return folder_; }
    const std::vector<BrowserEntry>& entries() const { return entries_; }
    // Home and the folders drives are mounted under, where they exist.
    static std::vector<Place> places();

private:
    std::string folder_;
    std::vector<BrowserEntry> entries_;
};

}  // namespace sonora::ui_drum_kit
