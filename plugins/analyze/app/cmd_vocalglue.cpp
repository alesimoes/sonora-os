// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora-analyze vocalglue harmony --vocal v.wav --mix m.wav --spec h.json
//                --out-dir D [--out report.json]            (ADR-0313)
// sonora-analyze vocalglue harmony --vocal v.wav --mix m.wav --detect-key
//                [--out key.json]
// sonora-analyze vocalglue seat    --session S --track T [--ref r.wav
//                --region A:B] [--out r.json]               (ADR-0312)
//                [--at A:B] [--ab-dir D] [--ducking --duck-bus BUS] [--budget N]
//
// Seat: renders the vocal track and the sum of the other tracks of the session
// over the analysed region (--at A:B, else the densest 30 s of the vocal),
// measures nine relations and searches native settings toward the plan's
// tolerances; the report holds before, after and the proposal. --ab-dir writes
// the current and proposed mixes at matched loudness. The session is only read.
//
// Harmony: reads the vocal and the mix (read only), finds the key from the
// audio, renders one mono WAV per voice from the singer's own voice (never a
// synthetic one) into --out-dir, and writes the report to --out, else to
// stdout. Besides the voice files it writes `<vocal>_harmony_preview.wav`,
// the lead centred with every voice at its level and pan, to hear the layer
// without building tracks. The vocal's file is never written: a destination
// that is the vocal is an error. If the spec's key is not confirmed the
// detected key is used, and refused below 0.5 confidence.
// No network, no model.
//
// Exit (ADR-0046): 0 written, 1 failed (unreadable file, unsupported key,
// no pitch shifter built), 2 usage, 130 cancelled with no file written.
// Progress lines go to stderr.
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#include "commands.h"
#include "harmony_dsp.h"
#include "harmony_render.h"
#include "key_scale.h"
#include "note_segmenter.h"
#include "shifter_provider.h"
#include "sonora/analyze/key_detector.h"
#include "sonora/analyze/vocal_glue_report.h"
#include "seat_pipeline.h"
#include "sonora/json/json.h"
#include "vg_audio.h"

