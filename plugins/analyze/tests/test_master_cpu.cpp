// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Master CPU table (master_cpu.h) is held equal to the processors' own
// quality.json: every processor with one has its class in the table, the class
// and its figures are the file's, and nothing in the table has no file. The
// budget's arithmetic is checked too: the assistant's whole chain fits it, and
// it does not take a second class C stage on top of a class B one.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>

#include "sonora/analyze/master_cpu.h"
#include "sonora/json/json.h"

using namespace sonora::analyze;
namespace fs = std::filesystem;

namespace {

int g_failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what.c_str());
        ++g_failures;
    }
}

double number(const sonora::json::Value* v) {
    double d = -1.0;
    if (v && v->is_number()) v->to_double(d);
    return d;
}

void test_table_equals_quality_files() {
    std::set<std::string> seen;
    int files = 0;
    for (const auto& entry : fs::directory_iterator(NATIVE_DIR)) {
        const fs::path q = entry.path() / "quality.json";
        if (!entry.is_directory() || !fs::exists(q)) continue;
        ++files;
        std::ifstream f(q, std::ios::binary);
        std::stringstream ss;
        ss << f.rdbuf();
        sonora::json::Value root;
        sonora::json::Error err;
        const std::string id = entry.path().filename().string();
        check(sonora::json::parse(ss.str(), root, err), id + ": quality.json parses: " + err.message);
        const sonora::json::Value* cls = root.find("class");
        const sonora::json::Value* cpu = root.find("cpu");
        check(cls && cls->is_string() && cpu, id + ": has a class and a cpu block");
        if (!cls || !cls->is_string() || !cpu) continue;
        const char c = native_cpu_class(id);
        check(c != 0, id + ": is in the Master CPU table");
        check(cls->text().size() == 1 && cls->text()[0] == c, id + ": the table's class is the file's (" + cls->text() + ")");
        const CpuCost k = cpu_class_cost(c);
        check(number(cpu->find("p999_us")) == k.p999_us, id + ": p99.9 figure is the file's");
        check(number(cpu->find("max_us")) == k.max_us, id + ": max figure is the file's");
        seen.insert(id);
    }
    check(files > 20, "found the processors' quality files (" + std::to_string(files) + ")");
    for (const CpuClassOf& c : kNativeCpuClasses) check(seen.count(c.id) == 1, std::string(c.id) + ": the table names a processor with no quality.json");
}

void test_budget_arithmetic() {
    auto sum = [](std::initializer_list<const char*> ids) {
        CpuCost t;
        for (const char* id : ids) {
            const CpuCost k = cpu_class_cost(native_cpu_class(id));
            t.p999_us += k.p999_us;
            t.max_us += k.max_us;
        }
        return t;
    };
    auto fits = [&](CpuCost t) { return t.p999_us <= kMasterChainBudget.p999_us && t.max_us <= kMasterChainBudget.max_us; };
    check(fits(sum({"eq", "multiband", "imager", "mastering"})), "the assistant's four stages fit the Master budget");
    check(fits(sum({"eq", "multiband", "imager", "mastering", "tape"})), "and one more class B colour processor");
    check(!fits(sum({"eq", "multiband", "imager", "mastering", "reverb"})), "but not a class C reverb on top");
    check(!fits(sum({"mastering", "mastering"})), "two consoles are over the budget");
    check(native_short_id("urn:sonora:native:eq") == "eq" && native_short_id("urn:lv2:something").empty(),
          "native ids are told from the others");
}

}  // namespace

int main() {
    test_table_equals_quality_files();
    test_budget_arithmetic();
    if (g_failures) return 1;
    std::puts("analyze_master_cpu: ok");
    return 0;
}
