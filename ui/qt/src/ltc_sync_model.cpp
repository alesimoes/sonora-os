// SPDX-License-Identifier: GPL-3.0-or-later
#include "ltc_sync_model.h"

namespace sonora::ui {
namespace {

// The settings the picks stand for on the wire: a chase names no output, a
// generator no input, off neither.
api::LtcSyncSettings as_sent(const api::LtcSyncSettings& picks) {
    api::LtcSyncSettings s;
    std::string why;
    if (!api::parse_ltc_sync(api::format_ltc_sync(picks), s, why)) return api::LtcSyncSettings{};
    return s;
}

}  // namespace

void LtcSyncModel::set_engine(bool implements_sync, uint32_t inputs, uint32_t outputs) {
    available_ = implements_sync;
    inputs_ = inputs;
    outputs_ = outputs;
    // A first chase reads the last input, a first generator the first output
    // past the monitor pair: where a timecode cable usually goes.
    if (picks_.input == 0 || picks_.input > inputs_) picks_.input = inputs_;
    if (picks_.output == 0 || picks_.output > outputs_) picks_.output = outputs_ >= 3 ? 3 : outputs_;
    emit changed();
}

void LtcSyncModel::on_event(const api::EngineEvent& event) {
    api::LtcSyncReport r;
    std::string why;
    if (!api::read_ltc_sync_event(event, r, why)) return;
    // The picks follow what the engine runs, keeping the other mode's port.
    if (!heard_ || r.settings != report_.settings) {
        picks_.mode = r.settings.mode;
        if (r.settings.mode != api::LtcSyncMode::Off) picks_.rate = r.settings.rate;
        if (r.settings.input != 0) picks_.input = r.settings.input;
        if (r.settings.output != 0) picks_.output = r.settings.output;
    }
    heard_ = true;
    report_ = std::move(r);
    refusal_ = QString::fromStdString(report_.reason);
    emit changed();
}

bool LtcSyncModel::apply() {
    if (!available_) {
        hold(QStringLiteral("this engine has no LTC sync"));
        return false;
    }
    if (!send_ || send_(argument()) == 0) {
        hold(QStringLiteral("the request could not be sent to the engine"));
        return false;
    }
    // The engine's answer, an LtcSync event, replaces the refusal or holds
    // a new one.
    return true;
}

void LtcSyncModel::revert() {
    picks_.mode = report_.settings.mode;
    if (report_.settings.mode != api::LtcSyncMode::Off) picks_.rate = report_.settings.rate;
    emit changed();
}

void LtcSyncModel::hold(const QString& why) {
    refusal_ = why;
    emit changed();
}

void LtcSyncModel::setOpen(bool on) {
    if (on == open_) return;
    open_ = on;
    emit openChanged();
}

QStringList LtcSyncModel::rates() const {
    QStringList out;
    for (uint32_t r = 0; r <= api::kLastLtcSyncRate; ++r) {
        out << QString::fromLatin1(api::ltc_rate_text(static_cast<api::LtcSyncRate>(r)));
    }
    return out;
}

void LtcSyncModel::setMode(int mode) {
    if (mode < 0 || mode > static_cast<int>(api::kLastLtcSyncMode) || mode == this->mode()) return;
    picks_.mode = static_cast<api::LtcSyncMode>(mode);
    emit changed();
}

void LtcSyncModel::setRate(int rate) {
    if (rate < 0 || rate > static_cast<int>(api::kLastLtcSyncRate) || rate == this->rate()) return;
    picks_.rate = static_cast<api::LtcSyncRate>(rate);
    emit changed();
}

void LtcSyncModel::setInput(int input) {
    if (input < 1 || static_cast<uint32_t>(input) > inputs_ || input == this->input()) return;
    picks_.input = static_cast<uint32_t>(input);
    emit changed();
}

void LtcSyncModel::setOutput(int output) {
    if (output < 1 || static_cast<uint32_t>(output) > outputs_ || output == this->output()) return;
    picks_.output = static_cast<uint32_t>(output);
    emit changed();
}

bool LtcSyncModel::edited() const { return as_sent(picks_) != report_.settings; }

QString LtcSyncModel::inForce() const {
    const api::LtcSyncSettings& s = report_.settings;
    const QString rate = QString::fromLatin1(api::ltc_rate_text(s.rate));
    switch (s.mode) {
        case api::LtcSyncMode::Off: return QStringLiteral("Off");
        case api::LtcSyncMode::Chase:
            return QStringLiteral("Chase %1 fps from in_%2").arg(rate).arg(s.input);
        case api::LtcSyncMode::Generate:
            return QStringLiteral("Generate %1 fps on out_%2").arg(rate).arg(s.output);
    }
    return QStringLiteral("Off");
}

QString LtcSyncModel::status() const {
    if (!heard_) return QStringLiteral("not reported yet");
    QString words = QString::fromLatin1(api::ltc_status_text(report_.status));
    if (!words.isEmpty()) words[0] = words[0].toUpper();
    return words;
}

QString LtcSyncModel::statusKind() const {
    switch (report_.status) {
        case api::LtcSyncStatus::Off: return QStringLiteral("off");
        case api::LtcSyncStatus::NoSignal: return QStringLiteral("nosignal");
        case api::LtcSyncStatus::Searching: return QStringLiteral("searching");
        case api::LtcSyncStatus::Locked: return QStringLiteral("locked");
        case api::LtcSyncStatus::FreeWheel: return QStringLiteral("freewheel");
        case api::LtcSyncStatus::Generating: return QStringLiteral("generating");
        case api::LtcSyncStatus::Idle: return QStringLiteral("idle");
    }
    return QStringLiteral("off");
}

QString LtcSyncModel::timecode() const {
    if (!report_.has_time) return QStringLiteral("--:--:--:--");
    return QString::fromStdString(api::format_ltc_time(report_.time, report_.settings.rate));
}

}  // namespace sonora::ui
