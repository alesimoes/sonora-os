// SPDX-License-Identifier: GPL-3.0-or-later
//
// The update model (ADR-0344; plan section 7) over a fake service: nothing
// is asked before the first-run answer or while Off, "Check now" is consent
// for one check, the states and their words, the background download only
// at that level and never for an expired manifest, the gate's reasons, and
// install() never installing.
#include <QCoreApplication>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "sonora/update/fakes.h"
#include "update_model.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::update;
using namespace sonora::update::testing;

static int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

namespace {

struct Call {
    bool user = false;
    UpdateLevel level = UpdateLevel::Off;
};

// Answers at once, on the caller's thread, with the scripted report.
class FakeService final : public UpdateService {
public:
    CheckReport next;
    bool download_ok = true;
    std::vector<Call> checks;
    int downloads = 0;
    int cancels = 0;
    void check(bool user, const std::string&, UpdateLevel level,
               std::function<void(CheckReport, uint64_t)> done) override {
        checks.push_back({user, level});
        done(next, 1000);
    }
    void download(const Artifact&, const std::string&, std::function<void(uint64_t, uint64_t)> progress,
                  std::function<void(bool, std::string, std::string)> done) override {
        ++downloads;
        progress(5, 10);
        done(download_ok, download_ok ? "" : "digest mismatch", "/tmp/p.deb");
    }
    void cancel() override { ++cancels; }
};

CheckReport available(bool expired = false, bool revoked = false) {
    CheckReport r;
    r.status = CheckStatus::Available;
    r.manifest.latest.version = "1.3.0";
    r.manifest.latest.notes_url = "https://u.example/notes";
    r.evaluation.newer = true;
    r.evaluation.expired = expired;
    r.evaluation.revoked = revoked;
    Artifact a;
    a.kind = "deb";
    r.evaluation.artifact = a;
    return r;
}

struct Rig {
    FakeUpdateSettings settings;
    FakeActivityGate gate;
    FakeService* service = nullptr;
    std::unique_ptr<UpdateModel> model;
    explicit Rig(bool configured = true) {
        auto s = std::make_unique<FakeService>();
        service = s.get();
        model = std::make_unique<UpdateModel>(settings, gate, std::move(s), configured);
    }
};

void first_run_is_silent() {
    Rig rig;
    CHECK(rig.model->askFirstRun());
    rig.model->start();
    CHECK(rig.service->checks.empty());
    CHECK(rig.model->state() == "off");
    rig.service->next = available();
    rig.model->answerFirstRun(0);
    CHECK(!rig.model->askFirstRun());
    CHECK(rig.service->checks.empty());   // "No, thanks": still nothing
    rig.model->start();
    CHECK(rig.service->checks.empty());
}

void answering_notify_checks_once() {
    Rig rig;
    rig.service->next = available();
    rig.model->answerFirstRun(1);
    CHECK(rig.service->checks.size() == 1 && !rig.service->checks[0].user);
    CHECK(rig.model->state() == "available");
    CHECK(rig.model->stateText().contains("1.3.0"));
    CHECK(rig.model->canDownload());
    CHECK(rig.service->downloads == 0);   // Notify tells, does not fetch
    CHECK(rig.settings.last_check() == 1000);
}

void check_now_is_consent() {
    Rig rig;
    rig.service->next.status = CheckStatus::UpToDate;
    rig.model->checkNow();
    CHECK(rig.service->checks.size() == 1 && rig.service->checks[0].user);
    CHECK(rig.service->checks[0].level == UpdateLevel::Off);
    CHECK(rig.model->state() == "upToDate");
}

void not_configured_asks_nobody() {
    Rig rig(false);
    CHECK(!rig.model->askFirstRun());
    rig.model->checkNow();
    rig.model->start();
    CHECK(rig.service->checks.empty());
    CHECK(rig.model->state() == "notConfigured");
}

void background_download() {
    Rig rig;
    rig.settings.set_level(UpdateLevel::Download);
    rig.service->next = available();
    rig.model->start();
    CHECK(rig.service->downloads == 1);
    CHECK(rig.model->state() == "ready");

    Rig expired;
    expired.settings.set_level(UpdateLevel::Download);
    expired.service->next = available(true);
    expired.model->start();
    CHECK(expired.service->downloads == 0);
    CHECK(expired.model->state() == "available" && expired.model->warning());
    CHECK(expired.model->stateText().contains("expired"));

    Rig bad;
    bad.settings.set_level(UpdateLevel::Download);
    bad.service->download_ok = false;
    bad.service->next = available();
    bad.model->start();
    CHECK(bad.model->state() == "error" && bad.model->stateText().contains("digest"));
}

void errors_and_warnings() {
    Rig rig;
    rig.service->next.status = CheckStatus::BadSignature;
    rig.service->next.reason = "not signed";
    rig.model->checkNow();
    CHECK(rig.model->state() == "error" && rig.model->stateText() == "not signed");
    rig.service->next = available(false, true);
    rig.model->checkNow();
    CHECK(rig.model->warning() && rig.model->stateText().contains("withdrawn"));
}

void gate_and_install() {
    Rig rig;
    rig.settings.set_level(UpdateLevel::Download);
    rig.service->next = available();
    rig.model->start();
    CHECK(rig.model->state() == "ready");
    for (const Activity a : {Activity::Recording, Activity::Playing, Activity::UnsavedChanges, Activity::Unknown}) {
        rig.gate.now = a;
        CHECK(!rig.model->installBlockedReason().isEmpty());
        CHECK(rig.model->install() == rig.model->installBlockedReason());
    }
    rig.gate.now = Activity::Idle;
    CHECK(rig.model->installBlockedReason().isEmpty());
    CHECK(rig.model->install().contains("not available yet"));
}

void level_off_cancels() {
    Rig rig;
    rig.settings.set_level(UpdateLevel::Notify);
    rig.model->setLevel(0);
    CHECK(rig.service->cancels == 1 && rig.model->state() == "off");
    CHECK(rig.model->level() == 0);
}

}  // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    first_run_is_silent();
    answering_notify_checks_once();
    check_now_is_consent();
    not_configured_asks_nobody();
    background_download();
    errors_and_warnings();
    gate_and_install();
    level_off_cancels();
    if (failures == 0) std::printf("ui_update_model: all passed\n");
    return failures == 0 ? 0 : 1;
}
