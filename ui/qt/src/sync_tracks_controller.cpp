// SPDX-License-Identifier: GPL-3.0-or-later
#include "sync_tracks_controller.h"

#include <QQuickItem>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>

#include "sonora/analyze/beat_tempo.h"
#include "sonora/api/wire.h"
#include "sonora/ui_sync_tracks/sync_preview.h"

namespace sonora::ui {

namespace st = sonora::ui_sync_tracks;

namespace {

constexpr int kPollMs = 100;

ui_sync_tracks::SyncPlanLimits limits() {
    st::SyncPlanLimits l;
    l.max_encoded_bytes = api::wire::kMaxModelBytes;
    return l;
}

std::string name_of(const model::Snapshot& s, std::uint64_t id) {
    if (s.edit)
        for (const auto& t : s.edit->tracks)
            if (t->id == id) return t->name;
    return "Track " + std::to_string(id);
}

QString text(const std::string& s) { return QString::fromStdString(s); }

QString format_ms(double v) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%+.1f ms", v);
    return QString::fromLatin1(buf);
}

}  // namespace

SyncTracksController::SyncTracksController(EditController& edit, Hooks hooks, RunnerFactory factory, QObject* parent)
    : QObject(parent),
      edit_(edit),
      hooks_(std::move(hooks)),
      factory_(std::move(factory)),
      drums_(edit, SyncDrumsController::Host{[this] { return busy(); }, [this](const std::string& t) { set_notice(t); },
                                             [this] { invalidate(); }}),
      wizard_(*this) {
    if (!factory_) factory_ = [](std::string& why) { return st::make_sync_process_runner({}, why); };
    timer_.setInterval(kPollMs);
    connect(&timer_, &QTimer::timeout, this, [this] { poll(); });
}

SyncTracksController::~SyncTracksController() {
    if (runner_) runner_->cancel();
    // A worker holds only a copy of the snapshot; waiting for it is bounded
    // by the planner and touches nothing of ours.
    if (plan_future_.valid()) plan_future_.wait();
}

QString SyncTracksController::state() const {
    switch (state_) {
        case State::Idle: return QStringLiteral("idle");
        case State::Analysing: return QStringLiteral("analysing");
        case State::Preview: return QStringLiteral("preview");
        case State::Applying: return QStringLiteral("applying");
        case State::Done: return QStringLiteral("done");
        case State::Failed: return QStringLiteral("failed");
    }
    return {};
}

QVariantList SyncTracksController::audioTracks() const {
    QVariantList out;
    const auto& snap = edit_.snapshot();
    if (!snap.edit) return out;
    for (const auto& t : snap.edit->tracks) {
        if (t->kind != model::TrackKind::Audio) continue;
        QVariantMap m;
        m.insert("id", QString::number(t->id));
        m.insert("name", text(t->name));
        out.push_back(m);
    }
    return out;
}

void SyncTracksController::set_state(State s) {
    state_ = s;
    if (s == State::Analysing || s == State::Applying) timer_.start();
    else timer_.stop();
    emit changed();
}

void SyncTracksController::set_notice(const std::string& t) {
    notice_ = text(t);
    emit changed();
}

void SyncTracksController::dismissNotice() {
    if (notice_.isEmpty()) return;
    notice_.clear();
    emit changed();
}

void SyncTracksController::fail(const std::string& t) {
    notice_ = text(t);
    set_state(State::Failed);
}

void SyncTracksController::reset_results() {
    report_ = {};
    prepared_.reset();
    rows_.clear();
    notes_.clear();
    summary_.clear();
    progress_.clear();
    step_ = steps_ = 0;
    notice_.clear();
    moves_ = 0;
    tempo_offer_ = false;
    fingerprint_ = 0;
    drums_.clear_report();
}

// A choice the report was made with changed: its rows and figures no
// longer say what Apply would do, so they go, loudly, and the window is
// back at Setup. A done apply stays done; a running job cannot get here.
void SyncTracksController::invalidate() {
    if (state_ != State::Preview && state_ != State::Failed) return;
    const bool had_report = state_ == State::Preview;
    reset_results();
    if (had_report) notice_ = QStringLiteral("A setting changed after the analysis, so its results were cleared. Analyse again.");
    set_state(State::Idle);
}

