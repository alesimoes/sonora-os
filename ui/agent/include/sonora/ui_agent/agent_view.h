// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the Mix Agent panel shows, as plain data. The window draws this and
// decides nothing: every string and enabled flag is computed in
// AgentPanelModel and checked by a test, so the QML stays a drawing.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace sonora::ui_agent {

struct AuditRow {
    uint64_t seq = 0;
    std::string verdict;   // "Staged", "Refused", "Note", "Applied", "Rolled back", "Ran"
    std::string tool;
    std::string reason;    // the agent's one line
    std::string text;      // the operation, or why it was refused, in plain words
    bool refused = false;
};

struct AgentView {
    // The status line, whole, and its parts.
    std::string status;
    bool connected = false;   // a job is open on the engine
    std::string phase;        // "No job", "Running", "Held until recording stops", ...
    std::string mode;         // "Apply automatically" / "Review first"
    std::string profile;      // "Careful" / "Full"
    std::string budget;       // "Changes 12 of 256, steps 14 of 200"

    // The chooser. Full is selectable only where the engine granted it.
    bool full_selectable = false;
    bool full_chosen = false;
    bool review_chosen = false;
    bool choosers_enabled = true;   // false while a job is open
    std::string profile_note;

    // Operator controls.
    bool can_stop = false;
    bool can_approve = false;
    bool can_reject = false;

    // A refusal or a hold the operator must see: kept until dismissed or the
    // state changes, never the shell's timed status line.
    std::string notice;
    std::string result;   // the last job's summary ("Mix agent applied 3 changes")

    // Review.
    std::vector<std::string> diff;
    std::vector<std::string> destructive;   // actions waiting on the operator's say
    std::string destructive_text;           // what approving them does, incl. the trash
    bool needs_confirm = false;             // approve asks a second time
    std::string approve_label;

    std::vector<AuditRow> audit;
};

}  // namespace sonora::ui_agent
