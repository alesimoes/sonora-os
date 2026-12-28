// SPDX-License-Identifier: GPL-3.0-or-later
#include "drum_kit_panel.h"

#include <QUrl>

#include "sonora/drumkit/kit_file.h"

namespace sonora::ui {
namespace {

constexpr const char* kSlot = "kit";

QVariantMap piece(const drumkit::PieceInfo& p) {
    return {{QStringLiteral("layers"), p.layers},
            // Alternatives per layer, as the panel words it.
            {QStringLiteral("takes"), p.layers == 0 ? 0u : p.samples / p.layers},
            {QStringLiteral("composite"), p.composite}};
}

}  // namespace

DrumKitPanel::DrumKitPanel(QObject* parent) : QObject(parent), folders_(drumkit::system_kit_folders()) {}

void DrumKitPanel::show(uint64_t insert, const void* stamp) {
    if (files_ != nullptr && insert != 0) {
        if (insert != insert_ || stamp != stamp_) {
            // Another insert, or the session moved under this one.
            read_path_.clear();
            files_->refresh(insert);
        } else {
            files_->request(insert);
        }
    }
    insert_ = insert;
    stamp_ = stamp;
    publish();
}

void DrumKitPanel::choose(const QString& path) {
    if (files_ == nullptr || insert_ == 0) return;
    const QString local = path.startsWith(QStringLiteral("file:")) ? QUrl(path).toLocalFile() : path;
    files_->choose(insert_, kSlot, local.toStdString());
    publish();
}

// `drum`, as the plugin's choices, keeps only the kits that hold that piece: a
// snare track is offered snares. A damaged kit stays listed, so it can be seen.
QVariantList DrumKitPanel::kits(int drum) const {
    QVariantList out;
    for (const drumkit::KitEntry& e : drumkit::list_kits(folders_)) {
        if (drum >= 0 && drum < static_cast<int>(std::size(drumkit::kAllDrums)) && e.problem.empty() &&
            e.info.piece(drumkit::kAllDrums[drum]).layers == 0)
            continue;
        const std::string name = e.problem.empty() ? e.info.name : e.path.substr(e.path.find_last_of('/') + 1);
        out << QVariantMap{{QStringLiteral("path"), QString::fromStdString(e.path)},
                           {QStringLiteral("name"), QString::fromStdString(name)},
                           {QStringLiteral("problem"), QString::fromStdString(e.problem)}};
    }
    return out;
}

void DrumKitPanel::describe(const std::string& path, QVariantMap& out) {
    if (path != read_path_) {
        read_path_ = path;
        read_.clear();
        drumkit::KitInfo info;
        std::string why;
        if (drumkit::read_kit_info(path, info, why)) {
            read_.insert(QStringLiteral("name"), QString::fromStdString(info.name));
            // In the order of the plugin's `drum` choices.
            QVariantList drums;
            for (const drumkit::Drum d : drumkit::kAllDrums) drums.push_back(piece(info.piece(d)));
            read_.insert(QStringLiteral("drums"), drums);
        } else {
            read_.insert(QStringLiteral("error"), QString::fromStdString(why));
        }
    }
    for (auto it = read_.cbegin(); it != read_.cend(); ++it) out.insert(it.key(), it.value());
}

void DrumKitPanel::publish() {
    QVariantMap out{{QStringLiteral("offered"), false}, {QStringLiteral("busy"), false},
                    {QStringLiteral("path"), QString()},  {QStringLiteral("name"), QString()},
                    {QStringLiteral("error"), QString()}};
    const api::PluginFileSlotInfo* slot =
        files_ != nullptr && insert_ != 0 ? files_->slot(insert_, kSlot) : nullptr;
    if (slot != nullptr) {
        out.insert(QStringLiteral("offered"), true);
        out.insert(QStringLiteral("busy"), files_->busy(insert_));
        out.insert(QStringLiteral("path"), QString::fromStdString(slot->path));
        if (!slot->path.empty()) describe(slot->path, out);
        // A file the engine just refused: the slot kept what it had.
        const std::string refused = files_->error(insert_);
        if (!refused.empty()) out.insert(QStringLiteral("error"), QString::fromStdString(refused));
    }
    if (out == view_) return;
    view_ = out;
    emit changed();
}

}  // namespace sonora::ui
