// SPDX-License-Identifier: GPL-3.0-or-later
#include "unused_media_rows.h"

#include "unused_media_link.h"

namespace sonora::ui {

int UnusedMediaRows::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(entries_.size());
}

QVariant UnusedMediaRows::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= rowCount()) return {};
    const auto i = static_cast<std::size_t>(index.row());
    const api::UnusedMediaEntry& e = entries_[i];
    switch (role) {
        case PathRole: return QString::fromStdString(e.path);
        case KindRole: return QString::fromLatin1(api::unused_media_kind_name(e.kind));
        case SizeRole: return media_size_text(e.bytes);
        case DateRole: return media_date_text(e.last_modified_ms);
        case TickedRole: return static_cast<bool>(ticked_[i]);
        default: return {};
    }
}

QHash<int, QByteArray> UnusedMediaRows::roleNames() const {
    return {{PathRole, "path"}, {KindRole, "kind"}, {SizeRole, "sizeText"},
            {DateRole, "dateText"}, {TickedRole, "ticked"}};
}

void UnusedMediaRows::reset(std::vector<api::UnusedMediaEntry> entries) {
    beginResetModel();
    entries_ = std::move(entries);
    ticked_.assign(entries_.size(), true);
    ticked_count_ = static_cast<int>(entries_.size());
    ticked_bytes_ = 0;
    for (const api::UnusedMediaEntry& e : entries_) ticked_bytes_ += e.bytes;
    endResetModel();
}

void UnusedMediaRows::toggle(int row) {
    if (row < 0 || row >= rowCount()) return;
    const auto i = static_cast<std::size_t>(row);
    ticked_[i] = !ticked_[i];
    ticked_count_ += ticked_[i] ? 1 : -1;
    if (ticked_[i]) {
        ticked_bytes_ += entries_[i].bytes;
    } else {
        ticked_bytes_ -= entries_[i].bytes;
    }
    emit dataChanged(index(row), index(row), {TickedRole});
}

void UnusedMediaRows::setAll(bool ticked) {
    if (entries_.empty()) return;
    ticked_.assign(entries_.size(), ticked);
    ticked_count_ = ticked ? rowCount() : 0;
    ticked_bytes_ = 0;
    if (ticked) {
        for (const api::UnusedMediaEntry& e : entries_) ticked_bytes_ += e.bytes;
    }
    emit dataChanged(index(0), index(rowCount() - 1), {TickedRole});
}

std::vector<std::pair<uint64_t, uint64_t>> UnusedMediaRows::tickedRanges() const {
    std::vector<uint64_t> indices;
    for (std::size_t i = 0; i < ticked_.size(); ++i) {
        if (ticked_[i]) indices.push_back(i);
    }
    return api::unused_media_ranges(indices);
}

}  // namespace sonora::ui
