// SPDX-License-Identifier: GPL-3.0-or-later
//
// A song under review in the Drum Kit Maker: the source and its kind, the
// hit document the analyser wrote, the user's choices and their undo. Nothing
// is accepted for the user. Runs behind KitRunner, polled from the interface
// thread; Qt-free, not the audio thread.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "sonora/drumkit/hit_doc.h"
#include "sonora/ui_drum_kit/kit_runner.h"

namespace sonora::ui_drum_kit {

enum class ReviewState { Empty, Analyzing, Reviewed, NoHits, Building, Failed };
const char* state_name(ReviewState s);  // "empty", "analyzing", ...

class ReviewModel {
public:
    ReviewState state() const { return state_; }
    bool busy() const { return state_ == ReviewState::Analyzing || state_ == ReviewState::Building; }
    // The analyser's sentence, held until the next run or a new source.
    const std::string& failure() const { return failure_; }

    // A new source forgets the last analysis. Ignored while a run goes.
    void set_source(const std::string& path);
    const std::string& source() const { return source_; }
    void set_kind(drumkit::SourceKind k) { kind_ = k; }
    drumkit::SourceKind kind() const { return kind_; }
    void set_region(double from_s, double to_s) { from_s_ = from_s, to_s_ = to_s; }
    double from_s() const { return from_s_; }
    double to_s() const { return to_s_; }

    // --- runs ---------------------------------------------------------------
    // Fails (with `error`) without a source or with a run going.
    bool analyze(KitRunner& runner, const std::string& work_dir, std::string& error);
    // Writes the choices and asks for the kit at kit_path().
    bool build(KitRunner& runner, const std::string& work_dir, const std::string& name, std::string& error);
    // True once the run has ended.
    bool poll(KitRunner& runner);
    // Writes the document for an audition of what is on screen now.
    bool write_hits(const std::string& work_dir, std::string& path, std::string& error) const;
    const std::string& kit_path() const { return kit_path_; }
    // True after a build that ended well, until the next run.
    bool built() const { return built_; }

    // --- review ---------------------------------------------------------------
    const drumkit::HitDoc& document() const { return doc_; }
    drumkit::Drum drum() const { return drum_; }
    void set_drum(drumkit::Drum d);
    // What this source was searched for: kick and snare, or its one drum.
    std::vector<drumkit::Drum> drums() const;
    void next_drum();  // round those
    // The hits of the shown drum, best first.
    std::vector<const drumkit::Hit*> shown() const;
    std::uint32_t selected() const { return selected_; }
    void select(std::uint32_t id);
    void step(int delta);

    bool accept();  // the selected hit, then the next
    bool reject();
    bool reset();   // back to what the analyser proposed
    // The selected hit alone is this drum of the kit.
    bool use_selected();
    bool set_mode(drumkit::Drum drum, drumkit::PieceMode mode);
    bool undo();
    bool can_undo() const { return !undo_.empty(); }
    // Choices that no saved kit holds.
    bool dirty() const { return dirty_; }
    void mark_saved() { dirty_ = false; }
    // Something to make a kit of.
    bool has_choice() const;

private:
    bool set_state_of(std::uint32_t id, drumkit::HitState s);
    void remember();
    void repair_choices();
    void take_document();

    ReviewState state_ = ReviewState::Empty;
    std::string source_, failure_, hits_path_, kit_path_;
    drumkit::SourceKind kind_ = drumkit::SourceKind::Mix;
    double from_s_ = 0.0, to_s_ = 0.0;
    drumkit::HitDoc doc_, proposed_;
    std::vector<drumkit::HitDoc> undo_;
    drumkit::Drum drum_ = drumkit::Drum::Kick;
    std::uint32_t selected_ = 0;
    bool dirty_ = false, built_ = false;
};

}  // namespace sonora::ui_drum_kit
