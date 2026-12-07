// SPDX-License-Identifier: GPL-3.0-or-later
//
// Import Audio (ui.editing.import), without Qt: the files chosen are
// converted to the session's rate and copied into its "Audio Files/" as BWF
// on a worker thread, and then, on the interface thread, placed as one
// Compound -- a new track per file, its source, its region -- so one undo
// step takes the placement back. The sources are a pool outside undo
// (timeline-model.md), so undo leaves the copies on disk, as it does a take.
//
// The same shape as the engine's Consolidate: the file is written first and
// named by the AddSource that follows. A file written but not placed (the
// model refused, the session changed while it converted, the operator
// cancelled) is deleted, never left for the recovery offer to find.
//
// The worker never touches the controller or the document: everything it
// needs is copied in start(), and its results are read only after it has
// said it is done.
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "edit_controller.h"
#include "sonora/audio_import.h"
#include "sonora/session_files/session_writers.h"

namespace sonora::ui {

// The most channels one imported file may have: a track is mono or stereo.
constexpr int kImportMaxChannels = 2;

class AudioImporter {
public:
    enum class State { Idle, Running, Done, Failed, Cancelled };

    explicit AudioImporter(EditController& ctl) : ctl_(ctl) {}
    ~AudioImporter();
    AudioImporter(const AudioImporter&) = delete;
    AudioImporter& operator=(const AudioImporter&) = delete;

    // Checks every file (readable WAV, 1 or 2 channels) and starts copying
    // them into `<folder>/Audio Files/`. Refused, nothing started, with
    // `why` naming the file that is the problem.
    //
    // `target_track` (display index, -1 = none): the one file is placed on
    // that audio track's active playlist instead of on a track of its own
    // (the loop browser's Insert). It is refused here, before anything is
    // converted, when it is not a single file or the channels do not match.
    bool start(const std::vector<std::string>& files, const std::string& folder,
               bool at_insertion, std::string& why, int target_track = -1);

    State state() const { return state_.load(std::memory_order_acquire); }
    // 0 to 1000 across all the files.
    int progress() const;
    // The file being converted, for the status text.
    std::string current() const;
    // Why the last import failed; empty after a cancel.
    const std::string& failure() const { return failure_; }

    // How the next import is laid out when the caller wants more than a track
    // per file (Vocal Glue's harmony voices): each file's track name and pan,
    // and a folder holding the new tracks, all in the same Compound, so the one
    // undo step takes the folder and its tracks back. Cleared by commit() and
    // reset(). Names and pans are per file, in file order; sizes must match.
    struct Layout {
        std::string folder_name;            // empty: no folder
        std::vector<std::string> names;     // empty: the file's stem
        std::vector<float> pans;            // empty: centre
    };
    void set_layout(Layout l) { layout_ = std::move(l); }

    // Asks the worker to stop; it deletes what it wrote. Done when state()
    // leaves Running.
    void cancel() { cancel_.store(true, std::memory_order_relaxed); }

    // Once state() is Done, on the interface thread: names the tracks, and
    // submits the Compound. `folder` is where the session is now; if it or
    // the session's rate is not what start() saw, the copies are deleted and
    // nothing is placed. Always leaves the importer Idle.
    bool commit(const std::string& folder, std::string& why);
    // Deletes anything a Failed or Cancelled run left and goes Idle.
    void reset();

    // How many tracks one import may make (a Compound's member limit).
    static std::size_t most_files();

private:
    struct Item {
        std::string src;
        std::string stem;   // the region's and the track's name
        std::string rel;    // "Audio Files/<stem>.wav"
        std::string part;   // absolute, while being written
        std::string final_path;
        uint16_t channels = 0;
        int64_t frames = 0;
        bool floating = false;
        int64_t time_reference = 0;
        bool written = false;
    };

    void run();
    void discard_files();
    // Idle, and the session no longer marked as being written.
    void go_idle();
    bool commit_onto_track(std::string& why);

    EditController& ctl_;
    std::vector<Item> items_;
    std::string folder_;
    uint32_t rate_ = 0;
    bool at_insertion_ = false;
    model::Frames insertion_ = 0;
    model::Id target_playlist_ = 0;  // 0: a new track per file

    std::thread worker_;
    std::atomic<State> state_{State::Idle};
    std::atomic<bool> cancel_{false};
    std::atomic<int> item_progress_{0};
    std::atomic<std::size_t> item_index_{0};
    std::string failure_;
    Layout layout_;
    // Held from start() until the files are placed or deleted.
    session_files::SessionWriterMark writing_;
};

}  // namespace sonora::ui
