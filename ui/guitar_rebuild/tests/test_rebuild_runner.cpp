// SPDX-License-Identifier: GPL-3.0-or-later
//
// The production runner's seams: the analyser's argv (the owner's tolerance
// and phase reach it, the render goes to the session folder) and the bus
// render phase, whose failure or cancel ends the run before any analyser
// starts.
#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <thread>

#include "rebuild_test_support.h"
#include "sonora/ui_guitar_rebuild/rebuild_process_runner.h"

using namespace sonora::ui_guitar_rebuild;

namespace {

bool has_pair(const std::vector<std::string>& a, const std::string& key, const std::string& value) {
    const auto it = std::find(a.begin(), a.end(), key);
    return it != a.end() && it + 1 != a.end() && *(it + 1) == value;
}

class FakeBounce final : public BusRenderer {
public:
    explicit FakeBounce(Status end, std::string* bus_seen, std::string file = {})
        : end_(end), bus_seen_(bus_seen), file_(std::move(file)) {}
    bool start(const std::string& bus_id, std::string&) override {
        *bus_seen_ = bus_id;
        return true;
    }
    Status poll(std::string& path, std::string& error) override {
        if (end_ == Status::Failed) error = "a take is recording";
        if (end_ == Status::Done) path = file_;
        return end_;
    }
    void cancel() override {}

private:
    Status end_;
    std::string* bus_seen_;
    std::string file_;
};

RebuildRequest request() {
    RebuildRequest r;
    r.bus_id = "21";
    r.reference_path = "/refs/song.wav";
    r.region_start_s = 10.0;
    r.region_end_s = 30.0;
    r.tolerance_db = 0.75;
    return r;
}

int the_argv_carries_the_owner_choices() {
    RebuildRequest r = request();
    auto a = rebuild_args(r, "/tmp/bus.wav", "/sessions/one", "/tmp/p.json");
    CHECK(a.size() >= 2 && a[0] == "guitar-rebuild" && a[1] == "/refs/song.wav");
    CHECK(has_pair(a, "--region", "10.000:30.000"));
    CHECK(has_pair(a, "--bus", "/tmp/bus.wav"));
    CHECK(has_pair(a, "--session", "/sessions/one"));
    CHECK(has_pair(a, "--tolerance", "0.75"));
    CHECK(has_pair(a, "--phase", "minimum"));
    CHECK(has_pair(a, "--out", "/tmp/p.json"));
    r.phase = "linear";
    a = rebuild_args(r, "/tmp/bus.wav", "", "/tmp/p.json");
    CHECK(has_pair(a, "--phase", "linear"));
    CHECK(std::find(a.begin(), a.end(), "--session") == a.end());
    return 0;
}

int a_missing_analyser_is_said(const std::string&) {
    std::string seen, why;
    auto r = make_process_runner(std::make_unique<FakeBounce>(BusRenderer::Status::Done, &seen), {},
                                 "/nonexistent/sonora-analyze", why);
    CHECK(!r && why.find("not found") != std::string::npos);
    return 0;
}

int the_bounce_ends_the_run_first(const std::string& self) {
    for (const auto end : {BusRenderer::Status::Failed, BusRenderer::Status::Cancelled}) {
        std::string seen, why;
        auto r = make_process_runner(std::make_unique<FakeBounce>(end, &seen), {}, self, why);
        CHECK(r);
        CHECK(r->start(request(), why));
        CHECK(seen == "21");   // the guitar bus, and only it, is rendered
        RunProgress p;
        RunOutcome o;
        CHECK(r->poll(p, o));
        CHECK(p.step == 1);
        if (end == BusRenderer::Status::Failed) {
            CHECK(o.kind == RunOutcome::Kind::Failed && o.message == "a take is recording");
        } else {
            CHECK(o.kind == RunOutcome::Kind::Cancelled);
        }
    }
    return 0;
}

// The bus render is scratch: once the analyser has run on it, it goes. The
// analyser here is this test binary, which exits 0 without a proposal.
int the_bus_render_goes_when_the_analyser_is_done(const std::string& self) {
    namespace fs = std::filesystem;
    const fs::path bus = fs::temp_directory_path() / ("sonora-rebuild-runner-bus-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".wav");
    std::ofstream(bus.string()) << "x";
    std::string seen, why;
    auto r = make_process_runner(std::make_unique<FakeBounce>(BusRenderer::Status::Done, &seen, bus.string()), {},
                                 self, why);
    CHECK(r && r->start(request(), why));
    RunProgress p;
    RunOutcome o;
    CHECK(!r->poll(p, o) && p.step == 2);   // the analyser started on the render
    CHECK(fs::exists(bus));
    bool ended = false;
    // The child's exit is the event; each turn yields to it.
    for (int i = 0; i < 200000 && !ended; ++i) {
        ended = r->poll(p, o);
        if (!ended) std::this_thread::sleep_for(std::chrono::microseconds(100));
    }
    CHECK(ended && o.kind == RunOutcome::Kind::Interrupted);   // exit 0, no proposal written
    CHECK(!fs::exists(bus));
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    // Run as the analyser by the test above: nothing to do.
    if (argc > 1 && std::strcmp(argv[1], "guitar-rebuild") == 0) return 0;
    if (int rc = the_argv_carries_the_owner_choices()) return rc;
    if (int rc = a_missing_analyser_is_said(argv[0])) return rc;
    if (int rc = the_bounce_ends_the_run_first(argv[0])) return rc;
    if (int rc = the_bus_render_goes_when_the_analyser_is_done(argv[0])) return rc;
    return 0;
}
