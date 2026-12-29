// SPDX-License-Identifier: GPL-3.0-or-later
#include "generate.h"

#include <cstdio>
#include <filesystem>
#include <system_error>

#include "bench.h"
#include "cases.h"
#include "spice_util.h"

namespace sonora::native::suites::amp_heads {

namespace {

namespace fs = std::filesystem;
namespace util = measure::spice_util;

bool run_case(const Case& c, const Results& results, const std::string& dir, const std::string& ngspice,
              const std::string& work, Numbers& out, std::string& error) {
    const std::string netlist = c.netlist(results);
    if (netlist.empty()) {
        error = "an earlier case failed";
        return false;
    }
    if (!util::write_file(dir + "/" + c.name + ".cir", netlist)) {
        error = "cannot write the netlist in " + dir;
        return false;
    }
    // An earlier case's files must not answer for this one.
    for (const std::string& f : c.files) std::remove((work + "/" + f).c_str());
    return util::run_ngspice(ngspice, work, netlist, error) && c.read(work, out, error);
}

bool generate_head(std::uint32_t head, const std::string& dir, const std::string& ngspice, const std::string& work,
                   const std::string& version) {
    std::error_code ec;
    fs::create_directories(dir, ec);
    // Netlists of cases that are gone would read as references.
    for (const auto& entry : fs::directory_iterator(dir, ec))
        if (entry.path().extension() == ".cir") fs::remove(entry.path(), ec);
    const HeadCases all = head_cases(head);
    bool ok = all.broken.empty();
    for (const std::string& b : all.broken) std::fprintf(stderr, "%s: %s\n", amp::kHeads[head].name, b.c_str());
    Results results;
    json::Value cases = json::Value::object();
    for (const Case& c : all.cases) {
        Numbers out;
        std::string error;
        if (!run_case(c, results, dir, ngspice, work, out, error)) {
            std::fprintf(stderr, "%s %s: %s\n", amp::kHeads[head].name, c.name.c_str(), error.c_str());
            ok = false;
            continue;
        }
        json::Value list = json::Value::array();
        for (double x : out) list.push(util::jnum(x));
        cases.set(c.name, list);
        results[c.name] = std::move(out);
    }
    json::Value root = json::Value::object();
    root.set("generator", json::Value::string("sonora-dsp-measure --spice-generate --spice-kind heads"));
    root.set("ngspice", json::Value::string(version));
    root.set("cases", cases);
    std::string text, error;
    if (!json::write(root, text, error) || !util::write_file(dir + "/reference.json", text)) {
        std::fprintf(stderr, "cannot write %s/reference.json: %s\n", dir.c_str(), error.c_str());
        return false;
    }
    std::printf("  %-12s %zu cases%s\n", amp::kHeads[head].name, results.size(), ok ? "" : " (FAILED)");
    std::fflush(stdout);
    return ok;
}

}  // namespace

int spice_generate_heads(const std::string& dir, const std::string& ngspice, const std::string& work) {
    std::error_code ec;
    fs::create_directories(work, ec);
    const std::string version = util::ngspice_version(ngspice, work);
    if (version == "unknown") {
        std::fprintf(stderr, "no ngspice at '%s'\n", ngspice.c_str());
        return 1;
    }
    bool ok = true;
    // A cascade head has no netlist of its own.
    for (std::uint32_t h = 0; h < amp::kHeadCount; ++h)
        if (amp::kHeads[h].spec({}).cascade.voicing == nullptr)
            ok = generate_head(h, dir + "/" + head_dir(h), ngspice, work, version) && ok;
    return ok ? 0 : 1;
}

}  // namespace sonora::native::suites::amp_heads
