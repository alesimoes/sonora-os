// SPDX-License-Identifier: GPL-3.0-or-later
// What the window's QML reads (drum_kit_controller.h).
#include "drum_kit_controller.h"

#include <cmath>
#include <cstdio>
#include <filesystem>

namespace sonora::ui {

namespace {

using drumkit::Drum;
using drumkit::HitState;
using drumkit::PieceMode;

QString q(const std::string& s) { return QString::fromStdString(s); }

QString file_name(const std::string& path) {
    return q(std::filesystem::path(path).filename().string());
}

const char* mode_word(PieceMode m) {
    switch (m) {
    case PieceMode::SingleHit: return "single";
    case PieceMode::Composite: return "composite";
    case PieceMode::Set: return "set";
    case PieceMode::None: break;
    }
    return "none";
}

const char* state_word(HitState s) {
    switch (s) {
    case HitState::Suggested: return "suggested";
    case HitState::Accepted: return "accepted";
    case HitState::Rejected: return "rejected";
    case HitState::None: break;
    }
    return "found";
}

const char* kind_word(drumkit::SourceKind k) {
    switch (k) {
    case drumkit::SourceKind::Drums: return "drums";
    case drumkit::SourceKind::Kick: return "kick";
    case drumkit::SourceKind::Snare: return "snare";
    case drumkit::SourceKind::Mix: break;
    }
    return "mix";
}

QVariantList file_rows(const std::vector<std::string>& files) {
    QVariantList out;
    for (const std::string& f : files)
        out.push_back(QVariantMap{{QStringLiteral("name"), file_name(f)}, {QStringLiteral("path"), q(f)}});
    return out;
}

}  // namespace

void DrumKitController::refresh_browser() {
    QVariantList entries, places;
    for (const auto& e : files_.entries())
        entries.push_back(QVariantMap{{QStringLiteral("name"), q(e.name)},
                                      {QStringLiteral("path"), q(e.path)},
                                      {QStringLiteral("folder"), e.folder}});
    for (const auto& p : ui_drum_kit::AudioBrowser::places())
        places.push_back(QVariantMap{{QStringLiteral("name"), q(p.name)}, {QStringLiteral("path"), q(p.path)}});
    browser_view_ = QVariantMap{{QStringLiteral("folder"), q(files_.folder())},
                                {QStringLiteral("entries"), entries},
                                {QStringLiteral("places"), places}};
    emit browserChanged();
}

void DrumKitController::refresh_hits() {
    hits_.clear();
    const drumkit::HitDoc& doc = review_->document();
    const drumkit::PieceChoice& choice = doc.choice(review_->drum());
    for (const drumkit::Hit* h : review_->shown()) {
        std::string reasons;
        for (const drumkit::Reason& r : h->reasons)
            reasons += (reasons.empty() ? "" : "; ") + ui_drum_kit::reason_text(hooks_.portuguese, r);
        const double s = doc.source.rate > 0 ? static_cast<double>(h->onset_frame) / doc.source.rate : 0.0;
        char at[32];
        std::snprintf(at, sizeof at, "%d:%04.1f", static_cast<int>(s) / 60, std::fmod(s, 60.0));
        hits_.push_back(QVariantMap{
            {QStringLiteral("id"), static_cast<int>(h->id)},
            {QStringLiteral("score"), static_cast<int>(std::lround(h->score))},
            {QStringLiteral("verdict"), QString::fromUtf8(ui_drum_kit::verdict_text(w(), h->verdict).c_str())},
            {QStringLiteral("time"), QString::fromLatin1(at)},
            {QStringLiteral("reasons"), QString::fromUtf8(reasons.c_str())},
            {QStringLiteral("state"), QString::fromLatin1(state_word(h->state))},
            {QStringLiteral("inKit"), choice.mode == PieceMode::SingleHit && choice.hit_id == h->id},
            {QStringLiteral("selected"), h->id == review_->selected()}});
    }
}

void DrumKitController::refresh() {
    refresh_hits();
    const drumkit::HitDoc& doc = review_->document();
    const drumkit::Hit* sel = doc.hit(review_->selected());
    QString detail;
    if (sel) {
        const auto& m = sel->measures;
        detail = QStringLiteral("%1 ms free, rest %2 dB, cymbals %3 dB, flat top %4")
                     .arg(std::lround(m.free_ms))
                     .arg(std::lround(m.other_db))
                     .arg(std::lround(m.cymbal_db))
                     .arg(m.clipped_run);
    }
    QString separator;
    if (doc.separation.used) separator = q(doc.separation.model + " (" + doc.separation.licence_label + ")");
    view_ = QVariantMap{
        {QStringLiteral("tab"), tab_},
        {QStringLiteral("name"), QString::fromStdString(name_)},
        {QStringLiteral("notice"), QString::fromUtf8(notice_.c_str())},
        {QStringLiteral("nameTaken"), !taken_name_.empty() && taken_name_ == name_},
        {QStringLiteral("playing"), !playing_path_.empty()},
        {QStringLiteral("canLoad"), target_.insert != 0},
        {QStringLiteral("target"), q(target_.name)},
        {QStringLiteral("kickFiles"), file_rows(set_.files(Drum::Kick))},
        {QStringLiteral("snareFiles"), file_rows(set_.files(Drum::Snare))},
        {QStringLiteral("state"), QString::fromLatin1(ui_drum_kit::state_name(review_->state()))},
        {QStringLiteral("busy"), review_->busy()},
        {QStringLiteral("source"), file_name(review_->source())},
        {QStringLiteral("kind"), QString::fromLatin1(kind_word(review_->kind()))},
        {QStringLiteral("separator"), separator},
        {QStringLiteral("drum"), review_->drum() == Drum::Kick ? QStringLiteral("kick") : QStringLiteral("snare")},
        {QStringLiteral("detail"), detail},
        {QStringLiteral("hasSelection"), sel != nullptr},
        {QStringLiteral("hasComposite"), doc.composite(review_->drum()) != nullptr},
        {QStringLiteral("mode"), QString::fromLatin1(mode_word(doc.choice(review_->drum()).mode))},
        {QStringLiteral("canUndo"), review_->can_undo()},
        {QStringLiteral("canSave"), tab_ == QLatin1String("song") ? review_->has_choice() && !review_->busy()
                                                                  : !set_.empty()}};
    emit changed();
}

}  // namespace sonora::ui
