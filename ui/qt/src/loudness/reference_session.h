// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which session folder the references belong to (ADR-0419): a session that is
// opened brings its own list, a Save As takes the list with it, and a sidecar
// that cannot be read is never written over.
#pragma once

#include <string>

#include "loudness/reference_library.h"
#include "loudness/reference_store.h"

namespace sonora::ui {

class ReferenceSession {
public:
    // `library` outlives it.
    explicit ReferenceSession(ReferenceLibrary& library) : library_(library) {}

    // Another session: its folder, or empty while it has none yet.
    void opened(const std::string& folder);
    // The same session, now in `folder`.
    void saved_as(const std::string& folder);
    // The engine's folder moved. Only a session with none yet takes it up:
    // opened() and saved_as() decide every other move.
    void engine_folder(const std::string& folder);
    // The list or the view changed: written now, if there is somewhere.
    void changed();

    int view() const { return view_; }
    void set_view(int view);
    const std::string& folder() const { return folder_; }
    // Why the list is not being kept; empty when it is.
    const std::string& problem() const { return problem_; }

private:
    void load();

    ReferenceLibrary& library_;
    std::string folder_;
    std::string problem_;
    bool keep_file_ = false;   // the file there was refused
    int view_ = 0;
};

}  // namespace sonora::ui
