// SPDX-License-Identifier: GPL-3.0-or-later
//
// The engine's saver thread (session-format.md, "Saving"; ADR-0015 §6 and
// its update of 2026-10-25): File > Save's writes, off the document thread,
// paced behind the disk thread's checkpoints while a take is open.
//
// The control thread hands it a save: the session file's path, the bytes a
// client serialised, and the engine's document as it is now (immutable and
// shared, so it is read here while the control thread goes on). The saver
// writes the sequence files those bytes name and then the session file
// (common/session_files), cleans up, and hands back the result, which the
// control thread sends as the client's reply.
//
// Pacing, while a take is open: on ext4 every fdatasync and folder fsync
// forces a journal commit, which under data=ordered also flushes the take
// files' dirty pages, so a save could push the disk thread's own syncs
// into a capture overrun. The saver therefore waits for the disk thread's
// checkpoint counter to move after the save arrived, and only then touches
// the disk: its commits sit just behind a checkpoint, never in front of
// one, and flush only what was written since it. One save per bump, so at
// most one batch per checkpoint period. Cleanup after such a save waits for
// the transport to stop. The disk thread never waits for the saver.
//
// Never on the audio thread. Its own thread may block on the medium for as
// long as the medium takes; nothing else waits for it.
#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "sonora/autosave_rotation.h"
#include "sonora/model/model.h"
#include "sonora/session_files/session_folder.h"

namespace sonora {

class SessionSaver {
public:
    // The disk thread's checkpoint passes so far (DiskThread::checkpoints()),
    // asked from the saver thread.
    using Checkpoints = std::function<uint32_t()>;
    // Called on the saver thread each time a result is ready to take.
    using Ready = std::function<void()>;

    // Save: File > Save, as above. States: a FlushPluginState's plugin
    // states written to "Plugin State/" in the session folder `file`
    // (ADR-0012 §6.1), paced as a save is and in the same queue, so a Save
    // sent after the flush's reply finds them on the medium. No cleanup.
    // SaveAs: Save As or Save Copy In (ADR-0018 §5, update of 2026-10-27),
    // a new folder for `file` made from `state_source`'s media and states,
    // never paced, since the control thread refuses one while a take is
    // open; the control thread enters the folder after, or not, for a copy.
    // Autosave: the engine's own (session-format.md, "Autosave"), `document`
    // serialised on this thread and written to the autosave of `file`,
    // paced and cleaned up as a save is; seq 0, so no client is answered.
    enum class Kind { Save, States, SaveAs, Autosave };
    struct Job {
        Kind kind = Kind::Save;
        uint64_t client = 0;
        uint64_t seq = 0;   // States: the flush's id, never 0; Autosave: 0
        std::string file;
        std::string bytes;
        model::Snapshot document;
        std::vector<session_files::StateFile> states;
        // States: the plugin files those states name, by path relative to
        // `file` (ADR-0029 §6). The hosts wrote them; each is checked to be
        // there, with its size and through no link, and its folder synced,
        // before the reply lets the document name it.
        std::map<std::string, model::PluginFileRef> plugin_files;
        // Save: the folder whose "Plugin State/" the flushes wrote (the
        // engine's --dir); the states the bytes name are copied from it into
        // the session file's own folder (SessionFolder::save, step 3).
        // SaveAs: the folder copied from.
        std::string state_source;
        // SaveAs: the media go too ("All audio files"); false only for a copy.
        bool media = true;
        // SaveAs: a Save Copy In, after which the session stays where it is.
        bool copy = false;
        // Autosave: the bytes the session was restored from (ADR-0303); the
        // autosave holding them is this saver's to replace, not to set aside.
        std::string adopt;
    };
    struct Done {
        Kind kind = Kind::Save;
        uint64_t client = 0;
        uint64_t seq = 0;   // 0: no reply, only `notice` (a deferred cleanup's)
        bool ok = false;
        // The reason when not ok; a caution, or empty, when ok.
        std::string message;
        // For every client: what a cleanup could not do.
        std::string notice;
        // The save waited for a checkpoint.
        bool paced = false;
        // An autosave: the name an earlier run's autosave was moved to.
        std::string set_aside;
        // The job's file and, for SaveAs, whether it was a copy.
        std::string file;
        bool copy = false;
        session_files::SaveAsReport report;
    };

