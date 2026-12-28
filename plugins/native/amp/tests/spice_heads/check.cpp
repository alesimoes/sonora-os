// SPDX-License-Identifier: GPL-3.0-or-later
//
// The model against the committed SPICE references (ADR-0417 section 6). No
// ngspice here. A head with no reference, a case with no answer or a netlist
// that is no longer what the parts list writes is a failure, never a skip.
//
//   test_native_amp_heads_spice plugins/native/amp/tests/spice
#include <algorithm>
#include <cstdio>

#include "cases.h"
#include "spice_util.h"

namespace sonora::native::suites::amp_heads {

void Report::check(const std::string& what, double value, double bar) {
    ++checks;
    if (value <= bar) return;  // NaN fails
    ++failures;
    std::printf("FAIL %s: %.6g, bar %.6g\n", what.c_str(), value, bar);
}

void Report::fail(const std::string& what) {
    ++checks;
    ++failures;
    std::printf("FAIL %s\n", what.c_str());
}

namespace {

bool read_references(const std::string& path, const HeadCases& all, Results& out) {
    std::string text;
    json::Value root;
    json::Error error;
    if (!measure::spice_util::read_file(path, text) || !json::parse(text, root, error)) return false;
    const json::Value* cases = root.find("cases");
    if (cases == nullptr) return false;
    for (const Case& c : all.cases) {
        const json::Value* list = cases->find(c.name);
        if (list == nullptr || !list->is_array()) continue;
        Numbers n;
        for (const json::Value& v : list->items()) {
            double x = 0.0;
            if (v.to_double(x)) n.push_back(x);
        }
        out[c.name] = std::move(n);
    }
    return true;
}

void check_head(std::uint32_t head, const std::string& dir, Report& r) {
    const std::string name = amp::kHeads[head].name;
    const HeadCases all = head_cases(head);
    for (const std::string& b : all.broken) r.fail(name + ": " + b);
    Results results;
    if (!read_references(dir + "/reference.json", all, results))
        return r.fail(name + ": no reference in " + dir + " (--spice-generate --spice-kind heads)");
    for (const Case& c : all.cases) {
        const std::string what = name + " " + c.name;
        const auto ref = results.find(c.name);
        std::string committed;
        if (ref == results.end() || !measure::spice_util::read_file(dir + "/" + c.name + ".cir", committed)) {
            r.fail(what + ": missing reference");
            continue;
        }
        committed.erase(std::remove(committed.begin(), committed.end(), '\r'), committed.end());
        if (committed != c.netlist(results)) {
            r.fail(what + ": the committed netlist is not what the parts list writes today");
            continue;
        }
        c.compare(ref->second, r, what);
    }
}

}  // namespace
}  // namespace sonora::native::suites::amp_heads

int main(int argc, char** argv) {
    using namespace sonora::native;
    if (argc != 2) {
        std::fprintf(stderr, "usage: %s DIR\n", argv[0]);
        return 2;
    }
    suites::amp_heads::Report r;
    for (std::uint32_t h = 0; h < amp::kHeadCount; ++h)
        suites::amp_heads::check_head(h, std::string(argv[1]) + "/" + suites::amp_heads::head_dir(h), r);
    std::printf("heads against SPICE: %d checks, %d failed\n", r.checks, r.failures);
    return r.failures == 0 ? 0 : 1;
}
