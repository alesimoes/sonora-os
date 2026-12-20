// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora-analyze compare A B [--section t0:t1[,..]] [--check]
//                                                   (plan finisher.role_rack, A1)
//
// B against A at matched loudness, as one compare report on stdout: B's
// bands with A's as target and A - B as the gain that moves B to A, the six
// broad-band tone differences, loudness and stereo of B. The report's
// tolerances judge it; every quantity out of tolerance is listed on stderr.
// With --check the exit code carries the verdict (3 = out of tolerance).
// Exit: 0 report written (and within tolerance under --check), 1 failed,
// 2 usage, 3 out of tolerance, 130 cancelled.
#include <cstdio>

#include "commands.h"
#include "measure_cli.h"
#include "sonora/analyze/measure/spectral_measurer.h"

namespace sonora::analyze::app {

namespace {
constexpr const char* kUsage = "sonora-analyze compare A B [--section t0:t1[,t0:t1...]] [--check]";
constexpr int kOutOfTolerance = 3;
}

int run_compare_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel) {
    std::vector<std::string> files;
    std::string sections_text, error;
    bool check = false;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        if (a == "--check") {
            check = true;
        } else if (a == "--section") {
            if (i + 1 >= args.size()) return usage_error(kUsage, "--section needs a value");
            sections_text = args[++i];
        } else if (a.rfind("--", 0) == 0) {
            return usage_error(kUsage, "unknown option " + a);
        } else {
            files.push_back(a);
        }
    }
    if (files.size() != 2) return usage_error(kUsage, "two files, A and B, are required");
    std::vector<measure::Section> sections;
    if (!sections_text.empty() && !parse_sections(sections_text, sections, error))
        return usage_error(kUsage, error);
    if (cancel.load()) return 130;

    LoadedAudio a, b;
    for (int k = 0; k < 2; ++k) {
        if (!load_audio(files[k], k == 0 ? a : b, error)) {
            std::fprintf(stderr, "sonora-analyze: compare: %s: %s\n", files[k].c_str(), error.c_str());
            return 1;
        }
    }
    // Two files of one name would make the label ambiguous; keep the order.
    measure::MeasureReport report;
    measure::CompareVerdict verdict;
    measure::SpectralMeasurer measurer;
    if (!measurer.compare_judged(request_of(a, "A:" + label_of(files[0]), sections),
                                 request_of(b, "B:" + label_of(files[1]), sections), report, verdict,
                                 error)) {
        std::fprintf(stderr, "sonora-analyze: compare: %s\n", error.c_str());
        return 1;
    }
    const int rc = print_report(report);
    if (rc != 0) return rc;
    for (const std::string& f : verdict.failures) std::fprintf(stderr, "out of tolerance: %s\n", f.c_str());
    return (check && !verdict.pass) ? kOutOfTolerance : 0;
}

}  // namespace sonora::analyze::app
