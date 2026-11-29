// SPDX-License-Identifier: GPL-3.0-or-later
//
// The second half of the neural Apply: the fitted model reaches the plugin
// as its "model" file slot (native tonematch.h; ADR-0345 plugin.file.set).
// A hosted plugin restores only its format's own state (an LV2 host reads
// Turtle), so the model cannot ride in the AddInsert; the insert is made
// with its ten values and, once the strip shows it running, the engine is
// asked to load the session's model into the slot. The engine then saves the
// insert's state, which copies the model into the session's Plugin Files.
//
// A refusal is a held notice that says the insert is on the strip without
// its model and what to do, never the passing status line. No Qt and no
// clock: the strip's state and the engine's answers are handed in.
#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace sonora::ui_tone_match {

constexpr const char* kModelSlotId = "model";

class ModelSlotApply {
public:
    struct Link {
        // The engine said "plugin.files" in its Hello.
        std::function<bool()> available;
        // Queues plugin.file.set for the insert's slot, returns its seq.
        std::function<uint64_t(uint64_t insert, const std::string& slot, const std::string& path)> send;
        // A refusal the operator must see.
        std::function<void(const std::string& text)> hold;
    };

    enum class State {
        Idle,     // nothing asked
        Waiting,  // the insert is not running yet
        Sent,     // the engine has the request
        Loaded,   // the plugin plays the model
        Failed,   // held: the insert is there without its model
    };

    void set_link(Link link) { link_ = std::move(link); }

    // After the AddInsert went in. False, with the reason held, when the
    // engine cannot set a plugin's file or there is no path.
    bool begin(uint64_t insert, const std::string& model_path);
    // What the strip shows for the insert now. Sends the request the first
    // time it runs; a plugin that is down or missing fails the apply.
    void on_slot(bool present, bool running, bool faulted, const std::string& fault);
    // The reply to the request this object sent; false for any other seq.
    bool on_reply(uint64_t seq, bool ok, const std::string& message);
    // A new window session: nothing is pending any more.
    void reset();

    State state() const { return state_; }
    bool pending() const { return state_ == State::Waiting || state_ == State::Sent; }
    uint64_t insert() const { return insert_; }

private:
    void fail(const std::string& why);

    Link link_;
    State state_ = State::Idle;
    uint64_t insert_ = 0;
    uint64_t seq_ = 0;
    std::string path_;
};

}  // namespace sonora::ui_tone_match
