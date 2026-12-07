// SPDX-License-Identifier: GPL-3.0-or-later
//
// The real planner, copier and applier behind the Import Session Data panel
// (ADR-0123 item 6): the source session read from disk, the files copied by
// common/session_files, the Compound submitted as one undo step.
#pragma once

#include <functional>
#include <string>

#include "edit_controller.h"
#include "session_import_model.h"
#include "sonora/model/session_file.h"
#include "sonora/session_files/session_writers.h"

namespace sonora::ui {

class DiskImportPlanner : public ImportPlanner {
public:
    explicit DiskImportPlanner(EditController& ctl) : ctl_(ctl) {}
    bool open_source(const std::string& folder, std::string& error) override;
    std::vector<session_files::ImportableTrack> tracks() override;
    bool plan(const session_files::SessionImportRequest& request, session_files::ImportPlan& plan,
              session_files::ImportRefusal& refusal) override;

private:
    EditController& ctl_;
    model::Loaded source_;
    bool open_ = false;
};

class DiskImportCopier : public ImportCopier {
public:
    session_files::CopyOutcome copy(const session_files::ImportPlan& plan,
                                    const std::atomic<bool>& cancel,
                                    const session_files::CopyProgressFn& progress,
                                    session_files::CopyReport& report,
                                    const std::string& destination) override;
    bool begin_writing(const std::string& destination, std::string& why) override {
        return mark_.begin(destination, why);
    }
    void end_writing() override { mark_.end(); }

private:
    session_files::SessionWriterMark mark_;
};

class ControllerImportApplier : public ImportApplier {
public:
    ControllerImportApplier(EditController& ctl, std::function<bool()> recording,
                            std::function<std::string()> folder)
        : ctl_(ctl), recording_(std::move(recording)), folder_(std::move(folder)) {}
    std::string destination() override { return folder_(); }
    bool take_open() override { return recording_(); }
    bool apply(const model::Compound& ops) override;

private:
    EditController& ctl_;
    std::function<bool()> recording_;
    std::function<std::string()> folder_;
};

}  // namespace sonora::ui
