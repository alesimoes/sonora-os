// SPDX-License-Identifier: GPL-3.0-or-later
#include "master_assistant_controller.h"

#include <QQuickItem>
#include <QStringList>
#include <QUrl>
#include <algorithm>
#include <chrono>

#include "master_assistant_view_map.h"
#include "sonora/analyze/master_loudness_owner.h"
#include "sonora/ui_master_assistant/bounce_loudness.h"
#include "sonora/ui_master_assistant/master_apply.h"
#include "sonora/ui_tone_match/tone_match_chain.h"
#include "tone_match_view_map.h"

namespace sonora::ui {

using namespace ui_master;

namespace {

constexpr int kPollMs = 100;
constexpr double kNoLufs = -1000.0;
// Ids the planner numbers its inserts from: one chain is at most four.
constexpr int kReservedIds = 8;

QString q(const std::string& s) { return QString::fromStdString(s); }

QString local_path(const QString& given) {
    const QUrl u(given);
    return u.isLocalFile() ? u.toLocalFile() : given;
}

}  // namespace

MasterAssistantController::MasterAssistantController(InsertController& inserts, RunnerFactory factory,
                                                     QObject* parent)
    : QObject(parent), inserts_(inserts), factory_(std::move(factory)) {
    model_ = std::make_unique<MasterModel>(make_config());
    timer_.setInterval(kPollMs);
    connect(&timer_, &QTimer::timeout, this, [this] { poll(); });
    refresh();
}

MasterAssistantController::~MasterAssistantController() {
    if (src_probe_.valid()) src_probe_.wait();
    if (ref_probe_.valid()) ref_probe_.wait();
}

bool MasterAssistantController::describe(const std::string& plugin_id, const std::string& param_id,
                                         ui_tone_match::CellParam& out) const {
    model::PluginRef ref;
    std::vector<std::string> keys;
    if (!inserts_.find_plugin_by_id("urn:sonora:native:" + plugin_id, ref, keys)) return false;
    const api::PluginInfo* info = inserts_.find_plugin(ref);
    if (!info) return false;
    for (const api::PluginParam& p : info->params) {
        if (p.key != param_id) continue;
        out.name = p.name;
        out.min = p.min;
        out.max = p.max;
        out.default_value = p.default_value;
        out.log = (p.flags & api::kParamLogarithmic) != 0;
        out.unit = p.unit;
        out.choices = p.steps > 1 && ((p.flags & (api::kParamEnum | api::kParamToggle)) != 0) ? int(p.steps) : 0;
        out.labels = p.labels;
        return true;
    }
    return false;
}

Config MasterAssistantController::make_config() const {
    Config c;
    // No render path for a loudness-matched preview exists in the engine
    // (offline bounce runs no inserts): A/B stays off and says so.
    c.ab_preview = false;
    // AiWindows.qml opens the Mix Balance window on this one's request.
    c.mix_balance_available = true;
    c.describe = [this](const std::string& plugin, const std::string& id, ui_tone_match::CellParam& out) {
        return describe(plugin, id, out);
    };
    return c;
}

QString MasterAssistantController::helpText() const {
    return QStringLiteral(
        "The Master Assistant reaches a loudness target on the Master strip by searching the settings of four of "
        "our own processors: EQ, multiband, imager and the mastering console. It measures the result, not a rule "
        "of thumb, and it says which measure it could not reach and why. The crest (peak to loudness) is a hard "
        "limit: it never buys loudness silently. Problems that a master cannot fix without harm are sent to Mix "
        "Balance; the assistant never edits a track. Nothing is hidden: every value of the chain is a normal "
        "insert parameter you can read and change. Analysis runs offline on this machine; no audio leaves it.");
}

qreal MasterAssistantController::lastChainLufs() const { return chain_lufs_; }

void MasterAssistantController::open() {
    if (runner_) return;  // an analysis runs: the window cannot be reopened under it
    model_ = std::make_unique<MasterModel>(make_config());
    selected_ = -1;
    notice_.clear();
    collapsed_.clear();
    refresh();
}

void MasterAssistantController::set_notice(const std::string& text) {
    notice_ = q(text);
    refresh();
}

void MasterAssistantController::dismissNotice() {
    notice_.clear();
    refresh();
}

void MasterAssistantController::start_probe(const QString& given, bool source) {
    if (runner_ || src_probe_.valid() || ref_probe_.valid()) return;
    const std::string path = local_path(given).toStdString();
    notice_.clear();
    auto job = std::async(std::launch::async, [path] { return ui_tone_match::probe_reference(path); });
    (source ? src_probe_ : ref_probe_) = std::move(job);
    timer_.start();
    refresh();
}

void MasterAssistantController::chooseSource(const QString& path) { start_probe(path, true); }
void MasterAssistantController::chooseReference(const QString& path) { start_probe(path, false); }
void MasterAssistantController::useSonoraCurve() { model_->set_curve_reference(false); refresh(); }
void MasterAssistantController::setLowEnd(const QString& word) {
    analyze::MasterLowEnd l;
    if (!analyze::parse_master_low_end(word.toStdString(), l)) return;
    model_->set_low_end(l);
    refresh();
}
void MasterAssistantController::setScopeRegion(bool region) { model_->set_scope_region(region); refresh(); }
void MasterAssistantController::setRegion(double s, double e) { model_->set_region(s, e); refresh(); }
void MasterAssistantController::setAbAfter(bool after) { model_->set_ab_after(after); refresh(); }

void MasterAssistantController::setDestination(const QString& name) {
    analyze::MasterDestination d;
    if (!analyze::parse_master_destination(name.toStdString(), d)) return;
    model_->set_destination(d);
    selected_ = -1;
    refresh();
}

void MasterAssistantController::setCustom(double lufs, double ceilingDbtp) {
    model_->set_custom(lufs, ceilingDbtp);
    selected_ = -1;
    refresh();
}

void MasterAssistantController::analyse() {
    MasterRequest req;
    if (runner_ || !model_->make_request(req)) return;
    std::string why;
    std::unique_ptr<MasterRunner> r = factory_ ? factory_(why) : make_process_runner("", why);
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

void MasterAssistantController::stop() {
    if (runner_) runner_->cancel();
}

void MasterAssistantController::poll() {
    if (src_probe_.valid() && src_probe_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        model_->set_source(src_probe_.get());
        refresh();
    }
    if (ref_probe_.valid() && ref_probe_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        model_->set_reference(ref_probe_.get());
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
            for (const auto& c : model_->view().cards)
                if (!c.pruned) {
                    selected_ = c.step;
                    break;
                }
        }
        refresh();
    }
    if (!runner_ && !src_probe_.valid() && !ref_probe_.valid()) timer_.stop();
}

void MasterAssistantController::apply() {
    if (!model_->view().enabled.apply) return;
    const analyze::MasterReport& report = model_->report();
    // A plugin or parameter the catalog does not have refuses the whole Apply.
    for (const auto& step : report.proposal.steps) {
        model::PluginRef ref;
        std::vector<std::string> keys;
        if (!inserts_.find_plugin_by_id("urn:sonora:native:" + step.plugin_id, ref, keys)) {
            set_notice("The " + step.plugin_id + " plugin is not installed here; nothing was applied.");
            return;
        }
        for (const auto& p : step.params)
            if (std::find(keys.begin(), keys.end(), p.id) == keys.end()) {
                set_notice("The " + step.plugin_id + " plugin has no parameter '" + p.id + "'; nothing was applied.");
                return;
            }
    }
    // The planner numbers its inserts from next_id: start past every id the
    // document has handed out and keep the block for ourselves.
    model::Snapshot at = inserts_.snapshot();
    at.next_id = inserts_.reserve_id();
    for (int i = 1; i < kReservedIds; ++i) inserts_.reserve_id();
    ApplyPlan plan;
    std::string why;
    if (!build_master_apply(report, at, plan, why) || !inserts_.submit(model::Operation(plan.compound), why)) {
        set_notice(why);
        return;
    }
    const auto* last = plan.compound.ops.empty() ? nullptr : plan.compound.ops.back().get_if<model::AddInsert>();
    chain_console_ = last ? last->insert : 0;
    chain_lufs_ = report.after.integrated_lufs;
    model_->mark_applied();
    QStringList notes;
    for (const auto& n : plan.notes) notes << q(n);
    notice_ = notes.join(QLatin1Char(' '));
    refresh();
}

QVariantMap MasterAssistantController::bounceLoudness(bool overrideOn, double targetLufs) const {
    const model::Snapshot& s = inserts_.snapshot();
    analyze::LoudnessOwner owner;
    std::optional<double> chain;
    if (s.edit) {
        owner = analyze::master_loudness_owner(s.edit->master_inserts, s.mix);
        // The report's figure only counts for the chain still on the Master.
        const auto& ins = s.edit->master_inserts;
        const bool ours = chain_console_ != 0 && chain_lufs_ > kNoLufs &&
                          std::any_of(ins.begin(), ins.end(), [&](const model::Insert& i) { return i.id == chain_console_; });
        if (ours) chain = chain_lufs_;
    }
    const BounceLoudnessView v = bounce_loudness_view(owner, overrideOn, targetLufs, chain);
    QVariantMap m;
    m["owned"] = v.owned;
    m["normaliseDefault"] = v.normalise_default;
    m["line"] = q(v.line);
    m["overrideOn"] = v.override_on;
    m["hasGain"] = v.has_gain;
    m["gainDb"] = v.gain_db;
    m["sumLine"] = q(v.sum_line);
    m["warn"] = v.warn;
    m["warnLine"] = q(v.warn_line);
    m["chainTarget"] = v.chain_target_lufs;
    return m;
}

void MasterAssistantController::openMasterPanel() {
    int track = -1, slot = -1;
    if (chain_console_ != 0 && inserts_.locate(chain_console_, track, slot)) emit insertPanelRequested(track, slot);
}

QString MasterAssistantController::ownerLostNotice() const { return QString::fromLatin1(owner_lost_notice()); }

void MasterAssistantController::selectStep(int step) {
    selected_ = step;
    refresh();
}

void MasterAssistantController::setSectionCollapsed(const QString& name, bool collapsed) {
    if (collapsed) collapsed_.insert(name);
    else collapsed_.remove(name);
    ++layout_revision_;
    emit layoutChanged();
}

const ui_tone_match::CellParam* MasterAssistantController::find_cell(const QString& key) const {
    const std::string k = key.toStdString();
    for (const auto& s : cells_)
        for (const auto& p : s.params)
            if (p.key == k) return &p;
    return nullptr;
}

void MasterAssistantController::edit(const QString& key, double value) {
    if (selected_ < 0) return;
    model_->edit_param(static_cast<std::size_t>(selected_), key.toStdString(), value);
    refresh();
}

void MasterAssistantController::paramPosition(const QString& key, qreal position) {
    if (const auto* c = find_cell(key)) edit(key, ui_tone_match::param_value_at(*c, position));
}

void MasterAssistantController::paramStep(const QString& key, int step) {
    if (const auto* c = find_cell(key)) edit(key, c->min + step);
}

void MasterAssistantController::paramReset(const QString& key) {
    if (const auto* c = find_cell(key)) edit(key, c->default_value);
}

void MasterAssistantController::refresh() {
    View v = model_->view();
    view_ = master_assistant_view_map(v);
    if (src_probe_.valid() || ref_probe_.valid()) {
        view_["status"] = QStringLiteral("Reading the file...");
        view_["held"] = false;
    }
    cells_ = selected_ >= 0 ? model_->sections(static_cast<std::size_t>(selected_))
                            : std::vector<ui_tone_match::CellSection>();
    sections_ = tone_match_sections(cells_);
    values_ = tone_match_values(cells_);
    emit changed();
}

std::unique_ptr<MasterAssistantController> attach_master_assistant(QQuickItem* root, InsertController& inserts) {
    auto c = std::make_unique<MasterAssistantController>(inserts);
    root->setProperty("masterAssistant", QVariant::fromValue(static_cast<QObject*>(c.get())));
    return c;
}

}  // namespace sonora::ui
