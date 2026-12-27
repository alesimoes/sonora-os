// SPDX-License-Identifier: GPL-3.0-or-later
#include "root_map_controller.h"

#include <QQuickItem>
#include <algorithm>
#include <utility>

namespace sonora::ui {

using namespace ui_root_notes;

namespace {

constexpr int kPollMs = 100;
constexpr double kAddedNoteSeconds = 0.5;

QString q(const std::string& s) { return QString::fromStdString(s); }

std::string counted(std::size_t n) { return std::to_string(n) + (n == 1 ? " note" : " notes"); }

}  // namespace

RootMapController::RootMapController(InsertController& inserts, std::function<std::string()> session_folder,
                                     FinderFactory finder, QObject* parent)
    : QObject(parent),
      inserts_(inserts),
      session_folder_(std::move(session_folder)),
      finder_factory_(std::move(finder)) {
    timer_.setInterval(kPollMs);
    connect(&timer_, &QTimer::timeout, this, [this] { poll(); });
    refresh();
}

RootMapController::~RootMapController() = default;

RootSlot RootMapController::slot_of(int strip, int slot) const {
    if (strip < 0 || strip >= inserts_.strip_count() || slot < 0) return {};
    return read_slot(inserts_.snapshot(), inserts_.track_op_id(strip), inserts_.slot(strip, slot).insert);
}

void RootMapController::open(int strip, int slot) {
    const RootSlot s = slot_of(strip, slot);
    const std::uint64_t generation = inserts_.session_generation();
    const bool same = s.insert != 0 && s.insert == insert_ && generation == generation_;
    if (same && (dirty_ || finder_)) return refresh();
    finder_.reset();   // cancels and waits for its thread
    timer_.stop();
    track_ = s.track;
    insert_ = s.insert;
    generation_ = generation;
    track_name_ = strip >= 0 && strip < inserts_.strip_count() ? inserts_.strip_name(strip) : std::string();
    map_.set(lane_notes(s.points));
    heard_.clear();
    dirty_ = applying_ = false;
    notice_ = problem_text(s.problem);
    if (s.problem == RootSlot::Problem::None && !s.automation_plays)
        notice_ = "The automation of this track is off: set it to Read, or the boost does not follow the notes.";
    sources_ = take_tracks(inserts_.snapshot());
    source_ = suggested_track(sources_, track_, track_name_);
    refresh();
}

QVariantMap RootMapController::panelState(int strip, int slot) const {
    QVariantMap m;
    m["shown"] = false;
    if (strip < 0 || strip >= inserts_.strip_count() || slot < 0) return m;
    const api::PluginInfo* plugin = inserts_.plugin_of(inserts_.slot(strip, slot).insert);
    if (plugin == nullptr) return m;
    model::PluginRef ref;
    ref.format = plugin->format == api::PluginFormat::Lv2 ? model::PluginFormat::Lv2 : model::PluginFormat::Vst3;
    ref.id = plugin->id;
    ref.name = plugin->name;
    if (!is_root_plugin(ref)) return m;
    m["shown"] = true;
    const RootSlot s = slot_of(strip, slot);
    const std::size_t count = lane_notes(s.points).size();
    std::string text = problem_text(s.problem);
    if (text.empty()) {
        if (count == 0) text = "No note map yet, so nothing is raised. Open it, pick the clean DI track and press Analyze.";
        else if (!s.automation_plays) text = "The automation of this track is off: set it to Read, or the map does not play.";
        else text = counted(count) + " in the map. The boost follows them.";
    }
    m["ready"] = s.problem == RootSlot::Problem::None && count > 0 && s.automation_plays;
    m["text"] = q(text);
    return m;
}

void RootMapController::pickSource(int index) {
    if (index >= 0 && index < int(sources_.size()) && !finder_) source_ = index;
    refresh();
}

void RootMapController::analyze() {
    if (finder_ || insert_ == 0 || source_ < 0) return;
    Take take;
    std::string why;
    const TakeTrack& from = sources_[std::size_t(source_)];
    if (!plan_take(inserts_.snapshot(), session_folder_ ? session_folder_() : std::string(), from.id, take, why)) {
        notice_ = why;
        return refresh();
    }
    notice_.clear();
    percent_ = 0;
    finder_ = finder_factory_();
    finder_->start(std::move(take));
    timer_.start();
    refresh();
}

void RootMapController::stop() {
    if (finder_) finder_->cancel();
}

void RootMapController::poll() {
    if (!finder_) return timer_.stop();
    FindOutcome o;
    if (!finder_->poll(percent_, o)) return refresh();
    finder_.reset();
    timer_.stop();
    // Another session came while it listened: its frames mean nothing here.
    if (inserts_.session_generation() != generation_) return refresh();
    if (o.kind == FindOutcome::Kind::Failed) {
        notice_ = o.why.empty() ? "The analysis failed." : o.why;
    } else if (o.kind == FindOutcome::Kind::Found && o.notes.empty()) {
        notice_ = "No notes found in \"" + sources_[std::size_t(source_)].name + "\". Pick the clean DI of this guitar.";
    } else if (o.kind == FindOutcome::Kind::Found) {
        map_.set_found(o.notes);
        heard_ = sources_[std::size_t(source_)].name;
        dirty_ = true;
    }
    refresh();
}

void RootMapController::apply() {
    if (applying_ || finder_ || !dirty_) return;
    model::EditAutomation edit;
    std::string why;
    const bool same_session = inserts_.session_generation() == generation_;
    const RootSlot slot = same_session ? read_slot(inserts_.snapshot(), track_, insert_) : RootSlot{};
    if (!make_lane_edit(slot, map_, edit, why)) {
        notice_ = why;
        return refresh();
    }
    applying_ = true;
    dirty_ = false;   // an edit made while the engine answers sets it again
    const auto done = [this, token = std::weak_ptr<int>(alive_), generation = generation_, insert = insert_](
                          TimelineDocument::EditAck ack, const std::string& message) {
        if (token.expired() || generation != generation_ || insert != insert_) return;
        applying_ = false;
        if (ack != TimelineDocument::EditAck::Ok) {
            dirty_ = true;
            notice_ = "The map was not applied: " + (message.empty() ? std::string("the engine did not answer.") : message);
        } else {
            notice_.clear();
            if (!read_slot(inserts_.snapshot(), track_, insert_).automation_plays)
                notice_ = "Applied, but the automation of this track is off: set it to Read to hear it.";
        }
        refresh();
    };
    if (!inserts_.submit_acked(edit, done, why)) {
        applying_ = false;
        dirty_ = true;
        notice_ = "The map was not applied: " + why;
    }
    refresh();
}

void RootMapController::dismissNotice() {
    notice_.clear();
    refresh();
}

void RootMapController::select(int i, bool extend) {
    if (i >= 0) map_.select(std::size_t(i), extend);
    refresh();
}

void RootMapController::clearSelection() {
    map_.clear_selection();
    refresh();
}

void RootMapController::edited(bool did) {
    dirty_ = dirty_ || did;
    refresh();
}

void RootMapController::setSpan(int i, double start_s, double end_s) {
    const double rate = inserts_.snapshot().settings.sample_rate;
    edited(i >= 0 && map_.set_span(std::size_t(i), std::int64_t(start_s * rate), std::int64_t(end_s * rate)));
}

void RootMapController::addNote(double at_s, int semitone) {
    const double rate = inserts_.snapshot().settings.sample_rate;
    if (insert_ == 0 || finder_) return;
    edited(map_.add(std::int64_t(at_s * rate), std::int64_t(kAddedNoteSeconds * rate), semitone_hz(semitone)));
}

bool RootMapController::key(const QString& name) {
    bool did = false;
    if (name == QLatin1String("selectAll")) {
        map_.select_all();
        refresh();
        return true;
    }
    if (name == QLatin1String("escape")) {
        did = map_.any_selected();
        clearSelection();
        return did;
    }
    if (name == QLatin1String("mute")) did = map_.toggle_mute();
    else if (name == QLatin1String("delete")) did = map_.delete_selected();
    else if (name == QLatin1String("up")) did = map_.shift_selected(1);
    else if (name == QLatin1String("down")) did = map_.shift_selected(-1);
    else if (name == QLatin1String("octaveUp")) did = map_.shift_selected(12);
    else if (name == QLatin1String("octaveDown")) did = map_.shift_selected(-12);
    edited(did);
    return did;
}

std::string RootMapController::applied_text() const {
    if (applying_) return "Applying...";
    return dirty_ ? "Not applied yet: press Apply to Track." : "On the track.";
}

std::string RootMapController::status() const {
    if (finder_) return "Listening to " + sources_[std::size_t(source_)].name + ": " + std::to_string(percent_) + " %";
    if (map_.notes().empty())
        return dirty_ || applying_ ? "The map is empty. " + applied_text()
                                   : "Pick the clean DI of this guitar and press Analyze. It may be muted.";
    std::string s = counted(map_.notes().size());
    if (const std::size_t muted = map_.notes().size() - map_.sounding(); muted > 0) s += ", " + std::to_string(muted) + " muted";
    if (!heard_.empty()) s += ", from " + heard_;
    return s + ". " + applied_text();
}

void RootMapController::refresh() {
    const double rate = std::max(1.0, double(inserts_.snapshot().settings.sample_rate));
    QVariantMap v;
    v["title"] = q(track_name_.empty() ? std::string("AS Root - note map") : "AS Root - note map of " + track_name_);
    v["status"] = q(status());
    v["notice"] = q(notice_);
    v["canAnalyze"] = !finder_ && insert_ != 0 && source_ >= 0 && !applying_;
    v["canStop"] = finder_ != nullptr;
    v["canApply"] = dirty_ && !applying_ && !finder_;
    v["canEdit"] = map_.any_selected() && !finder_;
    QVariantList names;
    for (const TakeTrack& t : sources_) names.push_back(q(t.name));
    v["sources"] = names;
    v["source"] = source_;
    // Two octaves of the low strings at least, so an empty lane is a place to write in.
    int lo = -33, hi = -9;
    std::int64_t last = 0;
    notes_.clear();
    for (const MapNote& n : map_.notes()) {
        const int semitone = semitone_of(n.hz);
        lo = std::min(lo, semitone);
        hi = std::max(hi, semitone);
        last = std::max(last, n.end);
        QVariantMap m;
        m["startS"] = double(n.start) / rate;
        m["endS"] = double(n.end) / rate;
        m["semitone"] = semitone;
        m["voices"] = QVariantList{semitone};
        m["confidence"] = n.confidence;
        m["muted"] = n.muted;
        m["palm"] = false;
        m["edited"] = n.edited;
        m["selected"] = n.selected;
        notes_.push_back(m);
    }
    v["lowSemitone"] = lo - 2;
    v["highSemitone"] = hi + 2;
    v["lengthS"] = double(last) / rate + 5.0;
    view_ = v;
    emit changed();
}

std::unique_ptr<RootMapController> attach_root_map(QQuickItem* root, InsertController& inserts,
                                                   std::function<std::string()> session_folder) {
    auto c = std::make_unique<RootMapController>(inserts, std::move(session_folder));
    root->setProperty("rootMap", QVariant::fromValue(static_cast<QObject*>(c.get())));
    return c;
}

}  // namespace sonora::ui
