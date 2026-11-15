// SPDX-License-Identifier: GPL-3.0-or-later
//
// PluginEditorService over the hosts that run the inserts (ADR-0088 and its
// amendment of 2026-11-15, item 4). The rules live here, std only; the
// engine gives it an EditorHost that knows the document and the hosts
// (engine/control plugin_editors.h), and tests give it a fake one.
//
// Editors are kept by insert id, not by address: a track reorder or an
// insert moved changes {track, slot}, never which window is whose. The
// address is looked up when a request arrives and reported with each change.
//
// What the host may do, and what each does here:
//   EditorOpened  answering an open: Open; answering a raise (a second open
//                 of an Open editor) after the window had closed: Open again.
//   EditorFailed  answering an open: Failed with the host's text; answering
//                 a raise: nothing, the window was raised (decision 2).
//   EditorClosed  Closed, unless it is the answer to a CloseEditor sent here.
//   host gone     every editor it had, Opening or Open, Closed with why.
// A close while Opening is held until the host answers the open, then sent,
// so no window the operator gave up on is left behind.
//
// Control thread only; nothing here is on the audio thread.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "sonora/editor_service/plugin_editor_service.h"

namespace sonora::editor_service {

using InsertId = std::uint64_t;
// Which host an editor was opened on, as the EditorHost names it (the
// engine: the track's model id, one host per chain).
using HostKey = std::uint64_t;

class EditorHost {
public:
    virtual ~EditorHost() = default;

    // The insert at {track, slot} now; 0 when the slot is empty.
    virtual InsertId insert_at(TrackIndex track, SlotIndex slot) const = 0;
    // Where `insert` is now; false when the document no longer has it.
    virtual bool locate(InsertId insert, TrackIndex& track, SlotIndex& slot) const = 0;

    struct Sent {
        std::uint32_t request = 0;  // 0: not sent, `why` says why
        HostKey host = 0;
    };
    // OpenEditor to the host running `insert`. Not sent when no host runs it
    // (inactive, its chain starting or restarting, hosting off) or the host
    // would not take the message.
    virtual Sent send_open(InsertId insert, std::string& why) = 0;
    // CloseEditor to that host; nothing when no host runs it.
    virtual void send_close(InsertId insert) = 0;
};

// Every change with the insert it is about, for the wire's event.
using InsertListener = std::function<void(InsertId, TrackIndex, SlotIndex, const EditorStatus&)>;

class HostedEditorService final : public PluginEditorService {
public:
    explicit HostedEditorService(EditorHost& host) : host_(host) {}

    EditorStatus open(TrackIndex track, SlotIndex slot) override;
    void close(TrackIndex track, SlotIndex slot) override;
    EditorStatus status(TrackIndex track, SlotIndex slot) const override;
    void set_listener(EditorListener listener) override { listener_ = std::move(listener); }
    void set_insert_listener(InsertListener listener) { insert_listener_ = std::move(listener); }

    // open() with its refusal: false, with `why`, only when the slot is
    // empty. An insert that cannot show its editor is Failed with the
    // reason instead, so the operator is offered the generic one.
    bool request_open(TrackIndex track, SlotIndex slot, std::string& why);

    // ---- from the hosts, mapped to inserts by the engine
    void opened(std::uint32_t request);
    void failed(std::uint32_t request, const std::string& text);
    // EditorClosed for any reason; `why` is the engine's for a host
    // stopping, empty when the operator closed the window.
    void closed(InsertId insert, const std::string& why);
    // The host is gone: crashed, stopped, restarting, or replaced by an edit
    // of its chain. Its Opening and Open editors report Closed with `why`.
    void host_gone(HostKey host, const std::string& why);

    // ---- from the document
    // It changed: addresses looked up again (a move reports the new one),
    // and an editor whose insert left the document is Closed.
    void document_changed();
    // A session opened: every editor of the last one Closed, nothing kept.
    void session_opened(const std::string& why);

    // Inserts with an editor that is not Closed, for a client that attaches
    // later: each with its address and status.
    struct Standing {
        InsertId insert = 0;
        TrackIndex track = 0;
        SlotIndex slot = 0;
        EditorStatus status;
    };
    std::vector<Standing> standing() const;

    // Raises sent to a host: opens of an editor already Open.
    int raises() const { return raises_; }

private:
    struct Entry {
        EditorStatus status;
        TrackIndex track = 0;
        SlotIndex slot = 0;
        HostKey host = 0;
        // Closed while Opening: CloseEditor goes when the host opens it.
        bool close_wanted = false;
        // CloseEditor sent; the EditorClosed answering it is not news.
        std::uint32_t closes_pending = 0;
    };
    struct Pending {
        InsertId insert = 0;
        bool raise = false;
    };

    void set(InsertId insert, Entry& e, EditorStatus next);
    void report(InsertId insert, const Entry& e);
    void forget_requests(InsertId insert);
    // Drops an entry that holds nothing: Closed, nothing pending on a host.
    void prune(InsertId insert);

    EditorHost& host_;
    std::map<InsertId, Entry> entries_;
    std::map<std::uint32_t, Pending> requests_;
    EditorListener listener_;
    InsertListener insert_listener_;
    int raises_ = 0;
};

}  // namespace sonora::editor_service
