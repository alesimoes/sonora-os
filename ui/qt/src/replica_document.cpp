// SPDX-License-Identifier: GPL-3.0-or-later
#include "replica_document.h"

#include <algorithm>
#include <utility>

#include "sonora/api/autosave_restore.h"
#include "sonora/api/wire.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/session_file.h"

namespace sonora::ui {

namespace {

model::ReplicationUpdate from_wire(const api::ModelUpdate& m) {
    model::ReplicationUpdate u;
    switch (m.kind) {
        case api::ModelUpdateKind::Op: u.kind = model::ReplicationUpdate::Kind::Op; break;
        case api::ModelUpdateKind::Undo: u.kind = model::ReplicationUpdate::Kind::Undo; break;
        case api::ModelUpdateKind::Redo: u.kind = model::ReplicationUpdate::Kind::Redo; break;
        case api::ModelUpdateKind::Snapshot:
            u.kind = model::ReplicationUpdate::Kind::Snapshot;
            break;
        case api::ModelUpdateKind::SnapshotHeader:
            u.kind = model::ReplicationUpdate::Kind::SnapshotHeader;
            break;
        case api::ModelUpdateKind::SnapshotPart:
            u.kind = model::ReplicationUpdate::Kind::SnapshotPart;
            break;
    }
    u.part_count = m.part_count;
    u.part_bytes = m.part_bytes;
    u.revision = m.revision;
    u.undo_floor = m.undo_floor;
    u.next_id = m.next_id;
    u.bytes = m.bytes;
    u.label = m.label;
    return u;
}

constexpr const char* kOffline = "the engine is not connected; nothing was changed";
constexpr const char* kResyncing =
    "the interface is catching up with the engine's document; nothing was changed";

}  // namespace

ReplicaDocument::ReplicaDocument(Submit submit, model::Snapshot placeholder)
    : submit_(std::move(submit)), placeholder_(placeholder), shown_(std::move(placeholder)) {}

uint64_t ReplicaDocument::send(api::ModelAction action, std::string bytes) {
    api::ModelRequest r;
    r.action = action;
    r.op = std::move(bytes);
    return submit_(r);
}

void ReplicaDocument::request_resync() {
    resync_seq_ = send(api::ModelAction::Resync, {});
    resync_pending_ = true;
    resync_refused_.clear();
    ++resyncs_sent_;
}

bool ReplicaDocument::opening() const {
    return std::any_of(pending_.begin(), pending_.end(), [](const Pending& p) {
        return (p.kind == Pending::Kind::Load && !p.answered) || p.kind == Pending::Kind::LoadPart;
    });
}

bool ReplicaDocument::refuse_while_lost(std::string& why) {
    if (offline_) {
        why = kOffline;
        return true;
    }
    // A request carries no session tag: sent before the engine answers a
    // Load, it would be applied to the session the engine kept if it refuses
    // that Load, where the same ids usually name other things.
    if (opening()) {
        why = "the session is still opening; nothing was changed";
        return true;
    }
    if (!resyncing()) return false;
    if (!resync_pending_ && !resync_refused_.empty()) {
        why = "the engine could not send its document (" + resync_refused_ +
              "); asked again; nothing was changed";
        request_resync();
        return true;
    }
    why = kResyncing;
    return true;
}

bool ReplicaDocument::submit(const model::Operation& op, std::string& why) {
    return submit_acked(op, EditDone(), why);
}

bool ReplicaDocument::submit_acked(const model::Operation& op, EditDone done, std::string& why) {
    if (refuse_while_lost(why)) return false;
    // Checked here first, against what is shown, so a refusal the engine
    // would make anyway reaches the status line in this frame, unsent.
    model::History trial = shown_;
    if (!trial.apply(op, why)) return false;
    std::string bytes;
    if (!model::encode_operation(op, bytes, why)) return false;
    Pending p;
    p.kind = Pending::Kind::Apply;
    p.op = op;
    p.done = std::move(done);
    p.seq = send(api::ModelAction::Apply, std::move(bytes));
    pending_.push_back(std::move(p));
    shown_ = std::move(trial);
    return true;
}

bool ReplicaDocument::undo(std::string& why) {
    if (refuse_while_lost(why)) return false;
    if (!shown_.undo()) {
        why = "nothing to undo";
        return false;
    }
    Pending p;
    p.kind = Pending::Kind::Undo;
    p.seq = send(api::ModelAction::Undo, {});
    pending_.push_back(std::move(p));
    return true;
}

bool ReplicaDocument::redo(std::string& why) {
    if (refuse_while_lost(why)) return false;
    if (!shown_.redo()) {
        why = "nothing to redo";
        return false;
    }
    Pending p;
    p.kind = Pending::Kind::Redo;
    p.seq = send(api::ModelAction::Redo, {});
    pending_.push_back(std::move(p));
    return true;
}

model::Id ReplicaDocument::reserve_id() {
    next_unreserved_ = std::max(next_unreserved_, shown_.current().next_id);
    return next_unreserved_++;
}

bool ReplicaDocument::reset(model::Snapshot s, const std::string& file, std::string& why) {
    return load_session(std::move(s), file, false, why);
}

bool ReplicaDocument::reset_restoring(model::Snapshot s, const std::string& file,
                                      std::string& why) {
    return load_session(std::move(s), file, true, why);
}

bool ReplicaDocument::load_session(model::Snapshot s, const std::string& file, bool restore,
                                   std::string& why) {
    if (offline_) {
        why = kOffline;
        return false;
    }
    model::WriteInfo info;
    info.written_by = "sonora-ui";
    std::string session, error;
    std::vector<std::string> parts;
    // With its MIDI, in parts: the engine reads nothing from this folder.
    if (!model::encode_load_parts(s, info, session, parts, error, nullptr,
                                  api::wire::kMaxPartBytes)) {
        why = "the session could not be sent to the engine: " + error;
        return false;
    }
    // Checked before it is shown: over the caps the engine never receives
    // it, and the screen would hold a session the engine did not load.
    uint64_t total = 0;
    for (const std::string& part : parts) total += part.size();
    if (total > max_snapshot_bytes() || session.size() > api::wire::kMaxModelBytes) {
        why = "the session's MIDI is " + std::to_string(total) +
              " bytes, over this interface's limit of " + std::to_string(max_snapshot_bytes()) +
              " (--max-snapshot-mib)";
        if (session.size() > api::wire::kMaxModelBytes) {
            why = "the session file is " + std::to_string(session.size()) +
                  " bytes, over the " + std::to_string(api::wire::kMaxModelBytes) +
                  " a Load can carry";
        }
        return false;
    }
    for (std::string& part : parts) {
        Pending p;
        p.kind = Pending::Kind::LoadPart;
        p.seq = send(api::ModelAction::LoadPart, std::move(part));
        pending_.push_back(std::move(p));
    }
    Pending p;
    p.kind = Pending::Kind::Load;
    p.load = s;
    api::LoadOptions options;
    options.restore_autosave = restore;
    p.seq = send(api::ModelAction::Load, api::wire::encode_load(file, session, options));
    pending_.push_back(std::move(p));
    shown_ = model::History(std::move(s), shown_.budget());
    next_unreserved_ = 0;
    ++session_generation_;
    return true;
}

void ReplicaDocument::discard_autosave(FlushDone done) {
    if (offline_) {
        done(false, kOffline);
        return;
    }
    Flush f;
    f.seq = send(api::ModelAction::DiscardAutosave, {});
    f.done = std::move(done);
    f.refused = "the engine could not go back to the saved file";
    f.lost = "the connection to the engine was lost before it answered; open the session again "
             "to see which file it holds";
    flushes_.push_back(std::move(f));
}

void ReplicaDocument::flush_plugin_state(model::Id insert, FlushDone done) {
    if (offline_) {
        done(false, kOffline);
        return;
    }
    Flush f;
    f.seq = send(api::ModelAction::FlushPluginState,
                 insert == kNoId ? std::string() : std::to_string(insert));
    f.done = std::move(done);
    f.refused = "the engine could not collect the plugins' state";
    f.lost = "the connection to the engine was lost before the plugins' state arrived";
    flushes_.push_back(std::move(f));
}

void ReplicaDocument::save_session(const std::string& file, std::string bytes, SaveDone done) {
    if (offline_) {
        done(false, kOffline);
        return;
    }
    Flush f;
    f.seq = send(api::ModelAction::Save, api::wire::encode_save(file, bytes));
    f.done = std::move(done);
    f.refused = "the engine could not save the session";
    f.lost = "the connection to the engine was lost before the save was answered; it may or may "
             "not have been written, so save again";
    flushes_.push_back(std::move(f));
}

void ReplicaDocument::save_session_as(const std::string& file, uint32_t flags, std::string bytes,
                                      SaveDone done) {
    if (offline_) {
        done(false, kOffline);
        return;
    }
    Flush f;
    f.seq = send(api::ModelAction::SaveAs, api::wire::encode_save_as(file, flags, bytes));
    f.done = std::move(done);
    f.refused = "the engine could not save the session as another";
    f.lost = "the connection to the engine was lost before the Save As was answered; look in the "
             "sessions folder for the new one before trying again";
    flushes_.push_back(std::move(f));
}

bool ReplicaDocument::set_link(bool up) {
    offline_ = !up;
    // A Resync asked of the old connection will not be answered; the new
    // one starts with the engine's Snapshot anyway.
    resync_pending_ = false;
    resync_seq_ = 0;
    resync_refused_.clear();
    // Whatever the old connection was asked to flush, it will never answer.
    std::vector<Flush> lost;
    lost.swap(flushes_);
    for (Flush& f : lost) f.done(false, f.lost);
    std::size_t dropped = 0;
    bool load_dropped = false;
    for (const Pending& p : pending_) {
        if (p.answered) continue;
        ++dropped;
        if (p.kind == Pending::Kind::LoadPart) continue;
        load_dropped = load_dropped || p.kind == Pending::Kind::Load;
    }
    if (dropped == 0) return false;
    std::vector<EditDone> unanswered;
    for (Pending& p : pending_)
        if (!p.answered && p.done) unanswered.push_back(std::move(p.done));
    pending_.erase(std::remove_if(pending_.begin(), pending_.end(),
                                  [](const Pending& p) { return !p.answered; }),
                   pending_.end());
    rebuild();
    if (on_refused) {
        on_refused("the connection to the engine was lost: " + std::to_string(dropped) +
                   (dropped == 1 ? " edit" : " edits") +
                   " it had not confirmed were dropped; the engine's document is shown");
    }
    if (load_dropped && on_load_abandoned) on_load_abandoned(std::string(), false);
    for (EditDone& d : unanswered) d(false, "the connection to the engine was lost before it answered");
    return true;
}

bool ReplicaDocument::receive(const std::vector<api::ModelUpdate>& updates,
                              const std::vector<api::CommandReply>& replies) {
    bool changed = false;
    bool applied = false;   // an update after this tick's replies reached the replica
    for (const api::ModelUpdate& m : updates) {
        // A part of a Snapshot changes nothing shown: the document before it
        // stays until its window has decoded (ADR-0015 §4).
        const bool part = m.kind == api::ModelUpdateKind::SnapshotHeader ||
                          m.kind == api::ModelUpdateKind::SnapshotPart;
        // The window of a Snapshot this replica abandoned at a bad part is
        // taken and dropped; it is not the document the Resync brings.
        const bool dropped_window = m.kind == api::ModelUpdateKind::Snapshot && abandoned_;
        // A whole document: possibly another session (another interface's
        // Open), possibly this one again after a Resync. Either way, an id
        // held across it is not to be trusted.
        if (m.kind == api::ModelUpdateKind::Snapshot && !dropped_window) {
            ++session_generation_;
            // The answer to a Resync, or a whole document anyway: the loss
            // it was asked for is over, whether this one loads or not.
            resync_pending_ = false;
            resync_refused_.clear();
        }
        if (m.kind == api::ModelUpdateKind::SnapshotHeader) abandoned_ = false;
        std::string why;
        if (replica_.receive(from_wire(m), why)) {
            if (dropped_window) abandoned_ = false;
            applied = applied || (!part && !dropped_window);
            if (part) continue;
        } else if (m.kind == api::ModelUpdateKind::SnapshotHeader) {
            // Over this interface's own cap: asking again would bring the
            // same. Said once; the next edit asks again, after the setting
            // has been raised and the interface restarted, or the session
            // made smaller elsewhere.
            abandoned_ = true;
            resync_pending_ = false;
            resync_refused_ = why;
            if (on_refused) {
                on_refused("the engine could not send its document: " + why +
                           "; the interface is behind it and edits are refused");
            }
        } else if (part) {
            abandoned_ = true;
            if (!resync_pending_) request_resync();
        } else if (!resync_pending_) {
            // Lost track: the whole document again, undo window and all.
            // Once: the updates still on their way before the Snapshot fail
            // the same way and say nothing new.
            request_resync();
        }
        changed = true;
    }
    struct Flushed {
        FlushDone done;
        bool ok;
        std::string why;
    };
    std::vector<Flushed> flushed;
    std::vector<std::string> loads_refused;
    struct EditAnswer {
        EditDone done;
        bool ok;
        std::string why;
    };
    std::vector<EditAnswer> edit_answers;
    for (const api::CommandReply& r : replies) {
        if (resync_seq_ != 0 && r.seq == resync_seq_) {
            resync_seq_ = 0;
            // Accepted: the Snapshot follows. Refused: nothing follows, so
            // the loss is not over and the next edit asks again.
            if (r.result != DispatchResult::Ok && resync_pending_) {
                resync_pending_ = false;
                resync_refused_ = r.message.empty() ? "no reason given" : r.message;
                if (on_refused) {
                    on_refused("the engine could not send its document: " + resync_refused_ +
                               "; the interface is behind it and edits are refused");
                }
            }
            continue;
        }
        const auto f = std::find_if(flushes_.begin(), flushes_.end(),
                                    [&r](const Flush& x) { return x.seq == r.seq; });
        if (f != flushes_.end()) {
            flushed.push_back({std::move(f->done), r.result == DispatchResult::Ok,
                               r.message.empty() && r.result != DispatchResult::Ok
                                   ? std::string(f->refused)
                                   : r.message});
            flushes_.erase(f);
            continue;
        }
        const auto it = std::find_if(pending_.begin(), pending_.end(),
                                     [&r](const Pending& p) { return p.seq == r.seq; });
        if (it == pending_.end()) continue;
        // A part's own refusal is the Load's too, which the engine refuses
        // with the same reason, and that is the one said.
        if (it->kind == Pending::Kind::LoadPart) {
            pending_.erase(it);
            continue;
        }
        if (it->done) {
            edit_answers.push_back({std::move(it->done), r.result == DispatchResult::Ok,
                                    r.message.empty() && r.result != DispatchResult::Ok
                                        ? std::string("the engine refused the edit")
                                        : r.message});
            // The caller says it, held; the status line would say it twice.
            if (r.result != DispatchResult::Ok) on_refused_quietly_ = true;
        }
        if (r.result == DispatchResult::Ok) {
            it->answered = true;
            // Said by the engine's own reply, so a Load that opened the file
            // (0) is never mistaken for a restore.
            if (it->kind == Pending::Kind::Load && r.restored_from_autosave_at != 0 &&
                on_restored) {
                on_restored(r.restored_from_autosave_at);
            }
        } else {
            const bool load = it->kind == Pending::Kind::Load;
            pending_.erase(it);
            changed = true;
            std::string why = !r.message.empty() ? r.message
                              : load             ? "the engine refused the session"
                                                 : "the engine refused the edit";
            // The session says it: it knows the file, and holds the notice.
            if (load && on_load_abandoned) {
                loads_refused.push_back(std::move(why));
            } else if (on_refused && !on_refused_quietly_) {
                on_refused(why);
            }
            on_refused_quietly_ = false;
        }
    }
    // The engine sends a request's reply just before its update, so an
    // accepted request is in the replica once an update has been applied
    // after its reply. Usually both arrive in one tick. In a tick where
    // none applied (lost before it), they stay on top of the last good
    // document until the Snapshot, which has them; see the header for the
    // tick that loses track.
    if (applied) {
        const std::size_t before = pending_.size();
        pending_.erase(std::remove_if(pending_.begin(), pending_.end(),
                                      [](const Pending& p) { return p.answered; }),
                       pending_.end());
        changed = changed || pending_.size() != before;
    }
    if (changed) rebuild();
    // After the rebuild, so the session reads what is shown now. The engine
    // answers in order, so each refused Load is older than any still out.
    if (!loads_refused.empty()) {
        const bool load_out = std::any_of(pending_.begin(), pending_.end(), [](const Pending& p) {
            return p.kind == Pending::Kind::Load;
        });
        for (std::size_t i = 0; i < loads_refused.size(); ++i) {
            on_load_abandoned(loads_refused[i], load_out || i + 1 < loads_refused.size());
        }
    }
    // Last, so each sees the updates the flush caused: the engine sent them
    // before its reply, and they were applied above.
    for (Flushed& f : flushed) f.done(f.ok, f.why);
    for (EditAnswer& a : edit_answers) a.done(a.ok, a.why);
    return changed;
}

void ReplicaDocument::rebuild() {
    // The last document the engine's updates made, even after losing
    // track; the placeholder only before the first one.
    model::History h = replica_.history() != nullptr
                           ? *replica_.history()
                           : model::History(placeholder_, shown_.budget());
    for (const Pending& p : pending_) {
        std::string why;
        switch (p.kind) {
            case Pending::Kind::Apply: h.apply(p.op, why); break;
            case Pending::Kind::Undo: h.undo(); break;
            case Pending::Kind::Redo: h.redo(); break;
            case Pending::Kind::Load: h = model::History(*p.load, h.budget()); break;
            case Pending::Kind::LoadPart: break;
        }
    }
    shown_ = std::move(h);
}

}  // namespace sonora::ui