namespace {

using namespace sonora::analyze;
using namespace sonora::analyze::vocalglue;
namespace fs = std::filesystem;
namespace json = sonora::json;

struct Options {
    bool harmony = false;
    bool seat = false;
    std::string vocal, mix, spec, out_dir, out;
    bool detect_key = false;
};

int usage(const char* why = nullptr) {
    if (why) std::fprintf(stderr, "sonora-analyze: vocalglue: %s\n", why);
    std::fputs(
        "usage: sonora-analyze vocalglue seat --session S --track T [--ref r.wav --region A:B] [--out r.json]\n"
        "                                     [--at A:B] [--ab-dir D] [--ducking --duck-bus BUS] [--budget N]\n"
        "       sonora-analyze vocalglue harmony --vocal v.wav --mix m.wav --spec h.json --out-dir D [--out r.json]\n"
        "       sonora-analyze vocalglue harmony --vocal v.wav --mix m.wav --detect-key [--out key.json]\n",
        stderr);
    return 2;
}

int fail(const std::string& what) {
    std::fprintf(stderr, "sonora-analyze: %s\n", what.c_str());
    return 1;
}

bool parse_harmony_args(const std::vector<std::string>& args, Options& o, std::string& why) {
    for (std::size_t i = 1; i < args.size(); ++i) {
        const std::string& a = args[i];
        if (a == "--detect-key") {
            o.detect_key = true;
            continue;
        }
        if (a.rfind("--", 0) != 0) return why = "unexpected word '" + a + "'", false;
        if (i + 1 >= args.size()) return why = a + " needs a value", false;
        const std::string& v = args[++i];
        if (a == "--vocal") o.vocal = v;
        else if (a == "--mix") o.mix = v;
        else if (a == "--spec") o.spec = v;
        else if (a == "--out-dir") o.out_dir = v;
        else if (a == "--out") o.out = v;
        else return why = "unknown option " + a, false;
    }
    if (o.vocal.empty() || o.mix.empty()) return why = "--vocal and --mix are required", false;
    if (o.detect_key) {
        if (!o.spec.empty() || !o.out_dir.empty()) return why = "--detect-key takes no --spec or --out-dir", false;
        return true;
    }
    if (o.spec.empty() || o.out_dir.empty()) return why = "--spec and --out-dir are required", false;
    return true;
}

// "A:B" in seconds, B after A.
bool parse_span(const std::string& v, double& a, double& b) {
    const std::size_t c = v.find(':');
    if (c == std::string::npos || c == 0 || c + 1 >= v.size()) return false;
    char* end = nullptr;
    a = std::strtod(v.substr(0, c).c_str(), &end);
    if (*end != '\0') return false;
    b = std::strtod(v.substr(c + 1).c_str(), &end);
    return *end == '\0' && std::isfinite(a) && std::isfinite(b) && a >= 0.0 && b > a;
}

bool parse_seat_args(const std::vector<std::string>& args, SeatOptions& o, std::string& why) {
    bool has_ref_region = false;
    for (std::size_t i = 1; i < args.size(); ++i) {
        const std::string& a = args[i];
        if (a == "--ducking") {
            o.ducking = true;
            continue;
        }
        if (a.rfind("--", 0) != 0) return why = "unexpected word '" + a + "'", false;
        if (i + 1 >= args.size()) return why = a + " needs a value", false;
        const std::string& v = args[++i];
        if (a == "--session") o.session = v;
        else if (a == "--track") o.track = v;
        else if (a == "--ref") o.ref = v;
        else if (a == "--region") {
            if (!parse_span(v, o.ref_from_s, o.ref_to_s)) return why = "--region needs A:B in seconds, B after A", false;
            has_ref_region = true;
        } else if (a == "--at") {
            if (!parse_span(v, o.at_from_s, o.at_to_s)) return why = "--at needs A:B in seconds, B after A", false;
        } else if (a == "--ab-dir") o.ab_dir = v;
        else if (a == "--duck-bus") o.duck_bus = v;
        else if (a == "--budget") {
            char* end = nullptr;
            const long b = std::strtol(v.c_str(), &end, 10);
            if (*end != '\0' || b < 4 || b > kSeatSearchBudget) return why = "--budget needs a whole number from 4 to 300", false;
            o.budget = static_cast<int>(b);
        }
        else if (a == "--out") o.out = v;
        else return why = "unknown option " + a, false;
    }
    if (o.session.empty() || o.track.empty()) return why = "--session and --track are required", false;
    if (o.ref.empty() == has_ref_region) return why = "--ref and --region go together", false;
    if (o.ducking && o.duck_bus.empty()) return why = "--ducking needs --duck-bus", false;
    if (!o.ducking && !o.duck_bus.empty()) return why = "--duck-bus needs --ducking", false;
    return true;
}

bool read_text(const std::string& path, std::string& text, std::string& error) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        error = path + ": cannot open";
        return false;
    }
    std::ostringstream ss;
    ss << f.rdbuf();
    text = ss.str();
    return true;
}

bool write_text(const std::string& path, const std::string& text, std::string& error) {
    if (path.empty()) {
        std::cout << text << std::flush;
        return true;
    }
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f << text;
    if (!f.good()) {
        error = path + ": cannot write the report";
        return false;
    }
    return true;
}

class CommandProgress final : public RenderProgress {
public:
    explicit CommandProgress(const std::atomic<bool>& cancel) : cancel_(cancel) {}
    void on_progress(double f) override {
        const int pct = static_cast<int>(f * 100.0);
        if (pct >= next_) {
            std::fprintf(stderr, "vocalglue: harmony %d%%\n", pct);
            next_ = pct - pct % 10 + 10;
        }
    }
    bool cancelled() const override { return cancel_.load(); }

private:
    const std::atomic<bool>& cancel_;
    int next_ = 0;
};

// A plain file name from the vocal's own: letters, digits, '-' and '_'.
std::string stem_of(const std::string& vocal) {
    std::string s = fs::path(vocal).stem().string();
    for (char& c : s)
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_') c = '_';
    return s.empty() ? "vocal" : s;
}

bool detect_key(const NoteSegmentation& notes, const MonoBuffer& mix, const std::atomic<bool>& cancel,
                KeyEstimate& key, std::string& error) {
    KeyVote mix_vote;
    if (!vote_from_mix(mix, &cancel, mix_vote, error)) return false;
    return combine_votes(mix_vote, vote_from_notes(notes), key, error);
}

int write_key_report(const Options& o, const KeyEstimate& key) {
    using json::Value;
    Value root = Value::object();
    root.set("pass", Value::string("vocalglue.key"));
    root.set("schema", Value::integer(kVocalGlueReportSchema));
    root.set("key", key_estimate_json(key));
    root.set("needs_confirmation", Value::boolean(key.confidence < kKeyConfirmBelow));
    std::string text, error;
    if (!json::write(root, text, error) || !write_text(o.out, text, error)) return fail(error);
    return 0;
}

