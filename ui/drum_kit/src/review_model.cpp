// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_drum_kit/review_model.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <system_error>

namespace sonora::ui_drum_kit {
namespace fs = std::filesystem;
using drumkit::Drum;
using drumkit::HitState;
using drumkit::PieceMode;

namespace {

constexpr std::size_t kMaxUndo = 50;

std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

drumkit::Hit* find(drumkit::HitDoc& d, std::uint32_t id) {
    for (drumkit::Hit& h : d.hits)
        if (h.id == id) return &h;
    return nullptr;
}

}  // namespace

const char* state_name(ReviewState s) {
    switch (s) {
    case ReviewState::Empty: return "empty";
    case ReviewState::Analyzing: return "analyzing";
    case ReviewState::Reviewed: return "reviewed";
    case ReviewState::NoHits: return "nohits";
    case ReviewState::Building: return "building";
    case ReviewState::Failed: break;
    }
    return "failed";
}

void ReviewModel::set_source(const std::string& path) {
    if (busy()) return;
    source_ = path;
    state_ = ReviewState::Empty;
    doc_ = proposed_ = {};
    undo_.clear();
    failure_.clear();
    selected_ = 0;
    dirty_ = built_ = false;
}

bool ReviewModel::analyze(KitRunner& runner, const std::string& work_dir, std::string& error) {
    if (busy() || source_.empty()) {
        error = busy() ? "a run is going" : "no file chosen";
        return false;
    }
    std::error_code ec;
    fs::create_directories(work_dir, ec);
    hits_path_ = (fs::path(work_dir) / "found-hits.json").string();
    fs::remove(hits_path_, ec);
    failure_.clear();
    built_ = false;
    if (!runner.start(analyze_args({source_, kind_, from_s_, to_s_, work_dir, hits_path_}), error)) return false;
    state_ = ReviewState::Analyzing;
    return true;
}

bool ReviewModel::write_hits(const std::string& work_dir, std::string& path, std::string& error) const {
    std::string text;
    if (!drumkit::hit_doc_to_json(doc_, text, error)) return false;
    std::error_code ec;
    fs::create_directories(work_dir, ec);
    path = (fs::path(work_dir) / "chosen-hits.json").string();
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f << text;
    f.close();
    if (!f) error = "the choices could not be written";
    return static_cast<bool>(f);
}

bool ReviewModel::build(KitRunner& runner, const std::string& work_dir, const std::string& name, std::string& error) {
    if (busy() || !has_choice()) {
        error = busy() ? "a run is going" : "no hit is kept";
        return false;
    }
    if (!drumkit::check_hit_doc(doc_, error)) return false;
    std::string hits;
    if (!write_hits(work_dir, hits, error)) return false;
    kit_path_ = (fs::path(work_dir) / "built.askit").string();
    std::error_code ec;
    fs::remove(kit_path_, ec);
    failure_.clear();
    built_ = false;
    if (!runner.start(build_args(hits, name, kit_path_), error)) return false;
    state_ = ReviewState::Building;
    return true;
}

bool ReviewModel::poll(KitRunner& runner) {
    if (!busy()) return false;
    RunOutcome out;
    if (!runner.poll(out)) return false;
    const bool building = state_ == ReviewState::Building;
    if (out.kind == RunOutcome::Kind::Done) {
        if (building) {
            state_ = ReviewState::Reviewed;
            built_ = true;
        } else {
            take_document();
        }
        return true;
    }
    if (out.kind == RunOutcome::Kind::Failed) failure_ = out.message;
    // A build that did not end keeps the review as it was.
    state_ = building ? ReviewState::Reviewed
             : out.kind == RunOutcome::Kind::Failed ? ReviewState::Failed
             : doc_.hits.empty() ? ReviewState::Empty : ReviewState::Reviewed;
    return true;
}

void ReviewModel::take_document() {
    drumkit::HitDoc d;
    std::string why;
    if (!drumkit::hit_doc_from_json(read_file(hits_path_), d, why)) {
        failure_ = "the analyser's answer could not be read: " + why;
        state_ = ReviewState::Failed;
        return;
    }
    doc_ = proposed_ = std::move(d);
    undo_.clear();
    dirty_ = false;
    state_ = doc_.hits.empty() ? ReviewState::NoHits : ReviewState::Reviewed;
    const std::vector<Drum> searched = drums();
    drum_ = searched.front();
    for (const Drum d : searched) {
        if (std::none_of(doc_.hits.begin(), doc_.hits.end(), [d](const drumkit::Hit& h) { return h.drum == d; })) continue;
        drum_ = d;
        break;
    }
    selected_ = shown().empty() ? 0 : shown().front()->id;
}

std::vector<Drum> ReviewModel::drums() const {
    std::vector<Drum> out;
    for (const Drum d : drumkit::kAllDrums)
        if (drumkit::searched_for(doc_.source.kind, d)) out.push_back(d);
    return out;
}

void ReviewModel::next_drum() {
    const std::vector<Drum> list = drums();
    const auto at = std::find(list.begin(), list.end(), drum_);
    set_drum(at == list.end() || at + 1 == list.end() ? list.front() : *(at + 1));
}

void ReviewModel::set_drum(Drum d) {
    drum_ = d;
    selected_ = shown().empty() ? 0 : shown().front()->id;
}

std::vector<const drumkit::Hit*> ReviewModel::shown() const {
    std::vector<const drumkit::Hit*> out;
    for (const drumkit::Hit& h : doc_.hits)
        if (h.drum == drum_) out.push_back(&h);
    std::stable_sort(out.begin(), out.end(),
                     [](const drumkit::Hit* a, const drumkit::Hit* b) { return a->score > b->score; });
    return out;
}

void ReviewModel::select(std::uint32_t id) {
    if (const drumkit::Hit* h = doc_.hit(id); h && h->drum == drum_) selected_ = id;
}

void ReviewModel::step(int delta) {
    const auto list = shown();
    if (list.empty()) return;
    int at = 0;
    for (std::size_t i = 0; i < list.size(); ++i)
        if (list[i]->id == selected_) at = static_cast<int>(i);
    at = std::clamp(at + delta, 0, static_cast<int>(list.size()) - 1);
    selected_ = list[static_cast<std::size_t>(at)]->id;
}

void ReviewModel::remember() {
    if (undo_.size() == kMaxUndo) undo_.erase(undo_.begin());
    undo_.push_back(doc_);
    dirty_ = true;
}

// A choice must not name a hit that was just rejected.
void ReviewModel::repair_choices() {
    for (const Drum d : drumkit::kAllDrums) {
        drumkit::PieceChoice& c = doc_.choice(d);
        const drumkit::Hit* h = c.mode == PieceMode::SingleHit ? doc_.hit(c.hit_id) : nullptr;
        const bool set_empty =
            c.mode == PieceMode::Set && std::none_of(doc_.hits.begin(), doc_.hits.end(), [d](const drumkit::Hit& x) {
                return x.drum == d && drumkit::kept(x.state);
            });
        if ((c.mode == PieceMode::SingleHit && (!h || h->state == HitState::Rejected)) || set_empty)
            c = drumkit::default_choice(doc_, d);
    }
}

bool ReviewModel::set_state_of(std::uint32_t id, HitState s) {
    drumkit::Hit* h = find(doc_, id);
    if (!h || busy()) return false;
    remember();
    h = find(doc_, id);
    h->state = s;
    // The first hit kept of a drum becomes that drum.
    drumkit::PieceChoice& c = doc_.choice(h->drum);
    if (drumkit::kept(s) && c.mode == PieceMode::None) c = {PieceMode::SingleHit, id};
    repair_choices();
    return true;
}

bool ReviewModel::accept() {
    const bool done = set_state_of(selected_, HitState::Accepted);
    if (done) step(1);
    return done;
}

bool ReviewModel::reject() {
    const bool done = set_state_of(selected_, HitState::Rejected);
    if (done) step(1);
    return done;
}

bool ReviewModel::reset() {
    const drumkit::Hit* was = proposed_.hit(selected_);
    return was && set_state_of(selected_, was->state);
}

bool ReviewModel::use_selected() {
    const drumkit::Hit* h = doc_.hit(selected_);
    if (!h || busy()) return false;
    remember();
    find(doc_, selected_)->state = HitState::Accepted;
    doc_.choice(drum_) = {PieceMode::SingleHit, selected_};
    return true;
}

bool ReviewModel::set_mode(Drum drum, PieceMode mode) {
    if (busy()) return false;
    if (mode == PieceMode::SingleHit) return drum == drum_ && use_selected();
    if (mode == PieceMode::Composite && !doc_.composite(drum)) return false;
    if (mode == PieceMode::Set && std::none_of(doc_.hits.begin(), doc_.hits.end(), [drum](const drumkit::Hit& h) {
            return h.drum == drum && drumkit::kept(h.state);
        }))
        return false;
    remember();
    doc_.choice(drum) = {mode, 0};
    return true;
}

bool ReviewModel::undo() {
    if (undo_.empty() || busy()) return false;
    doc_ = std::move(undo_.back());
    undo_.pop_back();
    dirty_ = true;
    return true;
}

bool ReviewModel::has_choice() const {
    return std::any_of(std::begin(drumkit::kAllDrums), std::end(drumkit::kAllDrums),
                       [this](Drum d) { return doc_.choice(d).mode != PieceMode::None; });
}

}  // namespace sonora::ui_drum_kit
