// SPDX-License-Identifier: GPL-3.0-or-later
//
// The real UpdateAppliers (ADR-0344 section 5, plan
// app.about_and_update_check PR 4). Each refuses unless the activity gate is
// idle, then hands the files to a privileged or system tool that checks them
// again: the interface is never the only barrier.
//
// Neutral (ADR-0008): a process is started only through the injected
// ProcessRunner; the interface supplies a QProcess one. Never on the audio
// thread.
#pragma once

#include <string>
#include <vector>

#include "sonora/update/apply.h"

namespace sonora::update {

class ProcessRunner {
public:
    virtual ~ProcessRunner() = default;
    // Runs argv[0] with the rest as arguments, no shell, and waits for it.
    // The exit code, or -1 when it could not be started.
    virtual int run(const std::vector<std::string>& argv) = 0;
};

inline constexpr const char* kPkexec = "pkexec";
inline constexpr const char* kDebHelper = "/usr/lib/sonora/sonora-apply-update";
inline constexpr const char* kImageUpdater = "sonora-update";

// Desktop .deb channel: pkexec sonora-apply-update install, which verifies
// the signature, size and SHA-256 itself and rolls back a failed install.
class DebUpdateApplier final : public UpdateApplier {
public:
    DebUpdateApplier(const ActivityGate& gate, ProcessRunner& runner,
                     std::string helper = kDebHelper);
    ApplyResult apply(const std::string& package, const std::string& manifest,
                      const std::string& signature) override;
    // pkexec sonora-apply-update rollback: the version kept by the last
    // install, under the same gate.
    ApplyResult rollback();

private:
    ApplyResult run_helper(const std::vector<std::string>& argv);

    const ActivityGate& gate_;
    ProcessRunner& runner_;
    const std::string helper_;
};

// Image channel: only sonora-update (ADR-0044/0101), never apt or dpkg.
// `package` is the directory holding the signed image bundle. Without
// /etc/sonora-release (`release_present` false) the image cannot tell what it
// runs, so it answers Unsupported.
class ImageUpdateApplier final : public UpdateApplier {
public:
    ImageUpdateApplier(const ActivityGate& gate, ProcessRunner& runner, bool release_present);
    ApplyResult apply(const std::string& package, const std::string& manifest,
                      const std::string& signature) override;

private:
    const ActivityGate& gate_;
    ProcessRunner& runner_;
    const bool release_present_;
};

// dev and tgz installs, and Windows until its installer exists.
class UnsupportedUpdateApplier final : public UpdateApplier {
public:
    ApplyResult apply(const std::string&, const std::string&, const std::string&) override {
        return {ApplyStatus::Unsupported, "This install cannot update itself; download the new version"};
    }
};

}  // namespace sonora::update
