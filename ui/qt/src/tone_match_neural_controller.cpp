// SPDX-License-Identifier: GPL-3.0-or-later
#include "tone_match_neural_controller.h"

#include <QUrl>
#include <filesystem>

#include "sonora/session_files/tonematch_assets.h"
#include "sonora/ui_tone_match/neural_apply.h"
#include "sonora/audio_file_reader.h"
#include "tone_match_neural_map.h"
#include "tone_match_resolver.h"

namespace sonora::ui {

using namespace ui_tone_match;

namespace {

constexpr int kPollMs = 100;

QString q(const std::string& s) { return QString::fromStdString(s); }

QString local_path(const QString& given) {
    const QUrl u(given);
    return u.isLocalFile() ? u.toLocalFile() : given;
}

// The trainer's own device choice decides; this only says early, and honestly,
// that the driver's device node is not there.
bool driver_present() {
    std::error_code ec;
    return std::filesystem::exists("/dev/nvidiactl", ec);
}

}  // namespace

ToneMatchNeuralController::ToneMatchNeuralController(InsertController& inserts, RunnerFactory factory,
                                                     QObject* parent)
    : QObject(parent), inserts_(inserts), factory_(std::move(factory)), gpu_(driver_present()) {
    // Per machine: the base models and the user's presets live outside any
    // session; the session's own tones follow the engine's folder (bind).
    lib_ = ToneLibrary(default_library_paths(std::string()));
    timer_.setInterval(kPollMs);
    connect(&timer_, &QTimer::timeout, this, [this] { poll(); });
    shelf_ = new ToneShelfController([this] { return plugin_files_named(inserts_.snapshot()); }, this);
}

ToneMatchNeuralController::~ToneMatchNeuralController() = default;

NeuralConfig ToneMatchNeuralController::make_config() const {
    NeuralConfig c;
    c.gpu_available = gpu_;
    c.preview_available = preview_;
    c.ml_separation = false;  // the ML stem model's install is not probed yet: HPSS is said
    c.free_slots = track_ >= 0 ? static_cast<int>(inserts_.free_slots(track_).size()) : 0;
    return c;
}

void ToneMatchNeuralController::bind(ToneMatchModel& base, int track) {
    if (runner_) return;  // a fit runs: the window cannot be reopened under it
    base_ = &base;
    track_ = track;
    model_ = std::make_unique<NeuralModel>(base, make_config());
    applied_slot_ = -1;
    slot_apply_.reset();  // a model still on its way belongs to the window that closed
    notice_.clear();
    collapsed_.clear();
    lib_.set_session_dir(folder());
    model_->set_usable_base_models(lib_.usable_base_models());
    library_ = library_map(lib_.scan());
    refresh();
}

void ToneMatchNeuralController::setSessionFolderSource(std::function<std::string()> f) { folder_ = std::move(f); }

void ToneMatchNeuralController::setLibraryPaths(const LibraryPaths& paths) {
    lib_ = ToneLibrary(paths);
    if (model_) model_->set_usable_base_models(lib_.usable_base_models());
    refresh();
}

void ToneMatchNeuralController::setGpuAvailable(bool gpu) {
    gpu_ = gpu;
    if (model_) model_->set_gpu_available(gpu);
    refresh();
}

void ToneMatchNeuralController::setPreviewAvailable(bool available) {
    preview_ = available;
    if (base_) bind(*base_, track_);
}

std::string ToneMatchNeuralController::folder() const { return folder_ ? folder_() : std::string(); }

void ToneMatchNeuralController::set_notice(const std::string& text) {
    notice_ = q(text);
    refresh();
}

void ToneMatchNeuralController::dismissNotice() {
    notice_.clear();
    refresh();
}

void ToneMatchNeuralController::refresh() {
    if (!model_) return;
    model_->set_free_slots(track_ >= 0 ? static_cast<int>(inserts_.free_slots(track_).size()) : 0);
    view_ = neural_view_map(model_->view());
    cells_ = tone_sections(model_->values());
    sections_ = tone_cells_sections(cells_);
    values_ = tone_cells_values(cells_);
    emit changed();
}

void ToneMatchNeuralController::setMode(const QString& key) {
    if (!model_ || runner_) return;
    if (key == QLatin1String("capture")) model_->set_mode(NeuralMode::Capture);
    else if (key == QLatin1String("isolated")) model_->set_mode(NeuralMode::Isolated);
    else if (key == QLatin1String("mix")) model_->set_mode(NeuralMode::Mix);
    notice_.clear();
    refresh();
}

void ToneMatchNeuralController::chooseDry(const QString& given) {
    if (!model_ || runner_) return;
    const std::string path = local_path(given).toStdString();
    AudioFileReader wav;
    std::string error;
    if (!wav.open(path, error) || wav.frames() <= 0 || wav.sample_rate() == 0) {
        set_notice("The dry file cannot be read as audio" + (error.empty() ? std::string(".") : ": " + error));
        return;
    }
    notice_.clear();
    model_->set_dry(path, double(wav.frames()) / double(wav.sample_rate()));
    refresh();
}

void ToneMatchNeuralController::clearDry() {
    if (!model_ || runner_) return;
    model_->clear_dry();
    refresh();
}

void ToneMatchNeuralController::setBestBudget(bool best) {
    if (!model_) return;
    model_->set_budget(best ? Budget::Best : Budget::Fast);
    refresh();
}

void ToneMatchNeuralController::setGoodEnough(bool on) {
    if (!model_) return;
    model_->set_good_enough(on);
    refresh();
}

void ToneMatchNeuralController::match() { start_run(false); }
void ToneMatchNeuralController::startOnCpu() { start_run(true); }

void ToneMatchNeuralController::start_run(bool on_cpu) {
    if (!model_ || runner_) return;
    const NeuralEnabled& en = model_->view().enabled;
    if (!(on_cpu ? en.start_on_cpu : en.match)) return;
    const std::string dir = folder();
    NeuralRequest req;
    if (dir.empty() || !model_->make_request(req, dir)) {
        set_notice("There is no session folder to write the model into: save the session first.");
        return;
    }
    std::string why;
    std::unique_ptr<NeuralRunner> r = factory_ ? factory_(why) : make_neural_process_runner("", why);
    if (!r) {
        set_notice(why);
        return;
    }
    if (!r->start(req, why)) {
        set_notice(why);
        return;
    }
    notice_.clear();
    runner_ = std::move(r);
    model_->begin_run(on_cpu);
    timer_.start();
    refresh();
}

// Cancel: the child ends and nothing is written to the session.
void ToneMatchNeuralController::stop() {
    if (runner_) runner_->cancel();
}

void ToneMatchNeuralController::setFileLink(ModelSlotApply::Link link) {
    link.hold = [this](const std::string& text) { set_notice(text); };
    slot_apply_.set_link(std::move(link));
}

bool ToneMatchNeuralController::onFileReply(uint64_t seq, bool ok, const std::string& message) {
    if (!slot_apply_.on_reply(seq, ok, message)) return false;
    refresh();
    return true;
}

// The insert is made with its values; the model goes in when the strip
// shows it running (the engine refuses a file for a chain still starting).
void ToneMatchNeuralController::load_model_into_insert() {
    const std::string dir = folder();
    const std::string path = dir.empty() ? std::string() : (std::filesystem::path(dir) / applied_model_).string();
    if (!slot_apply_.begin(applied_insert_, path)) return;
    follow_apply();
    if (slot_apply_.pending()) timer_.start();
}

void ToneMatchNeuralController::follow_apply() {
    if (slot_apply_.state() != ModelSlotApply::State::Waiting) return;
    int track = -1, slot = -1;
    if (!inserts_.locate(slot_apply_.insert(), track, slot)) {
        slot_apply_.on_slot(false, false, false, std::string());
        return;
    }
    const SlotView v = inserts_.slot(track, slot);
    slot_apply_.on_slot(v.present, v.running, v.faulted && !v.restarting, v.fault);
}

void ToneMatchNeuralController::poll() {
    follow_apply();
    if (!runner_) {
        if (!slot_apply_.pending()) timer_.stop();
        return;
    }
    NeuralProgress p;
    NeuralOutcome o;
    const bool done = runner_->poll(p, o);
    model_->on_progress(p);
    if (done) {
        model_->finish(o);
        runner_.reset();
        if (!slot_apply_.pending()) timer_.stop();
        after_fit();
    }
    refresh();
}

void ToneMatchNeuralController::after_fit() {
    sync_tone_details();
    check_asset();
    library_ = library_map(lib_.scan());
}

// The card's name and licence, which the report does not carry.
void ToneMatchNeuralController::sync_tone_details() {
    const ToneInfo& t = model_->tone();
    if (!t.present) return;
    bool nc = true;  // a card that does not read counts as non-commercial (ADR-0011 4.6)
    std::string name = lib_.session_tone_name(t.asset.sha256);
    for (const ToneRow& r : lib_.scan().tones)
        if (r.sha256 == t.asset.sha256 && !r.damaged) nc = r.nc;
    model_->set_tone_details(name, nc);
}

// What the plugin would find at load: said before Apply, not after the take.
void ToneMatchNeuralController::check_asset() {
    const ToneInfo& t = model_->tone();
    if (!t.present) {
        model_->set_plugin_status(PluginStatus::Ok);
        return;
    }
    switch (lib_.session_asset_health(t.asset.sha256)) {
    case AssetHealth::Ok: model_->set_plugin_status(PluginStatus::Ok); break;
    case AssetHealth::Missing: model_->set_plugin_status(PluginStatus::ModelMissing); break;
    case AssetHealth::Damaged: model_->set_plugin_status(PluginStatus::ModelDamaged); break;
    }
}

bool ToneMatchNeuralController::submit(const tonematch::ToneModelAsset& asset, const ToneValues& values) {
    const std::string dir = folder();
    if (dir.empty()) {
        set_notice("There is no session folder: save the session first.");
        return false;
    }
    TonePluginResolver resolver(inserts_);
    const std::vector<uint8_t> room = inserts_.free_slots(track_);
    NeuralApplyPlan plan;
    std::string why;
    if (!build_neural_apply_plan(asset, values, resolver, inserts_.track_op_id(track_), room,
                                 [this] { return inserts_.reserve_id(); }, plan, why) ||
        !inserts_.submit(model::Operation(plan.plan.compound), why)) {
        set_notice(why);
        return false;
    }
    applied_slot_ = room.empty() ? -1 : room.front();
    applied_insert_ = plan.insert;
    applied_model_ = plan.model_path;
    applied_shas_.insert(asset.sha256);
    return true;
}

void ToneMatchNeuralController::apply() {
    if (!model_ || !model_->can_apply()) return;
    if (!submit(model_->tone().asset, model_->values())) return;
    model_->mark_applied();
    notice_.clear();
    load_model_into_insert();
    refresh();
}

// Keep best so far: after a cancel, the model that beat the baseline goes on
// the strip with the Tone tab's defaults, as one undo step.
void ToneMatchNeuralController::keepBest() {
    if (!model_ || !model_->can_keep_best()) return;
    if (!submit(model_->report()->model, tone_defaults())) return;
    model_->mark_applied();
    notice_.clear();
    load_model_into_insert();
    refresh();
}

void ToneMatchNeuralController::saveAsPreset() {
    if (!model_ || !model_->tone().present) return;
    std::string why;
    const std::string sha = model_->tone().asset.sha256;
    if (!lib_.save_as_preset(sha, std::string(), why)) {
        set_notice(why);
        return;
    }
    model_->mark_saved_preset(lib_.session_tone_name(sha));
    notice_.clear();
    refreshLibrary();
}

void ToneMatchNeuralController::setAbSource(int source) {
    if (!model_) return;
    model_->set_ab_source(source);
    refresh();
}

void ToneMatchNeuralController::refreshLibrary() {
    shelf_->refresh();
    if (!model_) return;
    lib_.set_session_dir(folder());
    model_->set_usable_base_models(lib_.usable_base_models());
    library_ = library_map(lib_.scan());
    refresh();
}

void ToneMatchNeuralController::openTone(const QString& sha_q) {
    if (!model_ || runner_) return;
    const std::string sha = sha_q.toStdString();
    lib_.set_session_dir(folder());
    ToneInfo info;
    for (const ToneRow& r : lib_.scan().tones)
        if (r.sha256 == sha) {
            info.name = r.name;
            info.tier = r.badge.tier;
            info.mode = r.mode;
            info.nc = r.nc;
        }
    if (!lib_.session_asset(sha, info.asset)) {
        set_notice("This tone cannot be opened: there is no session folder.");
        return;
    }
    model_->open_tone(info);
    check_asset();
    notice_.clear();
    refreshLibrary();
}

bool ToneMatchNeuralController::renameTone(const QString& sha_q, const QString& name) {
    const std::string sha = sha_q.toStdString();
    std::string why;
    if (!lib_.rename_session_tone(sha, name.toStdString(), why)) {
        set_notice(why);
        return false;
    }
    if (model_ && model_->tone().present && model_->tone().asset.sha256 == sha)
        model_->set_tone_details(name.toStdString(), model_->tone().nc);
    notice_.clear();
    refreshLibrary();
    return true;
}

// The shas the session's plugins name: a tone one of them uses is not deleted.
std::set<std::string> ToneMatchNeuralController::models_in_use() const {
    // Three ways a model is in use: a state document of an older session
    // names it; an insert's saved state holds it as a plugin file (what Apply
    // leads to, under the same sha256: both are content addresses); or the
    // insert Apply just made is still in the document or its history, and
    // the engine has not saved its state yet.
    const std::string dir = folder();
    std::set<std::string> out =
        dir.empty() ? std::set<std::string>() : session_files::tonematch_models_named(dir, inserts_.snapshot());
    for (const std::string& sha : plugin_files_named(inserts_.snapshot())) out.insert(sha);
    out.insert(applied_shas_.begin(), applied_shas_.end());
    return out;
}

bool ToneMatchNeuralController::deleteTone(const QString& sha_q) {
    std::string why;
    if (!lib_.delete_session_tone(sha_q.toStdString(), models_in_use(), why)) {
        set_notice(why);
        return false;
    }
    notice_.clear();
    check_asset();  // an opened tone whose file went is said, not left to Apply
    refreshLibrary();
    return true;
}

void ToneMatchNeuralController::loadPreset(const QString& sha) {
    std::string why;
    if (!lib_.load_preset(sha.toStdString(), why)) {
        set_notice(why);
        return;
    }
    notice_.clear();
    refreshLibrary();
}

bool ToneMatchNeuralController::renamePreset(const QString& sha, const QString& name) {
    std::string why;
    if (!lib_.rename_preset(sha.toStdString(), name.toStdString(), why)) {
        set_notice(why);
        return false;
    }
    notice_.clear();
    refreshLibrary();
    return true;
}

bool ToneMatchNeuralController::deletePreset(const QString& sha) {
    std::string why;
    if (!lib_.delete_preset(sha.toStdString(), why)) {
        set_notice(why);
        return false;
    }
    notice_.clear();
    refreshLibrary();
    return true;
}

void ToneMatchNeuralController::setSectionCollapsed(const QString& name, bool collapsed) {
    if (collapsed) collapsed_.insert(name);
    else collapsed_.remove(name);
    ++layout_revision_;
    emit layoutChanged();
}

void ToneMatchNeuralController::paramPosition(const QString& key, qreal position) {
    if (!model_) return;
    for (const auto& s : cells_)
        for (const auto& p : s.params)
            if (p.key == key.toStdString()) {
                model_->edit_value(p.key, param_value_at(p, position));
                refresh();
                return;
            }
}

void ToneMatchNeuralController::paramStep(const QString& key, int step) {
    if (!model_) return;
    for (const auto& s : cells_)
        for (const auto& p : s.params)
            if (p.key == key.toStdString()) {
                // A change of model reloads it in the plugin: said, and done
                // here only as a value of the tone until Apply.
                model_->edit_value(p.key, p.min + step);
                refresh();
                return;
            }
}

void ToneMatchNeuralController::paramReset(const QString& key) {
    if (!model_) return;
    for (const auto& s : cells_)
        for (const auto& p : s.params)
            if (p.key == key.toStdString()) {
                model_->edit_value(p.key, p.default_value);
                refresh();
                return;
            }
}

}  // namespace sonora::ui
