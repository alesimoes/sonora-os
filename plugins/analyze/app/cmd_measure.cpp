// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora-analyze measure FILE [--section t0:t1[,t0:t1...]] [--source LABEL]
//                                                   (plan finisher.role_rack, A1)
//
// BS.1770 loudness, LRA, true peak, crest and crest400, L/R correlation and
// side/mid (whole and per broad band) and the 1/6-octave spectrum
// normalised by integrated LUFS, as one measure report (schema v1) on stdout.
// Exit: 0 report written, 1 failed, 2 usage, 130 cancelled.
#include <cstdio>

#include "commands.h"
#include "measure_cli.h"
#include "sonora/analyze/measure/spectral_measurer.h"

namespace sonora::analyze::app {

namespace {
constexpr const char* kUsage = "sonora-analyze measure FILE [--section t0:t1[,t0:t1...]] [--source LABEL]";
}

int run_measure_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel) {
    std::string file, source, sections_text, error;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        if (a == "--section" || a == "--source") {
            if (i + 1 >= args.size()) return usage_error(kUsage, a + " needs a value");
            (a == "--section" ? sections_text : source) = args[++i];
        } else if (a.rfind("--", 0) == 0 || !file.empty()) {
            return usage_error(kUsage, "unexpected " + a);
        } else {
            file = a;
        }
    }
    if (file.empty()) return usage_error(kUsage, "a file is required");
    std::vector<measure::Section> sections;
    if (!sections_text.empty() && !parse_sections(sections_text, sections, error))
        return usage_error(kUsage, error);
    if (cancel.load()) return 130;

    LoadedAudio audio;
    if (!load_audio(file, audio, error)) {
        std::fprintf(stderr, "sonora-analyze: measure: %s: %s\n", file.c_str(), error.c_str());
        return 1;
    }
    measure::MeasureReport report;
    measure::SpectralMeasurer measurer;
    if (!measurer.measure(request_of(audio, source.empty() ? label_of(file) : source, sections),
                          report, error)) {
        std::fprintf(stderr, "sonora-analyze: measure: %s\n", error.c_str());
        return 1;
    }
    return print_report(report);
}

}  // namespace sonora::analyze::app
