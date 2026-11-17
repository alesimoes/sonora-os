// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Bounce window's Source choice as mix.bounce's source= and each= words
// (ADR-0263, bounce_source.h). Kept beside bounce_request.h so the window and
// the tests spell a source one way.
#pragma once

#include <QString>
#include <QVariantList>

#include "sonora/api/bounce.h"

namespace sonora::ui {

// `kind` is main, output or tracks; `ids` are output ids or track ids. A
// word the window does not offer is Main, never a guess at another source.
inline void apply_bounce_source(api::BounceOptions& o, const QString& kind, const QVariantList& ids,
                                bool each) {
    o.source = api::BounceSource{};
    o.each = false;
    if (kind != QStringLiteral("output") && kind != QStringLiteral("tracks")) return;
    o.source.kind = kind == QStringLiteral("output") ? api::BounceSourceKind::Output
                                                     : api::BounceSourceKind::Tracks;
    for (const QVariant& id : ids) o.source.ids.push_back(id.toULongLong());
    o.each = each;
}

}  // namespace sonora::ui
