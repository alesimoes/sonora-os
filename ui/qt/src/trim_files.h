// SPDX-License-Identifier: GPL-3.0-or-later
//
// The trim panel's file slot as the interface sees it (ADR-0345): what
// plugin.file.get says an insert holds, and the chooser's plugin.file.set.
// The File button is shown only when the engine answered a get with at least
// one slot: an engine without the capability, one that answers
// UnknownCommand, or a plug-in with no slot all leave it hidden, so the
// panel never offers a button that cannot work (plan B of the plan's
// section 14). A refused set keeps the slot as it was and its reason is
// handed to `hold`, a held notice, not the status line. No Qt: the engine's
// side is injected, so a test scripts every answer.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <string>

#include "sonora/api/plugin_files.h"

namespace sonora::ui {

class TrimFiles {
public:
    struct Link {
        // The engine said "plugin.files" in its Hello.
        std::function<bool()> available;
        // Queues the command, returns its seq.
        std::function<uint64_t(const std::string& command, const std::string& argument)> send;
        // A refusal the operator must see.
        std::function<void(const std::string& text)> hold;
    };

    explicit TrimFiles(Link link) : link_(std::move(link)) {}

    // Asks what `insert` holds, once per insert until reset().
    void request(uint64_t insert);
    // Asks again, keeping what is known until the answer arrives.
    void refresh(uint64_t insert) {
        asked_.erase(insert);
        request(insert);
    }
    // Sends a set for slot `slot`; an empty path returns the plug-in's default.
    // False, with the reason held, when it cannot be sent.
    bool choose(uint64_t insert, const std::string& slot, const std::string& path);
    // The reply to a get or a set this object sent; false for any other seq.
    bool on_reply(uint64_t seq, bool ok, const std::string& message);
    // A new session or a new connection: nothing is known any more.
    void reset();

    // The slot to offer, or null: hidden until a get answered with it.
    const api::PluginFileSlotInfo* slot(uint64_t insert, const std::string& id) const;
    bool visible(uint64_t insert, const std::string& id) const { return slot(insert, id) != nullptr; }
    // Every slot the engine answered for `insert`, or null before its answer.
    const api::InsertInfo* info(uint64_t insert) const {
        const auto it = known_.find(insert);
        return it == known_.end() ? nullptr : &it->second;
    }
    // Forgets one insert, so the next request() asks again (its files changed).
    void forget(uint64_t insert) {
        known_.erase(insert);
        asked_.erase(insert);
        errors_.erase(insert);
    }
    // True while a set is waiting for its answer.
    bool busy(uint64_t insert) const;
    // Why the last file chosen for `insert` was not taken; empty once a set
    // succeeds or another is sent. The held notice is dismissed; this stays
    // beside the button so the operator still sees what happened.
    std::string error(uint64_t insert) const {
        const auto it = errors_.find(insert);
        return it == errors_.end() ? std::string() : it->second;
    }
    // The last answer changed what is known (the panel redraws).
    bool take_changed();

private:
    struct Pending {
        bool set = false;
        uint64_t insert = 0;
    };
    void held(const std::string& text) const {
        if (link_.hold) link_.hold(text);
    }
    void refused(uint64_t insert, const std::string& text) {
        errors_[insert] = text;
        changed_ = true;
        held(text);
    }

    Link link_;
    std::map<uint64_t, api::InsertInfo> known_;
    std::set<uint64_t> asked_;
    std::map<uint64_t, Pending> pending_;
    std::map<uint64_t, std::string> errors_;
    bool changed_ = false;
};

}  // namespace sonora::ui
