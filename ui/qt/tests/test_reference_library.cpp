// SPDX-License-Identifier: GPL-3.0-or-later
//
// The reference list (ADR-0419) with its jobs run in place: the refusals,
// a file that cannot be read, a stored list whose files are gone.
#include <cstdio>
#include <string>

#include "loudness/reference_library.h"

namespace {

using namespace sonora::ui;

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

struct InlineRunner : JobRunner {
    void run(Job job) override {
        const std::atomic<bool> cancel{false};
        job(cancel);
    }
};

ReferenceLibrary::Hooks hooks(InlineRunner& runner, bool& recording) {
    ReferenceLibrary::Hooks h;
    h.analyse = [](const std::string& path, const std::atomic<bool>&) {
        ReferenceAnalysis a;
        a.ok = path.find("bad") == std::string::npos;
        a.error = a.ok ? "" : "not audio";
        a.length_s = 200.0;
        a.db.fill(-20.0);
        return a;
    };
    h.exists = [](const std::string& path) { return path.find("gone") == std::string::npos; };
    h.recording = [&recording] { return recording; };
    h.runner = &runner;
    return h;
}

void adding_and_refusals() {
    InlineRunner runner;
    bool recording = true;
    ReferenceLibrary library(hooks(runner, recording));
    std::string why;
    CHECK(!library.add("/m/a.wav", why) && !why.empty() && library.entries().empty());
    recording = false;
    CHECK(library.add("/m/a.wav", why));
    CHECK(library.pending());
    CHECK(library.poll() && !library.pending());
    CHECK(library.entries()[0].name == "a.wav" && library.entries()[0].status == ReferenceEntry::Status::Ok);
    CHECK(!library.add("/m/a.wav", why));
    CHECK(library.add("/m/bad.wav", why));
    library.poll();
    CHECK(library.entries()[1].status == ReferenceEntry::Status::Refused && library.entries()[1].error == "not audio");
    CHECK(library.enabled_curves().size() == 1);
    CHECK(library.set_enabled(0, false) && library.enabled_curves().empty());
    for (int i = 2; i < 8; ++i) CHECK(library.add("/m/" + std::to_string(i) + ".wav", why));
    CHECK(!library.add("/m/ninth.wav", why));
    CHECK(library.remove(0) && library.entries().size() == 7 && !library.remove(7));
}

void a_stored_list_keeps_its_curves() {
    InlineRunner runner;
    bool recording = false;
    ReferenceLibrary library(hooks(runner, recording));
    ReferenceEntry kept;
    kept.path = "/m/gone.wav";
    kept.status = ReferenceEntry::Status::Ok;
    kept.db.fill(-12.0);
    library.replace({kept});
    CHECK(library.entries()[0].status == ReferenceEntry::Status::Missing);
    CHECK(library.enabled_curves().size() == 1 && library.enabled_curves()[0][5] == -12.0);
    CHECK(!library.pending());
}

}  // namespace

int main() {
    adding_and_refusals();
    a_stored_list_keeps_its_curves();
    if (failures != 0) return 1;
    std::puts("reference library: ok");
    return 0;
}
