// SPDX-License-Identifier: GPL-3.0-or-later
#include "refx_process_source.h"

#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <system_error>
#include <vector>

#include "sonora/api/mix_assist.h"
#include "sonora/platform/process.h"

namespace sonora::ui {
namespace fs = std::filesystem;
namespace {

constexpr int kExitUsage = 2;
constexpr int kExitCancelled = 130;  // ADR-0046
constexpr int kIdDigits = 12;
const char* const kRolePreference[] = {"vocal", "drums", "snare", "kick", "toms", "cymbals"};

std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

std::string scratch_path(const char* what, const char* ext) {
    static int runs = 0;
    std::error_code ec;
    const fs::path dir = fs::temp_directory_path(ec);
    return (dir / ("sonora-refx-" + std::to_string(platform::current_process_id()) + "-" +
                   std::to_string(++runs) + "-" + what + ext))
        .string();
}

// "reference-fx: 42%" is the analyzer's progress line; the last one wins.
int last_percent(const std::string& err) {
    static const std::string kTag = "reference-fx: ";
    int percent = -1;
    std::size_t at = 0;
    while ((at = err.find(kTag, at)) != std::string::npos) {
        at += kTag.size();
        char* end = nullptr;
        const long v = std::strtol(err.c_str() + at, &end, 10);
        if (end && end != err.c_str() + at && *end == '%' && v >= 0 && v <= 100)
            percent = static_cast<int>(v);
    }
    return percent;
}

std::string first_message_line(const std::string& err) {
    std::istringstream in(err);
    std::string line;
    while (std::getline(in, line))
        if (!line.empty() && last_percent(line) < 0) return line;
    return {};
}

bool is_reverb(const QJsonObject& step) {
    return step.value(QStringLiteral("plugin_id")).toString() == QStringLiteral("reverb");
}

QJsonObject pick_step(const QJsonArray& chain, bool& found) {
    found = true;
    for (const char* role : kRolePreference)
        for (const QJsonValue& v : chain) {
            const QJsonObject s = v.toObject();
            if (is_reverb(s) && s.value(QStringLiteral("role")).toString() == QLatin1String(role))
                return s;
        }
    for (const QJsonValue& v : chain)
        if (is_reverb(v.toObject())) return v.toObject();
    found = false;
    return {};
}

bool param(const QJsonObject& step, const char* id, double& out, std::string& why) {
    for (const QJsonValue& p : step.value(QStringLiteral("params")).toArray()) {
        const QJsonObject o = p.toObject();
        if (o.value(QStringLiteral("id")).toString() != QLatin1String(id)) continue;
        const QJsonValue v = o.value(QStringLiteral("value"));
        if (v.isDouble() && std::isfinite(v.toDouble())) {
            out = v.toDouble();
            return true;
        }
        break;
    }
    why = std::string("the report's reverb step has no finite ") + id;
    return false;
}

std::string report_tag(const QJsonObject& report) {
    const QString sha =
        report.value(QStringLiteral("reference")).toObject().value(QStringLiteral("sha256")).toString();
    if (sha.size() != 64) return {};
    for (const QChar c : sha)
        if (!((c >= QLatin1Char('0') && c <= QLatin1Char('9')) ||
              (c >= QLatin1Char('a') && c <= QLatin1Char('f'))))
            return {};
    return "r" + sha.left(kIdDigits).toStdString();
}

}  // namespace

bool refx_registration_from_report(const std::string& report_json,
                                   api::RefStyleRegistration& out, std::string& why) {
    const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromStdString(report_json));
    if (!doc.isObject()) {
        why = "the report is not a JSON object";
        return false;
    }
    const QJsonObject report = doc.object();
    api::RefStyleRegistration r;
    r.tag = report_tag(report);
    if (r.tag.empty() || !api::is_refx_style_id(api::kRefxStylePrefix + r.tag)) {
        why = "the report has no reference sha256 to name the style by";
        return false;
    }
    bool found = false;
    const QJsonObject step = pick_step(report.value(QStringLiteral("chain")).toArray(), found);
    if (!found) {
        why = "the report has no reverb in its chain; there is no space to register";
        return false;
    }
    double size_pct = 0, width_pct = 0, mix_pct = 0;
    if (!param(step, "decay", r.decay_s, why) || !param(step, "predelay", r.predelay_ms, why) ||
        !param(step, "size", size_pct, why) || !param(step, "low_cut", r.low_cut_hz, why) ||
        !param(step, "high_cut", r.high_cut_hz, why) || !param(step, "width", width_pct, why) ||
        !param(step, "mix", mix_pct, why))
        return false;
    if (!(mix_pct > 0.0)) {
        why = "the report's reverb mix is 0 %; there is no send level to register";
        return false;
    }
    r.size = size_pct / 100.0;
    r.width = width_pct / 100.0;
    r.wet_db = 20.0 * std::log10(mix_pct / 100.0);
    out = r;
    return true;
}

