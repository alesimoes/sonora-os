// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora-analyze master2 <mix.wav> [--destination streaming|loud|cd|custom]
//                [--target-lufs N] [--ceiling N] [--manual 3,5]
//                [--set id=value]... [--out report.json] [--profile p.json]
//                                                               (ADR-0389)
//
// The Master button of AS Mastering: measures the mix before the console,
// decides the fourteen stages, renders the song through a real console to
// reach the loudness, and reports settings, reasons and figures. --manual
// names the stages (from 1) the operator set by hand, --set what the console
// holds for them. The report also says what the master peaks at as an MP3,
// where the build has the encoder. Never audio (ADR-0011 section 4.1).
//
// Exit: 0 report written, 1 failed, 2 usage, 130 cancelled (ADR-0046).
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>

#include "commands.h"
#include "master2_codec.h"
#include "sonora/analyze/master2.h"
#include "sonora/audio_file_reader.h"

namespace {

using namespace sonora::analyze;
namespace mst = sonora::analyze::master2;
namespace con = sonora::native::mastering2;

struct Options {
    std::string mix, out, profile;
    mst::Request request;
    bool own_target = false;
};

int usage(const std::string& why) {
    if (!why.empty()) std::fprintf(stderr, "sonora-analyze: master2: %s\n", why.c_str());
    std::fputs(
        "usage: sonora-analyze master2 <mix.wav> [--destination streaming|loud|cd|custom] [--target-lufs N]"
        " [--ceiling N] [--manual 3,5] [--set id=value]... [--out report.json] [--profile profile.json]\n",
        stderr);
    return 2;
}

int fail(const std::string& what) {
    std::fprintf(stderr, "sonora-analyze: %s\n", what.c_str());
    return 1;
}

bool parse_number(const std::string& v, double& out) {
    char* end = nullptr;
    out = std::strtod(v.c_str(), &end);
    return !v.empty() && *end == '\0' && std::isfinite(out);
}

bool parse_destination(const std::string& v, mst::Request& r) {
    static const char* const kNames[] = {"streaming", "loud", "cd", "custom"};
    for (std::uint32_t d = 0; d < 4; ++d) {
        if (v != kNames[d]) continue;
        r.destination = static_cast<con::Destination>(d);
        if (d < con::kDestCustom) {
            r.target_lufs = con::kPresets[d].target_lufs;
            r.ceiling_dbtp = con::kPresets[d].ceiling_dbtp;
        }
        return true;
    }
    return false;
}

bool parse_manual(const std::string& v, mst::Request& r) {
    std::stringstream list(v);
    std::string item;
    while (std::getline(list, item, ',')) {
        double n = 0.0;
        if (!parse_number(item, n) || n < 1.0 || n > con::kStages || n != std::floor(n)) return false;
        r.manual[static_cast<std::size_t>(n) - 1] = true;
    }
    return true;
}

bool parse_setting(const std::string& v, mst::Request& r) {
    const std::size_t eq = v.find('=');
    double value = 0.0;
    if (eq == std::string::npos || eq == 0 || !parse_number(v.substr(eq + 1), value)) return false;
    r.present.push_back({v.substr(0, eq), value});
    return true;
}

bool parse_option(const std::string& a, const std::string& v, Options& o, std::string& why) {
    if (a == "--destination") {
        if (!parse_destination(v, o.request)) why = "unknown destination '" + v + "'";
    } else if (a == "--target-lufs") {
        if (!parse_number(v, o.request.target_lufs)) why = "--target-lufs wants a number";
        o.own_target = true;
    } else if (a == "--ceiling") {
        if (!parse_number(v, o.request.ceiling_dbtp)) why = "--ceiling wants a number";
        o.own_target = true;
    } else if (a == "--manual") {
        if (!parse_manual(v, o.request)) why = "--manual wants stage numbers from 1 to 14, comma separated";
    } else if (a == "--set") {
        if (!parse_setting(v, o.request)) why = "--set wants id=value";
    } else if (a == "--out") {
        o.out = v;
    } else if (a == "--profile") {
        o.profile = v;
    } else {
        why = "unknown option " + a;
    }
    return why.empty();
}

bool parse_args(const std::vector<std::string>& args, Options& o, std::string& why) {
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        if (a.rfind("--", 0) != 0) {
            if (!o.mix.empty()) return why = "more than one mix file", false;
            o.mix = a;
            continue;
        }
        if (i + 1 >= args.size()) return why = a + " needs a value", false;
        if (!parse_option(a, args[++i], o, why)) return false;
    }
    if (o.mix.empty()) return why = "a mix file is required", false;
    // The console's own ranges (table.cpp).
    if (o.request.target_lufs < -24.0 || o.request.target_lufs > -6.0 || o.request.ceiling_dbtp < -6.0 ||
        o.request.ceiling_dbtp > 0.0)
        return why = "target out of range (-24..-6 LUFS, -6..0 dBTP)", false;
    if (o.own_target) o.request.destination = con::kDestCustom;
    return true;
}

bool read_stereo(const std::string& path, StereoBuffer& out, std::string& error) {
    sonora::AudioFileReader r;
    if (!r.open(path, error)) {
        error = path + ": " + error;
        return false;
    }
    const std::int64_t n = r.frames();
    const std::size_t channels = r.channels();
    if (n <= 0 || channels == 0) {
        error = path + ": the file is empty";
        return false;
    }
    std::vector<float> buffer(static_cast<std::size_t>(n) * channels);
    if (r.read(0, n, buffer.data()) != n) {
        error = path + ": read error";
        return false;
    }
    out.sample_rate = double(r.sample_rate());
    out.left.resize(static_cast<std::size_t>(n));
    out.right.resize(static_cast<std::size_t>(n));
    for (std::size_t i = 0; i < out.left.size(); ++i) {
        out.left[i] = buffer[i * channels];
        out.right[i] = channels > 1 ? buffer[i * channels + 1] : buffer[i * channels];
    }
    return true;
}

bool save(const std::string& path, const std::string& text, std::string& error) {
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f << text << std::flush;
    if (f.good()) return true;
    error = path + ": cannot write";
    return false;
}

}  // namespace

namespace sonora::analyze::app {

int run_master2_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel) {
    Options o;
    std::string error;
    if (!parse_args(args, o, error)) return usage(error);
    StereoBuffer song;
    if (!read_stereo(o.mix, song, error)) return fail(error);
    mst::Report report;
    if (!mst::run(song, o.request, report, [&cancel] { return cancel.load(); }, error))
        return cancel.load() ? 130 : fail(error);
    // One more render, kept this time, for what an MP3 of it would peak at.
    StereoBuffer master;
    mst::Outcome again;
    const auto cancelled = [&cancel] { return cancel.load(); };
    if (!mst::render(song, o.request, report.plan, &master, again, cancelled, error))
        return cancel.load() ? 130 : fail(error);
    std::string why;
    if (!mp3_true_peak(master, report.after.mp3_true_peak_dbtp, why))
        std::fprintf(stderr, "sonora-analyze: master2: no MP3 figure: %s\n", why.c_str());
    const std::string text = mst::write_report(report, error);
    if (text.empty()) return fail(error);
    if (!o.profile.empty() && !save(o.profile, con::write_profile(report.plan.profile), error)) return fail(error);
    if (o.out.empty()) {
        std::cout << text << std::flush;
    } else if (!save(o.out, text, error)) {
        return fail(error);
    }
    return 0;
}

}  // namespace sonora::analyze::app
