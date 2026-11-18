// SPDX-License-Identifier: GPL-3.0-or-later
//
// Chord -> command -> engine or interface. One key system: the chord comes
// from qt_keys.h, the profile and every rule about it from ui/keymap, the
// vocabulary from contracts/api. This file only decides where a resolved
// command goes and what the operator is told when it goes nowhere.
//
// Where a command goes is its CommandSpec::domain (ADR-0007 §5). An
// Interface command runs in this router's own registry and never reaches the
// engine. An Engine command goes to the engine on the control API (M4) when
// the engine says it implements it; until it does, a handler the window
// installed for it stands in (the Edit window's edits, through the replica's
// model requests). Neither: NotImplemented, said out loud.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "sonora/command.h"
#include "sonora/key_sequence.h"
#include "sonora/keymap.h"

namespace sonora::ui {

struct RouteResult {
    enum class Kind {
        Unbound,         // no binding for this chord
        Local,           // ran in the interface; `result` says how it went
        Sent,            // queued to the engine as `seq`; the reply says more
        NotImplemented,  // in the catalog, implemented nowhere in this build
        FocusOff,        // a Commands Keyboard Focus key, and focus is off
        Pending,         // a key sequence is open; `message` shows it ("Recall: 12_")
        Cancelled,       // an open key sequence was abandoned (Escape)
    };
    Kind kind = Kind::Unbound;
    std::string command;
    CommandContext ctx;
    DispatchResult result = DispatchResult::Ok;
    uint64_t seq = 0;
    // What the status line should say, or empty when nothing went wrong.
    std::string message;
};

// The profile the interface runs on: the file at `path`, or the built-in
// default when `path` is empty. A profile that fails to load is refused
// whole, as at the tty -- nothing is partially applied. But this process has
// no shell behind it, and exiting would leave a black screen and a restart
// loop, so a refused profile gives the built-in default, and `refusal` the
// line the footer holds for as long as the interface runs, naming the file
// and the reason. `refusal` is empty when nothing was refused.
KeyMap keymap_or_built_in(const std::string& path, std::string& refusal);

// transport.play's "A-B" argument for the frames [start, end), or "" when
// that is no range to play.
std::string play_range_argument(int64_t start, int64_t end);

class KeyRouter {
public:
    using Send = std::function<uint64_t(const std::string&, const CommandContext&)>;

    // `engine_implemented` is api::Hello::implemented_commands, replaced by
    // setEngineCommands() on each new Hello. The router installs
    // focus.commands in its own registry: the focus is its state.
    KeyRouter(KeyMap map, std::vector<std::string> engine_implemented, Send send);
    // focus.commands' handler holds `this`.
    KeyRouter(const KeyRouter&) = delete;
    KeyRouter& operator=(const KeyRouter&) = delete;

    // Who a track command given no track acts on: the selected track, or -1
    // when nothing is selected (and the command then fails, as before).
    void setSelection(std::function<int()> selected) { selected_ = std::move(selected); }
    // What transport.play and transport.toggle_play play when given no
    // argument: play_range_argument() of the Edit selection, "" for none.
    // Sent only to an engine whose Hello announces api::kCapabilityPlayRange;
    // an older one would ignore it and play on past the selection.
    // transport.toggle_loop, transport.toggle_loop_record,
    // transport.toggle_cycle and transport.cycle_selection get it too,
    // always: the engine makes it the loop range (toggle_cycle only when no
    // range is set). transport.punch_selection gets it, always, as the
    // punch range.
    void setPlayRange(std::function<std::string()> range) { play_range_ = std::move(range); }
    // Pro Tools' Record over a timeline selection punches over it: when this
    // says yes at the press (stopped, QuickPunch off, a selection), the
    // selection is sent as the punch range (transport.punch_selection) just
    // before transport.record or transport.toggle_record, on the same wire,
    // so the engine takes it in that order. Never asked mid-take: a second
    // press must not move the range under a take.
    void setRecordPunchesSelection(std::function<bool()> yes) { record_punches_ = std::move(yes); }
    // Pro Tools plays from the insertion point the counter shows, not from
    // wherever the last roll stopped. When transport.play or
    // transport.toggle_play goes out with no range, this says the frame to
    // locate to first (the insertion point), or -1 for none (rolling, or the
    // playhead is already there). The locate is sent on the same wire just
    // before the play, so the engine takes them in that order.
    void setPlayFrom(std::function<int64_t()> from) { play_from_ = std::move(from); }
    // Told the frame an engine locate moved the position to (Return: 0), so
    // the insertion point and the counter follow it and the next Play
    // starts there rather than jumping back to a stale insertion point.
    void setLocated(std::function<void(int64_t)> moved) { located_ = std::move(moved); }
    // Why the window refuses an Engine command before it is sent, or empty.
    // A refused one is not sent: it comes back Local and Failed, with the
    // reason as its message.
    using Refusal = std::function<std::string(const std::string& command)>;
    void setRefusal(Refusal refusal) { refusal_ = std::move(refusal); }
    // api::Hello::capabilities, replaced on each new Hello.
    void setEngineCapabilities(std::vector<std::string> caps) { caps_ = std::move(caps); }
    const std::vector<std::string>& engineCapabilities() const { return caps_; }

