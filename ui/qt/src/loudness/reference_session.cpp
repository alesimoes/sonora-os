// SPDX-License-Identifier: GPL-3.0-or-later
#include "loudness/reference_session.h"

#include <utility>

namespace sonora::ui {

void ReferenceSession::opened(const std::string& folder) {
    folder_ = folder;
    problem_.clear();
    keep_file_ = false;
    view_ = 0;
    library_.replace({});
    if (!folder_.empty()) load();
}

void ReferenceSession::saved_as(const std::string& folder) {
    folder_ = folder;
    problem_.clear();
    keep_file_ = false;
    changed();
}

void ReferenceSession::engine_folder(const std::string& folder) {
    if (!folder_.empty() || folder.empty()) return;
    folder_ = folder;
    // References added before there was a folder are kept, and written.
    if (library_.entries().empty()) {
        load();
    } else {
        changed();
    }
}

void ReferenceSession::load() {
    StoredReferences stored;
    std::string why;
    switch (load_references(folder_, stored, why)) {
        case ReferenceLoad::Loaded:
            view_ = stored.view;
            library_.replace(std::move(stored.entries));
            break;
        case ReferenceLoad::Refused:
            keep_file_ = true;
            problem_ = std::string("The stored references of this session are not used, and ") +
                       kReferenceFileName + " is left untouched: " + why + ".";
            break;
        case ReferenceLoad::Absent: break;
    }
}

void ReferenceSession::set_view(int view) {
    if (view == view_) return;
    view_ = view;
    changed();
}

void ReferenceSession::changed() {
    if (folder_.empty() || keep_file_) return;
    StoredReferences stored;
    stored.view = view_;
    stored.entries = library_.entries();
    // Nothing to keep and nothing kept before: no file in the folder.
    std::string why;
    StoredReferences before;
    if (stored.entries.empty() && stored.view == 0 &&
        load_references(folder_, before, why) == ReferenceLoad::Absent) {
        return;
    }
    if (save_references(folder_, stored, why)) {
        problem_.clear();
    } else {
        problem_ = "The references are not saved with the session: " + why + ".";
    }
}

}  // namespace sonora::ui
