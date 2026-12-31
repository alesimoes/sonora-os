// SPDX-License-Identifier: GPL-3.0-or-later
#include "loudness/balance_model.h"

#include <QUrl>
#include <QVariantMap>
#include <cmath>

namespace sonora::ui {

namespace {

constexpr int kPollMs = 100;

QVariantList list_of(const spectral_match::Curve& curve) {
    QVariantList out;
    out.reserve(static_cast<int>(curve.size()));
    for (const double v : curve) out << v;
    return out;
}

QString hz_text(double hz) {
    return hz < 1000.0 ? QStringLiteral("%1 Hz").arg(std::lround(hz))
                       : QStringLiteral("%1 kHz").arg(hz / 1000.0, 0, 'f', 1);
}

QString db_text(double db) {
    return (db >= 0 ? QStringLiteral("+") : QString()) + QString::number(db, 'f', 1) + QStringLiteral(" dB");
}

}  // namespace

BalanceModel::BalanceModel(Hooks hooks, ReferenceLibrary& library, ReferenceSession& session,
                           QObject* parent)
    : QObject(parent), hooks_(std::move(hooks)), library_(library), session_(session) {
    poll_.setInterval(kPollMs);
    connect(&poll_, &QTimer::timeout, this, &BalanceModel::poll);
}

void BalanceModel::setActive(bool on) {
    if (on == active_) return;
    active_ = on;
    if (hooks_.engine_alive()) send(hooks_.send_enabled(on));
    emit activeChanged();
    refresh();
}

void BalanceModel::onEngineAlive(bool alive) {
    // What the old engine measured is gone with it.
    history_.clear();
    if (alive && active_) send(hooks_.send_enabled(true));
    refresh();
}

bool BalanceModel::send(uint64_t seq) {
    if (seq == 0) hold(QStringLiteral("The engine could not be reached."));
    return seq != 0;
}

void BalanceModel::setViewMode(int mode) {
    if (mode == session_.view()) return;
    session_.set_view(mode);
    emit viewModeChanged();
    emit noticeChanged();
}

void BalanceModel::setLast10(bool on) {
    if (on == last10_) return;
    last10_ = on;
    refresh();
}

bool BalanceModel::add(const QString& path) {
    const QString local = path.startsWith(QStringLiteral("file:")) ? QUrl(path).toLocalFile() : path.trimmed();
    std::string why;
    if (!library_.add(local.toStdString(), why)) {
        hold(QString::fromStdString(why));
        return false;
    }
    own_notice_.clear();
    poll_.start();
    listChanged();
    return true;
}

void BalanceModel::remove(int index) {
    if (index >= 0 && library_.remove(static_cast<std::size_t>(index))) listChanged();
}

void BalanceModel::setEnabled(int index, bool enabled) {
    if (index >= 0 && library_.set_enabled(static_cast<std::size_t>(index), enabled)) listChanged();
}

void BalanceModel::reset() {
    if (send(hooks_.send_reset())) history_.clear();
    refresh();
}

void BalanceModel::poll() {
    if (library_.poll()) listChanged();
    if (!library_.pending()) poll_.stop();
}

void BalanceModel::listChanged() {
    session_.changed();
    emit referencesChanged();
    emit noticeChanged();
    refresh();
}

void BalanceModel::sessionChanged() {
    if (library_.pending()) poll_.start();
    emit viewModeChanged();
    emit referencesChanged();
    emit noticeChanged();
    refresh();
}

void BalanceModel::sessionOpened(const QString& folder) {
    history_.clear();
    own_notice_.clear();
    session_.opened(folder.toStdString());
    sessionChanged();
}

void BalanceModel::sessionSavedAs(const QString& folder) {
    session_.saved_as(folder.toStdString());
    sessionChanged();
}

void BalanceModel::engineFolderChanged(const QString& folder) {
    session_.engine_folder(folder.toStdString());
    sessionChanged();
}

void BalanceModel::onSpectra(const api::BalanceSpectra& spectra) {
    history_.push(spectra);
    if (active_) refresh();
}

void BalanceModel::onCommandReply(bool ok, const std::string& message) {
    if (!ok) hold(QString::fromStdString(message));
}

void BalanceModel::refresh() {
    span_ = last10_ ? history_.recent(hooks_.sample_rate()) : history_.average();
    comparison_ = compare_balance(span_, library_.enabled_curves());
    regions_.clear();
    if (comparison_.has_mix && comparison_.has_reference) {
        for (const spectral_match::Region& r : spectral_match::find_regions(comparison_.difference.db)) {
            QVariantMap m;
            m[QStringLiteral("first")] = static_cast<int>(r.first);
            m[QStringLiteral("last")] = static_cast<int>(r.last);
            m[QStringLiteral("peak")] = static_cast<int>(r.peak);
            m[QStringLiteral("peakHz")] = spectral_match::curve_hz(r.peak);
            m[QStringLiteral("peakDb")] = r.peak_db;
            m[QStringLiteral("label")] = hz_text(spectral_match::curve_hz(r.peak)) + QLatin1Char(' ') + db_text(r.peak_db);
            const RegionOwner owner = name_region(r, span_, hooks_.source_info);
            m[QStringLiteral("owner")] = QString::fromStdString(owner.text);
            m[QStringLiteral("colour")] = owner.colour;
            regions_ << m;
        }
    }
    shares_.clear();
    for (const ShareSlice& slice : stack_shares(span_, hooks_.source_info)) {
        QVariantMap m;
        m[QStringLiteral("name")] = QString::fromStdString(slice.name);
        m[QStringLiteral("colour")] = slice.colour;
        m[QStringLiteral("share")] = list_of(slice.share);
        shares_ << m;
    }
    emit changed();
}

QVariantList BalanceModel::references() const {
    QVariantList rows;
    for (const ReferenceEntry& e : library_.entries()) {
        QVariantMap row;
        row[QStringLiteral("name")] = QString::fromStdString(e.name);
        const int seconds = static_cast<int>(e.length_s);
        row[QStringLiteral("length")] = e.has_curve()
            ? QStringLiteral("%1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, QLatin1Char('0'))
            : QString();
        row[QStringLiteral("enabled")] = e.enabled;
        QString note;
        switch (e.status) {
            case ReferenceEntry::Status::Analysing: note = QStringLiteral("analysing"); break;
            case ReferenceEntry::Status::Missing: note = QStringLiteral("file not found: stored curve"); break;
            case ReferenceEntry::Status::Refused: note = QString::fromStdString(e.error); break;
            case ReferenceEntry::Status::Ok: break;
        }
        row[QStringLiteral("note")] = note;
        row[QStringLiteral("bad")] = e.status == ReferenceEntry::Status::Refused;
        rows << row;
    }
    return rows;
}

QVariantList BalanceModel::mixDb() const {
    return comparison_.has_mix ? list_of(comparison_.mix_db) : QVariantList();
}

QVariantList BalanceModel::referenceDb() const {
    return comparison_.has_reference ? list_of(comparison_.reference_db) : QVariantList();
}

QVariantList BalanceModel::differenceDb() const {
    return comparison_.has_mix && comparison_.has_reference ? list_of(comparison_.difference.db) : QVariantList();
}

QString BalanceModel::matchedText() const {
    if (!comparison_.has_mix || !comparison_.has_reference) return QString();
    return QStringLiteral("level matched: the mix was %1 against the references")
        .arg(db_text(comparison_.difference.matched_db));
}

QString BalanceModel::stateText() const {
    if (!hooks_.engine_alive()) return QStringLiteral("The engine is offline.");
    QStringList said;
    if (!comparison_.has_reference) said << QStringLiteral("No reference: add a finished song to compare with.");
    switch (history_.state()) {
        case api::BalanceState::PausedRecording: said << QStringLiteral("Paused while recording."); break;
        case api::BalanceState::PausedSolo: said << QStringLiteral("Paused: a track or bus is soloed."); break;
        case api::BalanceState::Stopped:
            said << (comparison_.has_mix ? QStringLiteral("Paused: the transport is stopped.")
                                         : QStringLiteral("Nothing played yet: press play."));
            break;
        case api::BalanceState::Running:
            if (!comparison_.has_mix) said << QStringLiteral("Listening.");
            break;
        case api::BalanceState::TooManySources:
            said << QStringLiteral("More than 31 sources feed the Master, so no bus is named: route tracks into buses.");
            break;
    }
    if (history_.dropped_blocks() > 0) {
        said << QStringLiteral("%1 audio blocks were not measured.").arg(history_.dropped_blocks());
    }
    return said.join(QLatin1Char(' '));
}

QString BalanceModel::notice() const {
    return !own_notice_.isEmpty() ? own_notice_ : QString::fromStdString(session_.problem());
}

void BalanceModel::hold(const QString& why) {
    own_notice_ = why;
    emit noticeChanged();
}

void BalanceModel::clearNotice() {
    own_notice_.clear();
    emit noticeChanged();
}

}  // namespace sonora::ui
