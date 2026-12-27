// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Pitch panel's timing row and its audition (ADR-0398): what the notes can
// be aligned to, the proposals, and the phrase played before Apply.
#include <memory>

#include "pitch_panel_controller.h"
#include "sonora/ui_pitch/phrase.h"

namespace sonora::ui {

void PitchPanelController::connectTiming() {
    QQuickItem* p = panel_;
    connect(p, SIGNAL(alignChosen(int)), this, SLOT(onAlignChosen(int)));
    connect(p, SIGNAL(alignClicked()), this, SLOT(onAlign()));
    connect(p, SIGNAL(proposalToggled(int)), this, SLOT(onProposalToggled(int)));
    connect(p, SIGNAL(acceptTimingClicked()), this, SLOT(onAcceptTiming()));
    connect(p, SIGNAL(dropProposalsClicked()), this, SLOT(onDropProposals()));
    connect(p, SIGNAL(timingAmountMoved(qreal)), this, SLOT(onTimingAmount(qreal)));
    connect(p, SIGNAL(listenClicked(bool)), this, SLOT(onListen(bool)));
    connect(p, SIGNAL(foundKeyClicked()), this, SLOT(onFoundKey()));
    connect(p, SIGNAL(redoEditClicked()), this, SLOT(onRedoEdit()));
}

// The choices belong to the region being edited, so they are read once its
// notes are in.
void PitchPanelController::readAlignChoices() {
    aligns_ = host_.align ? host_.align(model_.region()) : std::vector<AlignChoice>();
    align_index_ = aligns_.size() > 1 ? 1 : 0;  // eighths
    beats_ = host_.beats ? host_.beats(model_.region()) : std::vector<uint64_t>();
}

void PitchPanelController::showTiming() {
    QStringList names;
    for (const AlignChoice& c : aligns_) names << QString::fromStdString(c.name);
    panel_->setProperty("alignNames", names);
    panel_->setProperty("alignIndex", align_index_);
    panel_->setProperty("canListen", bool(host_.listen));
    const ui_pitch::PitchViewport v = model_.dragging() ? drag_view_ : viewport();
    QVariantList lines;
    for (const uint64_t b : beats_) {
        if (b >= v.frame_from && b <= v.frame_to) lines << ui_pitch::x_of_frame(v, double(b));
    }
    panel_->setProperty("beatLines", lines);
}

void PitchPanelController::onAlignChosen(int index) {
    if (index < 0 || index >= int(aligns_.size())) return;
    align_index_ = index;
    model_.drop_proposals();
    refresh();
}

void PitchPanelController::onAlign() {
    if (align_index_ < 0 || align_index_ >= int(aligns_.size())) {
        edit([&](std::string& why) {
            why = "pitch: there is no tempo grid or track to align to here";
            return false;
        });
        return;
    }
    struct Found {
        std::vector<uint64_t> places;
        std::string why;
        bool ok = false;
    };
    auto found = std::make_shared<Found>();
    const AlignChoice choice = aligns_[std::size_t(align_index_)];
    runner_([found, find = choice.find] { found->ok = find(found->places, found->why); },
            [this, found, choice, generation = generation_] {
                if (generation != generation_) return;
                edit([&](std::string& why) {
                    if (found->ok) {
                        return model_.propose_timing(found->places, choice.reach_ms, choice.name, why);
                    }
                    why = "pitch: " + choice.name + " could not be read: " + found->why;
                    return false;
                });
            });
}

void PitchPanelController::onProposalToggled(int note) {
    model_.toggle_proposal(note);
    refresh();
}

void PitchPanelController::onAcceptTiming() {
    edit([&](std::string& why) { return model_.accept_timing(why); });
}

void PitchPanelController::onDropProposals() {
    model_.drop_proposals();
    refresh();
}

void PitchPanelController::onTimingAmount(qreal percent) {
    edit([&](std::string& why) { return model_.set_timing_amount(percent, why); });
}

void PitchPanelController::onFoundKey() {
    edit([&](std::string& why) { return model_.use_found_key(why); });
}

void PitchPanelController::onRedoEdit() { redoEdit(); }

void PitchPanelController::onListen(bool sung) {
    if (!host_.listen || !model_.is_open() || !mono_) return;
    if (!sung && !model_.preview_problem().empty()) {
        edit([&](std::string& why) {
            why = model_.preview_problem();
            return false;
        });
        return;
    }
    struct Heard {
        ui_pitch::Phrase phrase;
        std::vector<float> out;
        std::string why;
        bool ok = false;
    };
    auto heard = std::make_shared<Heard>();
    heard->phrase = ui_pitch::phrase_to_play(model_, time_, sung, mono_);
    const uint64_t ticket = ++listen_ticket_;
    runner_([heard] { heard->ok = ui_pitch::render(heard->phrase, heard->out, heard->why); },
            [this, heard, ticket] {
                // Another phrase, another region or Stop came first.
                if (ticket != listen_ticket_) return;
                edit([&](std::string& why) {
                    why = heard->why;
                    return heard->ok &&
                           host_.listen(heard->out, heard->phrase.analysis.contour.rate, why);
                });
            });
}

void PitchPanelController::listenRefused(const std::string& why) {
    if (panel_ == nullptr || !panel_->isVisible()) return;
    refusal_ = why;
    refresh();
}

void PitchPanelController::engineLost() {
    model_.engine_lost();
    refresh();
}

}  // namespace sonora::ui