std::string find_refx_analyzer(const std::string& given) {
    std::string exe = given;
    for (const char* var : {"SONORA_ANALYZE_EXE", "SONORA_ANALYZE"}) {
        if (!exe.empty()) break;
        if (const char* env = std::getenv(var); env && *env) exe = env;
    }
    if (exe.empty()) {
        const std::string dir = platform::executable_dir();
        if (!dir.empty()) exe = (fs::path(dir) / "sonora-analyze").string();
    }
    std::error_code ec;
    return !exe.empty() && fs::is_regular_file(exe, ec) ? exe : std::string();
}

ProcessRefxSource::ProcessRefxSource(std::string exe, Send send)
    : exe_(std::move(exe)),
      send_(std::move(send)),
      report_(scratch_path("report", ".json")),
      err_(scratch_path("err", ".txt")) {}

ProcessRefxSource::~ProcessRefxSource() {
    child_.reset();  // ends a child still running before its files go
    std::error_code ec;
    fs::remove(report_, ec);
    fs::remove(err_, ec);
}

bool ProcessRefxSource::available(std::string& why) const {
    if (exe_.empty()) {
        why = "The reference analysis is not installed in this build (no sonora-analyze).";
        return false;
    }
    if (!send_) {
        why = "The reference analysis has no engine link to register its style.";
        return false;
    }
    return true;
}

bool ProcessRefxSource::start(const std::string& path, std::string& error) {
    if (!available(error)) return false;
    if (child_) {
        error = "an analysis is already running";
        return false;
    }
    std::error_code ec;
    if (!fs::is_regular_file(path, ec)) {
        error = "The reference file cannot be read: " + path;
        return false;
    }
    fs::remove(report_, ec);
    platform::ChildProcess::Options opt;
    opt.stdout_path = err_;
    opt.stderr_path = err_;
    opt.own_group = true;
    std::string spawn_error;
    std::vector<std::string> argv{exe_, "reference-fx", path, "--out", report_};
    if (online_) argv.insert(argv.end(), {"--source-kind", "online_lossy", "--codec-class", "lossy"});
    child_ = platform::ChildProcess::spawn(argv, opt, spawn_error);
    if (!child_) {
        error = "could not start the analyzer: " + spawn_error;
        return false;
    }
    cancelled_ = false;
    return true;
}

bool ProcessRefxSource::poll(RefxProgress& progress, RefxOutcome& out) {
    if (!child_) {
        out.kind = RefxOutcome::Kind::Failed;
        out.message = "no analysis is running";
        return true;
    }
    const bool running = child_->running();
    progress.percent = last_percent(read_file(err_));
    progress.stage = progress.percent < 0 ? RefxProgress::Stage::Starting
                                          : RefxProgress::Stage::Measuring;
    if (running) return false;
    out = finish();
    child_.reset();
    return true;
}

void ProcessRefxSource::cancel() {
    cancelled_ = true;
    if (child_) child_->terminate();
}

void ProcessRefxSource::wait_for_child() {
    if (child_) child_->wait(-1);
}

RefxOutcome ProcessRefxSource::finish() {
    RefxOutcome o;
    if (!child_->exited_normally() || child_->exit_code() == kExitCancelled) {
        o.kind = cancelled_ ? RefxOutcome::Kind::Cancelled : RefxOutcome::Kind::Failed;
        if (!cancelled_) o.message = "the analyzer stopped before it wrote a report";
        return o;
    }
    const int code = child_->exit_code();
    if (code != 0) {
        o.kind = RefxOutcome::Kind::Failed;
        o.message = first_message_line(read_file(err_));
        if (o.message.empty())
            o.message = code == kExitUsage ? "the analyzer was called wrongly"
                                           : "the analysis failed";
        return o;
    }
    o.report_json = read_file(report_);
    if (o.report_json.empty()) {
        o.kind = RefxOutcome::Kind::Failed;
        o.message = "the analyzer wrote no report";
        return o;
    }
    o.kind = RefxOutcome::Kind::Report;
    return o;
}

bool ProcessRefxSource::register_style(const std::string& report_json, std::string& tag,
                                       std::string& error) {
    api::RefStyleRegistration style;
    if (!refx_registration_from_report(report_json, style, error)) return false;
    if (!send_ || send_(api::kCommandRegisterRefStyle, api::encode_ref_style(style)) == 0) {
        error = "the engine link is down; the style was not sent";
        return false;
    }
    tag = style.tag;
    return true;
}

}  // namespace sonora::ui
