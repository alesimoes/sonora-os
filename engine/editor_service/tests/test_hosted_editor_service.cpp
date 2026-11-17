// SPDX-License-Identifier: GPL-3.0-or-later
//
// HostedEditorService (ADR-0088, amendment of 2026-11-15) against a fake
// host that records what it is sent and answers when told:
//   open        Opening, then Open on EditorOpened; one OpenEditor
//   raise       a second open of an Open editor sends a raise, whose
//               EditorFailed changes nothing; an open while Opening sends none
//   failed      EditorFailed carries the host's text; no host: Failed with why
//   close       CloseEditor sent; its EditorClosed is not news; the window
//               the operator closes reports Closed with no reason
//   held close  a close while Opening is sent once the host opens it
//   host gone   Opening and Open editors of that host Closed with why;
//               a late reply from it changes nothing
//   document    a moved insert reports its new address; a removed one is
//               Closed, its window closed; a session opened closes all
#include "sonora/editor_service/hosted_editor_service.h"

#include <cstdio>
#include <map>
#include <string>
#include <utility>
#include <vector>

using namespace sonora::editor_service;

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}

class FakeHost final : public EditorHost {
public:
    // Inserts by address; the host key is the track (one host per chain).
    std::map<std::pair<TrackIndex, SlotIndex>, InsertId> slots;
    std::map<InsertId, std::string> refuse;  // send_open refused with this
    std::vector<std::pair<std::uint32_t, InsertId>> opens;
    std::vector<InsertId> closes;
    std::uint32_t next_request = 0x80000000u;

    InsertId insert_at(TrackIndex t, SlotIndex s) const override {
        const auto it = slots.find({t, s});
        return it == slots.end() ? 0 : it->second;
    }
    bool locate(InsertId insert, TrackIndex& t, SlotIndex& s) const override {
        for (const auto& [at, id] : slots) {
            if (id != insert) continue;
            t = at.first;
            s = at.second;
            return true;
        }
        return false;
    }
    Sent send_open(InsertId insert, std::string& why) override {
        const auto r = refuse.find(insert);
        if (r != refuse.end()) {
            why = r->second;
            return {};
        }
        TrackIndex t = 0;
        SlotIndex s = 0;
        locate(insert, t, s);
        opens.emplace_back(next_request, insert);
        return Sent{next_request++, t};
    }
    void send_close(InsertId insert) override { closes.push_back(insert); }

    std::uint32_t last_request() const { return opens.empty() ? 0 : opens.back().first; }
};

struct Change {
    InsertId insert;
    TrackIndex track;
    SlotIndex slot;
    EditorStatus status;
};

struct Rig {
    FakeHost host;
    HostedEditorService service{host};
    std::vector<Change> changes;

    Rig() {
        host.slots[{0, 0}] = 11;
        host.slots[{0, 3}] = 12;
        host.slots[{1, 0}] = 21;
        service.set_insert_listener([this](InsertId i, TrackIndex t, SlotIndex s, const EditorStatus& st) {
            changes.push_back(Change{i, t, s, st});
        });
    }
    EditorState state(TrackIndex t, SlotIndex s) const { return service.status(t, s).state; }
};

void open_then_raise() {
    Rig r;
    std::string why;
    check(!r.service.request_open(0, 5, why) && !why.empty(), "an empty slot is refused with a reason");
    check(r.service.request_open(0, 0, why), "open accepted");
    check(r.state(0, 0) == EditorState::Opening && r.host.opens.size() == 1, "Opening, one OpenEditor");
    r.service.open(0, 0);
    check(r.host.opens.size() == 1, "an open while Opening sends nothing");
    r.service.opened(r.host.last_request());
    check(r.state(0, 0) == EditorState::Open, "Open on EditorOpened");
    r.changes.clear();
    r.service.open(0, 0);
    check(r.host.opens.size() == 2 && r.service.raises() == 1, "an open of an Open editor raises it");
    r.service.failed(r.host.last_request(), "the editor is already open");
    check(r.state(0, 0) == EditorState::Open && r.changes.empty(), "the raise's EditorFailed is not a failure");
}

void failure_carries_reason() {
    Rig r;
    r.service.open(0, 3);
    r.service.failed(r.host.last_request(), "no display to open a plugin editor on (DISPLAY is not set)");
    const EditorStatus st = r.service.status(0, 3);
    check(st.state == EditorState::Failed && st.reason.find("DISPLAY") != std::string::npos,
          "Failed with the host's text, unchanged");
    r.service.close(0, 3);
    check(r.state(0, 3) == EditorState::Failed, "closing a Failed editor is ignored");
    r.service.open(0, 3);
    check(r.state(0, 3) == EditorState::Opening, "Failed is not sticky");
    r.host.refuse[21] = "its plug-in host is restarting";
    r.service.open(1, 0);
    check(r.service.status(1, 0).state == EditorState::Failed &&
              r.service.status(1, 0).reason == "its plug-in host is restarting",
          "no host to ask: Failed with why, so the generic editor is offered");
}