QString SyncTracksController::applyBlocker() const {
    return state_ == State::Preview ? text(drums_.apply_blocker(report_)) : QString();
}

bool SyncTracksController::session_changed() const { return edit_.document().session_generation() != generation_; }

void SyncTracksController::open() {
    if (busy()) return;
    reset_results();
    reference_ = QStringLiteral("auto");
    reference_track_.clear();
    feel_ = {};
    drums_.reset();
    if (hooks_.load_feel) {
        ui_sync_tracks::SyncFeel kept;
        if (hooks_.load_feel(kept)) feel_ = ui_sync_tracks::sync_feel_clamped(kept);
    }
    set_state(State::Idle);
}

void SyncTracksController::set_feel(ui_sync_tracks::SyncFeel f) {
    if (busy()) return;
    f = ui_sync_tracks::sync_feel_clamped(f);
    const bool same = f.tolerance_ms == feel_.tolerance_ms && f.strength == feel_.strength &&
                      f.scan_ms == feel_.scan_ms && f.max_lag_ms == feel_.max_lag_ms;
    feel_ = f;
    if (hooks_.save_feel) hooks_.save_feel(feel_);
    emit changed();
    if (!same) invalidate();
}

void SyncTracksController::setPreset(const QString& name) {
    ui_sync_tracks::SyncFeel f = feel_;
    if (ui_sync_tracks::sync_feel_preset(name.toStdString(), f)) set_feel(f);
}

void SyncTracksController::setToleranceMs(double ms) {
    ui_sync_tracks::SyncFeel f = feel_;
    f.tolerance_ms = std::round(ms * 10.0) / 10.0;
    set_feel(f);
}

void SyncTracksController::setStrengthPercent(int percent) {
    ui_sync_tracks::SyncFeel f = feel_;
    f.strength = percent / 100.0;
    set_feel(f);
}

void SyncTracksController::setScanMs(int ms) {
    ui_sync_tracks::SyncFeel f = feel_;
    f.scan_ms = ms;
    set_feel(f);
}

void SyncTracksController::setMaxLagMs(int ms) {
    ui_sync_tracks::SyncFeel f = feel_;
    f.max_lag_ms = ms;
    set_feel(f);
}

void SyncTracksController::setReference(const QString& mode) {
    if (busy()) return;
    if (mode != "auto" && mode != "grid" && mode != "track") return;
    if (mode == reference_) return;
    reference_ = mode;
    emit changed();
    invalidate();
}

void SyncTracksController::setReferenceTrack(const QString& id) {
    if (busy()) return;
    const bool same = id == reference_track_ && (id.isEmpty() || reference_ == "track");
    reference_track_ = id;
    if (!id.isEmpty()) reference_ = QStringLiteral("track");
    emit changed();
    if (!same) invalidate();
}

void SyncTracksController::analyse() {
    if (!canAnalyse()) return;
    reset_results();
    cancelled_ = false;
    std::string reference = reference_.toStdString();
    if (reference_ == "track") {
        if (reference_track_.isEmpty()) return fail("Choose the track to follow, or use Automatic.");
        reference = reference_track_.toStdString();
    }
    const std::string folder = hooks_.session_folder ? hooks_.session_folder() : std::string();
    if (folder.empty()) return fail("This session has no folder yet. Save it, then analyse.");
    std::string why;
    runner_ = factory_(why);
    if (!runner_) return fail(why.empty() ? "The analyser could not be started." : why);
    ui_sync_tracks::SyncJobRequest req;
    req.session_path = folder;
    req.reference = reference;
    req.tolerance_ms = feel_.tolerance_ms;
    req.strength = feel_.strength;
    req.scan_ms = feel_.scan_ms;
    req.max_lag_ms = feel_.max_lag_ms;
    drums_.fill(req);
    if (!runner_->start(req, why)) {
        runner_.reset();
        return fail(why.empty() ? "The analyser could not be started." : why);
    }
    analysed_ = edit_.snapshot();
    generation_ = edit_.document().session_generation();
    progress_ = QStringLiteral("Starting");
    set_state(State::Analysing);
}

void SyncTracksController::cancel() {
    if (state_ != State::Analysing) return;
    if (runner_) runner_->cancel();
    // The runner reports its end through poll(); a plan being built is dropped when it lands.
    if (!runner_ && !plan_future_.valid()) return;
    progress_ = QStringLiteral("Cancelling");
    cancelled_ = true;
    emit changed();
}

