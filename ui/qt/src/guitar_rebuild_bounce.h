// SPDX-License-Identifier: GPL-3.0-or-later
//
// Guitar Rebuild's bus render (ADR-0379 §6) on the engine's offline bounce:
// the Mix Balance bounce host's whole-bus renderer seen through the
// guitar_rebuild BusRenderer seam. Interface thread only; header-only because
// it is a pure adapter.
#pragma once

#include <map>
#include <memory>
#include <string>
#include <utility>

#include "sonora/ui_guitar_rebuild/rebuild_process_runner.h"
#include "sonora/ui_mix_balance/mix_balance_runner.h"

namespace sonora::ui {

class GuitarBusBounce final : public ui_guitar_rebuild::BusRenderer {
public:
    explicit GuitarBusBounce(std::unique_ptr<ui_mix_balance::TrackRenderer> r) : r_(std::move(r)) {}

    bool start(const std::string& bus_id, std::string& error) override {
        bus_id_ = bus_id;
        return r_->start({bus_id}, error);
    }

    Status poll(std::string& path, std::string& error) override {
        std::map<std::string, std::string> files;
        switch (r_->poll(files, error)) {
        case ui_mix_balance::TrackRenderer::Status::Running: return Status::Running;
        case ui_mix_balance::TrackRenderer::Status::Failed: return Status::Failed;
        case ui_mix_balance::TrackRenderer::Status::Cancelled: return Status::Cancelled;
        case ui_mix_balance::TrackRenderer::Status::Done: break;
        }
        const auto it = files.find(bus_id_);
        if (it == files.end()) {
            error = "the guitar bus render came back without a file";
            return Status::Failed;
        }
        path = it->second;
        return Status::Done;
    }

    void cancel() override { r_->cancel(); }

private:
    std::unique_ptr<ui_mix_balance::TrackRenderer> r_;
    std::string bus_id_;
};

}  // namespace sonora::ui
