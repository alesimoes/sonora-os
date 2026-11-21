// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/session_saver.h"

#include <utility>

namespace sonora {

SessionSaver::SessionSaver(Checkpoints checkpoints, Ready ready, std::chrono::milliseconds poll,
                           session_files::SessionFolder::SyncDirectory sync_directory,
                           std::size_t backups)
    : checkpoints_(std::move(checkpoints)),
      ready_(std::move(ready)),
      poll_(poll),
      folder_(sync_directory),
      rotation_(sync_directory),
      backups_(backups) {
    folder_.set_backups(backups);
}

SessionSaver::~SessionSaver() { stop(); }

void SessionSaver::start() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (thread_.joinable()) return;
    stopping_ = false;
    thread_ = std::thread([this]() { run(); });
}

void SessionSaver::stop() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
    }
    wake_.notify_all();
    if (thread_.joinable()) thread_.join();
}

void SessionSaver::set_backups(std::size_t backups) {
    std::lock_guard<std::mutex> lock(mutex_);
    backups_ = backups;
}

void SessionSaver::set_autosave_keep(std::size_t keep) {
    std::lock_guard<std::mutex> lock(mutex_);
    autosave_keep_ = keep;
}

void SessionSaver::set_take_open(bool open) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (take_open_ == open) return;
        take_open_ = open;
    }
    wake_.notify_all();
}

void SessionSaver::set_transport_stopped(bool stopped) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopped_ == stopped) return;
        stopped_ = stopped;
    }
    wake_.notify_all();
}

void SessionSaver::submit(Job job) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        // Counted only when a client waits: take_done() uncounts by seq.
        if (job.seq != 0) ++in_hand_;
        jobs_.push_back(std::move(job));
    }
    wake_.notify_all();
}

std::vector<SessionSaver::Done> SessionSaver::take_done() {
    std::vector<Done> out;
    std::lock_guard<std::mutex> lock(mutex_);
    out.swap(done_);
    for (const Done& d : out) {
        if (d.seq != 0) --in_hand_;
    }
    return out;
}

void SessionSaver::fence() {
    std::unique_lock<std::mutex> lock(mutex_);
    if (!thread_.joinable()) return;
    fencing_ = true;
    wake_.notify_all();
    idle_.wait(lock, [this]() { return stopping_ || (jobs_.empty() && !busy_); });
    fencing_ = false;
    clean_pending_ = false;
}

std::size_t SessionSaver::pending() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return in_hand_;
}

bool SessionSaver::pace(std::unique_lock<std::mutex>& lock) {
    if (!take_open_ || stopping_ || fencing_) return false;
    // A bump after the save arrived, not one already behind it: the next
    // checkpoint may be due any moment, and a commit must not sit in front
    // of it.
    const uint32_t at = checkpoints_();
    bool waited = false;
    while (take_open_ && !stopping_ && !fencing_ && checkpoints_() == at) {
        waited = true;
        wake_.wait_for(lock, poll_);
    }
    if (waited) paced_.fetch_add(1, std::memory_order_acq_rel);
    return waited;
}

void SessionSaver::clean(Done& out) {
    std::string caution;
    folder_.clean(caution);
    cleanups_.fetch_add(1, std::memory_order_acq_rel);
    if (!caution.empty()) out.notice = caution;
}

void SessionSaver::rotate_autosave(const std::string& session_file, bool take_open, std::string& caution) {
    const std::size_t before = rotation_.copies_written();
    std::string said;
    rotation_.after_autosave(folder_, session_files::autosave_file_of(session_file), take_open, said);
    if (rotation_.copies_written() != before) autosave_copies_.fetch_add(1, std::memory_order_acq_rel);
    // A copy that failed is a caution of an autosave already written.
    if (!said.empty()) caution = caution.empty() ? said : caution + "; " + said;
}

void SessionSaver::run() {
    std::unique_lock<std::mutex> lock(mutex_);
    for (;;) {
        wake_.wait(lock, [this]() {
            return stopping_ || !jobs_.empty() || (clean_pending_ && stopped_ && !take_open_);
        });
        if (!jobs_.empty()) {
            Job job = std::move(jobs_.front());
            jobs_.pop_front();
            busy_ = true;
            folder_.set_backups(backups_);
            rotation_.set_keep(autosave_keep_);
            Done d;
            d.kind = job.kind;
            d.client = job.client;
            d.seq = job.seq;
            d.paced = pace(lock);
            if (job.kind == Kind::States) {
                lock.unlock();
                std::string why;
                d.ok = folder_.write_states(job.file, job.states, why) &&
                       folder_.sync_plugin_files(job.file, job.plugin_files, why);
                d.message = d.ok ? std::string() : why;
                job = Job{};
                lock.lock();
                done_.push_back(std::move(d));
                busy_ = false;
                idle_.notify_all();
                lock.unlock();
                if (ready_) ready_();
                lock.lock();
                continue;
            }
            // Read with the pacing, under the lock: a take that opened after
            // the save began defers only its cleanup.
            const bool defer_clean = take_open_;
            lock.unlock();
            std::string why, caution;
            d.file = job.file;
            d.copy = job.copy;
            switch (job.kind) {
                case Kind::SaveAs:
                    d.ok = folder_.save_as(job.file, job.bytes, job.document, job.state_source, job.media,
                                           why, caution, &d.report);
                    break;
                case Kind::Autosave:
                    if (!job.adopt.empty()) folder_.adopt_autosave(job.file, job.adopt);
                    d.ok = folder_.autosave(job.file, job.document, "sonora-engine", job.state_source, why,
                                            caution);
                    if (d.ok) autosaves_.fetch_add(1, std::memory_order_acq_rel);
                    d.set_aside = folder_.set_aside();
                    if (d.ok) rotate_autosave(job.file, defer_clean, caution);
                    break;
                default:
                    d.ok = folder_.save(job.file, job.bytes, job.document, why, caution, job.state_source);
                    break;
            }
            d.message = d.ok ? caution : why;
            // O4, after a durable save only: with the folder unsynced the old
            // session file can come back after a power cut, and its sequence
            // files must still be there. A new folder has nothing to clean.
            const bool durable = d.ok && caution.empty() && job.kind != Kind::SaveAs;
            if (durable && !defer_clean) {
                clean(d);
                // Said with the save's own reply, as a caution.
                d.message = std::move(d.notice);
                d.notice.clear();
            }
            // The document's states may be freed here, off the control thread.
            job = Job{};
            lock.lock();
            if (durable && defer_clean) clean_pending_ = true;
            // The file on disk may still be the one a deferred cleanup's save
            // replaced; the next durable save's cleanup covers it. A Save As
            // has left that folder: its next save cleans it.
            if (!durable) clean_pending_ = false;
            done_.push_back(std::move(d));
            busy_ = false;
            idle_.notify_all();
            lock.unlock();
            if (ready_) ready_();
            lock.lock();
            continue;
        }
        if (clean_pending_ && stopped_ && !take_open_) {
            clean_pending_ = false;
            busy_ = true;
            lock.unlock();
            Done d;
            clean(d);
            lock.lock();
            busy_ = false;
            idle_.notify_all();
            if (!d.notice.empty()) {
                done_.push_back(std::move(d));
                lock.unlock();
                if (ready_) ready_();
                lock.lock();
            }
            continue;
        }
        if (stopping_) return;
    }
}

}  // namespace sonora