void SyncTracksController::poll() {
    if (state_ == State::Analysing) {
        if (runner_) poll_job();
        else if (plan_future_.valid()) poll_plan();
    }
}

void SyncTracksController::poll_job() {
    ui_sync_tracks::SyncJobProgress p;
    ui_sync_tracks::SyncJobOutcome out;
    if (!runner_->poll(p, out)) {
        if (p.known) {
            step_ = p.step;
            steps_ = p.steps;
            progress_ = QStringLiteral("Step %1 of %2").arg(p.step).arg(p.steps);
            emit changed();
        }
        return;
    }
    runner_.reset();
    using Kind = ui_sync_tracks::SyncJobOutcome::Kind;
    if (out.kind == Kind::Cancelled || cancelled_) {
        cancelled_ = false;
        reset_results();
        notice_ = QStringLiteral("Cancelled. The session was not changed.");
        return set_state(State::Idle);
    }
    if (out.kind != Kind::Done) {
        const std::string why = out.message.empty() ? "The analysis did not finish." : out.message;
        return fail(out.kind == Kind::Interrupted ? "The analysis was interrupted: " + why : "The analysis failed: " + why);
    }
    report_ = std::move(out.report);
    drums_.take_report(report_);
    fingerprint_ = st::playlists_fingerprint(analysed_, st::applied_tracks(report_));
    step_ = steps_ = 0;
    progress_ = QStringLiteral("Planning");
    start_plan();
    emit changed();
}

void SyncTracksController::start_plan() {
    const std::uint64_t base = edit_.document().reserve_id();
    const std::uint64_t revision = edit_.snapshot().revision;
    model::Snapshot snap = edit_.snapshot();
    // The worker owns copies of everything it reads; it never touches the document.
    plan_future_ = std::async(std::launch::async, [report = report_, snap = std::move(snap), fp = fingerprint_, base,
                                                   revision] {
        Prepared p;
        p.base = base;
        p.revision = revision;
        std::uint64_t next = base;
        std::size_t used = 0;
        p.ok = st::build_sync_plan(report, snap, fp, [&] { ++used; return ++next; }, limits(), p.plan, p.why);
        p.ids_used = used;
        return p;
    });
}

bool SyncTracksController::build_here(Prepared& out) {
    out = Prepared{};
    out.revision = edit_.snapshot().revision;
    out.ok = st::build_sync_plan(report_, edit_.snapshot(), fingerprint_, [this] { return edit_.document().reserve_id(); },
                                 limits(), out.plan, out.why);
    return out.ok;
}

