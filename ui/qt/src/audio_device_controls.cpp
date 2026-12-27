// SPDX-License-Identifier: GPL-3.0-or-later
#include "audio_device_controls.h"

namespace sonora::ui {

void AudioDeviceControls::on_report(const api::AudioDeviceReport& report) {
    const bool switched = reported_ && report.state == api::AudioDeviceState::Running &&
                          report.current != last_running_;
    if (report.state == api::AudioDeviceState::Running) last_running_ = report.current;
    report_ = report;
    reported_ = true;
    // The engine holds the last select's refusal until one moves the stream.
    refusal_ = QString::fromStdString(report.refused);
    // The pick follows the device in use; a refused one is not kept, since
    // the row shows what the engine records from.
    selected_ = currentIndex();
    emit changed();
    if (switched) emit deviceSwitched();
}

int AudioDeviceControls::captureChannels() const {
    const int i = currentIndex();
    return i < 0 ? 0 : static_cast<int>(report_.devices[static_cast<std::size_t>(i)].capture_channels);
}

void AudioDeviceControls::reset() {
    report_ = api::AudioDeviceReport{};
    reported_ = false;
    selected_ = -1;
    last_running_.clear();
    refusal_.clear();
    emit changed();
}

void AudioDeviceControls::choose(int index) {
    if (index < 0 || index >= static_cast<int>(report_.devices.size()) || index == selected_) return;
    selected_ = index;
    emit changed();
}

bool AudioDeviceControls::send(const char* command, const std::string& argument, const char* what) {
    if (!available() || !send_) {
        refusal_ = QStringLiteral("This engine cannot change its audio device from here.");
        emit changed();
        return false;
    }
    if (send_(command, argument) == 0) {
        refusal_ = QStringLiteral("The engine could not be asked to %1.").arg(QLatin1String(what));
        emit changed();
        return false;
    }
    return true;
}

bool AudioDeviceControls::refresh() {
    return send(api::kCommandListAudioDevices, std::string(), "list its audio devices");
}

bool AudioDeviceControls::apply() {
    if (!canApply()) return false;
    const std::string& id = report_.devices[static_cast<std::size_t>(selected_)].id;
    // The choice is the operator's next one: the old refusal goes.
    refusal_.clear();
    emit changed();
    return send(api::kCommandSelectAudioDevice, id, "change the audio device");
}

QString AudioDeviceControls::stateText() const {
    if (!reported_) return available() ? QStringLiteral("Waiting for the engine's devices") : QString();
    if (report_.state == api::AudioDeviceState::None) {
        return QStringLiteral("No audio device: ") + QString::fromStdString(report_.reason);
    }
    QString text = QString::fromStdString(report_.current) + QStringLiteral(", ") +
                   QString::number(report_.sample_rate) + QStringLiteral(" Hz");
    if (report_.buffer_frames != 0) {
        text += QStringLiteral(", ") + QString::number(report_.buffer_frames) +
                QStringLiteral(" frames");
    }
    return text;
}

QStringList AudioDeviceControls::devices() const {
    QStringList out;
    for (const api::AudioDeviceInfo& d : report_.devices) {
        QString line = QString::fromStdString(d.id) + QStringLiteral("  (") +
                       QString::number(d.capture_channels) + QStringLiteral(" in / ") +
                       QString::number(d.playback_channels) + QStringLiteral(" out");
        if (d.usb) line += QStringLiteral(", USB");
        line += QStringLiteral(")");
        out.push_back(line);
    }
    return out;
}

int AudioDeviceControls::currentIndex() const {
    if (report_.state != api::AudioDeviceState::Running) return -1;
    for (std::size_t i = 0; i < report_.devices.size(); ++i) {
        if (report_.devices[i].id == report_.current) return static_cast<int>(i);
    }
    return -1;
}

bool AudioDeviceControls::canApply() const {
    if (!reported_ || selected_ < 0 || selected_ >= static_cast<int>(report_.devices.size())) return false;
    if (report_.devices[static_cast<std::size_t>(selected_)].capture_channels == 0) return false;
    return selected_ != currentIndex();
}

}  // namespace sonora::ui
