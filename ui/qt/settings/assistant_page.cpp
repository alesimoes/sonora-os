// SPDX-License-Identifier: GPL-3.0-or-later
#include "assistant_page.h"

#include <utility>

#include "sonora/assistant/settings.h"

namespace sonora::ui {

AssistantSettingsModel::AssistantSettingsModel(Hooks hooks, AssistantRunner& runner,
                                               FeaturesSource& features, QObject* parent)
    : QObject(parent), hooks_(std::move(hooks)), runner_(runner), features_(features) {}

QString AssistantSettingsModel::switchLabel() {
    // Insert names are in the bundle, so the label says so (open question 7).
    return QStringLiteral(
        "Use Claude (sends track and insert names and measurements, never audio)");
}

void AssistantSettingsModel::setEnabled(bool on) {
    if (on == enabled()) return;
    runner_.prefs().set_enabled(on);
    emit changed();
}

QString AssistantSettingsModel::offLine() const {
    return enabled() ? QString()
                     : QString::fromUtf8(assistant::unavailable_text(
                           assistant::Unavailable::SwitchedOff));
}

QString AssistantSettingsModel::modelName() const {
    return QString::fromStdString(runner_.prefs().model());
}

void AssistantSettingsModel::setModelName(const QString& name) {
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty() || static_cast<std::size_t>(trimmed.size()) > kMaxModelNameChars) {
        model_refusal_ = QStringLiteral("The model name is 1 to 64 characters.");
        emit changed();
        return;
    }
    model_refusal_.clear();
    runner_.prefs().set_model(trimmed.toStdString());
    emit changed();
}

void AssistantSettingsModel::build_sheet(const std::string& features, const std::string& intent) {
    std::string body;
    std::string error;
    sheet_body_.clear();
    sheet_error_.clear();
    sheet_over_cap_ = false;
    switch (preview_request(features, intent, assistant::kDefaultMaxRequestBytes, body, error)) {
    case PreviewStatus::Ok:
        sheet_body_ = QString::fromStdString(pretty_json(body));
        sheet_size_ = QString("Size %1 KiB of %2 KiB")
                          .arg(static_cast<double>(body.size()) / 1024.0, 0, 'f', 1)
                          .arg(assistant::kDefaultMaxRequestBytes / 1024);
        break;
    case PreviewStatus::TooLarge:
        sheet_over_cap_ = true;
        sheet_size_ = QStringLiteral("Too large: Claude would not be asked");
        break;
    case PreviewStatus::Unreadable:
        sheet_size_.clear();
        sheet_error_ = QString::fromStdString(error);
        break;
    }
}

void AssistantSettingsModel::showSent() {
    sheet_open_ = true;
    sheet_busy_ = false;
    sheet_body_.clear();
    sheet_size_.clear();
    sheet_error_.clear();
    sheet_over_cap_ = false;
    features_.forget(sheet_seq_);
    sheet_seq_ = 0;
    // The last Suggest's bundle when there was one; otherwise a dry run on
    // the open session, which asks the engine for the features and sends
    // nothing anywhere.
    if (!runner_.last_features().empty()) {
        build_sheet(runner_.last_features(), runner_.last_intent());
        emit changed();
        return;
    }
    sheet_busy_ = true;
    sheet_seq_ = features_.request([this](bool ok, const std::string& text) {
        sheet_seq_ = 0;
        sheet_busy_ = false;
        if (!sheet_open_) return;
        if (ok) build_sheet(text, hooks_.intent ? hooks_.intent() : std::string());
        else sheet_error_ = QString::fromStdString("Nothing to show: " + text);
        emit changed();
    });
    emit changed();
}

void AssistantSettingsModel::closeSent() {
    features_.forget(sheet_seq_);
    sheet_seq_ = 0;
    sheet_open_ = false;
    sheet_busy_ = false;
    emit changed();
}

void AssistantSettingsModel::reset() {
    model_refusal_.clear();
    closeSent();
}

}  // namespace sonora::ui
