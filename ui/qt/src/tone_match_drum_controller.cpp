// SPDX-License-Identifier: GPL-3.0-or-later
#include "tone_match_drum_controller.h"

#include <QQuickItem>
#include <QStringList>
#include <QUrl>
#include <atomic>
#include <chrono>
#include <filesystem>

#include "sonora/ui_tone_match/drum_apply.h"
#include "sonora/wav_reader.h"
#include "tone_match_drum_view_map.h"
#include "tone_match_view_map.h"

namespace sonora::ui {

using namespace ui_tone_match;

namespace {

constexpr int kPollMs = 100;

QString q(const std::string& s) { return QString::fromStdString(s); }

QString local_path(const QString& given) {
    const QUrl u(given);
    return u.isLocalFile() ? u.toLocalFile() : given;
}

// The plugin of a step, from the catalog, by the id the engine's own native
// plugins carry (the same urn the guitar window and the mix planner write).
class InsertResolver final : public PluginResolver {
public:
    explicit InsertResolver(const InsertController& c) : c_(c) {}
    bool resolve(const std::string& plugin_id, ResolvedPlugin& out, std::string& why) override {
        if (c_.find_plugin_by_id("urn:sonora:native:" + plugin_id, out.ref, out.param_keys)) return true;
        const std::string name = plugin_id == kDrumPluginId ? std::string("Tone Match Drum") : step_plugin_name(plugin_id);
        why = "The " + name + " plugin is not installed here; nothing was applied.";
        return false;
    }

private:
    const InsertController& c_;
};

std::string temp_hits_path() {
    static std::atomic<unsigned> counter{0};
    const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
    std::error_code ec;
    return (std::filesystem::temp_directory_path(ec) /
            ("sonora-tmdrum-hits-" + std::to_string(tick) + "-" + std::to_string(counter++) + ".json"))
        .string();
}

}  // namespace

ToneMatchDrumController::ToneMatchDrumController(InsertController& inserts, ToneMatchDrumDeps deps, QObject* parent)
    : QObject(parent), inserts_(inserts), deps_(std::move(deps)) {
    model_ = std::make_unique<DrumMatchModel>(make_config());
    timer_.setInterval(kPollMs);
    connect(&timer_, &QTimer::timeout, this, [this] { poll(); });
    refresh();
}

ToneMatchDrumController::~ToneMatchDrumController() {
    if (runner_) runner_->cancel();
    if (probe_.valid()) probe_.wait();
    if (hits_job_.valid()) hits_job_.wait();
    if (!hits_file_.empty()) std::filesystem::remove(hits_file_);
}

DrumConfig ToneMatchDrumController::make_config() const {
    DrumConfig c;
    c.track_name = track_ >= 0 ? inserts_.strip_name(track_) : std::string("Kick");
    c.free_slots = track_ >= 0 ? static_cast<int>(inserts_.free_slots(track_).size()) : 0;
    c.stem_installed = deps_.stem_installed;
    c.stem_name = deps_.stem_name;
    c.hits_available = static_cast<bool>(deps_.hit_finder);
    c.hit_preview_available = static_cast<bool>(deps_.hit_preview);
    c.preview_available = deps_.preview_available;
    c.session_dir = deps_.session_dir ? deps_.session_dir() : std::string();
    c.nc = deps_.nc;
    return c;
}

QString ToneMatchDrumController::title() const {
    const std::string name = track_ >= 0 ? inserts_.strip_name(track_) : std::string();
    return name.empty() ? QStringLiteral("Tone Match Drum") : QStringLiteral("Tone Match Drum  -  ") + q(name);
}

QString ToneMatchDrumController::helpText() const {
    return QStringLiteral(
        "Tone Match Drum matches the kick or the snare of this track to a reference drum. It works with the "
        "drum's own processing (Shape), an optional fitted timbre model (Timbre), and reports what the stages "
        "cannot reach. It does not reproduce the room, overheads, bleed from other drums, the mix bus, the drum "
        "or its head, or tuning beyond what the stages reach. A reference taken from a mixed song is an "
        "approximation, and the window says so. Nothing is hidden: every value of the proposed stages is a "
        "normal parameter you can edit.");
}

void ToneMatchDrumController::open(int track) {
    if (runner_) return;  // a match runs: the window cannot be reopened under it
    track_ = track;
    model_ = std::make_unique<DrumMatchModel>(make_config());
    selected_ = -1;
    applied_slot_ = -1;
    notice_.clear();
    collapsed_.clear();
    min_peaks_.clear();
    max_peaks_.clear();
    reference_path_.clear();
    hits_failed_ = false;
    if (!hits_file_.empty()) std::filesystem::remove(hits_file_);
    hits_file_.clear();
    load_source();
    emit referenceChanged();
    refresh();
}

void ToneMatchDrumController::load_source() {
    DrumSource s;
    std::string why;
    if (deps_.source && track_ >= 0 && deps_.source(track_, s, why)) model_->set_source(s.path, s.start_s, s.length_s);
    else model_->clear_source();
}

void ToneMatchDrumController::set_notice(const std::string& text) {
    notice_ = q(text);
    refresh();
}

void ToneMatchDrumController::dismissNotice() {
    notice_.clear();
    refresh();
}

void ToneMatchDrumController::loadReference(const QString& given) {
    if (runner_ || probe_.valid()) return;
    const std::string path = local_path(given).toStdString();
    notice_.clear();
    probe_ = std::async(std::launch::async, [path] { return probe_reference(path); });
    timer_.start();
    refresh();
}

void ToneMatchDrumController::choosePrint(const QString& given) {
    if (runner_) return;
    const std::string path = local_path(given).toStdString();
    WavReader wav;
    std::string error;
    if (!wav.open(path, error) || wav.frames() <= 0 || wav.sample_rate() == 0) {
        set_notice("The print file cannot be read as audio" + (error.empty() ? std::string(".") : ": " + error));
        return;
    }
    notice_.clear();
    model_->set_print(path, double(wav.frames()) / double(wav.sample_rate()));
    refresh();
}

void ToneMatchDrumController::clearPrint() {
    model_->clear_print();
    refresh();
}

void ToneMatchDrumController::useSelection() {
    load_source();
    refresh();
}

void ToneMatchDrumController::suggest() { model_->suggest_region(); refresh(); }
void ToneMatchDrumController::useRegion() { model_->use_region(); refresh(); }
void ToneMatchDrumController::dragStart(double s) { model_->drag_start(s); refresh(); }
void ToneMatchDrumController::dragEnd(double s) { model_->drag_end(s); refresh(); }

void ToneMatchDrumController::setClass(const QString& cls) {
    analyze::InstrumentClass c;
    if (analyze::parse_instrument_class(cls.toStdString(), c)) model_->set_class(c);
    refresh();
}

void ToneMatchDrumController::setCase(const QString& id) {
    const std::string s = id.toStdString();
    model_->set_case(s == "capture" ? DrumCase::Capture : s == "isolated" ? DrumCase::Isolated : DrumCase::Mix);
    refresh();
}

void ToneMatchDrumController::setIsMix(bool mix) { model_->set_is_mix(mix); refresh(); }
void ToneMatchDrumController::setBackendStem(bool stem) { model_->set_backend_stem(stem); refresh(); }
void ToneMatchDrumController::setGoodEnough(bool on) { model_->set_good_enough(on); refresh(); }
void ToneMatchDrumController::toggleHit(int chip) {
    if (chip >= 0) model_->toggle_hit(static_cast<std::size_t>(chip));
    refresh();
}
void ToneMatchDrumController::setAb(const QString& choice) { model_->set_ab(choice.toStdString()); refresh(); }
void ToneMatchDrumController::setInContext(bool on) { model_->set_in_context(on); refresh(); }

void ToneMatchDrumController::playHit(int chip) {
    if (!deps_.hit_preview) {
        set_notice("Playing a hit is not available in this build: there is no preview path yet.");
        return;
    }
    int n = 0;
    for (const auto& h : model_->hit_map().hits) {
        if (!(h.used || h.reason == "excluded by you")) continue;
        if (n++ != chip) continue;
        std::string why;
        if (!deps_.hit_preview(reference_path_, double(h.onset_s), double(model_->hit_map().window_ms) / 1000.0, why))
            set_notice(why.empty() ? std::string("The hit could not be played.") : why);
        return;
    }
}

void ToneMatchDrumController::match() {
    DrumRequest req;
    if (runner_ || !model_->make_request(req)) return;
    if (model_->hits_edited()) {
        if (!hits_file_.empty()) std::filesystem::remove(hits_file_);
        hits_file_ = temp_hits_path();
        std::string why;
        if (!write_hits_file(model_->hit_map(), hits_file_, why)) {
            hits_file_.clear();
            set_notice(why);
            return;
        }
        req.hits_path = hits_file_;
    }
    start_run(std::move(req));
}

void ToneMatchDrumController::start_run(DrumRequest req) {
    std::string why;
    std::unique_ptr<DrumRunner> r = deps_.runner ? deps_.runner(why) : make_drum_process_runner("", why);
    if (!r || !r->start(req, why)) {
        set_notice(why);
        return;
    }
    notice_.clear();
    runner_ = std::move(r);
    model_->begin_run();
    selected_ = -1;
    timer_.start();
    refresh();
}

void ToneMatchDrumController::stop() {
    if (runner_) runner_->cancel();
}

void ToneMatchDrumController::launch_hit_job() {
    if (hits_job_.valid() || runner_ || !model_->needs_hits() || reference_path_.empty()) return;
    const DrumView v = model_->view();
    HitJob key;
    key.path = reference_path_;
    key.start = v.region_start_s;
    key.end = v.region_end_s;
    analyze::parse_instrument_class(v.cls, key.cls);
    if (hits_failed_ && hits_failed_key_.path == key.path && hits_failed_key_.start == key.start &&
        hits_failed_key_.end == key.end && hits_failed_key_.cls == key.cls)
        return;  // it failed for exactly this; changing the region or the class tries again
    hits_launched_ = key;
    hits_failed_ = false;
    const HitFinder finder = deps_.hit_finder;
    hits_job_ = std::async(std::launch::async, [finder, key] {
        HitJob out = key;
        out.ok = finder(key.path, key.start, key.end, key.cls, out.map, out.error);
        return out;
    });
    timer_.start();
}

void ToneMatchDrumController::collect_hit_job() {
    if (!hits_job_.valid() || hits_job_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    HitJob done = hits_job_.get();
    const DrumView v = model_->view();
    analyze::InstrumentClass now = analyze::InstrumentClass::Kick;
    analyze::parse_instrument_class(v.cls, now);
    const bool current = done.path == reference_path_ && done.start == v.region_start_s &&
                         done.end == v.region_end_s && done.cls == now;
    if (!current) return;  // the region or the class moved on: ask again for the new one
    if (done.ok) {
        model_->set_hits(std::move(done.map));
        return;
    }
    hits_failed_ = true;
    hits_failed_key_ = done;
    notice_ = q(done.error.empty() ? std::string("The hits of the region could not be found.") : done.error);
}

void ToneMatchDrumController::poll() {
    if (probe_.valid() && probe_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        ReferenceInfo info = probe_.get();
        min_peaks_.clear();
        max_peaks_.clear();
        for (float v : info.min_peaks) min_peaks_ << double(v);
        for (float v : info.max_peaks) max_peaks_ << double(v);
        reference_path_ = info.path;
        hits_failed_ = false;
        model_->load_reference(std::move(info));
        emit referenceChanged();
    }
    collect_hit_job();
    if (runner_) {
        DrumRunProgress p;
        DrumRunOutcome o;
        const bool done = runner_->poll(p, o);
        model_->on_progress(p);
        if (done) {
            model_->finish(o);
            runner_.reset();
            if (!hits_file_.empty()) {
                std::filesystem::remove(hits_file_);
                hits_file_.clear();
            }
        }
    }
    refresh();
    if (!runner_ && !probe_.valid() && !hits_job_.valid()) timer_.stop();
}

void ToneMatchDrumController::do_apply(bool native) {
    const DrumView before = model_->view();
    if (native ? !before.enabled.apply_native : !before.enabled.apply) return;
    InsertResolver resolver(inserts_);
    ApplyPlan plan;
    std::string why;
    const std::vector<uint8_t> room = inserts_.free_slots(track_);
    const auto reserve = [this] { return inserts_.reserve_id(); };
    const bool ok = native
        ? build_native_chain_plan(*model_->native_chain(), model_->state_values().cls, resolver,
                                  inserts_.track_op_id(track_), room, reserve, plan, why)
        : build_drum_apply_plan(model_->state_values(), resolver, inserts_.track_op_id(track_), room, reserve, plan,
                                why);
    if (!ok || !inserts_.submit(model::Operation(plan.compound), why)) {
        set_notice(why);
        return;
    }
    applied_slot_ = room.empty() ? -1 : room.front();
    model_->mark_applied();
    QStringList notes;
    for (const auto& n : plan.notes) notes << q(n);
    notice_ = notes.join(QLatin1Char(' '));
    refresh();
}

void ToneMatchDrumController::apply() { do_apply(false); }
void ToneMatchDrumController::applyNative() { do_apply(true); }

void ToneMatchDrumController::selectCard(int card) {
    selected_ = card;
    refresh();
}

void ToneMatchDrumController::setSectionCollapsed(const QString& name, bool collapsed) {
    if (collapsed) collapsed_.insert(name);
    else collapsed_.remove(name);
    ++layout_revision_;
    emit layoutChanged();
}

const CellParam* ToneMatchDrumController::find_cell(const QString& key) const {
    const std::string k = key.toStdString();
    for (const auto& s : cells_)
        for (const auto& p : s.params)
            if (p.key == k) return &p;
    return nullptr;
}

void ToneMatchDrumController::edit(const QString& key, double value) {
    model_->edit_param(key.toStdString(), value);
    refresh();
}

void ToneMatchDrumController::paramPosition(const QString& key, qreal position) {
    if (const CellParam* c = find_cell(key)) edit(key, param_value_at(*c, position));
}

void ToneMatchDrumController::paramStep(const QString& key, int step) {
    if (const CellParam* c = find_cell(key)) edit(key, c->min + step);
}

void ToneMatchDrumController::paramReset(const QString& key) {
    if (const CellParam* c = find_cell(key)) edit(key, c->default_value);
}

void ToneMatchDrumController::refresh() {
    model_->set_free_slots(track_ >= 0 ? static_cast<int>(inserts_.free_slots(track_).size()) : 0);
    launch_hit_job();
    view_ = tone_match_drum_view_map(model_->view());
    if (probe_.valid()) {
        view_["status"] = QStringLiteral("Reading the file...");
        view_["held"] = false;
    } else if (hits_job_.valid() && view_.value("state").toString() == QStringLiteral("ready")) {
        view_["status"] = QStringLiteral("Finding the hits of the region...");
    }
    cells_ = selected_ >= 0 ? model_->shape_cells(static_cast<std::size_t>(selected_)) : std::vector<CellSection>();
    sections_ = tone_match_sections(cells_);
    values_ = tone_match_values(cells_);
    emit changed();
}

ToneMatchDrumController* attach_tone_match_drum(QQuickItem* root, InsertController& inserts, QObject* owner) {
    ToneMatchDrumDeps deps;
    deps.source = session_source_of(root);
    auto* c = new ToneMatchDrumController(inserts, std::move(deps), owner);
    root->setProperty("toneMatchDrum", QVariant::fromValue(static_cast<QObject*>(c)));
    return c;
}

}  // namespace sonora::ui
