// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora-analyze guitar-layer analyze <bus.wav> --source NAME [--strip ID]
//                [--threshold T] [--out analysis.json]
// sonora-analyze guitar-layer render <bus.wav> --analysis doc.json
//                --session DIR [--reference ref.wav] [--out result.json]   (ADR-0381)
//
// analyze: the notes of the guitar bus's bounce (its mid), as the JSON of
// sonora.guitar_layer/1; zero notes is an answer, with a message saying so.
// render: the reviewed document's sounding notes as a clean plucked layer,
// shaped toward the reference (or the built-in target) and set under the
// guitar, written under DIR/Audio Files/ with its sidecar; the output is the
// document with its render filled in. A failed render leaves no file.
// Never MIDI: notes are Hz and semitones in the document only.
//
// Exit: 0 written, 1 failed, 2 usage, 130 cancelled.
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>

#include "commands.h"
#include "gl_audio.h"
#include "gl_detect.h"
#include "gl_render.h"
#include "gl_render_files.h"

namespace api = sonora::api;

namespace {

using namespace sonora::analyze::guitar_layer;

struct Options {
    std::string mode, bus, out, source, analysis, session, reference;
    std::uint64_t strip = 0;
    double threshold = api::kDefaultLayerConfidenceThreshold;
};

int usage(const char* why = nullptr) {
    if (why) std::fprintf(stderr, "sonora-analyze: guitar-layer: %s\n", why);
    std::fputs("usage: sonora-analyze guitar-layer analyze <bus.wav> --source NAME [--strip ID] [--threshold T]"
               " [--out analysis.json]\n"
               "       sonora-analyze guitar-layer render <bus.wav> --analysis doc.json --session DIR"
               " [--reference ref.wav] [--out result.json]\n",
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
    return !v.empty() && *end == '\0';
}

bool parse_args(const std::vector<std::string>& args, Options& o, std::string& why) {
    if (args.empty() || (args[0] != "analyze" && args[0] != "render")) return why = "analyze or render first", false;
    o.mode = args[0];
    for (std::size_t i = 1; i < args.size(); ++i) {
        const std::string& a = args[i];
        if (a.rfind("--", 0) != 0) {
            if (!o.bus.empty()) return why = "more than one bus file", false;
            o.bus = a;
            continue;
        }
        if (i + 1 >= args.size()) return why = a + " needs a value", false;
        const std::string& v = args[++i];
        double d = 0.0;
        if (a == "--out") o.out = v;
        else if (a == "--source") o.source = v;
        else if (a == "--analysis") o.analysis = v;
        else if (a == "--session") o.session = v;
        else if (a == "--reference") o.reference = v;
        else if (a == "--strip") {
            if (!parse_number(v, d) || d < 0.0) return why = "--strip wants a track or bus id", false;
            o.strip = static_cast<std::uint64_t>(d);
        } else if (a == "--threshold") {
            if (!parse_number(v, d) || !(d >= 0.0 && d <= 1.0)) return why = "--threshold wants 0 to 1", false;
            o.threshold = d;
        } else {
            return why = "unknown option " + a, false;
        }
    }
    if (o.bus.empty()) return why = "a bus file is required", false;
    if (o.mode == "analyze" && o.source.empty()) return why = "analyze needs --source", false;
    if (o.mode == "render" && (o.analysis.empty() || o.session.empty()))
        return why = "render needs --analysis and --session", false;
    return true;
}

bool write_out(const std::string& path, const std::string& text, std::string& error) {
    if (path.empty()) {
        std::cout << text << std::flush;
        return true;
    }
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f << text;
    if (!f.good()) {
        error = path + ": cannot write the result";
        return false;
    }
    return true;
}

bool read_text(const std::string& path, std::string& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::stringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return true;
}

std::string capped(std::string s) {
    if (s.size() > api::kMaxLayerText) s.resize(api::kMaxLayerText);
    return s.empty() ? std::string("Guitar") : s;
}

int run_analyze(const Options& o, const std::atomic<bool>& cancel) {
    Mono bus;
    std::string error;
    if (!read_mid(o.bus, bus, error)) return fail(error);
    DetectOptions d;
    d.confidence_threshold = o.threshold;
    d.cancel = &cancel;
    DetectResult r;
    bool cancelled = false;
    if (!detect_notes(bus, d, r, cancelled, error)) return cancelled ? 130 : fail(error);
    api::LayerAnalysis a;
    a.source_name = capped(o.source);
    a.source_strip = o.strip;
    a.sample_rate = bus.rate;
    a.length = static_cast<std::int64_t>(bus.size());
    a.notes = std::move(r.notes);
    if (a.notes.size() > api::kMaxLayerNotes) a.notes.resize(api::kMaxLayerNotes);
    a.settings.confidence_threshold = o.threshold;
    for (const std::string& m : r.messages)
        if (a.messages.size() < api::kMaxLayerMessages) a.messages.push_back(capped(m));
    if (!api::validate_layer_analysis(a, error)) return fail("guitar-layer: " + error);
    std::fprintf(stderr, "guitar-layer: %zu notes, %zu sounding\n", a.notes.size(), api::layer_sounding_count(a));
    return write_out(o.out, api::encode_layer_analysis(a), error) ? 0 : fail(error);
}

int run_render(const Options& o, const std::atomic<bool>& cancel) {
    std::string text, error;
    if (!read_text(o.analysis, text)) return fail(o.analysis + ": cannot read");
    api::LayerAnalysis a;
    if (!api::decode_layer_analysis(text, a, error)) return fail(o.analysis + ": " + error);
    Mono bus, ref;
    if (!read_mid(o.bus, bus, error)) return fail(error);
    // The bounce may be a frame or two off the analysed one; its level is all
    // the render reads from it.
    bus.samples.resize(static_cast<std::size_t>(a.length), 0.0f);
    const bool have_ref = !o.reference.empty();
    if (have_ref && !read_mid(o.reference, ref, error)) return fail(error);
    if (cancel.load()) return 130;
    LayerAudio audio;
    if (!render_layer(a, bus, have_ref ? &ref : nullptr, audio, error)) return fail(error);
    if (cancel.load()) return 130;
    for (const std::string& n : audio.shape.notes)
        if (a.messages.size() < api::kMaxLayerMessages) a.messages.push_back(n);
    if (!write_layer_files(o.session, a, audio.samples, bus.time_reference, error)) return fail(error);
    std::fprintf(stderr, "guitar-layer: rendered %s (presence %+.1f dB, air %+.1f dB, fizz cut %.1f dB)\n",
                 a.render.audio_file.c_str(), audio.shape.presence_gain_db, audio.shape.air_gain_db,
                 audio.shape.fizz_cut_db);
    return write_out(o.out, api::encode_layer_analysis(a), error) ? 0 : fail(error);
}

}  // namespace

namespace sonora::analyze::app {

int run_guitar_layer_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel) {
    Options o;
    std::string why;
    if (!parse_args(args, o, why)) return usage(why.c_str());
    return o.mode == "analyze" ? run_analyze(o, cancel) : run_render(o, cancel);
}

}  // namespace sonora::analyze::app
