// SPDX-License-Identifier: GPL-3.0-or-later
//
// THE MODEL SEAM. Everything the Edit and Mix windows know about the
// session's timeline and mix passes through `TimelineDocument`, the way
// everything they know about the engine passes through EngineAdapter.
//
// The model is common/model's (ADR-0007 M8): its Snapshot, its pure
// apply(), its byte-bounded History. Since M7 the document sonora-ui edits
// is the engine's: `ReplicaDocument` (replica_document.h) keeps a
// model::Replica fed by the engine's updates and shows it with the requests
// in flight applied on top. `ModelDocument` holds a History in this
// process, for the tests that need no engine.
//
//   TimelineDocument          ReplicaDocument, on the engine
//   ------------------------  ---------------------------------------------
//   submit(op)                ModelAction::Apply with the resolved op;
//                             shown at once, taken back if refused
//   undo / redo               ModelAction::Undo / Redo
//   reset (File > Open)       ModelAction::Load with the session file's
//                             path and bytes; every replica gets a Snapshot
//   reserve_id                from what is shown; a clash with another
//                             interface's edit is refused by the engine
//
// Still open: the edit controller resolves operations here, in the
// interface. Moving the resolve_* functions to engine/control, so a key is
// a command the engine resolves and allocates ids for, is the next step.
//
// Rules that keep the swap mechanical:
//
//   - The edit controller *resolves* commands into fully resolved
//     operations (edit_controller.cpp, the resolve_* functions). That code
//     moves to engine/control unchanged; nothing else builds an operation.
//   - Nothing here is Qt, and nothing outside SessionModel and main.cpp holds
//     a TimelineDocument.
//   - A drag in progress is interface state (EditController::drag), drawn
//     outside the model, as the spec says; only the drop is an operation.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

#include "model_access.h"
#include "sonora/model/history.h"
#include "sonora/model/preset_step.h"

namespace sonora::ui {

class TimelineDocument {
public:
    virtual ~TimelineDocument() = default;

    virtual const model::Snapshot& snapshot() const = 0;
    // Applies `op`. On refusal the snapshot is unchanged and `why` says what
    // was refused, for the status line.
    virtual bool submit(const model::Operation& op, std::string& why) = 0;
    // submit() for a caller that must not claim success before the engine
    // answers: `done` runs once, with the engine's own words on a refusal,
    // and the refusal is then not also sent to the status line. False (and
    // `done` never called) when the edit was refused before it was sent.
    // Lost is not a refusal: the engine may have applied the edit before the
    // link went, and only its next Snapshot says which, so a caller must not
    // tell the operator "nothing was applied" and invite a second send.
    // A local document has no engine to ask: it answers at once.
    enum class EditAck { Ok, Refused, Lost };
    using EditDone = std::function<void(EditAck ack, const std::string& message)>;
    virtual bool submit_acked(const model::Operation& op, EditDone done, std::string& why) {
        if (!submit(op, why)) return false;
        done(EditAck::Ok, std::string());
        return true;
    }
    virtual bool undo(std::string& why) = 0;
    virtual bool redo(std::string& why) = 0;
    virtual bool can_undo() const = 0;
    virtual bool can_redo() const = 0;
    // A session Open is sent and not yet answered, so every edit, undo and
    // redo is refused ("still opening"). Read-only: asking changes nothing.
    // A document held here opens at once.
    virtual bool opening() const { return false; }
    // What undo and redo would move over (History::undo_label): a
    // compound's label ("Paste"), else the operation's type. Empty when
    // there is nothing to undo or redo.
    virtual std::string undo_label() const = 0;
    virtual std::string redo_label() const = 0;
    // The steps undo and redo can reach, as the Undo History window lists
    // them: undo_depth() is where the document is, step 0 the floor.
    virtual const model::History& history() const = 0;
    // An id no operation has introduced and none will be given twice, for an
    // operation being resolved: at least the snapshot's next_id, which is
    // what apply() checks.
    virtual model::Id reserve_id() = 0;
    // `count` more ids reserved after one already taken, for a planner that
    // numbered its members from that one onwards (range_shift.h).
    void reserve_ids(std::size_t count) {
        for (std::size_t i = 0; i < count; ++i) reserve_id();
    }
    // A different session (one was opened): the snapshot replaced, and a new
    // history, because undo never crosses into another session. Refused,
    // with `why`, when the document's owner cannot be reached. `file` is the
    // session file it was read from, an absolute path, which the engine
    // takes the session's folder from (ADR-0018 §2); empty for a session
    // with no file yet.
    virtual bool reset(model::Snapshot s, const std::string& file, std::string& why) = 0;
    bool reset(model::Snapshot s, std::string& why) { return reset(std::move(s), {}, why); }
    // Restore from autosave (ADR-0303, protocol 105): as reset(), but the
    // engine opens the session as of its newer autosave when it has one,
    // keeping `file` as the session file; on_restored then says when that
    // autosave was written (Unix ms). Without an engine it is reset().
    virtual bool reset_restoring(model::Snapshot s, const std::string& file, std::string& why) {
        return reset(std::move(s), file, why);
    }
    std::function<void(uint64_t at_ms)> on_restored;
    uint64_t revision() const { return snapshot().revision; }
    // Changes whenever the document may have become another session (an
    // Open here, or a whole document from the engine), whose ids mean other
    // things: something that waited across it must not act on an id.
    uint64_t session_generation() const { return session_generation_; }

