// SPDX-License-Identifier: GPL-3.0-or-later
//
// The channel appliers (ADR-0344 section 5): closed unless idle, the .deb
// path only through pkexec and the helper, the image path only through
// sonora-update, and every helper exit mapped to what the operator sees.
#include <cstdio>
#include <string>
#include <vector>

#include "sonora/update/channel_appliers.h"
#include "sonora/update/fakes.h"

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

class FakeRunner final : public ProcessRunner {
public:
    int code = 0;
    std::vector<std::vector<std::string>> calls;
    int run(const std::vector<std::string>& argv) override {
        calls.push_back(argv);
        return code;
    }
};

bool names_apt(const std::vector<std::string>& argv) {
    for (const auto& a : argv) {
        if (a.find("apt") != std::string::npos || a.find("dpkg") != std::string::npos) return true;
    }
    return false;
}

void deb_refuses_unless_idle() {
    for (Activity a : {Activity::Recording, Activity::Playing, Activity::UnsavedChanges, Activity::Unknown}) {
        FakeActivityGate gate;
        gate.now = a;
        FakeRunner runner;
        DebUpdateApplier applier(gate, runner);
        CHECK(applier.apply("/p.deb", "/m.json", "/m.sig").status == ApplyStatus::Refused);
        CHECK(applier.rollback().status == ApplyStatus::Refused);
        CHECK(runner.calls.empty());
    }
}

void deb_runs_the_helper_through_pkexec() {
    FakeActivityGate gate;
    gate.now = Activity::Idle;
    FakeRunner runner;
    DebUpdateApplier applier(gate, runner);
    CHECK(applier.apply("/p.deb", "/m.json", "/m.sig").status == ApplyStatus::Started);
    CHECK(applier.rollback().status == ApplyStatus::Started);
    CHECK(runner.calls.size() == 2);
    const std::vector<std::string> install{"pkexec", kDebHelper, "install", "/p.deb", "/m.json", "/m.sig"};
    const std::vector<std::string> rollback{"pkexec", kDebHelper, "rollback"};
    CHECK(runner.calls[0] == install);
    CHECK(runner.calls[1] == rollback);
}

void deb_maps_helper_exits() {
    struct Case {
        int code;
        ApplyStatus want;
    };
    const Case cases[] = {{0, ApplyStatus::Started},  {2, ApplyStatus::Refused},
                          {126, ApplyStatus::Refused}, {127, ApplyStatus::Refused},
                          {3, ApplyStatus::Failed},   {4, ApplyStatus::Failed},
                          {-1, ApplyStatus::Failed},  {64, ApplyStatus::Failed}};
    for (const Case& c : cases) {
        FakeActivityGate gate;
        gate.now = Activity::Idle;
        FakeRunner runner;
        runner.code = c.code;
        DebUpdateApplier applier(gate, runner);
        const ApplyResult r = applier.apply("/p.deb", "/m.json", "/m.sig");
        CHECK(r.status == c.want);
        CHECK(r.status == ApplyStatus::Started || !r.reason.empty());
    }
}

void image_uses_only_sonora_update() {
    FakeActivityGate gate;
    gate.now = Activity::Idle;
    FakeRunner runner;
    ImageUpdateApplier applier(gate, runner, true);
    CHECK(applier.apply("/media/bundle", "/m.json", "/m.sig").status == ApplyStatus::Started);
    CHECK(runner.calls.size() == 1);
    const std::vector<std::string> want{"sonora-update", "apply", "--from", "/media/bundle"};
    CHECK(runner.calls[0] == want);
    CHECK(!names_apt(runner.calls[0]));
    runner.code = 2;
    CHECK(applier.apply("/media/bundle", "", "").status == ApplyStatus::Refused);
    runner.code = 1;
    CHECK(applier.apply("/media/bundle", "", "").status == ApplyStatus::Failed);
}

void image_without_release_is_unsupported() {
    FakeActivityGate gate;
    gate.now = Activity::Idle;
    FakeRunner runner;
    ImageUpdateApplier applier(gate, runner, false);
    CHECK(applier.apply("/media/bundle", "", "").status == ApplyStatus::Unsupported);
    CHECK(runner.calls.empty());
}

void image_refuses_unless_idle() {
    FakeActivityGate gate;
    gate.now = Activity::Recording;
    FakeRunner runner;
    ImageUpdateApplier applier(gate, runner, true);
    CHECK(applier.apply("/media/bundle", "", "").status == ApplyStatus::Refused);
    CHECK(runner.calls.empty());
}

void unsupported_says_why() {
    UnsupportedUpdateApplier applier;
    const ApplyResult r = applier.apply("/p", "", "");
    CHECK(r.status == ApplyStatus::Unsupported);
    CHECK(!r.reason.empty());
}

}  // namespace

int main() {
    deb_refuses_unless_idle();
    deb_runs_the_helper_through_pkexec();
    deb_maps_helper_exits();
    image_uses_only_sonora_update();
    image_without_release_is_unsupported();
    image_refuses_unless_idle();
    unsupported_says_why();
    if (failures == 0) std::printf("test_channel_appliers: all passed\n");
    return failures == 0 ? 0 : 1;
}
