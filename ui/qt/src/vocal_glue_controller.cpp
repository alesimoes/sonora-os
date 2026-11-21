// SPDX-License-Identifier: GPL-3.0-or-later
#include "vocal_glue_controller.h"

#include <QQuickItem>
#include <QStringList>
#include <QUrl>
#include <chrono>
#include <filesystem>

#include "sonora/ui_tone_match/reference_probe.h"
#include "sonora/ui_tone_match/tone_match_chain.h"
#include "sonora/ui_vocal_glue/seat_apply.h"
#include "tone_match_view_map.h"
#include "vocal_glue_view_map.h"

namespace sonora::ui {

using namespace ui_vocal_glue;
namespace fs = std::filesystem;

namespace {

constexpr int kPollMs = 100;

QString q(const std::string& s) { return QString::fromStdString(s); }

QString local_path(const QString& given) {
    const QUrl u(given);
    return u.isLocalFile() ? u.toLocalFile() : given;
}

// The plugin of a step, from the catalog, by the id the engine's own native
// plugins carry (the same urn the mix planner and Tone Match write).
class InsertResolver final : public ui_tone_match::PluginResolver {
public:
    explicit InsertResolver(const InsertController& c) : c_(c) {}
    bool resolve(const std::string& plugin_id, ui_tone_match::ResolvedPlugin& out, std::string& why) override {
        if (c_.find_plugin_by_id("urn:sonora:native:" + plugin_id, out.ref, out.param_keys)) return true;
        why = "The " + plugin_display_name(plugin_id) + " plugin is not installed here; nothing was applied.";
        return false;
    }

private:
    const InsertController& c_;
};

std::string unique_folder() {
    static unsigned counter = 0;
    const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
    std::error_code ec;
    return (fs::temp_directory_path(ec) / ("sonora-vocalglue-job-" + std::to_string(tick) + "-" + std::to_string(counter++)))
        .string();
}

}  // namespace

VocalGlueController::VocalGlueController(InsertController& inserts, EditController& edit, Hooks hooks,
                                         RunnerFactory factory, QObject* parent)
    : QObject(parent),
      inserts_(inserts),
      edit_(edit),
      hooks_(std::move(hooks)),
      factory_(std::move(factory)),
      importer_(edit) {
    harmony_model_ = std::make_unique<HarmonyModel>(harmony_config());
    seat_model_ = std::make_unique<SeatModel>(seat_config());
    timer_.setInterval(kPollMs);
    connect(&timer_, &QTimer::timeout, this, [this] { poll(); });
    refresh();
}

VocalGlueController::~VocalGlueController() {
    if (probe_.valid()) probe_.wait();
    importer_.cancel();
    importer_.reset();
    runner_.reset();  // ends a child still running
    std::error_code ec;
    if (!out_dir_.empty()) fs::remove_all(out_dir_, ec);
}

QString VocalGlueController::title() const {
    const std::string name = track_ >= 0 ? inserts_.strip_name(track_) : std::string();
    return name.empty() ? QStringLiteral("Vocal Glue") : QStringLiteral("Vocal Glue  -  ") + q(name);
}

QString VocalGlueController::mixText() const {
    if (!mix_path_.empty()) return q(fs::path(mix_path_).filename().string());
    return QStringLiteral("none: the key is read from the vocal alone");
}

QString VocalGlueController::helpText() const {
    return QStringLiteral(
        "Seat measures your vocal against the rest of the session and proposes ordinary native inserts, "
        "sends and small cuts on other tracks, so the vocal sits in the mix. It does not mix the song. "
        "Harmony makes a quiet support layer from the singer's own voice: it is not a choir and not a new "
        "singer. A wrong key makes wrong notes, so the key is shown with its confidence and must be "
        "confirmed when it is uncertain. Your vocal is never changed: every proposal is a diff you check, "
        "Apply makes one undo step, and the harmony voices are new files.");
}

HarmonyConfig VocalGlueController::harmony_config() const {
    HarmonyConfig c;
    c.lead_name = track_ >= 0 ? inserts_.strip_name(track_) : std::string();
    c.preview_available = static_cast<bool>(hooks_.preview);
    c.track_room = 1000;
    if (track_ >= 0) {
        std::string path, why;
        if (!resolve_lead(path, why)) c.lead_problem = why;
    }
    return c;
}

SeatConfig VocalGlueController::seat_config() const {
    SeatConfig c;
    c.lead_name = track_ >= 0 ? inserts_.strip_name(track_) : std::string();
    c.free_slots = track_ >= 0 ? static_cast<int>(inserts_.free_slots(track_).size()) : 0;
    return c;
}

void VocalGlueController::refresh_session_facts() {
    std::map<std::string, std::string> names;
    int tracks = 0;
    for (const auto& t : edit_.snapshot().edit->tracks) {
        names[std::to_string(t->id)] = t->name;
        ++tracks;
    }
    seat_model_->set_session(tracks > 0 ? tracks - 1 : 0,
                             track_ >= 0 ? static_cast<int>(inserts_.free_slots(track_).size()) : 0, std::move(names));
}

bool VocalGlueController::resolve_lead(std::string& path, std::string& why) const {
    const model::Id id = inserts_.track_op_id(track_);
    const model::Snapshot& s = edit_.snapshot();
    const model::TrackEdit* track = nullptr;
    for (const auto& t : s.edit->tracks)
        if (t->id == id) track = t.get();
    if (!track) return why = "Select a vocal track to start.", false;
    const model::Playlist* pl = nullptr;
    for (const auto& p : track->playlists)
        if (p->id == track->active_playlist) pl = p.get();
    std::vector<const model::Region*> regions;
    if (pl)
        for (const auto& r : pl->regions)
            if (!r.mute) regions.push_back(&r);
    const std::string consolidate =
        "Vocal Glue needs the lead as one region that plays its whole file from the start of the session. "
        "Consolidate the track first.";
    if (regions.size() != 1 || regions[0]->position != 0 || regions[0]->source_offset != 0 || regions[0]->channels.empty())
        return why = consolidate, false;
    const model::Source* src = nullptr;
    for (const auto& x : s.sources->sources)
        if (x.id == regions[0]->channels[0].source) src = &x;
    if (!src || src->length != regions[0]->length) return why = consolidate, false;
    const std::string root = folder();
    if (root.empty()) return why = "The session has no folder yet: save it first.", false;
    path = (fs::path(root) / src->path).string();
    return true;
}

void VocalGlueController::open(int track) {
    if (busy()) return;  // a job runs: the window cannot be reopened under it
    track_ = track;
    std::error_code ec;
    if (!out_dir_.empty()) fs::remove_all(out_dir_, ec);
    out_dir_.clear();
    lead_path_.clear();
    mix_path_.clear();
    harmony_model_ = std::make_unique<HarmonyModel>(harmony_config());
    seat_model_ = std::make_unique<SeatModel>(seat_config());
    refresh_session_facts();
    std::string why;
    if (track_ >= 0 && !resolve_lead(lead_path_, why)) lead_path_.clear();
    selected_.clear();
    first_slot_ = -1;
    notice_.clear();
    collapsed_.clear();
    min_peaks_.clear();
    max_peaks_.clear();
    emit referenceChanged();
    refresh();
}

void VocalGlueController::set_notice(const std::string& text) {
    notice_ = q(text);
    refresh();
}

void VocalGlueController::dismissNotice() {
    notice_.clear();
    refresh();
}

bool VocalGlueController::start_job(const JobRequest& req, Job job) {
    if (runner_ || importing_) return false;
    std::string why;
    std::unique_ptr<VocalGlueRunner> r = factory_ ? factory_(why) : make_process_runner("", why);
    if (!r) {
        set_notice(why);
        return false;
    }
    if (!r->start(req, why)) {
        set_notice(why);
        return false;
    }
    notice_.clear();
    runner_ = std::move(r);
    job_ = job;
    timer_.start();
    return true;
}

void VocalGlueController::cancel() {
    if (runner_) runner_->cancel();
    if (importing_) importer_.cancel();
}

// ---- Seat -----------------------------------------------------------------

void VocalGlueController::loadReference(const QString& given) {
    if (runner_ || probe_.valid()) return;
    const std::string path = local_path(given).toStdString();
    notice_.clear();
    probe_ = std::async(std::launch::async, [path] { return ui_tone_match::probe_reference(path); });
    timer_.start();
    refresh();
}

void VocalGlueController::suggest() { seat_model_->suggest_region(); refresh(); }
void VocalGlueController::useRegion() { seat_model_->use_region(); refresh(); }
void VocalGlueController::dragStart(double s) { seat_model_->drag_start(s); refresh(); }
void VocalGlueController::dragEnd(double s) { seat_model_->drag_end(s); refresh(); }
void VocalGlueController::setIsolationOn(bool on) { seat_model_->set_isolation_on(on); refresh(); }

void VocalGlueController::analyse() {
    JobRequest req;
    refresh_session_facts();
    if (!seat_model_->make_request(req, folder(), std::to_string(inserts_.track_op_id(track_)))) return;
    if (!start_job(req, Job::Analyse)) return;
    seat_model_->begin_run();
    selected_.clear();
    refresh();
}

void VocalGlueController::setChecked(const QString& block, bool checked) {
    seat_model_->set_checked(block.toStdString(), checked);
    refresh();
}

void VocalGlueController::selectBlock(const QString& block) {
    selected_ = selected_ == block ? QString() : block;
    refresh();
}

SeatSessionView VocalGlueController::session_view() const {
    SeatSessionView v;
    v.lead = inserts_.track_op_id(track_);
    for (const auto& t : edit_.snapshot().edit->tracks) {
        if (t->kind == model::TrackKind::Midi) continue;
        TrackRoom r;
        r.id = t->id;
        r.name = t->name;
        bool ins[model::kInsertSlots] = {};
        bool snd[model::kSendSlots] = {};
        for (const auto& i : t->inserts)
            if (i.slot < model::kInsertSlots) ins[i.slot] = true;
        for (const auto& s : t->sends)
            if (s.slot < model::kSendSlots) snd[s.slot] = true;
        for (std::uint8_t i = 0; i < model::kInsertSlots; ++i)
            if (!ins[i]) r.free_inserts.push_back(i);
        for (std::uint8_t i = 0; i < model::kSendSlots; ++i)
            if (!snd[i]) r.free_sends.push_back(i);
        v.tracks.push_back(std::move(r));
    }
    return v;
}

void VocalGlueController::apply() {
    if (!seat_model_->view().enabled.apply) return;
    InsertResolver resolver(inserts_);
    SeatApplyPlan plan;
    std::string why;
    const std::vector<std::uint8_t> room = inserts_.free_slots(track_);
    if (!build_seat_plan(seat_model_->selected_proposal(), resolver, session_view(),
                         [this] { return inserts_.reserve_id(); }, plan, why)) {
        set_notice(why);
        return;
    }
    if (!inserts_.submit(model::Operation(plan.compound), why)) {
        set_notice(why);
        return;
    }
    first_slot_ = room.empty() ? -1 : room.front();
    seat_model_->mark_applied();
    notice_.clear();
    refresh();
}

// ---- Harmony --------------------------------------------------------------

void VocalGlueController::chooseMix(const QString& given) {
    if (runner_) return;
    const std::string path = local_path(given).toStdString();
    std::error_code ec;
    if (!fs::is_regular_file(path, ec)) {
        set_notice("The mix file cannot be read: " + path);
        return;
    }
    mix_path_ = path;
    notice_.clear();
    refresh();
}

void VocalGlueController::detectKey() {
    if (!harmony_model_->view().enabled.detect_key) return;
    JobRequest req;
    req.kind = JobRequest::Kind::DetectKey;
    req.vocal_path = lead_path_;
    req.mix_path = mix_path_.empty() ? lead_path_ : mix_path_;
    if (!start_job(req, Job::DetectKey)) return;
    harmony_model_->begin_detect();
    refresh();
}

void VocalGlueController::setKey(int tonic, bool minor) { harmony_model_->set_key(tonic, minor); refresh(); }
void VocalGlueController::confirmKey() { harmony_model_->confirm_key(); refresh(); }
void VocalGlueController::useDetected() { harmony_model_->use_detected(); refresh(); }
void VocalGlueController::setPreset(int p) { harmony_model_->apply_preset(p); refresh(); }
void VocalGlueController::setVoiceUse(int v, bool use) { harmony_model_->set_voice_use(std::size_t(v), use); refresh(); }
void VocalGlueController::setDegree(int v, int d) { harmony_model_->set_degree(std::size_t(v), d); refresh(); }
void VocalGlueController::setLevel(int v, double db) { harmony_model_->set_level(std::size_t(v), db); refresh(); }
void VocalGlueController::setPan(int v, double p) { harmony_model_->set_pan(std::size_t(v), p); refresh(); }
void VocalGlueController::setTiming(int v, double ms) { harmony_model_->set_timing(std::size_t(v), ms); refresh(); }
void VocalGlueController::setCents(int v, double c) { harmony_model_->set_cents(std::size_t(v), c); refresh(); }
void VocalGlueController::addVoice() { harmony_model_->add_voice(); refresh(); }
void VocalGlueController::setLowCut(double hz) { harmony_model_->set_low_cut(hz); refresh(); }
void VocalGlueController::setFormant(double st) { harmony_model_->set_formant(st); refresh(); }

void VocalGlueController::render() {
    std::string why;
    if (!harmony_model_->render_allowed(why)) {
        set_notice(why);  // held: a refusal the operator must see
        return;
    }
    JobRequest req;
    req.kind = JobRequest::Kind::Harmony;
    req.vocal_path = lead_path_;
    req.mix_path = mix_path_.empty() ? lead_path_ : mix_path_;
    harmony_model_->make_spec(req.spec);
    std::error_code ec;
    if (!out_dir_.empty()) fs::remove_all(out_dir_, ec);
    out_dir_ = hooks_.job_folder ? hooks_.job_folder() : unique_folder();
    req.out_dir = out_dir_;
    if (!start_job(req, Job::Render)) return;
    harmony_model_->begin_render(out_dir_, lead_path_);
    refresh();
}

void VocalGlueController::preview() {
    if (!harmony_model_->view().enabled.preview || !hooks_.preview) return;
    std::string why;
    if (!hooks_.preview(harmony_model_->preview_path(), why)) set_notice(why);
}

void VocalGlueController::addAsTracks() {
    if (!harmony_model_->view().enabled.add_tracks || importing_) return;
    std::vector<std::string> files;
    AudioImporter::Layout layout;
    layout.folder_name = harmony_model_->folder_name();
    for (const auto& v : harmony_model_->rendered_voices()) {
        files.push_back(v.path);
        layout.names.push_back(v.name);
        layout.pans.push_back(static_cast<float>(v.pan));
    }
    std::string why;
    if (!importer_.start(files, folder(), false, why)) {
        set_notice(why);
        return;
    }
    // After start(), which resets the importer; commit() reads it.
    importer_.set_layout(std::move(layout));
    importing_ = true;
    notice_.clear();
    timer_.start();
    refresh();
}

void VocalGlueController::poll_import() {
    const auto st = importer_.state();
    if (st == AudioImporter::State::Running) return;
    importing_ = false;
    if (st == AudioImporter::State::Done) {
        std::string why;
        const int n = static_cast<int>(harmony_model_->rendered_voices().size());
        if (importer_.commit(folder(), why)) {
            harmony_model_->mark_added(n);
            std::error_code ec;
            if (!out_dir_.empty()) fs::remove_all(out_dir_, ec);  // the files are in the session now
        } else {
            set_notice(why);
        }
    } else if (st == AudioImporter::State::Failed) {
        notice_ = q(importer_.failure());
        importer_.reset();
    } else {
        importer_.reset();
    }
}

// ---- polling and cells ----------------------------------------------------

void VocalGlueController::poll() {
    if (probe_.valid() && probe_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        ui_tone_match::ReferenceInfo info = probe_.get();
        min_peaks_.clear();
        max_peaks_.clear();
        for (float v : info.min_peaks) min_peaks_ << double(v);
        for (float v : info.max_peaks) max_peaks_ << double(v);
        seat_model_->load_reference(std::move(info));
        emit referenceChanged();
    }
    if (runner_) {
        JobProgress p;
        JobOutcome o;
        const bool done = runner_->poll(p, o);
        if (job_ == Job::Analyse) seat_model_->on_progress(p);
        if (job_ == Job::Render) harmony_model_->on_progress(p);
        if (done) {
            const Job was = job_;
            runner_.reset();
            job_ = Job::None;
            if (was == Job::Analyse) {
                seat_model_->finish(o);
                for (const auto& b : seat_model_->blocks())
                    if (b.group == BlockGroup::Vocal && selected_.isEmpty()) selected_ = q(b.id);
            } else if (was == Job::Render) {
                harmony_model_->finish(o);
            } else if (o.kind == JobOutcome::Kind::Done) {
                harmony_model_->on_key(o.key);
            } else {
                harmony_model_->on_key_failed(o.kind == JobOutcome::Kind::Failed ? o.message : "the analyzer stopped");
            }
        }
    }
    if (importing_) poll_import();
    refresh();
    if (!runner_ && !probe_.valid() && !importing_) timer_.stop();
}

void VocalGlueController::setSectionCollapsed(const QString& name, bool collapsed) {
    if (collapsed) collapsed_.insert(name);
    else collapsed_.remove(name);
    ++layout_revision_;
    emit layoutChanged();
}

const ui_tone_match::CellParam* VocalGlueController::find_cell(const QString& key) const {
    const std::string k = key.toStdString();
    for (const auto& s : cells_)
        for (const auto& p : s.params)
            if (p.key == k) return &p;
    return nullptr;
}

void VocalGlueController::edit_cell(const QString& key, double value) {
    if (selected_.isEmpty()) return;
    seat_model_->edit_param(selected_.toStdString(), key.toStdString(), value);
    refresh();
}

void VocalGlueController::paramPosition(const QString& key, qreal position) {
    if (const auto* c = find_cell(key)) edit_cell(key, ui_tone_match::param_value_at(*c, position));
}

void VocalGlueController::paramStep(const QString& key, int step) {
    if (const auto* c = find_cell(key)) edit_cell(key, c->min + step);
}

void VocalGlueController::paramReset(const QString& key) {
    if (const auto* c = find_cell(key)) edit_cell(key, c->default_value);
}

void VocalGlueController::refresh() {
    seat_model_->set_free_slots(track_ >= 0 ? static_cast<int>(inserts_.free_slots(track_).size()) : 0);
    SeatView sv = seat_model_->view();
    seat_ = vocal_glue_seat_map(sv);
    if (probe_.valid()) {
        seat_["status"] = QStringLiteral("Reading the file...");
        seat_["held"] = false;
    }
    harmony_ = vocal_glue_harmony_map(harmony_model_->view());
    cells_ = selected_.isEmpty() ? std::vector<ui_tone_match::CellSection>() : seat_model_->sections(selected_.toStdString());
    sections_ = tone_match_sections(cells_);
    values_ = vocal_glue_values(cells_);
    emit changed();
}

std::unique_ptr<VocalGlueController> attach_vocal_glue(QQuickItem* root, InsertController& inserts,
                                                       EditController& edit, VocalGlueController::Hooks hooks) {
    auto c = std::make_unique<VocalGlueController>(inserts, edit, std::move(hooks));
    root->setProperty("vocalGlue", QVariant::fromValue(static_cast<QObject*>(c.get())));
    return c;
}

}  // namespace sonora::ui