void SyncTracksController::poll_plan() {
    if (plan_future_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    Prepared p = plan_future_.get();
    if (cancelled_) {
        cancelled_ = false;
        reset_results();
        notice_ = QStringLiteral("Cancelled. The session was not changed.");
        return set_state(State::Idle);
    }
    finish_plan(std::move(p));
}

void SyncTracksController::finish_plan(Prepared p) {
    if (session_changed()) {
        reset_results();
        return fail("A different session was opened while the analysis ran. Analyse again.");
    }
    // The worker's ids are ours only if nobody reserved any in between.
    bool ids_ours = true;
    if (p.ok)
        for (std::size_t i = 0; i < p.ids_used && ids_ours; ++i)
            ids_ours = edit_.document().reserve_id() == p.base + 1 + i;
    if (p.ok && (!ids_ours || p.revision != edit_.snapshot().revision)) build_here(p);
    prepared_ = std::move(p);
    show_preview();
}

void SyncTracksController::show_preview() {
    const Prepared& p = *prepared_;
    const auto rows = st::preview_rows(report_, p.ok ? &p.plan : nullptr,
                                       [this](std::uint64_t id) { return name_of(analysed_, id); });
    const auto sum = st::preview_summary(report_, rows);
    rows_.clear();
    moves_ = 0;
    for (const auto& r : rows) {
        QVariantMap m;
        m.insert("track", text(r.track));
        m.insert("unit", text(r.unit));
        m.insert("status", text(r.status));
        m.insert("moves", r.moves);
        m.insert("confidence", r.confidence);
        m.insert("cuts", static_cast<int>(r.cuts));
        m.insert("medianMs", r.median_ms);
        m.insert("maxMs", r.max_ms);
        m.insert("worstJoinDb", r.worst_join_db);
        QStringList pieces;
        for (double ms : r.piece_ms) pieces << format_ms(ms);
        m.insert("pieces", pieces);
        rows_.push_back(m);
        if (r.moves) ++moves_;
    }
    summary_.clear();
    summary_.insert("tempo", text(sum.tempo));
    summary_.insert("key", text(sum.key));
    summary_.insert("totals", text(sum.totals));
    summary_.insert("tempoDiffers", sum.tempo_differs);
    notes_.clear();
    if (p.ok)
        for (const auto& n : p.plan.notes) notes_ << text(n);
    tempo_offer_ = report_.tempo_found && sum.tempo_differs;
    progress_.clear();
    notice_ = p.ok || moves_ == 0 ? QString() : text("Apply is not possible: " + p.why);
    if (moves_ == 0 && p.ok) notice_ = QStringLiteral("Nothing to move: every track was left alone or is the reference.");
    set_state(State::Preview);
}

void SyncTracksController::apply() {
    if (!canApply()) return;
    if (session_changed()) {
        set_notice("A different session was opened. Analyse again.");
        return;
    }
    // Only a plan made on the document as it is now carries ids and edits
    // that are still right; any change since gets a fresh one, which also
    // refuses by name when a playlist changed under the analysis.
    Prepared& p = *prepared_;
    if (!p.ok || p.revision != edit_.snapshot().revision) build_here(p);
    if (!p.ok) {
        show_preview();
        notice_ = text("Sync Tracks was not applied: " + p.why);
        emit changed();
        return;
    }
    // Nothing reaches the drums before the kit list is confirmed and the
    // analysis ran on it; refused loudly, never applied half.
    const std::string blocker = drums_.apply_blocker(report_);
    if (!blocker.empty()) {
        set_notice("Sync Tracks was not applied: " + blocker);
        return;
    }
    set_state(State::Applying);
    std::string why;
    // The tempo map first, as its own step on the Undo Tempo stack: the
    // audio's undo step must not hold it (SetSettings is not undoable).
    if (!drums_.write_map_before_apply(report_, why)) {
        set_state(State::Preview);
        set_notice("Sync Tracks was not applied: the tempo map was not written: " + why);
        return;
    }
    if (!edit_.document().submit(model::Operation{p.plan.compound}, why)) {
        prepared_->ok = false;
        prepared_->why = why;
        set_state(State::Preview);
        set_notice("Sync Tracks was not applied: " + why);
        return;
    }
    std::string done = "Synced " + std::to_string(moves_) + (moves_ == 1 ? " track. " : " tracks. ") +
                       "Undo puts every track back.";
    if (drums_.alignDrums() && drums_.writeTempoMap())
        done += " The tempo map was written as its own step: Undo Tempo or Restore the previous tempo takes it back.";
    notice_ = text(done);
    set_state(State::Done);
}

void SyncTracksController::setSessionTempo() {
    if (!canSetTempo()) return;
    const auto& tempo = edit_.snapshot().settings.tempo;
    const std::array<std::uint32_t, 2> meter = tempo.empty() ? std::array<std::uint32_t, 2>{{4, 4}} : tempo.front().meter;
    std::vector<model::TempoEntry> map;
    std::string why;
    if (!analyze::tempo_from_beats(report_.beats, report_.sample_rate, report_.bpm, 0, meter,
                                   analyze::TempoFromBeatsMode::constant, map, why) ||
        !edit_.submit_tempo(std::move(map), why)) {
        set_notice("The session tempo was not changed: " + why);
        return;
    }
    tempo_offer_ = false;
    char buf[64];
    std::snprintf(buf, sizeof buf, "Session tempo set to %.1f bpm. Undo Tempo takes it back.", report_.bpm);
    set_notice(buf);
}

std::unique_ptr<SyncTracksController> attach_sync_tracks(QQuickItem* root, EditController& edit,
                                                         SyncTracksController::Hooks hooks) {
    auto c = std::make_unique<SyncTracksController>(edit, std::move(hooks));
    root->setProperty("syncTracks", QVariant::fromValue(static_cast<QObject*>(c.get())));
    return c;
}

}  // namespace sonora::ui
