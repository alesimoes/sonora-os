// SPDX-License-Identifier: GPL-3.0-or-later
#include "guitar_layer_controller.h"

#include <QQuickItem>
#include <QUrl>
#include <algorithm>
#include <fstream>
#include <sstream>

#include "sonora/api/mix_assist.h"
#include "sonora/ui_guitar_layer/layer_apply.h"
#include "sonora/ui_guitar_rebuild/rebuild_apply.h"

namespace sonora::ui {

using namespace ui_guitar_layer;

namespace {

constexpr int kPollMs = 100;

QString q(const std::string& s) { return QString::fromStdString(s); }

QString local_path(const QString& given) {
    const QUrl u(given);
    return u.isLocalFile() ? u.toLocalFile() : given;
}

bool read_file(const std::string& path, std::string& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::stringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return true;
}

bool setting_named(const QString& n, Setting& out) {
    static const std::pair<const char*, Setting> kNames[] = {
        {"level", Setting::Level}, {"lowCut", Setting::LowCut}, {"presence", Setting::Presence},
        {"air", Setting::Air},     {"pluck", Setting::Pluck},   {"decay", Setting::Decay},
        {"threshold", Setting::Threshold}, {"fizzTolerance", Setting::FizzTolerance}};
    for (const auto& [name, s] : kNames)
        if (n == QLatin1String(name)) {
            out = s;
            return true;
        }
    return false;
}

QVariantMap note_map(const api::LayerNote& n, double rate, bool selected) {
    QVariantMap m;
    m["startS"] = double(n.start) / rate;
    m["endS"] = double(n.end) / rate;
    QVariantList voices;
    for (const auto& v : n.voices) voices.push_back(v.semitone);
    m["semitone"] = n.voices.empty() ? 0 : n.voices[0].semitone;
    m["voices"] = voices;
    m["confidence"] = n.confidence;
    m["muted"] = n.muted;
    m["palm"] = n.articulation == api::LayerArticulation::PalmMute;
    m["edited"] = n.user_edited;
    m["selected"] = selected;
    return m;
}

}  // namespace

GuitarLayerController::GuitarLayerController(InsertController& inserts, Hooks hooks, RunnerFactory runner,
                                             QObject* parent)
    : QObject(parent),
      inserts_(inserts),
      hooks_(std::move(hooks)),
      runner_factory_(std::move(runner)),
      model_(std::make_unique<LayerModel>("", "")) {
    timer_.setInterval(kPollMs);
    connect(&timer_, &QTimer::timeout, this, [this] { poll(); });
    refresh();
}

GuitarLayerController::~GuitarLayerController() {
    if (runner_) runner_->cancel();
}

void GuitarLayerController::open(int strip) {
    if (runner_) runner_->cancel();
    runner_.reset();
    timer_.stop();
    pending_seq_ = 0;
    placed_ = false;
    const bool known = strip >= 0;
    strip_id_ = known ? inserts_.track_op_id(strip) : 0;
    const std::string name = known ? inserts_.strip_name(strip) : std::string();
    model_ = std::make_unique<LayerModel>(strip_id_ ? std::to_string(strip_id_) : std::string(), name);
    const std::string folder = hooks_.session_folder ? hooks_.session_folder() : std::string();
    std::string text, why;
    const auto read = [this](const std::string& p, std::string& out) {
        return hooks_.read_text ? hooks_.read_text(p, out) : read_file(p, out);
    };
    const bool found = !folder.empty() && read_newest_sidecar(folder, model_->document().source_name, read, text);
    if (known && !folder.empty() && found) model_->open_sidecar(text, why);
    refresh();
}

void GuitarLayerController::start_runner(bool render) {
    std::string why;
    runner_ = runner_factory_ ? runner_factory_(why) : nullptr;
    if (!runner_) {
        LayerOutcome o;
        o.message = why.empty() ? "The analyser is not available in this build." : why;
        render ? model_->begin_render() : model_->begin_analyze();
        model_->finish(o);
        return;
    }
    bool ok = false;
    if (render) {
        RenderRequest r;
        ok = model_->make_render_request(r) && runner_->start_render(r, why);
        if (ok) model_->begin_render();
    } else {
        ok = runner_->start_analyze(model_->analyze_request(), why);
        if (ok) model_->begin_analyze();
    }
    if (!ok) {
        runner_.reset();
        LayerOutcome o;
        o.message = why.empty() ? "The run could not start." : why;
        render ? model_->begin_render() : model_->begin_analyze();
        model_->finish(o);
        return;
    }
    timer_.start();
}

void GuitarLayerController::analyze() {
    if (!model_->can_analyze() || strip_id_ == 0) return;
    start_runner(false);
    refresh();
}

void GuitarLayerController::render() {
    if (!model_->can_render() || pending_seq_ != 0) return;
    if (hooks_.recording && hooks_.recording()) {
        model_->begin_render();
        LayerOutcome o;
        o.message = "A take is recording: render the layer when it stops.";
        model_->finish(o);
        refresh();
        return;
    }
    start_runner(true);
    refresh();
}

void GuitarLayerController::stop() {
    if (runner_) runner_->cancel();
}

void GuitarLayerController::poll() {
    if (!runner_) {
        timer_.stop();
        return;
    }
    LayerProgress p;
    LayerOutcome o;
    if (!runner_->poll(p, o)) return;
    runner_.reset();
    timer_.stop();
    model_->finish(o);
    if (model_->state() == State::Placing) place();
    refresh();
}

bool GuitarLayerController::strip_output(model::Id id, model::Id& out) const {
    const auto& e = *inserts_.snapshot().edit;
    for (const auto& t : e.tracks)
        if (t->id == id) return out = t->output, true;
    for (const auto& b : e.buses)
        if (b.id == id) return out = b.output, true;
    return false;
}

void GuitarLayerController::place() {
    const api::LayerAnalysis& doc = model_->document();
    PlaceTarget t;
    if (!strip_output(strip_id_, t.output)) {
        model_->on_place_failed("the guitar strip is no longer in this session");
        return;
    }
    for (const auto& b : inserts_.snapshot().edit->buses) t.bus_names.push_back(b.name);
    const std::string folder = hooks_.session_folder ? hooks_.session_folder() : std::string();
    const std::string path = folder.empty() ? doc.render.audio_file : folder + "/" + doc.render.audio_file;
    AudioInfo info;
    std::string why;
    const bool read = hooks_.probe_render ? hooks_.probe_render(path, info, why) : probe_audio(path, info, why);
    if (!read) {
        model_->on_place_failed(why.empty() ? "the rendered file could not be read" : why);
        return;
    }
    t.frames = static_cast<std::uint64_t>(std::max<std::int64_t>(0, info.frames));
    t.channels = info.channels;
    t.position = info.time_reference;
    t.floating = info.floating;
    std::vector<model::Operation> ops;
    std::vector<std::string> members;
    if (!build_layer_members(doc, t, [this] { return inserts_.reserve_id(); }, ops, why) ||
        !ui_guitar_rebuild::encode_members(ops, members, why)) {
        model_->on_place_failed(why);
        return;
    }
    api::MixPlanApply request;
    request.base_revision = inserts_.snapshot().revision;
    request.members = std::move(members);
    depth_before_ = hooks_.undo_depth ? hooks_.undo_depth() : 0;
    const std::uint64_t seq =
        hooks_.send ? hooks_.send(api::kCommandApplyMixPlan, api::encode_mix_plan_apply(request)) : 0;
    if (seq == 0) {
        model_->on_place_failed("the engine is not connected");
        return;
    }
    pending_seq_ = seq;
}

void GuitarLayerController::onApplyReply(std::uint64_t seq, bool ok, const std::string& message) {
    if (seq == 0 || seq != pending_seq_) return;
    pending_seq_ = 0;
    if (ok) {
        model_->on_placed();
        placed_ = true;
    } else {
        model_->on_place_failed(message);
    }
    refresh();
}

void GuitarLayerController::undo() {
    if (!placed_ || pending_seq_ != 0) return;
    const bool last = hooks_.undo_depth && hooks_.undo_depth() == depth_before_ + 1;
    std::string why;
    if (last && hooks_.undo && hooks_.undo(why)) {
        placed_ = false;
        model_->on_undone();
    } else {
        model_->say(last ? (why.empty() ? std::string("Undo was refused.") : why)
                         : std::string("Another edit came after the layer: use Edit > Undo."));
    }
    refresh();
}

void GuitarLayerController::dismissNotice() {
    model_->dismiss_notice();
    refresh();
}

void GuitarLayerController::select(int i, bool extend) {
    if (i >= 0) model_->select(std::size_t(i), extend);
    refresh();
}

void GuitarLayerController::selectAll() {
    model_->select_all();
    refresh();
}

void GuitarLayerController::clearSelection() {
    model_->clear_selection();
    refresh();
}

void GuitarLayerController::toggleMute() {
    model_->toggle_mute();
    refresh();
}

void GuitarLayerController::deleteSelected() {
    model_->delete_selected();
    refresh();
}

void GuitarLayerController::shift(int semitones) {
    model_->shift_selected(semitones);
    refresh();
}

void GuitarLayerController::setSpan(int i, double start_s, double end_s) {
    const double rate = model_->document().sample_rate;
    if (i >= 0)
        model_->set_span(std::size_t(i), static_cast<std::int64_t>(start_s * rate),
                         static_cast<std::int64_t>(end_s * rate));
    refresh();
}

void GuitarLayerController::setSetting(const QString& name, double value) {
    Setting s;
    if (setting_named(name, s)) model_->set(s, value);
    refresh();
}

void GuitarLayerController::setReference(const QString& path) {
    model_->set_reference(local_path(path).toStdString());
    refresh();
}

bool GuitarLayerController::key(const QString& name) {
    static const std::pair<const char*, Key> kKeys[] = {{"mute", Key::Mute},     {"delete", Key::Delete},
                                                        {"up", Key::Up},         {"down", Key::Down},
                                                        {"selectAll", Key::SelectAll}, {"escape", Key::Escape}};
    for (const auto& [n, k] : kKeys)
        if (name == QLatin1String(n)) {
            const bool acted = model_->key(k);
            refresh();
            return acted;
        }
    return false;
}

void GuitarLayerController::refresh() {
    const api::LayerAnalysis& d = model_->document();
    QVariantMap v;
    v["title"] = q("AS Guitar Layer - " + d.source_name);
    v["state"] = q(state_name(model_->state()));
    v["status"] = q(model_->status());
    v["notice"] = q(model_->notice());
    v["canAnalyze"] = model_->can_analyze() && strip_id_ != 0;
    v["canRender"] = model_->can_render() && pending_seq_ == 0;
    v["canStop"] = runner_ != nullptr;
    v["canUndo"] = placed_ && pending_seq_ == 0;
    v["lengthS"] = d.sample_rate > 0.0 ? double(d.length) / d.sample_rate : 0.0;
    int lo = -29, hi = 7;
    for (const auto& n : d.notes)
        for (const auto& voice : n.voices) {
            lo = std::min(lo, voice.semitone);
            hi = std::max(hi, voice.semitone);
        }
    v["lowSemitone"] = lo - 2;
    v["highSemitone"] = hi + 2;
    QVariantMap s;
    s["level"] = d.settings.level_db;
    s["lowCut"] = d.settings.low_cut_hz;
    s["presence"] = d.settings.presence_db;
    s["air"] = d.settings.air_db;
    s["pluck"] = d.settings.pluck;
    s["decay"] = d.settings.decay;
    s["threshold"] = d.settings.confidence_threshold;
    s["fizzTolerance"] = d.settings.fizz_tolerance_db;
    s["reference"] = q(d.settings.reference);
    v["settings"] = s;
    view_ = v;
    notes_.clear();
    const auto& sel = model_->selected();
    for (std::size_t i = 0; i < d.notes.size(); ++i)
        notes_.push_back(note_map(d.notes[i], d.sample_rate, i < sel.size() && sel[i]));
    emit changed();
}

std::unique_ptr<GuitarLayerController> attach_guitar_layer(QQuickItem* root, InsertController& inserts,
                                                           GuitarLayerController::Hooks hooks,
                                                           GuitarLayerController::RunnerFactory runner) {
    auto c = std::make_unique<GuitarLayerController>(inserts, std::move(hooks), std::move(runner));
    root->setProperty("guitarLayer", QVariant::fromValue(static_cast<QObject*>(c.get())));
    return c;
}

}  // namespace sonora::ui
