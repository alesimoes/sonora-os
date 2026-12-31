// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Reference view's songs (ADR-0419): up to 8, added from files that are
// measured off the interface thread. Every method is the interface thread's;
// poll() takes up what the jobs finished.
#pragma once

#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "loudness/reference_analysis.h"
#include "loudness/reference_jobs.h"
#include "loudness/reference_types.h"

namespace sonora::ui {

class ReferenceLibrary {
public:
    static constexpr std::size_t kMaxReferences = 8;

    struct Hooks {
        std::function<ReferenceAnalysis(const std::string&, const std::atomic<bool>&)> analyse;
        std::function<bool(const std::string&)> exists;
        std::function<bool()> recording;   // may be empty: never
        JobRunner* runner = nullptr;       // not owned; outlives the library
    };

    explicit ReferenceLibrary(Hooks hooks);

    // False with `why`, in words for the operator, adding nothing: while
    // recording, past the eighth, or a path already there.
    bool add(const std::string& path, std::string& why);
    bool remove(std::size_t index);
    bool set_enabled(std::size_t index, bool enabled);
    // The stored list of a session: curves as they were, files looked for,
    // nothing analysed again except an entry stored without a curve.
    void replace(std::vector<ReferenceEntry> stored);

    // True when a finished analysis changed the list.
    bool poll();
    bool pending() const;

    const std::vector<ReferenceEntry>& entries() const { return entries_; }
    // Every enabled entry that has a curve.
    std::vector<spectral_match::Curve> enabled_curves() const;

private:
    struct Done {
        int id = 0;
        ReferenceAnalysis result;
    };
    // Shared with the jobs, so one finishing late writes somewhere alive.
    struct Inbox {
        std::mutex mutex;
        std::vector<Done> done;
    };
    void start(const ReferenceEntry& entry);

    Hooks hooks_;
    std::vector<ReferenceEntry> entries_;
    std::shared_ptr<Inbox> inbox_ = std::make_shared<Inbox>();
    int next_id_ = 1;
};

}  // namespace sonora::ui
