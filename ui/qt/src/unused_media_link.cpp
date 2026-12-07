// SPDX-License-Identifier: GPL-3.0-or-later
#include "unused_media_link.h"

#include <QDateTime>
#include <QLocale>

#include "sonora/api/unused_media.h"

namespace sonora::ui {

QString media_size_text(uint64_t bytes) {
    return QLocale::c().formattedDataSize(static_cast<qint64>(bytes), 1, QLocale::DataSizeSIFormat);
}

QString media_date_text(uint64_t ms) {
    return QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(ms))
        .toString(QStringLiteral("yyyy-MM-dd HH:mm"));
}

QString media_files_text(uint64_t files) {
    return QString::number(files) + (files == 1 ? QStringLiteral(" file") : QStringLiteral(" files"));
}

QString media_refusal_text(const CommandOutcome& r, uint32_t* why) {
    api::UnusedMediaRefusalInfo info;
    std::string unread;
    if (why != nullptr) *why = 0;
    if (r.result == DispatchResult::Failed &&
        api::decode_unused_media_refusal(r.message, info, unread)) {
        if (why != nullptr) *why = static_cast<uint32_t>(info.reason);
        return QString::fromStdString(api::unused_media_refusal_words(info));
    }
    return QString::fromStdString(r.message.empty() ? std::string("The engine did not do it.")
                                                    : r.message);
}

}  // namespace sonora::ui