    // `sync_directory` is for the tests (SessionFolder::SyncDirectory).
    // `backups`: the rotated backups each save keeps (SessionFolder).
    SessionSaver(Checkpoints checkpoints, Ready ready,
                 std::chrono::milliseconds poll = std::chrono::milliseconds(2),
                 session_files::SessionFolder::SyncDirectory sync_directory = nullptr,
                 std::size_t backups = session_files::kDefaultBackups);
    ~SessionSaver();
    SessionSaver(const SessionSaver&) = delete;
    SessionSaver& operator=(const SessionSaver&) = delete;

    void start();
    // Finishes the saves already handed over, unpaced, then joins. A
    // deferred cleanup is dropped: the next save's cleanup covers it.
    void stop();

    // --- the control thread ---
    // Whether a take is open and whether the transport is stopped, as the
    // control thread last saw them; set every turn of its loop.
    void set_take_open(bool open);
    void set_transport_stopped(bool stopped);
    void submit(Job job);
    // The rotated backups each later save keeps (Preferences, ADR-0204
    // section 4): a job already handed over keeps the count it was taken with.
    void set_backups(std::size_t backups);
    // The rotated autosave copies kept (ADR-0303 §4, AutosaveRotation).
    void set_autosave_keep(std::size_t keep);
    std::vector<Done> take_done();
    // Waits until every job handed over is written, unpaced, and drops a
    // deferred cleanup: a Load calls it before the session leaves its
    // folder, which is unlocked from then on and is the folder the jobs
    // and a cleanup write (ADR-0018 §1). Their results wait in take_done().
    // Returns at once when the thread is not running.
    void fence();

    // For the tests and the measurement: saves that waited for a
    // checkpoint, and cleanups run.
    uint64_t paced_saves() const { return paced_.load(std::memory_order_acquire); }
    uint64_t cleanups() const { return cleanups_.load(std::memory_order_acquire); }
    // Saves handed over and not yet taken back with take_done(); an
    // autosave, which no client waits for, is not counted.
    std::size_t pending() const;
    // Autosaves written, for the tests.
    uint64_t autosaves() const { return autosaves_.load(std::memory_order_acquire); }
    // Rotated autosave copies written, for the tests.
    uint64_t autosave_copies() const { return autosave_copies_.load(std::memory_order_acquire); }

private:
    void run();
    // Waits, when a take is open, for the checkpoint counter to move.
    // True when it waited.
    bool pace(std::unique_lock<std::mutex>& lock);
    void clean(Done& out);
    // After an autosave of `session_file` lands: a rotated copy, maybe.
    void rotate_autosave(const std::string& session_file, bool take_open, std::string& caution);

    Checkpoints checkpoints_;
    Ready ready_;
    std::chrono::milliseconds poll_;
    session_files::SessionFolder folder_;   // the saver thread's alone
    AutosaveRotation rotation_;             // the saver thread's alone

    mutable std::mutex mutex_;
    std::condition_variable wake_;
    // fence()'s: the thread has nothing queued and nothing in hand.
    std::condition_variable idle_;
    std::deque<Job> jobs_;
    bool busy_ = false;      // a job or a cleanup between the queue and done_
    bool fencing_ = false;   // a fence() waits: no pacing
    std::vector<Done> done_;
    std::size_t in_hand_ = 0;   // submitted, not yet taken back
    bool stopping_ = false;
    bool take_open_ = false;
    bool stopped_ = true;
    bool clean_pending_ = false;
    // Handed to folder_ as each job is taken, on the saver thread.
    std::size_t backups_ = 0;
    std::size_t autosave_keep_ = 5;
    std::thread thread_;

    std::atomic<uint64_t> paced_{0};
    std::atomic<uint64_t> cleanups_{0};
    std::atomic<uint64_t> autosaves_{0};
    std::atomic<uint64_t> autosave_copies_{0};
};

}  // namespace sonora
