// SPDX-License-Identifier: GPL-3.0-or-later
#include "update_service_qt.h"

#include <QDateTime>
#include <QDir>
#include <QMetaObject>
#include <QNetworkAccessManager>
#include <cctype>

#include "sonora/update/ed25519.h"
#include "sonora/update/package_check.h"

namespace sonora::ui {

namespace {

class SystemClock final : public update::Clock {
public:
    uint64_t unix_seconds() const override {
        return static_cast<uint64_t>(QDateTime::currentSecsSinceEpoch());
    }
};

// What the interface thread read from QSettings, handed over by value so the
// worker never touches QSettings from its thread.
class SnapshotSettings final : public update::UpdateSettings {
public:
    std::string base;
    update::UpdateLevel level_value = update::UpdateLevel::Off;
    uint64_t checked_at = 0;
    update::UpdateLevel level() const override { return level_value; }
    void set_level(update::UpdateLevel l) override { level_value = l; }
    bool asked() const override { return true; }
    std::string base_url() const override { return base; }
    uint64_t last_check() const override { return checked_at; }
    void set_last_check(uint64_t s) override { checked_at = s; }
};

std::string package_name(const update::Artifact& a, const std::string& version) {
    const std::string ext = a.kind == update::kArtifactDeb ? ".deb" : ".bin";
    std::string safe;
    for (char c : version) safe += (std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '-') ? c : '_';
    return "sonora-" + safe + ext;
}

}  // namespace

struct ThreadedUpdateService::Worker {
    explicit Worker(const UpdateServiceConfig& c)
        : source(nam, c.schemes),
          fetcher(nam, c.schemes),
          verifier(c.keys),
          checker(source, verifier, settings, clock, c.checker, !c.keys.empty()) {}
    QNetworkAccessManager nam;
    QtManifestSource source;
    QtPackageFetcher fetcher;
    update::Ed25519Verifier verifier;
    update::StreamFileHasher hasher;
    SystemClock clock;
    SnapshotSettings settings;
    update::UpdateChecker checker;
};

ThreadedUpdateService::ThreadedUpdateService(UpdateServiceConfig config) : config_(std::move(config)) {
    thread_.setObjectName(QStringLiteral("sonora-update"));
    thread_.start();
    context_ = new QObject;
    context_->moveToThread(&thread_);
    QMetaObject::invokeMethod(context_, [this] { worker_ = std::make_unique<Worker>(config_); },
                              Qt::BlockingQueuedConnection);
}

ThreadedUpdateService::~ThreadedUpdateService() {
    QMetaObject::invokeMethod(context_, [this] {
        worker_->source.cancel();
        worker_->fetcher.cancel();
        worker_.reset();
    }, Qt::BlockingQueuedConnection);
    thread_.quit();
    thread_.wait();
    delete context_;
}

void ThreadedUpdateService::on_worker(std::function<void(Worker&)> f) {
    QMetaObject::invokeMethod(context_, [this, f = std::move(f)] {
        if (worker_) f(*worker_);
    }, Qt::QueuedConnection);
}

void ThreadedUpdateService::check(bool user_initiated, const std::string& base_url, update::UpdateLevel level,
                                  std::function<void(update::CheckReport, uint64_t)> done) {
    on_worker([user_initiated, base_url, level, done = std::move(done)](Worker& w) {
        w.settings.base = base_url;
        w.settings.level_value = level;
        w.settings.checked_at = 0;
        w.checker.check(user_initiated, [&w, done](update::CheckReport r) { done(std::move(r), w.settings.checked_at); });
    });
}

void ThreadedUpdateService::download(const update::Artifact& artifact, const std::string& version,
                                     std::function<void(uint64_t, uint64_t)> progress,
                                     std::function<void(bool, std::string, std::string)> done) {
    const std::string dir = config_.download_dir;
    on_worker([artifact, version, dir, progress = std::move(progress), done = std::move(done)](Worker& w) {
        if (!QDir().mkpath(QString::fromStdString(dir))) {
            done(false, "The download folder could not be made", {});
            return;
        }
        const std::string path = dir + "/" + package_name(artifact, version);
        // 60 s without a byte ends it; a slow link is fine, a dead one is not.
        update::download_package(w.fetcher, w.hasher, artifact, path, 60000, progress,
                                 [done, path](bool ok, std::string why) { done(ok, std::move(why), path); });
    });
}

void ThreadedUpdateService::cancel() {
    on_worker([](Worker& w) {
        w.source.cancel();
        w.fetcher.cancel();
    });
}

}  // namespace sonora::ui
