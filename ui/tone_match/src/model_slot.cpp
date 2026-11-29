// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_tone_match/model_slot.h"

namespace sonora::ui_tone_match {

namespace {

// What every failure leaves and how to finish by hand.
constexpr const char* kLeft =
    " Tone Match is on the strip with its values and passes the input until it has a model: undo the Apply, or "
    "press Apply again once this is fixed. The fitted model is kept in the session folder (assets/tonematch).";

}  // namespace

void ModelSlotApply::fail(const std::string& why) {
    state_ = State::Failed;
    if (link_.hold) link_.hold("The model was not loaded into Tone Match: " + why + kLeft);
}

bool ModelSlotApply::begin(uint64_t insert, const std::string& model_path) {
    insert_ = insert;
    path_ = model_path;
    seq_ = 0;
    if (!link_.available || !link_.available() || !link_.send) {
        fail("this engine does not load a plug-in's files (plugin.files is not offered).");
        return false;
    }
    if (insert == 0 || model_path.empty()) {
        fail("the session has no folder to read the model from; save the session first.");
        return false;
    }
    state_ = State::Waiting;
    return true;
}

void ModelSlotApply::on_slot(bool present, bool running, bool faulted, const std::string& fault) {
    if (state_ != State::Waiting) return;
    if (!present) {
        // The AddInsert was undone or the strip went: nothing to load into.
        state_ = State::Idle;
        return;
    }
    if (faulted) {
        fail(fault.empty() ? std::string("the plug-in is not running.") : "the plug-in is not running: " + fault + ".");
        return;
    }
    if (!running) return;
    seq_ = link_.send(insert_, kModelSlotId, path_);
    state_ = State::Sent;
}

bool ModelSlotApply::on_reply(uint64_t seq, bool ok, const std::string& message) {
    if (state_ != State::Sent || seq != seq_) return false;
    if (ok) {
        state_ = State::Loaded;
        return true;
    }
    // The engine's or the plug-in's own words (a model over class E, a file
    // that is gone, a take in flight).
    fail(message.empty() ? std::string("the engine refused it.") : message);
    return true;
}

void ModelSlotApply::reset() {
    state_ = State::Idle;
    insert_ = 0;
    seq_ = 0;
    path_.clear();
}

}  // namespace sonora::ui_tone_match
