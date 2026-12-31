// SPDX-License-Identifier: GPL-3.0-or-later
//
// The reference sidecar (ADR-0419): load, Save As, a bad or unknown file
// left untouched.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "loudness/reference_session.h"

namespace {

using namespace sonora::ui;
namespace fs = std::filesystem;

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

std::string read(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

void load_save_as_and_refusal(const fs::path& root) {
    const fs::path one = root / "one", two = root / "two", bad = root / "bad";
    fs::create_directories(one);
    fs::create_directories(two);
    fs::create_directories(bad);

    InlineRunner runner;
    ReferenceLibrary::Hooks hooks;
    hooks.analyse = [](const std::string&, const std::atomic<bool>&) {
        ReferenceAnalysis a;
        a.ok = true;
        a.db.fill(-30.0);
        return a;
    };
    hooks.runner = &runner;
    ReferenceLibrary library(hooks);
    ReferenceSession session(library);

    session.opened(one.u8string());
    CHECK(library.entries().empty() && !fs::exists(one / kReferenceFileName));
    std::string why;
    CHECK(library.add("/m/song.wav", why) && library.poll());
    session.set_view(1);
    CHECK(fs::exists(one / kReferenceFileName));

    session.saved_as(two.u8string());
    CHECK(read(two / kReferenceFileName) == read(one / kReferenceFileName));

    session.opened("");
    CHECK(library.entries().empty() && session.view() == 0);
    session.opened(two.u8string());
    CHECK(library.entries().size() == 1 && library.entries()[0].db[50] == -30.0 && session.view() == 1);

    std::ofstream(bad / kReferenceFileName) << "{\"schema\": \"sonora.refcurves/9\"}";
    const std::string before = read(bad / kReferenceFileName);
    session.opened(bad.u8string());
    CHECK(library.entries().empty() && !session.problem().empty());
    CHECK(library.add("/m/other.wav", why) && library.poll());
    session.changed();
    CHECK(read(bad / kReferenceFileName) == before);
}

}  // namespace

int main() {
    const fs::path root = fs::temp_directory_path() / "sonora_test_reference_store";
    fs::remove_all(root);
    load_save_as_and_refusal(root);
    std::error_code ec;
    fs::remove_all(root, ec);
    if (failures != 0) return 1;
    std::puts("reference store: ok");
    return 0;
}
