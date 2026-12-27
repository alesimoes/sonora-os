// SPDX-License-Identifier: GPL-3.0-or-later
//
// Reading a take and finding its roots, off the interface's thread: an
// interface, the real one, and a fake for the window's tests. Polled.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "sonora/pitch/root_line.h"
#include "sonora/ui_root_notes/root_take.h"

namespace sonora::ui_root_notes {

struct FindOutcome {
    enum class Kind { Found, Failed, Cancelled };
    Kind kind = Kind::Failed;
    std::vector<pitch::RootNote> notes;
    std::string why;
};

class RootFinder {
public:
    virtual ~RootFinder() = default;
    virtual void start(Take take) = 0;
    // True once, when it is over. `percent`: 0..100 of the listening.
    virtual bool poll(int& percent, FindOutcome& out) = 0;
    virtual void cancel() = 0;
};

// One thread per start(); the destructor cancels and joins it.
std::unique_ptr<RootFinder> make_root_finder();

class FakeRootFinder final : public RootFinder {
public:
    FindOutcome outcome;
    Take asked;
    bool cancelled = false;
    void start(Take take) override { asked = std::move(take); }
    bool poll(int& percent, FindOutcome& out) override {
        percent = 100;
        out = outcome;
        if (cancelled) out = {FindOutcome::Kind::Cancelled, {}, {}};
        return true;
    }
    void cancel() override { cancelled = true; }
};

}  // namespace sonora::ui_root_notes
