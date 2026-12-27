// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_root_notes/root_finder.h"

#include <atomic>
#include <exception>
#include <thread>
#include <utility>

namespace sonora::ui_root_notes {

namespace {

class ThreadRootFinder final : public RootFinder {
public:
    ~ThreadRootFinder() override { stop(); }

    void start(Take take) override {
        stop();
        cancel_ = false;
        percent_ = 0;
        over_ = false;
        told_ = false;
        thread_ = std::thread([this, t = std::move(take)] {
            outcome_ = find(t);
            over_.store(true, std::memory_order_release);
        });
    }

    bool poll(int& percent, FindOutcome& out) override {
        percent = percent_.load();
        if (told_ || !over_.load(std::memory_order_acquire)) return false;
        thread_.join();
        told_ = true;
        out = std::move(outcome_);
        return true;
    }

    void cancel() override { cancel_ = true; }

private:
    void stop() {
        cancel_ = true;
        if (thread_.joinable()) thread_.join();
    }

    FindOutcome find(const Take& take) {
        FindOutcome o;
        // A thread's exception ends the program; running out of memory on a long
        // take is a thing to say, not to die of.
        try {
            std::vector<float> mono;
            pitch::RootLineControl control;
            control.cancel = &cancel_;
            control.percent = &percent_;
            if (read_take(take, mono, o.why, &cancel_) &&
                pitch::find_root_line(mono, take.rate, {}, o.notes, o.why, control))
                o.kind = FindOutcome::Kind::Found;
            else if (cancel_)
                o.kind = FindOutcome::Kind::Cancelled;
        } catch (const std::exception& e) {
            o.why = std::string("The analysis stopped: ") + e.what();
        }
        return o;
    }

    std::thread thread_;
    std::atomic<bool> cancel_{false}, over_{false};
    std::atomic<int> percent_{0};
    bool told_ = true;
    FindOutcome outcome_;
};

}  // namespace

std::unique_ptr<RootFinder> make_root_finder() { return std::make_unique<ThreadRootFinder>(); }

}  // namespace sonora::ui_root_notes
