// SPDX-License-Identifier: GPL-3.0-or-later
//
// The preview list of Remove Unused Audio: up to 10000 files, so a list
// model and not a QVariantList, which a tick would rebuild row by row.
#pragma once

#include <QAbstractListModel>
#include <cstdint>
#include <utility>
#include <vector>

#include "sonora/api/unused_media.h"

namespace sonora::ui {

class UnusedMediaRows : public QAbstractListModel {
    Q_OBJECT

public:
    enum Role { PathRole = Qt::UserRole + 1, KindRole, SizeRole, DateRole, TickedRole };
    using QAbstractListModel::QAbstractListModel;

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // Everything listed starts ticked.
    void reset(std::vector<api::UnusedMediaEntry> entries);
    void toggle(int row);
    void setAll(bool ticked);

    int tickedCount() const { return ticked_count_; }
    uint64_t tickedBytes() const { return ticked_bytes_; }
    // The ticked rows as the ranges a remove names.
    std::vector<std::pair<uint64_t, uint64_t>> tickedRanges() const;

private:
    std::vector<api::UnusedMediaEntry> entries_;
    std::vector<bool> ticked_;
    int ticked_count_ = 0;
    uint64_t ticked_bytes_ = 0;
};

}  // namespace sonora::ui
