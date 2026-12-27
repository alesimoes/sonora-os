// SPDX-License-Identifier: GPL-3.0-or-later
#include "track_filter_model.h"

#include <QVariantMap>
#include <algorithm>
#include <cmath>
#include <string>

#include "session_model.h"
#include "sonora/model/render_in_place.h"
#include "sonora/model/track_filters.h"

namespace sonora::ui {

namespace {

float lo(bool high) { return high ? model::kHpfMinHz : model::kLpfMinHz; }
float hi(bool high) { return high ? model::kHpfMaxHz : model::kLpfMaxHz; }

// "+3.5 dB", "0.0 dB", "-12.0 dB".
QString trim_text(float db) {
    return (db > 0.0f ? QStringLiteral("+") : QString()) +
           QString::number(static_cast<double>(db), 'f', 1) + QStringLiteral(" dB");
}

}  // namespace

TrackFilterModel::TrackFilterModel(SessionModel& session, QObject* parent)
    : QObject(parent), session_(session) {
    connect(&session_, &SessionModel::mixChanged, this, &TrackFilterModel::changed);
    connect(&session_, &SessionModel::sessionOpened, this, &TrackFilterModel::changed);
}

QVariantList TrackFilterModel::tracks() const {
    QVariantList out;
    const model::Snapshot& s = session_.controller().snapshot();
    for (const auto& t : s.edit->tracks) {
        const model::TrackMix* m = s.mix.find(t->id);
        const model::TrackFilters f = m != nullptr ? m->filters : model::TrackFilters{};
        QVariantMap row;
        row.insert(QStringLiteral("audio"), t->kind == model::TrackKind::Audio);
        row.insert(QStringLiteral("hpOn"), f.hp.enabled);
        row.insert(QStringLiteral("hpHz"), f.hp.freq_hz);
        row.insert(QStringLiteral("hpSteep"), f.hp.slope_db == model::kFilterSlopeSteep);
        row.insert(QStringLiteral("hpText"), hzText(f.hp.freq_hz));
        row.insert(QStringLiteral("lpOn"), f.lp.enabled);
        row.insert(QStringLiteral("lpHz"), f.lp.freq_hz);
        row.insert(QStringLiteral("lpSteep"), f.lp.slope_db == model::kFilterSlopeSteep);
        row.insert(QStringLiteral("lpText"), hzText(f.lp.freq_hz));
        const model::InputStage in = m != nullptr ? m->input_stage : model::InputStage{};
        row.insert(QStringLiteral("trimDb"), in.trim_db);
        row.insert(QStringLiteral("trimText"), trim_text(in.trim_db));
        row.insert(QStringLiteral("inverted"), in.invert);
        row.insert(QStringLiteral("frozen"), model::frozen_playlist(*t) != nullptr);
        out.push_back(row);
    }
    return out;
}

bool TrackFilterModel::toggle(int track, bool high) {
    std::string why;
    const bool ok = session_.controller().toggle_track_filter(track, high, why);
    return session_.reportEdit(ok, why);
}

bool TrackFilterModel::setHz(int track, bool high, qreal hz) {
    std::string why;
    model::TrackFilters f;
    if (!session_.controller().track_filters(track, f, why)) return session_.reportEdit(false, why);
    (high ? f.hp : f.lp).freq_hz = static_cast<float>(hz);
    const bool ok = session_.controller().set_track_filters(track, f, why);
    return session_.reportEdit(ok, why);
}

bool TrackFilterModel::setSteep(int track, bool high, bool steep) {
    std::string why;
    model::TrackFilters f;
    if (!session_.controller().track_filters(track, f, why)) return session_.reportEdit(false, why);
    (high ? f.hp : f.lp).slope_db = steep ? model::kFilterSlopeSteep : model::kFilterSlopeGentle;
    const bool ok = session_.controller().set_track_filters(track, f, why);
    return session_.reportEdit(ok, why);
}

bool TrackFilterModel::resetHz(int track, bool high) {
    return setHz(track, high, high ? model::kHpfDefaultHz : model::kLpfDefaultHz);
}

bool TrackFilterModel::setTrim(int track, qreal db) {
    std::string why;
    const bool ok = session_.controller().set_input_trim(track, static_cast<float>(db), why);
    return session_.reportEdit(ok, why);
}

bool TrackFilterModel::togglePolarity(int track) {
    std::string why;
    const bool ok = session_.controller().toggle_polarity(track, why);
    return session_.reportEdit(ok, why);
}

qreal TrackFilterModel::norm(bool high, qreal hz) const {
    const double a = std::log(lo(high)), b = std::log(hi(high));
    const double v = std::clamp(static_cast<double>(hz), double(lo(high)), double(hi(high)));
    return (std::log(v) - a) / (b - a);
}

qreal TrackFilterModel::hzAt(bool high, qreal n) const {
    const double a = std::log(lo(high)), b = std::log(hi(high));
    return std::exp(a + std::clamp(static_cast<double>(n), 0.0, 1.0) * (b - a));
}

QString TrackFilterModel::hzText(qreal hz) const {
    if (hz < 1000.0) return QString::number(qRound(hz)) + QStringLiteral(" Hz");
    return QString::number(hz / 1000.0, 'g', 3) + QStringLiteral(" kHz");
}

}  // namespace sonora::ui