    // The interface's own commands. Installed before prepare().
    CommandRegistry& local() { return local_; }

    // Runs ensure_essentials() against `device` and what this build
    // implements, engine and interface together, and builds the footer. Its
    // notices are returned for the operator, as the tty does.
    std::vector<std::string> prepare(const std::vector<KeyChord>& device);

    // Another profile, at run time, after prepare(): the same checks and
    // repairs against the same device, and its notices. The focus state is
    // kept; it is the operator's, not the profile's.
    std::vector<std::string> setMap(KeyMap map);

    // The engine's list from a new Hello: an engine restarted as another
    // build may run commands the first did not, or no longer run one the
    // window has a stand-in for. The profile is checked and repaired again
    // from the file as loaded, not from the last repair, and its notices
    // returned, as setMap's are. Before prepare() it only stores the list.
    std::vector<std::string> setEngineCommands(std::vector<std::string> engine_implemented);
    const std::vector<std::string>& engineCommands() const { return engine_; }

    // Every chord goes through the sequence matcher first (ADR-0295): an open
    // sequence swallows its chords (Pending), a finished one runs its command
    // with the captured digits as the argument, a broken one is reported and
    // its last chord routed again as an ordinary key (Escape is swallowed).
    RouteResult route(const KeyChord& chord);
    // A key sequence is open: the status must stay up until it ends.
    bool sequencePending() const { return matcher_.pending(); }
    // The same entry point for a command that did not come from a key: a
    // click on an arm button goes exactly where its key would.
    RouteResult invoke(const std::string& command, const CommandContext& ctx);

    bool implemented(const std::string& id) const;
    const KeyMap& map() const { return map_; }
    // "chord=command" entries, only for bindings the device can send, the
    // build implements, and the focus state lets run, as engine/app's
    // build_help() does for the tty.
    const std::vector<std::string>& help() const { return help_; }

    // Pro Tools' Commands Keyboard Focus. On at start: the letters worked
    // unconditionally before there was a toggle, and Avid does not say
    // which state a new session opens in.
    bool commandsFocus() const { return commands_focus_; }
    void setCommandsFocus(bool on);
    // Whether this profile has any key that needs focus; a profile without
    // one has nothing for an a-z button to change.
    bool hasFocusKeys() const;
    // The chord that toggles focus in this profile, "" when it has none.
    std::string focusToggleChord() const;

private:
    void buildHelp();
    RouteResult routeOrdinary(const KeyChord& chord);
    RouteResult routeBinding(const Binding& b, const KeyChord& chord,
                             const std::string& argument);
    std::string pendingMessage() const;
    std::string pendingLabel() const;

    KeyMap map_;
    KeyMap profile_;   // map_ before ensure_essentials() repaired it
    bool prepared_ = false;
    std::vector<std::string> engine_;
    Send send_;
    CommandRegistry local_;
    std::vector<std::string> help_;
    std::vector<KeyChord> device_;
    std::function<int()> selected_;
    std::function<std::string()> play_range_;
    Refusal refusal_;
    std::function<bool()> record_punches_;
    std::function<int64_t()> play_from_;
    std::function<void(int64_t)> located_;
    std::vector<std::string> caps_;
    bool commands_focus_ = true;
    // After map_: it reads map_'s sequences; prepare() resets it.
    SequenceMatcher matcher_;
};

}  // namespace sonora::ui