void close_paths() {
    Rig r;
    r.service.open(0, 0);
    r.service.opened(r.host.last_request());
    r.service.close(0, 0);
    check(r.state(0, 0) == EditorState::Closed && r.host.closes.size() == 1, "close sends CloseEditor");
    r.changes.clear();
    r.service.closed(11, "");
    check(r.changes.empty(), "the EditorClosed answering our close is not news");
    r.service.open(0, 0);
    r.service.opened(r.host.last_request());
    r.changes.clear();
    r.service.closed(11, "");
    check(r.changes.size() == 1 && r.changes[0].status.state == EditorState::Closed &&
              r.changes[0].status.reason.empty(),
          "the operator closing the window reports Closed with no reason");
}

void close_while_opening() {
    Rig r;
    r.service.open(0, 0);
    const std::uint32_t first = r.host.last_request();
    r.service.close(0, 0);
    check(r.state(0, 0) == EditorState::Closed && r.host.closes.empty(), "close while Opening is held");
    r.service.opened(first);
    check(r.host.closes.size() == 1 && r.state(0, 0) == EditorState::Closed,
          "the window the host opened anyway is closed");
    r.service.closed(11, "");
    check(r.state(0, 0) == EditorState::Closed, "and its EditorClosed is not news");

    // Given up on and wanted again before the host answered: no second open.
    r.service.open(0, 3);
    const std::uint32_t again = r.host.last_request();
    r.service.close(0, 3);
    r.service.open(0, 3);
    check(r.host.opens.size() == 2 && r.state(0, 3) == EditorState::Opening, "reopen rides the open in flight");
    r.service.opened(again);
    check(r.state(0, 3) == EditorState::Open && r.host.closes.size() == 1, "and it opens, not closes");

    // A failed open with a close held: nothing to close.
    r.service.open(1, 0);
    r.service.close(1, 0);
    r.service.failed(r.host.last_request(), "LV2 plug-in UIs are not opened by this host");
    check(r.state(1, 0) == EditorState::Closed && r.host.closes.size() == 1, "a failed open needs no close");
}

void host_gone_closes() {
    Rig r;
    r.service.open(0, 0);
    r.service.opened(r.host.last_request());
    r.service.open(0, 3);
    const std::uint32_t late = r.host.last_request();
    r.service.open(1, 0);
    r.service.opened(r.host.last_request());
    r.changes.clear();
    r.service.host_gone(0, "its plug-in host stopped");
    check(r.state(0, 0) == EditorState::Closed && r.state(0, 3) == EditorState::Closed,
          "Open and Opening editors of the host Closed");
    check(r.state(1, 0) == EditorState::Open, "another host's editor untouched");
    check(r.changes.size() == 2 && r.changes[0].status.reason == "its plug-in host stopped",
          "Closed says why, once per editor");
    r.service.opened(late);
    check(r.state(0, 3) == EditorState::Closed, "a late reply from the dead host changes nothing");

    // A host that never answers OpenEditor is killed past kReplyTimeoutMs
    // (the supervisor's bound, test_plugin_client_excused editor_timeout),
    // and the engine reports that host gone: the editor leaves Opening.
    r.service.open(0, 0);
    check(r.state(0, 0) == EditorState::Opening, "waiting on a host that will not answer");
    r.changes.clear();
    r.service.host_gone(0, "its plug-in host stopped and is restarting (no answer to OpenEditor within 5000 ms)");
    check(r.state(0, 0) == EditorState::Closed && r.changes.size() == 1 &&
              r.changes[0].status.reason.find("OpenEditor") != std::string::npos,
          "an unanswered open is Closed with the reason, not left Opening");
}

void document_follows() {
    Rig r;
    r.service.open(0, 3);
    r.service.opened(r.host.last_request());
    r.service.open(1, 0);
    r.service.opened(r.host.last_request());
    r.changes.clear();
    // Insert 12 moves to slot 5; insert 21 leaves the document.
    r.host.slots.erase({0, 3});
    r.host.slots[{0, 5}] = 12;
    r.host.slots.erase({1, 0});
    r.service.document_changed();
    check(r.state(0, 5) == EditorState::Open, "a moved insert keeps its editor");
    bool moved = false, left = false;
    for (const Change& c : r.changes) {
        moved = moved || (c.insert == 12 && c.slot == 5 && c.status.state == EditorState::Open);
        left = left || (c.insert == 21 && c.status.state == EditorState::Closed &&
                        c.status.reason == "the insert left the chain");
    }
    check(moved, "the move reports the new address");
    check(left, "the removed insert reports Closed, saying why");
    check(!r.host.closes.empty() && r.host.closes.back() == 21, "its window is closed");
    r.changes.clear();
    r.service.session_opened("another session was opened");
    check(r.changes.size() == 1 && r.changes[0].insert == 12 &&
              r.changes[0].status.reason == "another session was opened",
          "a session opened closes every editor");
    check(r.service.standing().empty(), "and nothing of the last session stands");
}

void standing_for_late_clients() {
    Rig r;
    r.service.open(0, 0);
    r.service.opened(r.host.last_request());
    r.service.open(0, 3);
    r.service.failed(r.host.last_request(), "no X11");
    const auto s = r.service.standing();
    check(s.size() == 2, "Open and Failed stand");
    r.service.close(0, 0);
    check(r.service.standing().size() == 1, "Closed withdraws it");
}

}  // namespace

int main() {
    open_then_raise();
    failure_carries_reason();
    close_paths();
    close_while_opening();
    host_gone_closes();
    document_follows();
    standing_for_late_clients();
    if (failures == 0) std::printf("hosted_editor_service: all passed\n");
    return failures == 0 ? 0 : 1;
}
