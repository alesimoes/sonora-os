// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/update/channel_appliers.h"

#include <utility>

namespace sonora::update {

namespace {

constexpr const char* kBusy = "Stop recording or playback and save the session before updating";

// pkexec: 126 the user dismissed the dialog, 127 not authorized.
constexpr int kPkexecDismissed = 126;
constexpr int kPkexecNotAuthorized = 127;

// sonora-apply-update's exit codes.
constexpr int kHelperInstalled = 0;
constexpr int kHelperRefused = 2;
constexpr int kHelperReverted = 3;
constexpr int kHelperBroken = 4;

ApplyResult from_helper(int code) {
    switch (code) {
    case kHelperInstalled:
        return {ApplyStatus::Started, {}};
    case kHelperRefused:
        return {ApplyStatus::Refused, "The update did not pass its checks; nothing was changed"};
    case kPkexecDismissed:
    case kPkexecNotAuthorized:
        return {ApplyStatus::Refused, "The update was not authorized; nothing was changed"};
    case kHelperReverted:
        return {ApplyStatus::Failed, "The update failed to install; the previous version is back"};
    case kHelperBroken:
        return {ApplyStatus::Failed,
                "The update failed and the previous version could not be restored; reinstall Sonora"};
    case -1:
        return {ApplyStatus::Failed, "The update helper could not be started (is pkexec installed?)"};
    default:
        return {ApplyStatus::Failed, "The update helper stopped unexpectedly; nothing was changed"};
    }
}

}  // namespace

DebUpdateApplier::DebUpdateApplier(const ActivityGate& gate, ProcessRunner& runner, std::string helper)
    : gate_(gate), runner_(runner), helper_(std::move(helper)) {}

ApplyResult DebUpdateApplier::apply(const std::string& package, const std::string& manifest,
                                    const std::string& signature) {
    return run_helper({kPkexec, helper_, "install", package, manifest, signature});
}

ApplyResult DebUpdateApplier::rollback() {
    return run_helper({kPkexec, helper_, "rollback"});
}

ApplyResult DebUpdateApplier::run_helper(const std::vector<std::string>& argv) {
    if (!may_install(gate_.activity())) return {ApplyStatus::Refused, kBusy};
    return from_helper(runner_.run(argv));
}

ImageUpdateApplier::ImageUpdateApplier(const ActivityGate& gate, ProcessRunner& runner,
                                       bool release_present)
    : gate_(gate), runner_(runner), release_present_(release_present) {}

ApplyResult ImageUpdateApplier::apply(const std::string& package, const std::string& manifest,
                                      const std::string& signature) {
    // sonora-update checks the bundle with its own key (gpgv, ADR-0044); the
    // app's manifest is not its trust root.
    (void)manifest;
    (void)signature;
    if (!release_present_)
        return {ApplyStatus::Unsupported, "This image does not say its release; use sonora-update"};
    if (!may_install(gate_.activity())) return {ApplyStatus::Refused, kBusy};
    // sonora-update: 0 staged for the next boot, 2 refused, else an error.
    const int code = runner_.run({kImageUpdater, "apply", "--from", package});
    if (code == 0) return {ApplyStatus::Started, {}};
    if (code == 2) return {ApplyStatus::Refused, "sonora-update refused the update; nothing was changed"};
    return {ApplyStatus::Failed, "sonora-update failed; the running system is unchanged"};
}

}  // namespace sonora::update