    // Brings the document's plugin values up to date with the running
    // plugins (ADR-0012 §8, ModelAction::FlushPluginState): before File >
    // Save, and before an insert is copied. `insert` is kNoId for every
    // insert. `done` is called exactly once, now or from a later tick, once
    // the updates the flush caused are in snapshot(); `ok` false says which
    // plugins' state could not be had (the others' still arrived). Here no
    // plugin runs in this process, so the document is already current.
    using FlushDone = std::function<void(bool ok, const std::string& why)>;
    virtual void flush_plugin_state(model::Id insert, FlushDone done) {
        (void)insert;
        done(true, {});
    }

    // File > Save (ModelAction::Save, ADR-0015 update of 2026-10-25): the
    // document's owner writes `bytes`, a canonical session file of
    // snapshot(), to the absolute path `file`, with the MIDI sequence files
    // it names, and cleans up. `done` is called exactly once, now or from a
    // later tick: `ok` true once the file is in place, with `message` empty
    // when the save is durable or a caution when it is not; `ok` false with
    // the reason when the save did not happen and the previous file is as
    // it was. The interface never writes a session folder itself.
    using SaveDone = std::function<void(bool ok, const std::string& message)>;
    virtual void save_session(const std::string& file, std::string bytes, SaveDone done) {
        (void)file;
        (void)bytes;
        done(false, "there is no engine to save the session");
    }

    // "Revert to saved" (ModelAction::DiscardAutosave, ADR-0303): the engine
    // loads the saved file again and sets the autosave aside. `done` as for
    // flush_plugin_state: from the tick whose updates hold the saved file.
    virtual void discard_autosave(FlushDone done) {
        done(false, "there is no engine to revert from");
    }

    // File > Save As and Save Copy In (ModelAction::SaveAs, protocol 29):
    // the document's owner makes `file`'s folder a new session folder from
    // the active one's media and writes `bytes` there last; `flags` are
    // contracts/api's kSaveAs*. Unless a copy, the owner moves the session
    // there, and says so (the SessionFolder event) before `done`. `done` as
    // for save_session; ok with a caution when the copy is written and the
    // session could not move.
    virtual void save_session_as(const std::string& file, uint32_t flags, std::string bytes,
                                 SaveDone done) {
        (void)file;
        (void)flags;
        (void)bytes;
        done(false, "there is no engine to save the session");
    }

protected:
    uint64_t session_generation_ = 0;
};

// The document, held here. Undo is common/model's History: a pointer over
// immutable EditStates, bounded by bytes, with a floor below which steps
// are evicted (ADR-0009 §1). Mix and settings operations change the
// snapshot and push no step.
class ModelDocument final : public TimelineDocument {
public:
    explicit ModelDocument(model::Snapshot initial,
                           std::size_t budget_bytes = model::History::kDefaultBudget);

    const model::Snapshot& snapshot() const override { return history_.current(); }
    bool submit(const model::Operation& op, std::string& why) override;
    bool undo(std::string& why) override;
    bool redo(std::string& why) override;
    bool can_undo() const override { return history_.can_undo(); }
    bool can_redo() const override { return history_.can_redo(); }
    std::string undo_label() const override { return history_.undo_label(); }
    std::string redo_label() const override { return history_.redo_label(); }
    model::Id reserve_id() override;
    using TimelineDocument::reset;
    bool reset(model::Snapshot s, const std::string& file, std::string& why) override;

    const model::History& history() const override { return history_; }

    // What stands in for the engine's saver: the tests give it
    // common/session_files, which this library does not link. Unset, a save
    // is refused.
    using Saver = std::function<bool(const std::string& file, const std::string& bytes,
                                     const model::Snapshot& document, std::string& why,
                                     std::string& caution)>;
    void set_saver(Saver saver) { saver_ = std::move(saver); }
    void save_session(const std::string& file, std::string bytes, SaveDone done) override;
    // The same for Save As; unset, refused.
    using SaverAs = std::function<bool(const std::string& file, uint32_t flags, const std::string& bytes,
                                       const model::Snapshot& document, std::string& why,
                                       std::string& caution)>;
    void set_saver_as(SaverAs saver) { saver_as_ = std::move(saver); }
    void save_session_as(const std::string& file, uint32_t flags, std::string bytes,
                         SaveDone done) override;

private:
    Saver saver_;
    SaverAs saver_as_;
    std::size_t budget_;
    model::History history_;
    model::PresetSteps preset_steps_;  // what an engine does for ReplicaDocument (ADR-0393)
    model::Id next_unreserved_ = 0;
};

// An empty session with `tracks` mono tracks named "Audio 1".., each with one
// empty playlist and its input on the capture channel of the same index,
// at 01:00:00:00, 120 bpm 4/4. Built through apply(), so it is valid by the
// same checks a loaded file passes.
model::Snapshot make_empty_session(uint32_t tracks, uint32_t sample_rate);

// The same, with named tracks and sources and regions laid out the way a
// tracking session looks, for the demo and the screenshots. The sources
// name files that do not exist: their audio is synthetic, and the window
// says so.
model::Snapshot make_demo_session(uint32_t tracks, uint32_t sample_rate);

}  // namespace sonora::ui
