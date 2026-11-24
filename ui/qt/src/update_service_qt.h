// SPDX-License-Identifier: GPL-3.0-or-later
//
// The app's UpdateService (ADR-0344 section 1): a thread of its own in the
// interface process with its QNetworkAccessManager, the checker, the
// Ed25519 verifier with the build's keys, and the package download and
// hash. Nothing here runs on the interface thread except the posting, and
// nothing reaches the engine.
#pragma once

#include <QThread>
#include <memory>
#include <string>
#include <vector>

#include "sonora/update/checker.h"
#include "sonora/update/verify.h"
#include "update_fetch_qt.h"
#include "update_model.h"

namespace sonora::ui {

struct UpdateServiceConfig {
    update::CheckerConfig checker;
    std::vector<update::PublicKey> keys;
    std::string download_dir;   // created on first download
    UpdateSchemes schemes = UpdateSchemes::HttpsOnly;
};

class ThreadedUpdateService final : public UpdateService {
public:
    explicit ThreadedUpdateService(UpdateServiceConfig config);
    // Cancels what runs and joins the thread.
    ~ThreadedUpdateService() override;

    void check(bool user_initiated, const std::string& base_url, update::UpdateLevel level,
               std::function<void(update::CheckReport, uint64_t)> done) override;
    void download(const update::Artifact& artifact, const std::string& version,
                  std::function<void(uint64_t, uint64_t)> progress,
                  std::function<void(bool, std::string, std::string)> done) override;
    void cancel() override;

private:
    struct Worker;
    void on_worker(std::function<void(Worker&)> f);

    UpdateServiceConfig config_;
    QThread thread_;
    QObject* context_ = nullptr;      // lives on thread_
    std::unique_ptr<Worker> worker_;  // made and destroyed on thread_
};

}  // namespace sonora::ui
