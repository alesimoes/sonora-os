// SPDX-License-Identifier: GPL-3.0-or-later
//
// ProcessRefxSource against a fake sonora-analyze: a shell script this test
// writes, whose behaviour the reference file's first word picks. No network,
// no audio, no clock: every wait is on the child's exit.
#include <QCoreApplication>
#include <QTemporaryDir>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>
#include <sys/stat.h>
#include <utility>
#include <vector>

#include "refx_process_source.h"
#include "sonora/api/refx_style.h"

using namespace sonora::ui;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

const char* const kSha = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";

std::string report_json(double mix) {
    return std::string(R"({"format":"sonora.refx/1","reference":{"sha256":")") + kSha +
           R"("},"chain":[{"role":"bass","plugin_id":"comp","params":[]},)"
           R"({"role":"vocal","plugin_id":"reverb","params":[)"
           R"({"id":"decay","value":1.8},{"id":"predelay","value":24},{"id":"size","value":50},)"
           R"({"id":"low_cut","value":200},{"id":"high_cut","value":8000},)"
           R"({"id":"width","value":80},{"id":"mix","value":)" +
           std::to_string(mix) + "}]}]}";
}

void write(const std::string& path, const std::string& text) {
    std::ofstream(path, std::ios::binary) << text;
}

struct Fixture {
    QTemporaryDir dir;
    std::string exe, ok_wav, fail_wav, hang_wav;
    std::vector<std::pair<std::string, std::string>> sent;

    Fixture() {
        const std::string d = dir.path().toStdString();
        exe = d + "/fake-sonora-analyze";
        write(d + "/report.json", report_json(25.0));
        write(exe, "#!/bin/sh\n"
                   "[ \"$1\" = reference-fx ] || exit 2\n"
                   "[ \"$3\" = --out ] || exit 2\n"
                   "mode=$(head -n 1 \"$2\")\n"
                   "echo 'reference-fx: 40%' >&2\n"
                   "case \"$mode\" in\n"
                   "  ok) cp '" + d + "/report.json' \"$4\"; exit 0 ;;\n"
                   "  fail) echo 'sonora-analyze: cannot open the reference' >&2; exit 1 ;;\n"
                   "  hang) exec sleep 600 ;;\n"
                   "esac\nexit 1\n");
        ::chmod(exe.c_str(), 0755);
        ok_wav = d + "/ok.wav";
        fail_wav = d + "/fail.wav";
        hang_wav = d + "/hang.wav";
        write(ok_wav, "ok\n");
        write(fail_wav, "fail\n");
        write(hang_wav, "hang\n");
    }

    ProcessRefxSource source() {
        return ProcessRefxSource(exe, [this](const std::string& c, const std::string& a) {
            sent.emplace_back(c, a);
            return std::uint64_t{7};
        });
    }
};

bool run_to_end(ProcessRefxSource& src, RefxProgress& p, RefxOutcome& out) {
    src.wait_for_child();
    return src.poll(p, out);
}

void report_read_back() {
    Fixture f;
    ProcessRefxSource src = f.source();
    std::string why;
    CHECK(src.available(why));
    CHECK(src.start(f.ok_wav, why));
    RefxProgress p;
    RefxOutcome out;
    CHECK(run_to_end(src, p, out));
    CHECK(out.kind == RefxOutcome::Kind::Report);
    CHECK(out.report_json == report_json(25.0));
    CHECK(p.percent == 40);
}

void failure_in_words() {
    Fixture f;
    ProcessRefxSource src = f.source();
    std::string why;
    CHECK(src.start(f.fail_wav, why));
    RefxProgress p;
    RefxOutcome out;
    CHECK(run_to_end(src, p, out));
    CHECK(out.kind == RefxOutcome::Kind::Failed);
    CHECK(out.message == "sonora-analyze: cannot open the reference");
    CHECK(!src.start(f.ok_wav + ".missing", why) && !why.empty());
}

void cancel_ends_the_child() {
    Fixture f;
    ProcessRefxSource src = f.source();
    std::string why;
    CHECK(src.start(f.hang_wav, why));
    src.cancel();
    RefxProgress p;
    RefxOutcome out;
    CHECK(run_to_end(src, p, out));
    CHECK(out.kind == RefxOutcome::Kind::Cancelled);
}

void register_sends_numbers_only() {
    Fixture f;
    ProcessRefxSource src = f.source();
    std::string tag, error;
    CHECK(src.register_style(report_json(25.0), tag, error));
    CHECK(tag == "r0123456789ab");
    CHECK(f.sent.size() == 1);
    if (f.sent.size() != 1) return;
    CHECK(f.sent[0].first == sonora::api::kCommandRegisterRefStyle);
    sonora::api::RefStyleRegistration got;
    std::string why;
    CHECK(sonora::api::decode_ref_style(f.sent[0].second, got, why));
    CHECK(got.tag == tag && got.decay_s == 1.8 && got.predelay_ms == 24.0);
    CHECK(got.size == 0.5 && got.width == 0.8 && got.low_cut_hz == 200.0);
    CHECK(std::fabs(got.wet_db - 20.0 * std::log10(0.25)) < 1e-12);
    CHECK(f.sent[0].second.find(f.dir.path().toStdString()) == std::string::npos);
    // A zero mix is refused, never clamped, and nothing is sent.
    CHECK(!src.register_style(report_json(0.0), tag, error) && !error.empty());
    CHECK(!src.register_style("{}", tag, error));
    CHECK(f.sent.size() == 1);
}

void not_installed() {
    ProcessRefxSource src("", [](const std::string&, const std::string&) { return 1; });
    std::string why;
    CHECK(!src.available(why) && !why.empty());
    CHECK(find_refx_analyzer("/nonexistent/sonora-analyze").empty());
}

}  // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    report_read_back();
    failure_in_words();
    cancel_ends_the_child();
    register_sends_numbers_only();
    not_installed();
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
