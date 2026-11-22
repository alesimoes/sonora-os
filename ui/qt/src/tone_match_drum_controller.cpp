// SPDX-License-Identifier: GPL-3.0-or-later
#include "tone_match_drum_controller.h"

#include "sonora/ui_tone_match/drum_chain.h"
#include "sonora/ui_tone_match/tone_match_apply.h"
#include "tone_match_drum_map.h"
#include "tone_match_resolver.h"
#include "tone_match_view_map.h"

namespace sonora::ui {

using namespace ui_tone_match;

namespace {

constexpr int kPollMs = 100;

QString q(const std::string& s) { return QString::fromStdString(s); }

}  // namespace

ToneMatchDrumController::ToneMatchDrumController(InsertController& inserts, RunnerFactory factory, QObject* parent)
    : QObject(parent), inserts_(inserts), factory_(std::move(factory)) {
    timer_.setInterval(kPollMs);
    connect(&timer_, &QTimer::timeout, this, [this] { poll(); });
}

ToneMatchDrumController::~ToneMatchDrumController() = default;

DrumConfig ToneMatchDrumController::make_config() const {
    DrumConfig c;
    c.cls = model_ ? model_->cls() : analyze::InstrumentClass::Kick;
    c.free_slots = track_ >= 0 ? static_cast<int>(inserts_.free_slots(track_).size()) : 0;
    return c;
}

void ToneMatchDrumController::bind(ToneMatchModel& base, int track) {
    if (runner_) return;  // a run is going: the window cannot be reopened under it
    base_ = &base;
    track_ = track;
    model_.reset();
    model_ = std::make_unique<DrumModel>(base, make_config());
    active_ = false;  // per session: a new window starts on the guitar
    selected_ = -1;
    applied_slot_ = -1;
    notice_.clear();
    collapsed_.clear();
    refresh();
}

void ToneMatchDrumController::set_notice(const std::string& text) {
    notice_ = q(text);
    refresh();
}

void ToneMatchDrumController::dismissNotice() {
    notice_.clear();
    refresh();
}

void ToneMatchDrumController::refresh() {
    if (!model_) return;
    model_->set_free_slots(track_ >= 0 ? static_cast<int>(inserts_.free_slots(track_).size()) : 0);
    view_ = drum_view_map(model_->view());
    cells_ = selected_ >= 0 && model_->has_result() ? model_->sections(static_cast<std::size_t>(selected_))
                                                    : std::vector<CellSection>();
    sections_ = tone_match_sections(cells_);
    values_ = tone_match_values(cells_);
    emit changed();
}

bool ToneMatchDrumController::setClass(const QString& cls) {
    if (!model_ || runner_) return false;
    if (cls == QLatin1String("guitar")) {
        active_ = false;
    } else if (cls == QLatin1String("kick") || cls == QLatin1String("snare")) {
        const auto c = cls == QLatin1String("kick") ? analyze::InstrumentClass::Kick : analyze::InstrumentClass::Snare;
        if (!model_->set_class(c)) return false;
        active_ = true;
        selected_ = -1;
    } else {
        return false;
    }
    notice_.clear();
    refresh();
    return true;
}

void ToneMatchDrumController::setForceMix(bool on) {
    if (!model_ || runner_) return;
    model_->set_force_mix(on);
    refresh();
}

void ToneMatchDrumController::setGoodEnough(bool on) {
    if (!model_) return;
    model_->set_good_enough(on);
    refresh();
}

void ToneMatchDrumController::match() {
    DrumRequest req;
    if (!model_ || runner_ || !active_ || !model_->make_request(req)) return;
    std::string why;
    std::unique_ptr<DrumRunner> r = factory_ ? factory_(why) : make_drum_process_runner("", why);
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

// Cancel: the child ends and nothing is written to the track.
void ToneMatchDrumController::stop() {
    if (runner_) runner_->cancel();
}

void ToneMatchDrumController::poll() {
    if (!runner_) {
        timer_.stop();
        return;
    }
    DrumProgress p;
    DrumOutcome o;
    const bool done = runner_->poll(p, o);
    model_->on_progress(p);
    if (done) {
        model_->finish(o);
        runner_.reset();
        timer_.stop();
        const DrumView v = model_->view();
        if (!v.cards.empty()) selected_ = v.cards.front().step;  // the first step's cells show
    }
    refresh();
}

void ToneMatchDrumController::apply() {
    if (!model_ || !active_ || !model_->can_apply()) return;
    TonePluginResolver resolver(inserts_);
    ApplyPlan plan;
    std::string why;
    const std::vector<uint8_t> room = inserts_.free_slots(track_);
    if (!build_apply_plan(model_->proposal(), resolver, inserts_.track_op_id(track_), room,
                          [this] { return inserts_.reserve_id(); }, plan, why, drum_apply_label(model_->cls())) ||
        !inserts_.submit(model::Operation(plan.compound), why)) {
        set_notice(why);  // nothing half applied
        return;
    }
    applied_slot_ = room.empty() ? -1 : room.front();
    model_->mark_applied();
    notice_.clear();
    refresh();
}

void ToneMatchDrumController::selectStep(int step) {
    selected_ = step;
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
    if (!model_ || selected_ < 0) return;
    model_->edit_param(static_cast<std::size_t>(selected_), key.toStdString(), value);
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

}  // namespace sonora::ui
