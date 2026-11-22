// SPDX-License-Identifier: GPL-3.0-or-later
//
// Fakes for the online reference seam (ADR-0350): a scripted fetcher that
// walks Downloading -> Converting -> Done (or fails, or waits for a cancel)
// one step per poll, and a factory that counts what it created so a test
// proves a refused gate creates nothing. No process, no network, no clock.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "sonora/analyze/refx_online.h"

namespace sonora::analyze {

class FakeOnlineFetcher : public OnlineFetcher {
public:
    enum class Mode { Ok, Fail, Private, Hang };

    explicit FakeOnlineFetcher(Mode mode = Mode::Ok) : mode_(mode) {}

    OnlineError start(const NormalizedUrl& url, const std::string& out_dir) override {
        started_url_ = url.url;
        out_dir_ = out_dir;
        status_ = OnlineStatus{};
        status_.stage = OnlineStage::Downloading;
        polls_ = 0;
        return OnlineError::None;
    }

    OnlineStatus poll() override {
        if (status_.stage == OnlineStage::Done || status_.stage == OnlineStage::Failed) return status_;
        ++polls_;
        if (mode_ == Mode::Hang) return status_;
        if (mode_ == Mode::Fail) return fail(OnlineError::ToolFailed, 1, "ERROR: tool failed");
        if (mode_ == Mode::Private) return fail(OnlineError::Unavailable, 1, "ERROR: Private video");
        if (status_.stage == OnlineStage::Downloading) {
            status_.percent += 50;
            if (status_.percent >= 100) {
                status_.stage = OnlineStage::Converting;
                status_.percent = 0;
            }
        } else {
            status_.stage = OnlineStage::Done;
            status_.percent = 100;
            status_.output_file = out_dir_ + "/ref.wav";
        }
        return status_;
    }

    void cancel() override {
        ++cancels_;
        if (status_.stage == OnlineStage::Done || status_.stage == OnlineStage::Failed) return;
        fail(OnlineError::Cancelled, 0, "");
    }

    const std::string& started_url() const { return started_url_; }
    int cancels() const { return cancels_; }
    int polls() const { return polls_; }

private:
    OnlineStatus fail(OnlineError e, int code, const std::string& tail) {
        status_.stage = OnlineStage::Failed;
        status_.error = e;
        status_.exit_code = code;
        status_.stderr_tail = tail;
        return status_;
    }

    Mode mode_;
    OnlineStatus status_;
    std::string started_url_;
    std::string out_dir_;
    int polls_ = 0;
    int cancels_ = 0;
};

class FakeOnlineFetcherFactory : public OnlineFetcherFactory {
public:
    explicit FakeOnlineFetcherFactory(FakeOnlineFetcher::Mode mode = FakeOnlineFetcher::Mode::Ok,
                                      bool tool_present = true)
        : mode_(mode), tool_present_(tool_present) {}

    OnlineFetcher* create() override {
        ++created_;
        if (!tool_present_) return nullptr;
        made_.push_back(std::make_unique<FakeOnlineFetcher>(mode_));
        return made_.back().get();
    }

    int created() const { return created_; }
    FakeOnlineFetcher* last() const { return made_.empty() ? nullptr : made_.back().get(); }

private:
    FakeOnlineFetcher::Mode mode_;
    bool tool_present_;
    int created_ = 0;
    std::vector<std::unique_ptr<FakeOnlineFetcher>> made_;
};

}  // namespace sonora::analyze
