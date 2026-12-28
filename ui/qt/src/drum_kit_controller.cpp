// SPDX-License-Identifier: GPL-3.0-or-later
// The window's session, its files and the song under review (drum_kit_controller.h).
#include "drum_kit_controller.h"

#include <QQuickItem>
#include <QUrl>

#include <filesystem>
#include <system_error>
#include <utility>

#include "sonora/api/loop_preview.h"
#include "sonora/drumkit/kit_file.h"
#include "sonora/ui_drum_kit/clips.h"

namespace sonora::ui {

namespace {

namespace fs = std::filesystem;
using drumkit::Drum;
using drumkit::PieceMode;

Drum drum_of(const QString& key) {
    Drum d = Drum::Kick;
    drumkit::drum_from_word(key.toStdString(), d);
    return d;
}

// A dropped file arrives as a percent-encoded file: URL.
std::string local_path(const QString& path) {
    return (path.startsWith(QStringLiteral("file:")) ? QUrl(path).toLocalFile() : path).toStdString();
}

}  // namespace

DrumKitController::DrumKitController(Hooks hooks, RunnerFactory runner, QObject* parent)
    : QObject(parent), hooks_(std::move(hooks)), factory_(std::move(runner)),
      review_(std::make_unique<ui_drum_kit::ReviewModel>()) {
    const ui_drum_kit::Words& t = w();
    const std::pair<const char*, const char*> labels[] = {
        {"title", t.title}, {"close", t.close}, {"tabFiles", t.tab_files}, {"tabSong", t.tab_song},
        {"tabKits", t.tab_kits},
        {"remove", t.remove}, {"play", t.play}, {"stop", t.stop}, {"name", t.name},
        {"save", t.save}, {"saveLoad", t.save_load}, {"replace", t.replace}, {"load", t.load},
        {"erase", t.erase}, {"confirmErase", t.confirm_erase}, {"filesHint", t.files_hint},
        {"filesEmpty", t.files_empty}, {"kitsEmpty", t.kits_empty}, {"up", t.up}, {"chooseFile", t.choose_file},
        {"sourceNone", t.source_none}, {"from", t.from}, {"to", t.to}, {"whole", t.whole},
        {"analyze", t.analyze}, {"analyzing", t.analyzing}, {"kindMix", t.kind_mix}, {"kindDrums", t.kind_drums},
        {"songCaution", t.song_caution},
        {"accept", t.accept}, {"reject", t.reject}, {"reset", t.reset}, {"inSong", t.in_song},
        {"useThis", t.use_this}, {"modeSingle", t.mode_single}, {"modeComposite", t.mode_composite},
        {"modeSet", t.mode_set}, {"modeNone", t.mode_none}, {"undo", t.undo}, {"rights", t.rights},
        {"noTarget", t.no_target}};
    for (const auto& [key, text] : labels) labels_.insert(QString::fromUtf8(key), QString::fromUtf8(text));
    for (const Drum d : drumkit::kAllDrums) {
        const std::size_t i = drumkit::drum_index(d);
        drums_.push_back(QVariantMap{{QStringLiteral("key"), QString::fromLatin1(drumkit::drum_word(d))},
                                     {QStringLiteral("label"), QString::fromUtf8(t.drum[i])},
                                     {QStringLiteral("add"), QString::fromUtf8(t.add[i])},
                                     {QStringLiteral("only"), QString::fromUtf8(t.only[i])}});
    }
    files_.go(hooks_.start_folder);
    timer_.setInterval(100);
    connect(&timer_, &QTimer::timeout, this, &DrumKitController::poll);
    refresh_browser();
    refreshKits();
    refresh();
}

DrumKitController::~DrumKitController() { discard(); }

ui_drum_kit::KitRunner* DrumKitController::runner(std::unique_ptr<ui_drum_kit::KitRunner>& slot) {
    if (slot) return slot.get();
    std::string why;
    slot = factory_ ? factory_(why) : nullptr;
    if (!slot) say(why.empty() ? "this build has no analyser" : why);
    return slot.get();
}

void DrumKitController::say(const std::string& notice) {
    notice_ = notice;
    if (!open_ && !notice.empty() && hooks_.hold) hooks_.hold(notice);
    refresh();
}

void DrumKitController::dismissNotice() {
    notice_.clear();
    taken_name_.clear();
    refresh();
}

// Stops what runs and removes the scratch files: hits are the user's audio.
void DrumKitController::discard() {
    if (runner_) runner_->cancel();
    if (audition_runner_) audition_runner_->cancel();
    runner_.reset();
    audition_runner_.reset();
    timer_.stop();
    if (!playing_path_.empty()) stopPlay();
    std::error_code ec;
    if (!hooks_.work_dir.empty()) fs::remove_all(hooks_.work_dir, ec);
}

bool DrumKitController::open(int track, int slot) {
    if (open_) {
        retarget(track, slot);
        refresh();
        return false;
    }
    start(track, slot);
    return true;
}

void DrumKitController::retarget(int track, int slot) {
    target_ = {};
    if (track >= 0 && slot >= 0 && isTrigger(track, slot)) hooks_.target(track, slot, target_);
}

void DrumKitController::start(int track, int slot) {
    discard();
    review_ = std::make_unique<ui_drum_kit::ReviewModel>();
    set_.clear();
    name_.clear();
    notice_.clear();
    taken_name_.clear();
    retarget(track, slot);
    open_ = true;
    confirm_close_ = set_dirty_ = false;
    load_seq_ = preview_seq_ = 0;
    tab_ = QStringLiteral("files");
    files_.go(files_.folder());
    refresh_browser();
    refreshKits();
    refresh();
}

bool DrumKitController::close() {
    const bool dirty = set_dirty_ || review_->dirty();
    if (dirty && !confirm_close_) {
        confirm_close_ = true;
        say(w().unsaved_close);
        return false;
    }
    discard();
    open_ = false;
    set_dirty_ = false;
    refresh();
    return true;
}

void DrumKitController::reset() {
    start(-1, -1);
    open_ = false;
    emit closeRequested();
}

bool DrumKitController::isTrigger(int track, int slot) const {
    Target t;
    return hooks_.target && hooks_.target(track, slot, t) && t.plugin.find("drumtrigger") != std::string::npos;
}

void DrumKitController::setTab(const QString& tab) {
    tab_ = tab;
    confirm_close_ = false;
    if (tab == QLatin1String("kits")) refreshKits();
    refresh();
}

void DrumKitController::setName(const QString& name) {
    name_ = name.trimmed().toStdString();
    taken_name_.clear();
    refresh();
}

void DrumKitController::go(const QString& folder) {
    files_.go(folder.toStdString());
    if (hooks_.remember_folder) hooks_.remember_folder(files_.folder());
    refresh_browser();
}

void DrumKitController::up() {
    files_.up();
    if (hooks_.remember_folder) hooks_.remember_folder(files_.folder());
    refresh_browser();
}

void DrumKitController::addHit(const QString& path, const QString& drum) {
    std::string why;
    if (!set_.add(drum_of(drum), local_path(path), why)) return say(why);
    set_dirty_ = true;
    confirm_close_ = false;
    say({});
}

void DrumKitController::removeHit(const QString& drum, int index) {
    set_.remove(drum_of(drum), static_cast<std::size_t>(index));
    set_dirty_ = !set_.empty();
    refresh();
}

// --- playing ------------------------------------------------------------------

void DrumKitController::preview(const std::string& path) {
    if (hooks_.recording && hooks_.recording()) return say(w().recording);
    if (!hooks_.send || !hooks_.preview_available || !hooks_.preview_available()) return say(w().no_preview);
    api::LoopPreviewRequest request;
    request.path = path;
    preview_seq_ = hooks_.send(api::kCommandStartLoopPreview, api::encode_loop_preview_argument(request));
    playing_path_ = path;
    refresh();
}

void DrumKitController::playFile(const QString& path) { preview(local_path(path)); }

void DrumKitController::stopPlay() {
    playing_path_.clear();
    preview_seq_ = 0;
    if (hooks_.send) hooks_.send(api::kCommandStopLoopPreview, std::string());
    refresh();
}

bool DrumKitController::onPreviewReply(std::uint64_t seq, bool ok, const std::string& message) {
    if (seq == 0 || seq != preview_seq_) return false;
    preview_seq_ = 0;
    if (!ok) {
        playing_path_.clear();
        say(message.empty() ? std::string(w().no_preview) : message);
    }
    return true;
}

void DrumKitController::onPreviewEnded(const std::string& path) {
    if (path != playing_path_) return;
    playing_path_.clear();
    refresh();
}

// --- a song -------------------------------------------------------------------

void DrumKitController::setSource(const QString& path) {
    review_->set_source(local_path(path));
    confirm_close_ = false;
    notice_.clear();
    refresh();
}

void DrumKitController::setKind(const QString& kind) {
    drumkit::SourceKind k = drumkit::SourceKind::Mix;
    drumkit::kind_from_word(kind.toStdString(), k);
    review_->set_kind(k);
    refresh();
}

void DrumKitController::setRegion(const QString& from, const QString& to) {
    review_->set_region(from.toDouble(), to.toDouble());
    refresh();
}

void DrumKitController::analyze() {
    ui_drum_kit::KitRunner* r = runner(runner_);
    if (!r) return;
    std::string why;
    notice_.clear();
    if (!review_->analyze(*r, hooks_.work_dir, why)) return say(why);
    timer_.start();
    refresh();
}

void DrumKitController::stopRun() {
    if (runner_) runner_->cancel();
}

void DrumKitController::setDrum(const QString& drum) {
    review_->set_drum(drum_of(drum));
    refresh();
}

void DrumKitController::nextDrum() {
    review_->next_drum();
    refresh();
}

void DrumKitController::select(int id) {
    review_->select(static_cast<std::uint32_t>(id));
    refresh();
}

void DrumKitController::step(int delta) {
    review_->step(delta);
    refresh();
    playSelected();
}

void DrumKitController::accept() {
    if (review_->accept()) confirm_close_ = false;
    refresh();
}

void DrumKitController::reject() {
    if (review_->reject()) confirm_close_ = false;
    refresh();
}

void DrumKitController::resetHit() {
    review_->reset();
    refresh();
}

void DrumKitController::useSelected() {
    review_->use_selected();
    refresh();
}

void DrumKitController::setMode(const QString& drum, const QString& mode) {
    const PieceMode m = mode == QLatin1String("composite") ? PieceMode::Composite
                        : mode == QLatin1String("set") ? PieceMode::Set
                        : mode == QLatin1String("none") ? PieceMode::None : PieceMode::SingleHit;
    review_->set_mode(drum_of(drum), m);
    refresh();
}

void DrumKitController::undo() {
    review_->undo();
    refresh();
}

void DrumKitController::audition(const std::string& id) {
    ui_drum_kit::KitRunner* r = runner(audition_runner_);
    if (!r) return;
    r->cancel();
    std::string hits, why;
    if (!review_->write_hits(hooks_.work_dir, hits, why)) return say(why);
    audition_out_ = ui_drum_kit::new_clip_path(hooks_.work_dir);
    if (!r->start(ui_drum_kit::audition_args(hits, id, audition_out_), why)) {
        audition_out_.clear();
        return say(why);
    }
    timer_.start();
}

void DrumKitController::playSelected() {
    if (review_->selected() != 0) audition(std::to_string(review_->selected()));
}

void DrumKitController::playComposite() {
    audition(std::string("composite-") + drumkit::drum_word(review_->drum()));
}

void DrumKitController::playInSong() {
    const drumkit::Hit* h = review_->document().hit(review_->selected());
    if (!h) return;
    const std::string out = ui_drum_kit::new_clip_path(hooks_.work_dir);
    std::string why;
    if (!ui_drum_kit::write_song_clip(review_->document().source.path, h->onset_frame, 2.0, out, why))
        return say(why);
    preview(out);
}

void DrumKitController::poll_audition() {
    if (audition_out_.empty() || !audition_runner_) return;
    ui_drum_kit::RunOutcome out;
    if (!audition_runner_->poll(out)) return;
    const std::string path = std::exchange(audition_out_, {});
    if (out.kind == ui_drum_kit::RunOutcome::Kind::Done) preview(path);
    else if (out.kind == ui_drum_kit::RunOutcome::Kind::Failed) say(out.message);
}

void DrumKitController::poll() {
    poll_audition();
    if (runner_ && review_->poll(*runner_)) {
        if (!review_->failure().empty()) notice_ = review_->failure();
        if (review_->built()) {
            drumkit::DrumKit kit;
            std::string why;
            if (drumkit::read_kit(review_->kit_path(), kit, why)) store(kit, {});
            else say(why);
        }
        refresh();
    }
    if (!review_->busy() && audition_out_.empty()) timer_.stop();
}

std::unique_ptr<DrumKitController> attach_drum_kit(QQuickItem* root, DrumKitController::Hooks hooks,
                                                   DrumKitController::RunnerFactory runner) {
    auto c = std::make_unique<DrumKitController>(std::move(hooks), std::move(runner));
    if (root) root->setProperty("drumKits", QVariant::fromValue(static_cast<QObject*>(c.get())));
    return c;
}

}  // namespace sonora::ui
