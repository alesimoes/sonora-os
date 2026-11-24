// SPDX-License-Identifier: GPL-3.0-or-later
//
// ShellModel's Bounce Source (ADR-0263): mix.bounce with source= and each=.
// Header-only and included at the end of shell_model.h, as the stems are.
// Sent only when the engine announced "mix.bounce.source": against an engine
// without it the window offers Main alone and this refuses by name rather
// than sending words the engine would not know.
#pragma once

#include <algorithm>

#include "bounce_request.h"
#include "bounce_source_request.h"
#include "shell_model.h"
#include "sonora/api/bounce.h"
#include "sonora/api/bounce_source.h"

namespace sonora::ui {

inline bool ShellModel::bounceSourceAvailable() const {
    const auto& caps = engine_.info().capabilities;
    return std::find(caps.begin(), caps.end(), api::kCapabilityBounceSource) != caps.end();
}

inline bool ShellModel::bounceRangeAvailable() const {
    const auto& caps = engine_.info().capabilities;
    return std::find(caps.begin(), caps.end(), api::kCapabilityBounceRange) != caps.end();
}

inline bool ShellModel::bounceInsertsOffline() const {
    const auto& caps = engine_.info().capabilities;
    return std::find(caps.begin(), caps.end(), api::kCapabilityBounceOfflineInserts) != caps.end();
}

inline void ShellModel::startBounceFrom(bool real_time, const QString& file, int bits, int rate,
                                        const QString& dither, bool normalise, qreal target_lufs,
                                        const QString& name, int kbps, int vbr,
                                        const QString& source, const QVariantList& ids, bool each,
                                        qlonglong start, qlonglong end, qlonglong preroll) {
    holdBounceRefusal(QString());
    if (!bounceRunning()) bounce_is_stems_ = false;
    api::BounceOptions o = bounce_request(real_time, file, bits, rate, dither, kbps, vbr);
    o.normalise = normalise;
    o.target_lufs = static_cast<double>(target_lufs);
    o.name = name.trimmed().toStdString();
    apply_bounce_range(o, start, end, preroll, bounceRangeAvailable());
    if (!bounceRunning()) noteBounceStart(real_time, start, end, o.preroll > 0 ? preroll : 0);
    apply_bounce_source(o, source, ids, each);
    if (o.source.kind != api::BounceSourceKind::Main && !bounceSourceAvailable()) {
        holdBounceRefusal(QStringLiteral("This engine bounces the main mix only."));
        return;
    }
    CommandContext ctx;
    ctx.argument = bounceArgument(o, real_time);
    const RouteResult r = router_.invoke("mix.bounce", ctx);
    report(r);
    if (r.kind == RouteResult::Kind::Sent) {
        if (o.each && !bounceRunning()) bounce_is_stems_ = true;
    } else if (!r.message.empty()) {
        holdBounceRefusal(QString::fromStdString(r.message));
    }
}

}  // namespace sonora::ui
