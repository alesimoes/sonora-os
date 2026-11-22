// SPDX-License-Identifier: GPL-3.0-or-later
//
// The update check as the operator sees it (ADR-0344; plan section 2): the
// level in Preferences (Off until the first-run question is answered), the
// state in the About window, "Check now" (consent for that one check), the
// optional background download. It never installs: installing is PR 4,
// and even then only on a click, idle, with the session saved. The work
// runs behind UpdateService, on its own thread in the app (update_service_qt)
// and inline in tests.
#pragma once

#include <QObject>
#include <QString>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "sonora/update/apply.h"
#include "sonora/update/checker.h"
#include "sonora/update/settings.h"

namespace sonora::ui {

class UpdateService {
public:
    virtual ~UpdateService() = default;
    // `done(report, checked_at)` once, on any thread; checked_at is the
    // Unix time the server answered, 0 when it was not reached.
    virtual void check(bool user_initiated, const std::string& base_url, update::UpdateLevel level,
                       std::function<void(update::CheckReport, uint64_t)> done) = 0;
    // `done(ok, why, path)` once, on any thread; the file at `path` matched
    // the manifest's size and SHA-256 when ok.
    virtual void download(const update::Artifact& artifact, const std::string& version,
                          std::function<void(uint64_t, uint64_t)> progress,
                          std::function<void(bool, std::string, std::string)> done) = 0;
    virtual void cancel() = 0;
};

class UpdateModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString stateText READ stateText NOTIFY changed)
    Q_PROPERTY(QString latestVersion READ latestVersion NOTIFY changed)
    Q_PROPERTY(QString notesUrl READ notesUrl NOTIFY changed)
    Q_PROPERTY(bool warning READ warning NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY changed)
    Q_PROPERTY(int level READ level WRITE setLevel NOTIFY changed)
    Q_PROPERTY(bool askFirstRun READ askFirstRun NOTIFY changed)
    Q_PROPERTY(bool configured READ configured NOTIFY changed)
    Q_PROPERTY(bool canDownload READ canDownload NOTIFY changed)
    Q_PROPERTY(QString installBlockedReason READ installBlockedReason NOTIFY gateChanged)

public:
    enum class State { Off, NotConfigured, Checking, UpToDate, Available, Downloading, Ready, Error };

    // `configured`: the build has a base URL and a key (else every check
    // says "not configured" without asking anyone).
    UpdateModel(update::UpdateSettings& settings, const update::ActivityGate& gate,
                std::unique_ptr<UpdateService> service, bool configured, QObject* parent = nullptr);
    ~UpdateModel() override;

    // At start: one check when the user chose Notify or Download. Never
    // before the first-run question is answered.
    void start();

    State stateValue() const { return state_; }
    QString state() const;
    QString stateText() const;
    QString latestVersion() const { return QString::fromStdString(report_.manifest.latest.version); }
    QString notesUrl() const { return QString::fromStdString(report_.manifest.latest.notes_url); }
    bool warning() const;
    double progress() const { return progress_; }
    int level() const { return static_cast<int>(settings_.level()); }
    void setLevel(int level);
    bool askFirstRun() const { return configured_ && !settings_.asked(); }
    bool configured() const { return configured_; }
    bool canDownload() const;
    // Empty when installing would be allowed by the gate; the reason otherwise.
    QString installBlockedReason() const;

    Q_INVOKABLE void checkNow();
    // The first-run question: 0 Off, 1 Notify, 2 Download.
    Q_INVOKABLE void answerFirstRun(int level);
    Q_INVOKABLE void download();
    Q_INVOKABLE void cancel();
    // Refuses with the gate's reason; idle, it says where the checked
    // package is: installing from Sonora is PR 4. Never installs here.
    Q_INVOKABLE QString install();

    // The transport or the session changed: re-read the gate.
    void gateMoved() { emit gateChanged(); }

signals:
    void changed();
    void gateChanged();

private:
    void runCheck(bool user_initiated);
    void onReport(update::CheckReport report, uint64_t checked_at);
    void onDownloaded(bool ok, std::string why, std::string path);
    void onProgress(uint64_t received, uint64_t total);
    // Runs `f` on this object's thread: at once when already there.
    void post(std::function<void()> f);
    void setState(State s);

    update::UpdateSettings& settings_;
    const update::ActivityGate& gate_;
    std::unique_ptr<UpdateService> service_;
    bool configured_;
    State state_;
    update::CheckReport report_;
    QString error_;
    std::string package_path_;
    double progress_ = 0.0;
};

}  // namespace sonora::ui