// The lead centred, each voice at its pan: the file the owner plays.
bool write_preview(const std::string& path, const std::string& lead_path, const MonoBuffer& lead,
                   const HarmonySpec& spec, const HarmonyRenderResult& r, std::string& error) {
    std::vector<float> left = lead.samples, right = lead.samples;
    for (std::size_t v = 0; v < r.voices.size(); ++v) {
        float gl = 1.0f, gr = 1.0f;
        pan_gains(spec.voices[v].pan, gl, gr);
        for (std::size_t i = 0; i < left.size(); ++i) {
            left[i] += gl * r.voices[v].samples[i];
            right[i] += gr * r.voices[v].samples[i];
        }
    }
    return write_wav_float(path, lead_path, lead.sample_rate, {&left, &right}, error);
}

int run_harmony(const Options& o, const std::atomic<bool>& cancel) {
    std::string error;
    HarmonySpec spec;
    if (!o.detect_key) {
        std::string text;
        if (!read_text(o.spec, text, error) || !parse_harmony_spec_text(text, spec, error)) return fail(error);
        // Before any audio is read: a render that cannot run must not cost a long analysis.
        if (!real_shifter_built())
            return fail("harmony: no pitch shifter was built into this sonora-analyze (Rubber Band not found at build time)");
    }
    MonoBuffer vocal, mix;
    if (!read_mono_file(o.vocal, 0.0, 0.0, vocal, error) || !read_mono_file(o.mix, 0.0, 0.0, mix, error)) return fail(error);
    if (cancel.load()) return 130;

    PyinNoteSegmenter segmenter;
    NoteSegmentation notes;
    if (!segmenter.segment(vocal, notes, error)) return fail(error);
    KeyEstimate detected;
    if (!detect_key(notes, mix, cancel, detected, error)) return error == "cancelled" ? 130 : fail(error);
    if (cancel.load()) return 130;
    std::fprintf(stderr, "vocalglue: key %s %s, confidence %.2f\n", tonic_name(detected.tonic),
                 scale_mode_name(detected.mode), detected.confidence);
    if (o.detect_key) return write_key_report(o, detected);

    if (!spec.key_confirmed) spec.key = detected;
    if (!harmony_render_allowed(spec, error)) return fail(error);

    auto shifter = make_real_shifter();
    OfflineHarmonyRenderer renderer;
    CommandProgress progress(cancel);
    HarmonyRenderResult result;
    if (!renderer.render(vocal, notes, spec, *shifter, progress, result, error)) return fail(error);
    if (result.cancelled || cancel.load()) return 130;
    if (result.vibrato_notes > 0) std::fprintf(stderr, "vocalglue: vibrato scaled on %zu notes\n", result.vibrato_notes);

    std::error_code ec;
    fs::create_directories(o.out_dir, ec);
    if (ec) return fail(o.out_dir + ": cannot create the folder");
    HarmonyReport report;
    report.spec = spec;
    report.out_of_scale_notes = static_cast<int>(result.out_of_scale_notes);
    const std::string stem = stem_of(o.vocal);
    for (std::size_t v = 0; v < result.voices.size(); ++v) {
        HarmonyVoiceFile f;
        f.file = stem + "_harmony_" + std::to_string(v + 1) + ".wav";
        f.degree_offset = spec.voices[v].degree_offset;
        if (!write_wav_float((fs::path(o.out_dir) / f.file).string(), o.vocal, vocal.sample_rate,
                             {&result.voices[v].samples}, error))
            return fail(error);
        report.files.push_back(f);
    }
    const std::string preview = (fs::path(o.out_dir) / (stem + "_harmony_preview.wav")).string();
    if (!write_preview(preview, o.vocal, vocal, spec, result, error)) return fail(error);
    std::fprintf(stderr, "vocalglue: preview %s\n", preview.c_str());

    std::string text;
    if (!harmony_report_to_json(report, text, error) || !write_text(o.out, text, error)) return fail(error);
    return 0;
}

}  // namespace

namespace sonora::analyze::app {

int run_vocalglue_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel) {
    if (args.empty()) return usage();
    Options o;
    std::string why;
    if (args[0] == "harmony") {
        if (!parse_harmony_args(args, o, why)) return usage(why.c_str());
        return run_harmony(o, cancel);
    }
    if (args[0] == "seat") {
        SeatOptions so;
        if (!parse_seat_args(args, so, why)) return usage(why.c_str());
        return run_seat(so, cancel);
    }
    return usage("the subcommand is seat or harmony");
}

}  // namespace sonora::analyze::app
