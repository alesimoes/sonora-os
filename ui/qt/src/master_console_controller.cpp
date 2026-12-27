// SPDX-License-Identifier: GPL-3.0-or-later
#include "master_console_controller.h"

#include <QDateTime>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <system_error>
#include <utility>

#include "sonora/mastering2/profile.h"

namespace sonora::ui {

namespace fs = std::filesystem;
namespace mst = sonora::analyze::master2;
namespace m2 = sonora::native::mastering2;

namespace {

constexpr const char* kSlot = "profile";
constexpr std::uintmax_t kMaxProfileBytes = 1u << 20;

QString q(const std::string& s) { return QString::fromStdString(s); }

std::string stage_key(int stage, const char* what) {
    char key[24];
    std::snprintf(key, sizeof key, "s%02d_%s", stage + 1, what);
    return key;
}

// 0 to 13 for "s01_..." to "s14_...", else -1.
int stage_of(const std::string& key) {
    if (key.size() < 5 || key[0] != 's' || key[3] != '_') return -1;
    if (key[1] < '0' || key[1] > '9' || key[2] < '0' || key[2] > '9') return -1;
    const int n = (key[1] - '0') * 10 + (key[2] - '0');
    return n >= 1 && n <= MasterConsoleController::kStages ? n - 1 : -1;
}

const api::PluginParam* param_of(const api::PluginInfo& p, const std::string& key) {
    for (const api::PluginParam& q : p.params)
        if (q.key == key) return &q;
    return nullptr;
}

QString joined(const std::vector<std::string>& lines) {
    QStringList out;
    for (const std::string& l : lines) out << q(l);
    return out.join(QStringLiteral("; "));
}

QString summary_of(const mst::ReportView& r) {
    const QString text = QStringLiteral("Mix %1 LUFS, %2 dBTP. Master %3 LUFS, %4 dBTP. Target %5 LUFS, ceiling %6 dBTP.")
        .arg(r.before_lufs, 0, 'f', 1)
        .arg(r.before_peak_dbtp, 0, 'f', 1)
        .arg(r.after_lufs, 0, 'f', 1)
        .arg(r.after_peak_dbtp, 0, 'f', 1)
        .arg(r.target_lufs, 0, 'f', 1)
        .arg(r.ceiling_dbtp, 0, 'f', 1);
    // An encoder adds peaks; over 0 dBTP a player may clip them.
    if (r.mp3_peak_dbtp <= -200.0) return text;
    return text + QStringLiteral(" As MP3 it peaks at %1 dBTP%2.")
                      .arg(r.mp3_peak_dbtp, 0, 'f', 1)
                      .arg(r.mp3_peak_dbtp > 0.0 ? QStringLiteral(": lower the ceiling for an MP3") : QString());
}

bool write_text(const fs::path& path, const std::string& text) {
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f << text << std::flush;
    return f.good();
}

}  // namespace

MasterConsoleController::MasterConsoleController(InsertController& inserts, Hooks hooks, QObject* parent)
    : QObject(parent), inserts_(inserts), hooks_(std::move(hooks)), files_(hooks_.files),
      generation_(inserts.session_generation()) {
    timer_.setInterval(kPollMs);
    connect(&timer_, &QTimer::timeout, this, &MasterConsoleController::pollNow);
}

MasterConsoleController::~MasterConsoleController() = default;

const api::PluginInfo* MasterConsoleController::console(model::Id insert) const {
    const api::PluginInfo* p = insert != 0 ? inserts_.plugin_of(insert) : nullptr;
    // By what it publishes, not by an id (ADR-0057).
    return p != nullptr && param_of(*p, "s14_manual") != nullptr && param_of(*p, "m_loud") != nullptr ? p : nullptr;
}

bool MasterConsoleController::on_master(model::Id insert) const {
    int strip = -1, slot = -1;
    return inserts_.locate(insert, strip, slot) && strip == inserts_.strip_count() - 1;
}

QString MasterConsoleController::unavailable() const {
    if (console(shown_) == nullptr) return tr("The console is not running.");
    if (!on_master(shown_))
        return tr("Master measures the whole mix: put AS Mastering on the Master strip.");
    if (busy() && target_ != shown_) return tr("Another console is being mastered.");
    return {};
}

QStringList MasterConsoleController::reasons() const {
    QStringList out;
    const auto it = known_.find(shown_);
    for (int s = 0; s < kStages; ++s) out << (it == known_.end() ? QString() : it->second.reasons[std::size_t(s)]);
    return out;
}

QStringList MasterConsoleController::fixInMix() const {
    const auto it = known_.find(shown_);
    return it == known_.end() ? QStringList() : it->second.fix;
}

QString MasterConsoleController::summary() const {
    const auto it = known_.find(shown_);
    return it == known_.end() ? QString() : it->second.summary;
}

bool MasterConsoleController::canUndo() const {
    const auto it = known_.find(shown_);
    return it != known_.end() && it->second.can_undo && !busy();
}

void MasterConsoleController::show(int strip, int slot) {
    const SlotView v = strip >= 0 && slot >= 0 ? inserts_.slot(strip, slot) : SlotView{};
    const model::Id insert = v.present ? v.insert : 0;
    if (insert != shown_) {
        shown_ = insert;
        if (!busy()) {
            status_.clear();
            failed_ = false;
        }
    }
    if (console(shown_) != nullptr) {
        files_.request(shown_);
        read_profile_reasons(shown_);
    }
    emit changed();
}

void MasterConsoleController::end(const QString& status, bool failed) {
    phase_ = Phase::Idle;
    timer_.stop();
    runner_.reset();
    render_.reset();  // removes the scratch render
    target_ = 0;
    status_ = status;
    failed_ = failed;
    // A press takes a minute: the operator may be elsewhere when it fails.
    if (failed && hooks_.files.hold) hooks_.files.hold("AS Mastering: " + status.toStdString());
    emit changed();
}

void MasterConsoleController::master() {
    if (busy()) return;
    const QString no = unavailable();
    if (!no.isEmpty()) return end(no, true);
    std::string why = "this build cannot render the mix";
    render_ = hooks_.make_render ? hooks_.make_render(why) : nullptr;
    if (!render_ || !render_->start({std::to_string(shown_)}, why)) return end(q(why), true);
    target_ = shown_;
    phase_ = Phase::Rendering;
    status_ = tr("Rendering the mix as it enters the console");
    failed_ = false;
    if (hooks_.timer) timer_.start();
    emit changed();
}

void MasterConsoleController::cancel() {
    if (phase_ == Phase::Rendering) render_->cancel();
    if (phase_ == Phase::Analysing) runner_->cancel();
}

MasterConsoleRequest MasterConsoleController::request_for(model::Id insert, const std::string& mix) const {
    MasterConsoleRequest r;
    r.mix_path = mix;
    const api::PluginInfo* p = console(insert);
    if (p == nullptr) return r;
    const auto now = [&](const std::string& key, double other) {
        const api::PluginParam* q = param_of(*p, key);
        return q == nullptr ? other : static_cast<double>(inserts_.value(insert, *q));
    };
    const int d = std::clamp(static_cast<int>(std::lround(now("destination", 0.0))), 0, 3);
    r.settings.destination = static_cast<m2::Destination>(d);
    r.settings.target_lufs = now("target_lufs", -14.0);
    r.settings.ceiling_dbtp = now("ceiling_dbtp", -1.0);
    for (int s = 0; s < kStages; ++s) r.settings.manual[std::size_t(s)] = now(stage_key(s, "manual"), 0.0) >= 0.5;
    for (const api::PluginParam& q : p->params) {
        const int s = stage_of(q.key);
        if (q.key == "quality" || (s >= 0 && r.settings.manual[std::size_t(s)]))
            r.settings.present.push_back({q.key, static_cast<double>(inserts_.value(insert, q))});
    }
    return r;
}

void MasterConsoleController::pollNow() {
    if (phase_ == Phase::Idle) return;
    if (inserts_.session_generation() != generation_ || console(target_) == nullptr)
        return end(tr("The console went away while its mix was measured; nothing was changed."), true);
    if (phase_ == Phase::Rendering) {
        std::map<std::string, std::string> files;
        std::string why;
        switch (render_->poll(files, why)) {
            case ui_mix_balance::TrackRenderer::Status::Running: return;
            case ui_mix_balance::TrackRenderer::Status::Cancelled: return end(tr("Cancelled; nothing was changed."), false);
            case ui_mix_balance::TrackRenderer::Status::Failed: return end(q(why), true);
            case ui_mix_balance::TrackRenderer::Status::Done: break;
        }
        const std::string mix = files[std::to_string(target_)];
        why = "this build cannot measure the mix";
        runner_ = hooks_.make_runner ? hooks_.make_runner(why) : nullptr;
        if (!runner_ || !runner_->start(request_for(target_, mix), why)) return end(q(why), true);
        phase_ = Phase::Analysing;
        status_ = tr("Measuring the mix and finding the settings");
        emit changed();
        return;
    }
    if (inserts_.gesture_running()) return;  // never under the operator's hand
    MasterConsoleOutcome o;
    if (!runner_->poll(o)) return;
    switch (o.kind) {
        case MasterConsoleOutcome::Kind::Cancelled: return end(tr("Cancelled; nothing was changed."), false);
        case MasterConsoleOutcome::Kind::Failed: return end(q(o.message), true);
        case MasterConsoleOutcome::Kind::Report: return apply(o);
    }
}

bool MasterConsoleController::set_values(model::Id insert, const Values& wanted, Values* was, std::string& why) {
    const api::PluginInfo* p = console(insert);
    if (p == nullptr) {
        why = "the console is not running";
        return false;
    }
    Values changes;
    for (const auto& [key, to] : wanted) {
        const api::PluginParam* q = param_of(*p, key);
        if (q == nullptr) {
            why = "the console has no setting \"" + key + "\"";
            return false;
        }
        const float now = inserts_.value(insert, *q);
        if (now == to) continue;
        changes[key] = to;
        if (was != nullptr) (*was)[key] = now;
    }
    if (changes.empty()) return true;
    if (!inserts_.param_begin(insert, why)) return false;
    bool ok = true;
    for (const auto& [key, to] : changes) ok = ok && inserts_.param_set(insert, key, to, why);
    // Ended also after a refusal: a gesture left open would swallow the next one.
    std::string end_why;
    if (!inserts_.param_end(end_why) && ok) {
        why = end_why;
        ok = false;
    }
    return ok;
}

void MasterConsoleController::apply(const MasterConsoleOutcome& o) {
    const model::Id insert = target_;
    // Read again: a stage taken over by hand while this ran stays as it is.
    const MasterConsoleRequest now = request_for(insert, {});
    Values wanted;
    for (const mst::Setting& s : o.report.console) wanted[s.id] = static_cast<float>(s.value);
    for (int s = 0; s < kStages; ++s) {
        const mst::ReportStage& stage = o.report.stage[std::size_t(s)];
        if (stage.manual || now.settings.manual[std::size_t(s)]) continue;
        wanted[stage_key(s, "on")] = stage.on ? 1.0f : 0.0f;
        for (const mst::Setting& v : stage.set) wanted[v.id] = static_cast<float>(v.value);
    }
    Values was;
    std::string why;
    if (!set_values(insert, wanted, &was, why)) return end(tr("The settings were not applied: ") + q(why), true);

    Known& k = known_[insert];
    for (int s = 0; s < kStages; ++s)
        k.reasons[std::size_t(s)] = now.settings.manual[std::size_t(s)] ? tr("Set by hand: left as it is")
                                                                       : joined(o.report.stage[std::size_t(s)].reasons);
    k.fix.clear();
    for (const std::string& f : o.report.fix_in_mix) k.fix << q(f);
    k.summary = summary_of(o.report);
    k.before = std::move(was);
    const api::PluginFileSlotInfo* slot = files_.slot(insert, kSlot);
    k.profile_before = slot != nullptr ? slot->path : std::string();
    k.can_undo = !k.before.empty();
    keep_files(insert, o);
    end(tr("Mastered. Listen with A/B; Undo puts the settings back."), false);
}

void MasterConsoleController::keep_files(model::Id insert, const MasterConsoleOutcome& o) {
    const std::string folder = hooks_.session_folder ? hooks_.session_folder() : std::string();
    if (folder.empty()) return;
    std::error_code ec;
    const fs::path dir = fs::path(folder) / "Mastering";
    fs::create_directories(dir, ec);
    const std::string stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HHmmss")).toStdString();
    const fs::path report = dir / (stamp + " report.json"), profile = dir / (stamp + " profile.json");
    if (ec || !write_text(report, o.report_text) || !write_text(profile, o.report.profile)) {
        if (hooks_.files.hold)
            hooks_.files.hold("AS Mastering: the settings are applied, but the report could not be written to " +
                              dir.string() + ", so the reasons will not be there when the session is opened again.");
        return;
    }
    if (!files_.visible(insert, kSlot)) return;  // an engine without file slots
    if (files_.choose(insert, kSlot, profile.string())) known_[insert].profile = profile.string();
}

void MasterConsoleController::undo() {
    if (!canUndo()) return;
    if (inserts_.gesture_running()) return;
    Known& k = known_[shown_];
    std::string why;
    if (!set_values(shown_, k.before, nullptr, why)) return end(tr("The settings were not put back: ") + q(why), true);
    if (files_.visible(shown_, kSlot)) files_.choose(shown_, kSlot, k.profile_before);
    k = Known{};
    status_ = tr("The settings are as they were before Master.");
    failed_ = false;
    emit changed();
}

bool MasterConsoleController::onFileReply(uint64_t seq, bool ok, const std::string& message) {
    if (!files_.on_reply(seq, ok, message)) return false;
    if (files_.take_changed()) {
        read_profile_reasons(shown_);
        emit changed();
    }
    return true;
}

void MasterConsoleController::read_profile_reasons(model::Id insert) {
    const api::PluginFileSlotInfo* slot = files_.slot(insert, kSlot);
    if (slot == nullptr || slot->path.empty()) return;
    Known& k = known_[insert];
    // The words of a press made in this session are already here, and fuller.
    if (slot->path == k.profile || k.can_undo) return;
    k.profile = slot->path;
    fs::path path(slot->path);
    if (path.is_relative() && hooks_.session_folder) path = fs::path(hooks_.session_folder()) / path;
    std::error_code ec;
    const std::uintmax_t size = fs::file_size(path, ec);
    if (ec || size > kMaxProfileBytes) return;
    std::ifstream in(path, std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    m2::Profile p;
    std::string error;
    if (!m2::read_profile(text.str(), p, error)) return;
    k.reasons = {};
    for (const m2::Reason& r : p.reasons) {
        if (r.stage >= static_cast<std::uint32_t>(kStages)) continue;
        QString& line = k.reasons[r.stage];
        line += (line.isEmpty() ? QString() : QStringLiteral("; ")) + q(mst::reason_text(r));
    }
}

void MasterConsoleController::documentChanged() {
    if (inserts_.session_generation() != generation_) sessionOpened();
    if (auditions_pending_ && inserts_.has_catalog() && !inserts_.gesture_running()) release_auditions();
}

void MasterConsoleController::sessionOpened() {
    if (busy()) end(tr("Another session was opened; nothing was changed."), false);
    generation_ = inserts_.session_generation();
    known_.clear();
    files_.reset();
    files_.take_changed();
    shown_ = 0;
    status_.clear();
    failed_ = false;
    auditions_pending_ = true;
    emit changed();
}

void MasterConsoleController::release_auditions() {
    // Down first: setting a value comes back here through the document.
    auditions_pending_ = false;
    std::string why;
    for (int strip = 0; strip < inserts_.strip_count(); ++strip)
        for (int slot = 0; slot < static_cast<int>(model::kInsertSlots); ++slot) {
            const SlotView v = inserts_.slot(strip, slot);
            if (v.present && console(v.insert) != nullptr)
                set_values(v.insert, {{"ab", 0.0f}, {"delta", 0.0f}, {"check", 0.0f}}, nullptr, why);
        }
}

}  // namespace sonora::ui
