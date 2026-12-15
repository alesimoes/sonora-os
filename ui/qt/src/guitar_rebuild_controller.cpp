// SPDX-License-Identifier: GPL-3.0-or-later
#include "guitar_rebuild_controller.h"

#include <QLocale>
#include <QQuickItem>
#include <QUrl>
#include <algorithm>
#include <chrono>
#include <cctype>

#include "guitar_rebuild_view_map.h"
#include "sonora/api/mix_assist.h"
#include "sonora/audio_import.h"
#include "sonora/ui_guitar_rebuild/rebuild_apply.h"
#include "tone_match_resolver.h"

namespace sonora::ui {

using namespace ui_guitar_rebuild;

namespace {

constexpr int kPollMs = 100;

QString q(const std::string& s) { return QString::fromStdString(s); }

QString local_path(const QString& given) {
    const QUrl u(given);
    return u.isLocalFile() ? u.toLocalFile() : given;
}

bool mentions_recording(const std::string& message) {
    std::string low = message;
    std::transform(low.begin(), low.end(), low.begin(), [](unsigned char c) { return std::tolower(c); });
    return low.find("record") != std::string::npos;
}

QVariantMap make_labels(Lang l) {
    QVariantMap m;
    auto put = [&](const char* name, Key k) { m[name] = QString::fromUtf8(text(l, k)); };
    put("title", Key::Title);
    put("reference", Key::ReferenceLabel);
    put("chooseFile", Key::ChooseFile);
    put("suggest", Key::Suggest);
    put("useRegion", Key::UseRegion);
    put("bus", Key::BusLabel);
    put("curve", Key::CurveTitle);
    put("legendNow", Key::LegendNow);
    put("legendTarget", Key::LegendTarget);
    put("legendAfter", Key::LegendAfter);
    put("legendRemaining", Key::LegendRemaining);
    put("legendAfterPending", Key::LegendAfterPending);
    put("meters", Key::MetersTitle);
    put("notes", Key::NotesTitle);
    put("over", Key::Over);
    put("apply", Key::Apply);
    put("undo", Key::Undo);
    put("cancel", Key::Cancel);
    put("close", Key::Close);
    put("stop", Key::Stop);
    put("tolerance", Key::Tolerance);
    put("helpTip", Key::HelpTip);
    put("dropHint", Key::StIdleNoReference);
    return m;
}

}  // namespace

GuitarRebuildController::GuitarRebuildController(InsertController& inserts, Hooks hooks, RunnerFactory runner,
                                                 QObject* parent)
    : QObject(parent), inserts_(inserts), hooks_(std::move(hooks)), runner_factory_(std::move(runner)) {
    labels_ = make_labels(lang());
    model_ = std::make_unique<RebuildModel>(make_config(-1));
    timer_.setInterval(kPollMs);
    connect(&timer_, &QTimer::timeout, this, [this] { poll(); });
    refresh();
}

GuitarRebuildController::~GuitarRebuildController() {
    if (probe_.valid()) probe_.wait();
}

Lang GuitarRebuildController::lang() const {
    const QString l = hooks_.language.empty() ? QLocale::system().name() : q(hooks_.language);
    return l.startsWith(QLatin1String("pt")) ? Lang::Pt : Lang::En;
}

// The session's aux buses are the strips between the tracks and the Master.
Config GuitarRebuildController::make_config(int strip) {
    Config c;
    c.lang = lang();
    bus_strips_.clear();
    for (int i = inserts_.track_count(); i < inserts_.strip_count() - 1; ++i) {
        bus_strips_.push_back(i);
        c.buses.push_back({std::to_string(inserts_.track_op_id(i)), inserts_.strip_name(i)});
    }
    if (strip < 0) return c;
    model::Id bus = 0;
    if (strip >= inserts_.track_count()) {
        bus = inserts_.track_op_id(strip);
    } else {
        const auto& tracks = inserts_.snapshot().edit->tracks;
        if (static_cast<std::size_t>(strip) < tracks.size()) bus = tracks[static_cast<std::size_t>(strip)]->output;
    }
    if (bus != 0) c.preselected_bus = std::to_string(bus);
    return c;
}

void GuitarRebuildController::open(int strip) {
    if (probe_.valid()) probe_.wait();
    runner_.reset();
    timer_.stop();
    pending_seq_ = 0;
    model_ = std::make_unique<RebuildModel>(make_config(strip));
    model_->set_analyser_available(static_cast<bool>(runner_factory_));
    min_peaks_.clear();
    max_peaks_.clear();
    notice_.clear();
    notice_from_state_ = false;
    open_ = true;
    emit referenceChanged();
    refresh();
}

void GuitarRebuildController::set_notice(const std::string& text) {
    notice_ = q(text);
    notice_from_state_ = false;
}

void GuitarRebuildController::refresh() {
    if (hooks_.recording) model_->set_recording(hooks_.recording());
    const View v = model_->view();
    view_ = guitar_rebuild_view_map(v);
    // A held refusal follows the state: it goes when the state moves on.
    const bool refusal = v.state == State::RefusedRecording || v.state == State::Stale ||
                         v.state == State::ApplyRefused || v.state == State::UndoRefused;
    if (refusal) {
        notice_ = q(v.status);
        notice_from_state_ = true;
    } else if (notice_from_state_) {
        notice_.clear();
        notice_from_state_ = false;
    }
    emit changed();
}

void GuitarRebuildController::dismissNotice() {
    notice_.clear();
    emit changed();
}

void GuitarRebuildController::accept_reference(ui_tone_match::ReferenceInfo info) {
    min_peaks_.clear();
    max_peaks_.clear();
    for (float v : info.min_peaks) min_peaks_ << double(v);
    for (float v : info.max_peaks) max_peaks_ << double(v);
    model_->load_reference(std::move(info));
    emit referenceChanged();
    refresh();
}

void GuitarRebuildController::loadReference(const QString& path) {
    if (model_->running() || probe_.valid()) return;
    const std::string p = local_path(path).toStdString();
    if (hooks_.probe) {
        accept_reference(hooks_.probe(p));
        return;
    }
    probe_ = std::async(std::launch::async, [p] { return ui_tone_match::probe_reference(p); });
    timer_.start();
}

void GuitarRebuildController::suggest() {
    model_->suggest_region();
    refresh();
}

void GuitarRebuildController::useRegion() {
    model_->use_region();
    refresh();
}

void GuitarRebuildController::dragStart(double s) {
    model_->drag_start(s);
    refresh();
}

void GuitarRebuildController::dragEnd(double s) {
    model_->drag_end(s);
    refresh();
}

void GuitarRebuildController::setBus(int index) {
    model_->set_bus(index);
    refresh();
}

void GuitarRebuildController::setTolerance(double db) {
    model_->set_tolerance(db);
    refresh();
}

void GuitarRebuildController::analyse() {
    RebuildRequest req;
    if (!model_->make_request(req)) return;
    std::string why;
    runner_ = runner_factory_ ? runner_factory_(why) : nullptr;
    if (!runner_ || !runner_->start(req, why)) {
        runner_.reset();
        RunOutcome o;
        o.kind = RunOutcome::Kind::Failed;
        o.message = why.empty() ? "the analyser could not start" : why;
        model_->begin_run();
        model_->finish(o);
        refresh();
        return;
    }
    model_->begin_run();
    timer_.start();
    refresh();
}

void GuitarRebuildController::stop() {
    if (runner_) runner_->cancel();   // the next poll sees it end
}

void GuitarRebuildController::poll() {
    if (probe_.valid() && probe_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        auto info = probe_.get();
        accept_reference(std::move(info));
    }
    if (runner_) {
        RunProgress p;
        RunOutcome o;
        if (runner_->poll(p, o)) {
            runner_.reset();
            model_->finish(o);
        } else {
            model_->on_progress(p);
        }
        refresh();
    }
    if (!runner_ && !probe_.valid()) timer_.stop();
}

bool GuitarRebuildController::guitar_bus(std::size_t choice, GuitarBus& out) const {
    if (choice >= bus_strips_.size()) return false;
    const int strip = bus_strips_[choice];
    out.id = inserts_.track_op_id(strip);
    out.name = inserts_.strip_name(strip);
    out.channels = inserts_.strip_channels(strip);
    out.free_inserts = inserts_.free_slots(strip);
    return fill_bus_facts(out) && read_render(out);
}

bool GuitarRebuildController::fill_bus_facts(GuitarBus& out) const {
    const auto& buses = inserts_.snapshot().edit->buses;
    std::vector<bool> used(model::kSendSlots, false);
    for (const auto& b : buses) {
        out.bus_names.push_back(b.name);
        if (b.id != out.id) continue;
        out.output = b.output;
        for (const auto& s : b.sends)
            if (s.slot < used.size()) used[s.slot] = true;
    }
    for (std::size_t i = 0; i < used.size(); ++i)
        if (!used[i]) out.free_sends.push_back(static_cast<std::uint8_t>(i));
    if (const model::BusMix* m = inserts_.snapshot().mix.find_bus(out.id)) out.mix = *m;
    out.mix.bus = out.id;
    return true;
}

// The rendered file's length, read from the file itself: Apply must not name a
// source that is not there or that says another length (ADR-0307 amendment).
bool GuitarRebuildController::read_render(GuitarBus& out) const {
    const api::RebuildRender& r = model_->proposal().render;
    if (!r.rendered()) return true;
    const std::string folder = hooks_.session_folder ? hooks_.session_folder() : std::string();
    const std::string path = folder.empty() ? r.audio_file : folder + "/" + r.audio_file;
    AudioInfo info;
    std::string why;
    const bool read = hooks_.probe_render ? hooks_.probe_render(path, info, why) : probe_audio(path, info, why);
    if (read && info.frames > 0 && info.channels > 0) {
        out.render_frames = static_cast<std::uint64_t>(info.frames);
        out.render_channels = info.channels;
        out.render_position = info.time_reference;
        out.render_floating = info.floating;
    }
    return true;   // an unread file leaves render_frames 0: the builder refuses it with the reason
}

void GuitarRebuildController::apply() {
    if (hooks_.recording && hooks_.recording()) {
        model_->set_recording(true);   // refused before anything is built or sent
        refresh();
        return;
    }
    if (!model_->can_apply() || pending_seq_ != 0) return;
    GuitarBus bus;
    const View v = model_->view();
    std::string why;
    if (!guitar_bus(static_cast<std::size_t>(std::max(0, v.bus_index)), bus)) {
        model_->on_apply_failed("The guitar bus is not in this session.", false, false);
        refresh();
        return;
    }
    TonePluginResolver resolver(inserts_);
    std::vector<model::Operation> ops;
    std::vector<std::string> members;
    if (!build_rebuild_members(model_->proposal(), bus, resolver, [this] { return inserts_.reserve_id(); }, ops, why) ||
        !encode_members(ops, members, why)) {
        model_->on_apply_failed(why, false, false);
        refresh();
        return;
    }
    api::MixPlanApply request;
    request.base_revision = inserts_.snapshot().revision;
    request.members = std::move(members);
    depth_before_ = hooks_.undo_depth ? hooks_.undo_depth() : 0;
    const std::uint64_t seq =
        hooks_.send ? hooks_.send(api::kCommandApplyMixPlan, api::encode_mix_plan_apply(request)) : 0;
    if (seq == 0) {
        model_->on_apply_failed("The engine is not connected.", false, false);
        refresh();
        return;
    }
    pending_seq_ = seq;
}

void GuitarRebuildController::onApplyReply(std::uint64_t seq, bool ok, const std::string& message) {
    if (seq == 0 || seq != pending_seq_) return;
    pending_seq_ = 0;
    if (ok) {
        model_->on_applied();
    } else {
        model_->on_apply_failed(message, message == api::kMixPlanStale, mentions_recording(message));
    }
    refresh();
}

void GuitarRebuildController::undo() {
    if (!model_->view().can_undo) return;
    const bool last = hooks_.undo_depth && hooks_.undo_depth() == depth_before_ + 1;
    if (!model_->request_undo(last)) {
        refresh();
        return;
    }
    std::string why;
    if (hooks_.undo && hooks_.undo(why)) {
        model_->on_undone();
    } else {
        set_notice(why.empty() ? "Undo was refused." : why);
    }
    refresh();
}

std::unique_ptr<GuitarRebuildController> attach_guitar_rebuild(QQuickItem* root, InsertController& inserts,
                                                              GuitarRebuildController::Hooks hooks,
                                                              GuitarRebuildController::RunnerFactory runner) {
    auto c = std::make_unique<GuitarRebuildController>(inserts, std::move(hooks), std::move(runner));
    root->setProperty("guitarRebuild", QVariant::fromValue(static_cast<QObject*>(c.get())));
    return c;
}

}  // namespace sonora::ui
