// SPDX-License-Identifier: GPL-3.0-or-later
#include "audio_output_controls.h"

#include <algorithm>

namespace sonora::ui {

void AudioOutputControls::on_devices(const api::AudioDeviceReport& report) {
    outputs_.clear();
    for (const api::AudioDeviceInfo& d : report.devices) {
        if (d.playback_channels > 0) outputs_.push_back(d.id);
    }
    emit changed();
}

void AudioOutputControls::on_report(const api::AudioOutputReport& report) {
    report_ = report;
    refusal_ = QString::fromStdString(report.refused);
    emit changed();
}

std::vector<std::string> AudioOutputControls::ids() const {
    std::vector<std::string> out{std::string(), api::kAudioOutputSystem};
    out.insert(out.end(), outputs_.begin(), outputs_.end());
    if (std::find(out.begin(), out.end(), report_.chosen) == out.end()) {
        out.push_back(report_.chosen);
    }
    return out;
}

QStringList AudioOutputControls::choices() const {
    QStringList out;
    for (const std::string& id : ids()) {
        if (id.empty()) {
            out.push_back(QStringLiteral("Automatic: the USB interface, else the system's output"));
            continue;
        }
        if (id == api::kAudioOutputSystem) {
            out.push_back(QStringLiteral("The system's output (follows the sound settings)"));
            continue;
        }
        const bool present = std::find(outputs_.begin(), outputs_.end(), id) != outputs_.end();
        out.push_back(QString::fromStdString(id) +
                      (present ? QString() : QStringLiteral("  (not connected)")));
    }
    return out;
}

int AudioOutputControls::chosenIndex() const {
    const std::vector<std::string> all = ids();
    return static_cast<int>(std::find(all.begin(), all.end(), report_.chosen) - all.begin());
}

bool AudioOutputControls::waiting() const {
    return !report_.chosen.empty() && report_.chosen != api::kAudioOutputSystem &&
           report_.current != report_.chosen;
}

QString AudioOutputControls::stateText() const {
    const QString now = QString::fromStdString(report_.current);
    if (waiting()) {
        const QString away =
            QString::fromStdString(report_.chosen) + QStringLiteral(" is not in use; ");
        return now.isEmpty() ? away + QStringLiteral("nothing is heard until it is back")
                             : away + QStringLiteral("playing through ") + now +
                                   QStringLiteral(" until it is back");
    }
    return now.isEmpty() ? QStringLiteral("The outputs are not connected to a device")
                         : QStringLiteral("Playing through ") + now;
}

bool AudioOutputControls::pick(int index) {
    const std::vector<std::string> all = ids();
    if (index < 0 || index >= static_cast<int>(all.size())) return false;
    refusal_.clear();
    bool sent = false;
    if (!available() || !send_) {
        refusal_ = QStringLiteral("This engine cannot change its output device from here.");
    } else if (send_(api::kCommandSelectAudioOutput, all[static_cast<std::size_t>(index)]) == 0) {
        refusal_ = QStringLiteral("The engine could not be asked to change the output device.");
    } else {
        sent = true;
    }
    emit changed();
    return sent;
}

}  // namespace sonora::ui
