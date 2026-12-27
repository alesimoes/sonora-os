// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Fades dialog's commands: edit.fades asks (no argument) or applies
// ("<shape> <ms> <align>"), edit.fades_remove takes the fade away. A refusal
// is also held as a notice, because the dialog may be closed and the status
// line gone before it is read.
#include <QMetaObject>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <sstream>

#include "session_model.h"
#include "session_model_support.h"

namespace sonora::ui {

using namespace model;

namespace {

const char* shape_token(FadeShape s) {
    switch (s) {
        case FadeShape::Linear: return "linear";
        case FadeShape::EqualPower: return "equal_power";
        case FadeShape::SCurve: return "s_curve";
    }
    return "linear";
}

bool shape_of(const std::string& t, FadeShape& out) {
    for (const FadeShape s : {FadeShape::Linear, FadeShape::EqualPower, FadeShape::SCurve}) {
        if (t == shape_token(s)) {
            out = s;
            return true;
        }
    }
    return false;
}

bool align_of(const std::string& t, Align& out) {
    if (t == "pre") out = Align::Pre;
    else if (t == "post") out = Align::Post;
    else if (t == "centre") out = Align::Centre;
    else return false;
    return true;
}

const char* kind_token(FadeTarget::Kind k) {
    switch (k) {
        case FadeTarget::Kind::FadeIn: return "fade_in";
        case FadeTarget::Kind::FadeOut: return "fade_out";
        case FadeTarget::Kind::Crossfade: return "crossfade";
        case FadeTarget::Kind::Both: return "fade_both";
        case FadeTarget::Kind::None: break;
    }
    return "";
}

const char* align_token(Align a) {
    return a == Align::Pre ? "pre" : a == Align::Post ? "post" : "centre";
}

}  // namespace

double SessionModel::fadeGain(const QString& shape, double x) const {
    FadeShape s = FadeShape::Linear;
    shape_of(shape.toStdString(), s);
    return static_cast<double>(fade_gain(s, static_cast<float>(std::clamp(x, 0.0, 1.0))));
}

void SessionModel::installFadeCommands(CommandRegistry& /*local*/, const InstallSimple& simple) {
    using Why = std::string;
    const auto held = [this](bool ok, const Why& why) {
        if (!ok && !why.empty()) emit heldNotice(q(why));
        return ok;
    };
    simple("edit.fades", [this, held](const CommandContext& ctx, Why& why) {
        const double rate = static_cast<double>(ctl_.snapshot().settings.sample_rate);
        if (ctx.argument.empty()) {
            FadeTarget t;
            if (!held(ctl_.fade_target(t, why), why)) return false;
            emit fadesRequested(QString::fromLatin1(kind_token(t.kind)),
                                QString::fromLatin1(shape_token(t.shape)),
                                static_cast<double>(t.length) * 1000.0 / rate,
                                QString::fromLatin1(align_token(t.align)), t.existing);
            return true;
        }
        std::istringstream in(ctx.argument);
        std::string shape, align;
        double ms = 0;
        FadeSettings s;
        if (!(in >> shape >> ms >> align) || !shape_of(shape, s.shape) || !align_of(align, s.align) ||
            !std::isfinite(ms) || ms <= 0) {
            why = "the fade needs a shape, a length in milliseconds above zero and an alignment";
            return false;
        }
        s.length = static_cast<Frames>(std::llround(ms * rate / 1000.0));
        if (s.length < 1) {
            why = "that length is less than one frame";
            return false;
        }
        if (!ctl_.apply_fades(s, why)) return false;
        if (!why.empty()) {
            QMetaObject::invokeMethod(
                this, [this, said = q(why)]() { emit notice(said); }, Qt::QueuedConnection);
        }
        why.clear();
        return true;
    });
    simple("edit.fades_remove", [this, held](const CommandContext&, Why& why) {
        return held(ctl_.remove_fades(why), why);
    });
}

}  // namespace sonora::ui
