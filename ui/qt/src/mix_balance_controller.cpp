// SPDX-License-Identifier: GPL-3.0-or-later
#include "mix_balance_controller.h"

#include <QPointer>
#include <QQuickItem>
#include <QUrl>
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "mix_balance_view_map.h"
#include "sonora/ui_mix_balance/mix_balance_cells.h"
#include "sonora/ui_mix_balance/mix_balance_targets.h"
#include "sonora/ui_tone_match/tone_match_chain.h"

namespace sonora::ui {

using namespace ui_mix_balance;

namespace {

constexpr int kPollMs = 100;
// Said when the link went before the engine answered an Apply: it may hold
// the inserts already, and a second Apply of the same proposal would double them.
constexpr const char* kUnsure =
    "The connection to the engine was lost before it answered Mix Balance; it may have been "
    "applied. Look at the strips' inserts, and run Analyse again before applying.";

QString q(const std::string& s) { return QString::fromStdString(s); }

QString local_path(const QString& given) {
    const QUrl u(given);
    return u.isLocalFile() ? u.toLocalFile() : given;
}

// The plugin of a step, from the catalog, by the id the engine's own native
// plugins carry (the same urn the mix planner writes).
class InsertResolver final : public PluginResolver {
public:
    explicit InsertResolver(const InsertController& c) : c_(c) {}
    bool resolve(const std::string& plugin_id, ResolvedPlugin& out, std::string& why) override {
        if (c_.find_plugin_by_id("urn:sonora:native:" + plugin_id, out.ref, out.param_keys)) return true;
        why = "The " + step_title(plugin_id) + " plugin is not installed here; nothing was applied.";
        return false;
    }

private:
    const InsertController& c_;
};

double length_of(const model::TrackEdit& t, std::uint32_t rate) {
    for (const auto& p : t.playlists) {
        if (!p || p->id != t.active_playlist) continue;
        model::Frames end = 0;
        for (const auto& r : p->regions) end = std::max(end, r.position + r.length);
        return rate > 0 ? double(end) / double(rate) : 0.0;
    }
    return 0.0;
}

// Whether a track is heard on the mix bus, and at what gain: its fader plus
// every bus fader down its output chain. A muted track or bus, a bus that
// plays on a hardware pair, or an output that is no bus is not heard. Only
// tracks routed straight to the Master were taken before, so a mix built on
// sub-buses (drums, guitars, vocals) offered one track out of thirty.
bool heard_gain(const model::Snapshot& snap, const model::TrackEdit& t, double& gain_db) {
    const model::TrackMix* tm = snap.mix.find(t.id);
    if (tm && tm->mute) return false;
    gain_db = tm ? double(tm->gain_db) : 0.0;
    model::Id out = t.output;
    for (std::size_t hops = 0; out != model::kMasterOutput; ++hops) {
        if (hops > snap.edit->buses.size()) return false;  // a loop the model forbids: not heard
        const model::Bus* bus = nullptr;
        for (const auto& b : snap.edit->buses)
            if (b.id == out) bus = &b;
        if (!bus || bus->hardware != model::kNoHardwareOut) return false;
        const model::BusMix* bm = snap.mix.find_bus(bus->id);
        if (bm && bm->mute) return false;
        gain_db += bm ? double(bm->gain_db) : 0.0;
        out = bus->output;
    }
    return true;
}

}  // namespace

MixBalanceController::MixBalanceController(InsertController& inserts, RunnerFactory runner, RenderFactory render,
                                           QObject* parent)
    : QObject(parent), inserts_(inserts), runner_factory_(std::move(runner)), render_factory_(std::move(render)) {
    targets_ = load_target_table();
    model_ = std::make_unique<MixBalanceModel>(make_config());
    timer_.setInterval(kPollMs);
    connect(&timer_, &QTimer::timeout, this, [this] { poll(); });
    refresh();
}

MixBalanceController::~MixBalanceController() {
    if (probe_.valid()) probe_.wait();
}

bool MixBalanceController::strip_slots(const std::string& key, StripSlots& out, int* index) const {
    int at = -1;
    if (key == "bus") {
        at = inserts_.strip_count() - 1;  // the Master's chain: the mix bus, before its fader
    } else {
        for (int i = 0; i < inserts_.track_count(); ++i)
            if (std::to_string(inserts_.track_op_id(i)) == key) at = i;
    }
    if (at < 0) return false;
    out.op_id = inserts_.track_op_id(at);
    out.name = inserts_.strip_name(at);
    out.channels = inserts_.strip_channels(at);
    out.free = inserts_.free_slots(at);
    if (index) *index = at;
    return true;
}

Config MixBalanceController::make_config() const {
    Config c;
    const model::Snapshot& snap = inserts_.snapshot();
    for (const auto& t : snap.edit->tracks) {
        double gain_db = 0.0;
        if (t->kind != model::TrackKind::Audio || !heard_gain(snap, *t, gain_db)) continue;
        // The sub-bus it feeds: no cut is proposed between two tracks on one.
        const std::string bus = t->output == model::kMasterOutput ? std::string() : std::to_string(t->output);
        const model::TrackMix* tm = snap.mix.find(t->id);
        c.tracks.push_back({std::to_string(t->id), t->name, gain_db, tm ? double(tm->gain_db) : 0.0, bus});
        c.session_length_s = std::max(c.session_length_s, length_of(*t, snap.settings.sample_rate));
    }
    // Each track's pre-fader render is the engine's offline bounce
    // (tap=prefader), when the window was given one; there is no preview
    // render, so A/B is off and says so rather than on and doing nothing.
    c.render_available = static_cast<bool>(render_factory_);
    c.preview_available = false;
    c.loudest_start_s = -1.0;
    c.start_target.clear();  // a reference or a genre is chosen, never guessed
    c.strips = [this](const std::string& k, StripSlots& s) { return strip_slots(k, s); };
    if (targets_.loaded) {
        c.table_provisional = targets_.provisional;
        c.target_table = targets_.lookup;
    }
    return c;
}

QString MixBalanceController::helpText() const {
    return QStringLiteral(
        "Mix Balance measures your tracks and the mix bus offline and proposes fader levels per track, each "
        "yours to accept or leave, and equaliser and multiband settings as ordinary inserts, placed after each "
        "strip's own chain. It moves the mix toward your reference, or toward the genre you pick. It works inside hard limits that are shown on screen, and it never "
        "goes past them. It does not change takes, regions, clip gain, pan, sends, reverb, the master chain or the loudness target. "
        "Every value is a normal insert parameter you can edit. Undo takes the inserts back in one step and "
        "Put faders back the faders; Cancel writes nothing.");
}

void MixBalanceController::open() {
    if (runner_ || renderer_ || probe_.valid()) return;  // a run is under way: the window cannot restart under it
    model_ = std::make_unique<MixBalanceModel>(make_config());
    ++model_epoch_;
    session_length_ = model_->config().session_length_s;
    applied_track_ = applied_slot_ = -1;
    moved_faders_.clear();
    notice_.clear();
    collapsed_.clear();
    refresh();
}

void MixBalanceController::set_notice(const std::string& text) {
    notice_ = q(text);
    refresh();
}

void MixBalanceController::dismissNotice() {
    notice_.clear();
    refresh();
}

void MixBalanceController::loadReference(const QString& given) {
    if (runner_ || renderer_ || probe_.valid()) return;
    const std::string path = local_path(given).toStdString();
    notice_.clear();
    probe_ = std::async(std::launch::async, [path] { return ui_tone_match::probe_reference(path); });
    timer_.start();
    refresh();
}

void MixBalanceController::setGenre(const QString& word) {
    model_->set_genre(word.toStdString());
    refresh();
}
void MixBalanceController::setReferenceMode(bool on) { model_->set_reference_mode(on); refresh(); }
void MixBalanceController::selectAll(bool on) { model_->select_all(on); refresh(); }
void MixBalanceController::setSelected(const QString& id, bool on) { model_->set_selected(id.toStdString(), on); refresh(); }
void MixBalanceController::toggleLeader(const QString& id) { model_->toggle_leader(id.toStdString()); refresh(); }
void MixBalanceController::wholeSong() { model_->whole_song(); refresh(); }
void MixBalanceController::loudest() { model_->loudest(); refresh(); }
void MixBalanceController::setRegion(double s, double e) { model_->set_region(s, e); refresh(); }
void MixBalanceController::setAbWith(bool with) { model_->set_ab_with(with); refresh(); }
void MixBalanceController::setFolded(const QString& card, bool f) { model_->set_folded(card.toStdString(), f); refresh(); }
void MixBalanceController::setPairsAll(bool all) { model_->set_pairs_all(all); refresh(); }

void MixBalanceController::setApplyScope(const QString& scope) {
    model_->set_apply_scope(scope == QLatin1String("bus") ? Scope::Bus
                            : scope == QLatin1String("tracks") ? Scope::Tracks
                            : scope == QLatin1String("levels") ? Scope::Levels : Scope::All);
    refresh();
}

void MixBalanceController::analyse() {
    MixRequest req;
    if (runner_ || renderer_) return;
    model_->update_gains(make_config().tracks);
    if (!model_->make_request(req) || !render_factory_) return;
    std::string why;
    std::unique_ptr<TrackRenderer> r = render_factory_(why);
    std::vector<std::string> ids;
    for (const auto& t : req.tracks) ids.push_back(t.id);
    if (!r || !r->start(ids, why)) {
        set_notice(why);
        return;
    }
    notice_.clear();
    pending_ = std::move(req);
    renderer_ = std::move(r);
    model_->begin_run();
    timer_.start();
    refresh();
}

void MixBalanceController::stop() {
    if (renderer_) renderer_->cancel();
    else if (runner_) runner_->cancel();
}

void MixBalanceController::fail_run(RunOutcome::Kind kind, const std::string& message) {
    renderer_.reset();
    runner_.reset();
    rendered_.reset();
    RunOutcome o;
    o.kind = kind;
    o.message = message;
    model_->finish(o);
}

void MixBalanceController::poll_render() {
    std::map<std::string, std::string> files;
    std::string error;
    const TrackRenderer::Status status = renderer_->poll(files, error);
    int done = 0, total = 0;
    renderer_->progress(done, total);
    model_->on_render_progress(done, total);
    switch (status) {
    case TrackRenderer::Status::Running: return;
    case TrackRenderer::Status::Failed: fail_run(RunOutcome::Kind::Failed, error); return;
    case TrackRenderer::Status::Cancelled: fail_run(RunOutcome::Kind::Cancelled, {}); return;
    case TrackRenderer::Status::Done: break;
    }
    for (auto& t : pending_.tracks) {
        auto it = files.find(t.id);
        if (it == files.end() || it->second.empty()) {
            fail_run(RunOutcome::Kind::Failed, "the render of '" + t.name + "' did not produce a file");
            return;
        }
        t.file = it->second;
    }
    // Kept until the analyser is done with the files: they go with it.
    rendered_ = std::move(renderer_);
    std::string why;
    std::unique_ptr<MixRunner> r = runner_factory_ ? runner_factory_(why) : make_process_runner("", why);
    if (!r || !r->start(pending_, why)) {
        fail_run(RunOutcome::Kind::Failed, why);
        return;
    }
    runner_ = std::move(r);
    model_->on_rendered();
}

void MixBalanceController::poll_runner() {
    RunProgress p;
    RunOutcome o;
    const bool done = runner_->poll(p, o);
    model_->on_progress(p);
    if (!done) return;
    model_->finish(o);
    runner_.reset();
    rendered_.reset();
}

void MixBalanceController::poll() {
    if (probe_.valid() && probe_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        model_->load_reference(probe_.get());
        refresh();
    }
    if (renderer_) poll_render();
    else if (runner_) poll_runner();
    refresh();
    if (!runner_ && !renderer_ && !probe_.valid()) timer_.stop();
}

void MixBalanceController::apply() {
    const View v = model_->view();
    if (!v.enabled.apply || applying_) return;
    if (unsure_ && *unsure_ == proposal_id()) {
        set_notice(kUnsure);
        return;
    }
    InsertResolver resolver(inserts_);
    model::Compound compound;
    std::string why;
    SentApply sent_apply;
    const StripLookup lookup = [this](const std::string& k, StripSlots& s) { return strip_slots(k, s); };
    if (scope_has_steps(model_->proposal(), v.apply_scope) &&
        !build_mix_apply(model_->proposal(), v.apply_scope, apply_label(model_->apply_target()), resolver, lookup,
                         [this] { return inserts_.reserve_id(); }, compound, why)) {
        set_notice(why);
        return;
    }
    if (!compound.ops.empty())
        if (const auto* add = compound.ops.front().get_if<model::AddInsert>()) {
            sent_apply.track = first_written_strip(*add);
            sent_apply.slot = add->slot;
        }
    if (!append_level_ops(
            model_->accepted_levels(),
            [this](const std::string& id, std::string& name, double& db) { return model_->fader_read(id, name, db); },
            [this](const std::string& id, model::TrackMix& m) { return strip_mix(id, m); }, compound,
            sent_apply.faders, why)) {
        set_notice(why);
        return;
    }
    compound.label = apply_label(model_->apply_target());
    // "Applied" is the engine's word, not ours: a replica shows the edit at
    // once and takes it back if the engine refuses, so the window waits for
    // the answer and a refusal stays on it as a held notice.
    sent_apply.generation = inserts_.session_generation();
    sent_apply.proposal = proposal_id();
    applying_ = true;
    const bool sent = inserts_.submit_acked(
        model::Operation(compound),
        [self = QPointer<MixBalanceController>(this), sent_apply](TimelineDocument::EditAck ack,
                                                                 const std::string& message) {
            if (!self) return;
            self.data()->finish_apply(ack, message, sent_apply);
        },
        why);
    if (!sent) {
        applying_ = false;
        set_notice(why);
        return;
    }
    refresh();
}

void MixBalanceController::finish_apply(TimelineDocument::EditAck ack, const std::string& message,
                                        const SentApply& sent) {
    using Ack = TimelineDocument::EditAck;
    applying_ = false;
    if (sent.generation != inserts_.session_generation()) return;  // another session: nothing to say
    // The operator ran Analyse, changed the scope or a value while the engine
    // was answering: the answer is about a proposal no longer on screen, so it
    // is said but never marks the new one Applied.
    const bool current = sent.proposal == proposal_id();
    switch (ack) {
        case Ack::Refused:
            set_notice("The engine refused Mix Balance: " + message + ". Nothing was applied.");
            break;
        case Ack::Lost:
            if (current) unsure_ = sent.proposal;
            set_notice(kUnsure);
            break;
        case Ack::Ok:
            if (!sent.faders.empty()) moved_faders_ = sent.faders;
            if (!current) {
                set_notice(sent.faders.empty()
                               ? "The earlier Mix Balance was applied; its inserts are on the strips."
                               : "The earlier Mix Balance was applied, its fader moves included.");
                break;
            }
            applied_track_ = sent.track;
            applied_slot_ = sent.slot;
            model_->mark_applied();
            notice_.clear();
            break;
    }
    refresh();
}

void MixBalanceController::acceptLevel(const QString& id, bool accept) {
    model_->accept_level(id.toStdString(), accept);
    refresh();
}

bool MixBalanceController::strip_mix(const std::string& id, model::TrackMix& out) const {
    const model::Snapshot& snap = inserts_.snapshot();
    for (const auto& t : snap.edit->tracks) {
        if (std::to_string(t->id) != id) continue;
        const model::TrackMix* tm = snap.mix.find(t->id);
        if (tm) out = *tm;
        return tm != nullptr;
    }
    return false;
}

void MixBalanceController::restoreFaders() {
    if (applying_ || moved_faders_.empty()) return;
    int kept = 0;
    const model::Compound back = restore_fader_ops(
        moved_faders_, [this](const std::string& id, model::TrackMix& m) { return strip_mix(id, m); }, kept);
    if (back.ops.empty()) {
        moved_faders_.clear();
        set_notice("The faders were moved by hand since; none was changed.");
        return;
    }
    std::string why;
    applying_ = true;
    const bool sent = inserts_.submit_acked(
        model::Operation(back),
        [self = QPointer<MixBalanceController>(this), generation = inserts_.session_generation(),
         kept](TimelineDocument::EditAck ack, const std::string& message) {
            if (!self) return;
            self.data()->applying_ = false;
            if (generation == self.data()->inserts_.session_generation()) self.data()->finish_restore(ack, message, kept);
        },
        why);
    if (!sent) {
        applying_ = false;
        set_notice(why);
    }
}

void MixBalanceController::finish_restore(TimelineDocument::EditAck ack, const std::string& message, int kept) {
    if (ack != TimelineDocument::EditAck::Ok) {
        set_notice(ack == TimelineDocument::EditAck::Refused
                       ? "The engine refused to put the faders back: " + message
                       : std::string("The connection to the engine was lost; look at the faders."));
        return;
    }
    moved_faders_.clear();
    set_notice(kept == 0 ? std::string("The faders are back where they were.")
                         : "The faders are back where they were, except " + std::to_string(kept) +
                               " you have moved since.");
}

int MixBalanceController::first_written_strip(const model::AddInsert& add) const {
    if (add.track == model::kMasterOutput) return inserts_.strip_count() - 1;
    for (int i = 0; i < inserts_.track_count(); ++i)
        if (inserts_.track_op_id(i) == add.track) return i;
    return -1;
}

void MixBalanceController::setSectionCollapsed(const QString& name, bool collapsed) {
    if (collapsed) collapsed_.insert(name);
    else collapsed_.remove(name);
    ++layout_revision_;
    emit layoutChanged();
}

const CellParam* MixBalanceController::find_cell(const QString& key) const {
    const std::string k = key.toStdString();
    for (const auto& s : cells_)
        for (const auto& p : s.params)
            if (p.key == k) return &p;
    return nullptr;
}

void MixBalanceController::edit(const QString& key, double value) {
    model_->edit_param(key.toStdString(), value);
    refresh();
}

void MixBalanceController::paramPosition(const QString& key, qreal position) {
    if (const CellParam* c = find_cell(key)) edit(key, ui_tone_match::param_value_at(*c, position));
}

void MixBalanceController::paramStep(const QString& key, int step) {
    if (const CellParam* c = find_cell(key)) edit(key, c->min + step);
}

void MixBalanceController::paramReset(const QString& key) {
    if (const CellParam* c = find_cell(key)) edit(key, c->default_value);
}

void MixBalanceController::refresh() {
    const View v = model_->view();
    view_ = mix_balance_view_map(v);
    view_["canRestoreFaders"] = !moved_faders_.empty() && !v.enabled.stop;
    // Only faders were moved: there is no insert panel to open.
    view_["insertsApplied"] = v.enabled.open_insert_panel && applied_track_ >= 0;
    if (probe_.valid()) {
        view_["status"] = QStringLiteral("Reading the file...");
        view_["held"] = false;
    }
    values_ = mix_balance_values(v);
    cells_.clear();
    for (const auto& c : v.cards)
        for (const auto& s : c.steps) cells_.insert(cells_.end(), s.sections.begin(), s.sections.end());
    emit changed();
}

std::unique_ptr<MixBalanceController> attach_mix_balance(QQuickItem* root, InsertController& inserts,
                                                        MixBalanceController::RenderFactory render) {
    auto c = std::make_unique<MixBalanceController>(inserts, MixBalanceController::RunnerFactory{}, std::move(render));
    root->setProperty("mixBalance", QVariant::fromValue(static_cast<QObject*>(c.get())));
    return c;
}

}  // namespace sonora::ui
