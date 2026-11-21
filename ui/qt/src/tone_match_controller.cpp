// SPDX-License-Identifier: GPL-3.0-or-later
#include "tone_match_controller.h"

#include <QQuickItem>
#include <QStringList>
#include <QUrl>
#include <chrono>

#include "sonora/ui_tone_match/tone_match_apply.h"
#include "sonora/wav_reader.h"
#include "tone_match_drum_controller.h"
#include "tone_match_view_map.h"

namespace sonora::ui {

using namespace ui_tone_match;

namespace {

constexpr int kPollMs = 100;

QString q(const std::string& s) { return QString::fromStdString(s); }

// The plugin of a chain step, from the catalog, by the id the engine's own
// native plugins carry (the same urn the mix planner writes).
class InsertResolver final : public PluginResolver {
public:
    explicit InsertResolver(const InsertController& c) : c_(c) {}
    bool resolve(const std::string& plugin_id, ResolvedPlugin& out, std::string& why) override {
        if (c_.find_plugin_by_id("urn:sonora:native:" + plugin_id, out.ref, out.param_keys)) return true;
        why = "The " + step_plugin_name(plugin_id) + " plugin is not installed here; nothing was applied.";
        return false;
    }

private:
    const InsertController& c_;
};

QString local_path(const QString& given) {
    const QUrl u(given);
    return u.isLocalFile() ? u.toLocalFile() : given;
}

}  // namespace

ToneMatchController::ToneMatchController(InsertController& inserts, RunnerFactory factory, QObject* parent)
    : QObject(parent), inserts_(inserts), factory_(std::move(factory)) {
    model_ = std::make_unique<ToneMatchModel>(make_config());
    timer_.setInterval(kPollMs);
    connect(&timer_, &QTimer::timeout, this, [this] { poll(); });
    refresh();
}

ToneMatchController::~ToneMatchController() {
    if (probe_.valid()) probe_.wait();
}

Config ToneMatchController::make_config() const {
    Config c;
    c.track_name = track_ >= 0 ? inserts_.strip_name(track_) : std::string("Guitar");
    c.free_slots = track_ >= 0 ? static_cast<int>(inserts_.free_slots(track_).size()) : 0;
    // The window cannot yet record the DI itself, render the chain for
    // listening, or read a model manifest: those controls are off, and say
    // so, rather than being on and doing nothing.
    c.record_di_available = false;
    c.preview_available = false;
    c.ml_installed = false;
    return c;
}

QString ToneMatchController::title() const {
    const std::string name = track_ >= 0 ? inserts_.strip_name(track_) : std::string();
    return name.empty() ? QStringLiteral("Tone Match") : QStringLiteral("Tone Match  -  ") + q(name);
}

QString ToneMatchController::helpText() const {
    return QStringLiteral(
        "Tone Match matches the guitar chain's spectrum, distortion and dynamics to a reference region, "
        "using the chain's own native processors. It does not reproduce the mix bus, the room, the "
        "microphone blend, the guitar, the strings or your hands. When a feature stays red, the window "
        "says what the chain cannot reach. Nothing is hidden: every value of the proposed chain is a "
        "normal insert parameter you can edit.");
}

void ToneMatchController::open(int track) {
    if (runner_) return;  // a search runs: the window cannot be reopened under it
    track_ = track;
    model_ = std::make_unique<ToneMatchModel>(make_config());
    selected_ = -1;
    applied_slot_ = -1;
    notice_.clear();
    collapsed_.clear();
    min_peaks_.clear();
    max_peaks_.clear();
    emit referenceChanged();
    refresh();
}

void ToneMatchController::set_notice(const std::string& text) {
    notice_ = q(text);
    refresh();
}

void ToneMatchController::dismissNotice() {
    notice_.clear();
    refresh();
}

void ToneMatchController::loadReference(const QString& given) {
    if (runner_ || probe_.valid()) return;
    const std::string path = local_path(given).toStdString();
    notice_.clear();
    probe_ = std::async(std::launch::async, [path] { return probe_reference(path); });
    timer_.start();
    refresh();
}

void ToneMatchController::chooseDi(const QString& given) {
    if (runner_) return;
    const std::string path = local_path(given).toStdString();
    WavReader wav;
    std::string error;
    if (!wav.open(path, error) || wav.frames() <= 0 || wav.sample_rate() == 0) {
        set_notice("The DI file cannot be read as audio" + (error.empty() ? std::string(".") : ": " + error));
        return;
    }
    notice_.clear();
    model_->set_di(path, double(wav.frames()) / double(wav.sample_rate()));
    refresh();
}

void ToneMatchController::suggest() { model_->suggest_region(); refresh(); }
void ToneMatchController::useRegion() { model_->use_region(); refresh(); }
void ToneMatchController::dragStart(double s) { model_->drag_start(s); refresh(); }
void ToneMatchController::dragEnd(double s) { model_->drag_end(s); refresh(); }
void ToneMatchController::setIsolationOn(bool on) { model_->set_isolation_on(on); refresh(); }
void ToneMatchController::setBackendMl(bool ml) { model_->set_backend_ml(ml); refresh(); }
void ToneMatchController::setAbMine(bool mine) { model_->set_ab_mine(mine); refresh(); }

void ToneMatchController::match() {
    ToneMatchRequest req;
    if (runner_ || !model_->make_request(req)) return;
    std::string why;
    std::unique_ptr<ToneMatchRunner> r = factory_ ? factory_(why) : make_process_runner("", why);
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
    model_->begin_run();
    selected_ = -1;
    timer_.start();
    refresh();
}

void ToneMatchController::stop() {
    if (runner_) runner_->cancel();
}

void ToneMatchController::poll() {
    if (probe_.valid() && probe_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        ReferenceInfo info = probe_.get();
        min_peaks_.clear();
        max_peaks_.clear();
        for (float v : info.min_peaks) min_peaks_ << double(v);
        for (float v : info.max_peaks) max_peaks_ << double(v);
        model_->load_reference(std::move(info));
        emit referenceChanged();
        refresh();
    }
    if (runner_) {
        RunProgress p;
        RunOutcome o;
        const bool done = runner_->poll(p, o);
        model_->on_progress(p);
        if (done) {
            model_->finish(o);
            runner_.reset();
            // The first real step is the one whose cells show.
            const auto cards = model_->view().cards;
            for (const auto& c : cards)
                if (!c.ghost) {
                    selected_ = c.step;
                    break;
                }
        }
        refresh();
    }
    if (!runner_ && !probe_.valid()) timer_.stop();
}

void ToneMatchController::apply() {
    if (!model_->view().enabled.apply) return;
    InsertResolver resolver(inserts_);
    ApplyPlan plan;
    std::string why;
    const std::vector<uint8_t> room = inserts_.free_slots(track_);
    if (!build_apply_plan(model_->proposal(), resolver, inserts_.track_op_id(track_), room,
                          [this] { return inserts_.reserve_id(); }, plan, why)) {
        set_notice(why);
        return;
    }
    if (!inserts_.submit(model::Operation(plan.compound), why)) {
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

void ToneMatchController::selectStep(int step) {
    selected_ = step;
    refresh();
}

void ToneMatchController::setSectionCollapsed(const QString& name, bool collapsed) {
    if (collapsed) collapsed_.insert(name);
    else collapsed_.remove(name);
    ++layout_revision_;
    emit layoutChanged();
}

const CellParam* ToneMatchController::find_cell(const QString& key) const {
    const std::string k = key.toStdString();
    for (const auto& s : cells_)
        for (const auto& p : s.params)
            if (p.key == k) return &p;
    return nullptr;
}

void ToneMatchController::edit(const QString& key, double value) {
    if (selected_ < 0) return;
    model_->edit_param(static_cast<std::size_t>(selected_), key.toStdString(), value);
    refresh();
}

void ToneMatchController::paramPosition(const QString& key, qreal position) {
    if (const CellParam* c = find_cell(key)) edit(key, param_value_at(*c, position));
}

void ToneMatchController::paramStep(const QString& key, int step) {
    if (const CellParam* c = find_cell(key)) edit(key, c->min + step);
}

void ToneMatchController::paramReset(const QString& key) {
    if (const CellParam* c = find_cell(key)) edit(key, c->default_value);
}

void ToneMatchController::refresh() {
    model_->set_free_slots(track_ >= 0 ? static_cast<int>(inserts_.free_slots(track_).size()) : 0);
    View v = model_->view();
    view_ = tone_match_view_map(v);
    if (probe_.valid()) {
        view_["status"] = QStringLiteral("Reading the file...");
        view_["held"] = false;
    }
    cells_ = selected_ >= 0 ? model_->sections(static_cast<std::size_t>(selected_)) : std::vector<CellSection>();
    sections_ = tone_match_sections(cells_);
    values_ = tone_match_values(cells_);
    emit changed();
}

std::unique_ptr<ToneMatchController> attach_tone_match(QQuickItem* root, InsertController& inserts) {
    auto c = std::make_unique<ToneMatchController>(inserts);
    root->setProperty("toneMatch", QVariant::fromValue(static_cast<QObject*>(c.get())));
    // The kick and snare window (ADR-0325) lives with the guitar one: the
    // same insert menu opens either, and one owner keeps both alive.
    attach_tone_match_drum(root, inserts, c.get());
    return c;
}

}  // namespace sonora::ui
