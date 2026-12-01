// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks worker threads (design section 12): the report is the same
// JSON byte for byte with 1, 2, 4 and 8 workers (invariant I9), progress
// steps arrive in order on the calling thread, a cancel stops the run with
// "cancelled", and a unit that fails to render fails the run with its own
// error whatever the thread count.
#include <atomic>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

#include "sync_scenes.h"

using namespace sync_test;

namespace {

Renderer session(const Scene& sc) {
    Renderer r;
    r.add("kit", sc.ref);
    for (int k = 0; k < 9; ++k) {
        Notes n = k % 3 == 0 ? quarters(sc.beats) : bassline(sc.beats, std::uint64_t(k));
        jitter(n, 8.0, 30.0, std::uint64_t(100 + k));
        const Material m = k % 3 == 1 ? Material::bass : Material::burst;
        if (k == 4) {  // a stereo-like unit of two members
            r.add("pair", {render_notes(m, n, sc.seconds, 7), render_notes(m, n, sc.seconds, 8)});
            continue;
        }
        r.add("u" + std::to_string(k), render_notes(m, n, sc.seconds, std::uint64_t(k)));
    }
    return r;
}

std::string report_json(Renderer& r, int threads, std::vector<int>* steps) {
    SyncSettings s = with_reference(r, "kit");
    s.threads = threads;
    const std::thread::id caller = std::this_thread::get_id();
    bool same_thread = true;
    auto progress = [&](int done, int) {
        same_thread = same_thread && std::this_thread::get_id() == caller;
        if (steps) steps->push_back(done);
    };
    SyncReport rep;
    std::string error, text;
    if (!run_sync(r, r.specs(), s, nullptr, progress, rep, error)) return "error: " + error;
    CHECK(same_thread);
    if (!sync_report_to_json(rep, text, error)) return "error: " + error;
    return text;
}

void determinism(Renderer& r) {
    std::vector<int> steps;
    const std::string one = report_json(r, 1, nullptr);
    CHECK(one.rfind("error", 0) != 0);
    for (int t : {2, 4, 8}) {
        steps.clear();
        const std::string many = report_json(r, t, &steps);
        std::printf("    I9 %d threads: report %s the 1-thread one (%zu bytes)\n", t, many == one ? "identical to" : "DIFFERS from",
                    many.size());
        CHECK(many == one);
        bool ordered = !steps.empty();
        for (std::size_t i = 0; i < steps.size(); ++i) ordered = ordered && steps[i] == int(i) + 1;
        CHECK(ordered);
    }
}

void cancel(Renderer& r) {
    for (int t : {1, 4}) {
        SyncSettings s = with_reference(r, "kit");
        s.threads = t;
        std::atomic<bool> stop{false};
        int last = 0;
        auto progress = [&](int done, int) {
            last = done;
            if (done == 2) stop.store(true);
        };
        SyncReport rep;
        std::string error;
        const bool ok = run_sync(r, r.specs(), s, &stop, progress, rep, error);
        std::printf("    cancel at step 2, %d threads: %s, last step %d\n", t, ok ? "ran on" : error.c_str(), last);
        CHECK(!ok && error == "cancelled" && last == 2);
    }
}

void render_failure(const Scene& sc) {
    for (int t : {1, 4}) {
        Renderer r = session(sc);
        auto specs = r.specs();
        specs.push_back({"missing", {99}});
        SyncSettings s = with_reference(r, "kit");
        s.threads = t;
        SyncReport rep;
        std::string error;
        CHECK(!run_sync(r, specs, s, nullptr, {}, rep, error, nullptr));
        CHECK(error == "sync-tracks: a unit could not be rendered");
    }
}

}  // namespace

int main() {
    const Scene sc = make_scene(120.0, 3);
    Renderer r = session(sc);
    determinism(r);
    cancel(r);
    render_failure(sc);
    return finish("analyze_synctracks_threads");
}
