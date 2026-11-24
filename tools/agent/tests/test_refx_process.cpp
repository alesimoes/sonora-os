// SPDX-License-Identifier: GPL-3.0-or-later
//
// ProcessRefxAnalyzer against a stand-in sonora-analyze
// (fake-sonora-analyze.sh): the report comes back, the roles reach the
// child, a failure is a refusal that names no path, the work files are
// gone after every call, a cancelled call ends the child, and a reference
// that is not an absolute file path never starts one. No wall-clock wait:
// cancellation is the context's answer on its second read.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include "../ssp/refx_process.h"
#include "sonora/json/json.h"
#include "sonora/platform/process.h"

using namespace sonora::agent;
namespace fs = std::filesystem;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

class Ctx final : public ssp::CallContext {
public:
    int cancel_on_read = 0;   // 0: never
    mutable int reads = 0;
    bool cancelled() const override { return cancel_on_read != 0 && ++reads >= cancel_on_read; }
};

struct Dir {
    fs::path root;
    Dir() {
        root = fs::temp_directory_path() /
               ("agent_refx_process_" + std::to_string(sonora::platform::current_process_id()));
        fs::remove_all(root);
        fs::create_directories(root / "in");
    }
    ~Dir() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
    std::string reference(const char* mode) const {
        const fs::path p = root / "in" / (std::string("my mix ") + mode + ".wav");
        std::ofstream(p) << mode << "\n";
        return p.string();
    }
    std::string work() const { return (root / "work").string(); }
    bool work_empty() const {
        std::error_code ec;
        return !fs::exists(work(), ec) || fs::is_empty(work(), ec);
    }
};

void returns_the_report() {
    Dir d;
    ssp::ProcessRefxAnalyzer a(FAKE_ANALYZE, d.work(), 50);
    Ctx ctx;
    ssp::RefxRequest r;
    r.reference = d.reference("ok");
    r.roles = {"vocal", "drums"};
    sonora::json::Value report;
    std::string why;
    CHECK(a.analyze(r, ctx, report, why));
    const sonora::json::Value* f = report.find("format");
    CHECK(f && f->text() == "sonora.refx/1");
    const sonora::json::Value* u = report.find("unreached");
    CHECK(u && u->items().size() == 1 && u->items()[0].text() == "roles=vocal,drums");
    CHECK(d.work_empty());
    // The work directory is the owner's alone.
    const fs::perms p = fs::status(d.work()).permissions();
    CHECK((p & (fs::perms::group_all | fs::perms::others_all)) == fs::perms::none);
}

void failures_name_no_path() {
    Dir d;
    ssp::ProcessRefxAnalyzer a(FAKE_ANALYZE, d.work(), 50);
    Ctx ctx;
    sonora::json::Value report;
    for (const char* mode : {"fail", "silent"}) {
        ssp::RefxRequest r;
        r.reference = d.reference(mode);
        std::string why;
        CHECK(!a.analyze(r, ctx, report, why));
        CHECK(!why.empty() && why.find("my mix") == std::string::npos &&
              why.find(d.root.string()) == std::string::npos);
        CHECK(d.work_empty());
    }
}

void cancel_ends_the_child() {
    Dir d;
    ssp::ProcessRefxAnalyzer a(FAKE_ANALYZE, d.work(), 20);
    Ctx ctx;
    ctx.cancel_on_read = 2;
    ssp::RefxRequest r;
    r.reference = d.reference("hang");
    sonora::json::Value report;
    std::string why;
    CHECK(!a.analyze(r, ctx, report, why));
    CHECK(why.find("cancelled") != std::string::npos);
    CHECK(ctx.reads == 2);
    CHECK(d.work_empty());
}

void bad_references_start_nothing() {
    Dir d;
    ssp::ProcessRefxAnalyzer a(FAKE_ANALYZE, d.work(), 50);
    Ctx ctx;
    sonora::json::Value report;
    for (const std::string ref : {std::string("lib:1"), std::string("relative.wav"),
                                  (d.root / "in" / "missing.wav").string(), (d.root / "in").string()}) {
        ssp::RefxRequest r;
        r.reference = ref;
        std::string why;
        CHECK(!a.analyze(r, ctx, report, why));
        CHECK(why.find("absolute path") != std::string::npos);
    }
    // Nothing was started, so no work directory was made.
    CHECK(!fs::exists(d.work()));
    ssp::ProcessRefxAnalyzer none("", d.work(), 50);
    ssp::RefxRequest r;
    r.reference = d.reference("ok");
    std::string why;
    CHECK(!none.analyze(r, ctx, report, why) && why.find("not installed") != std::string::npos);
}

}  // namespace

int main() {
    returns_the_report();
    failures_name_no_path();
    cancel_ends_the_child();
    bad_references_start_nothing();
    if (failures != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    std::puts("agent_refx_process: ok");
    return 0;
}
