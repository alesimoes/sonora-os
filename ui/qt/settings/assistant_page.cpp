// SPDX-License-Identifier: GPL-3.0-or-later
#include "assistant_page.h"

#include <algorithm>
#include <utility>

#include "sonora/assistant/key_store.h"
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

QString AssistantSettingsModel::keyText() const {
    std::string key;
    if (!runner_.keys().load(key)) return QStringLiteral("no key stored");
    const QString masked = QString::fromStdString(assistant::mask_key(key));
    // Best effort: the key does not stay in this stack frame's heap block.
    std::fill(key.begin(), key.end(), '\0');
    return masked;
}

QString AssistantSettingsModel::keyLine() const {
    return enabled() && !hasKey()
               ? QString::fromUtf8(assistant::unavailable_text(assistant::Unavailable::NoKey))
               : QString();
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

bool AssistantSettingsModel::replaceKey(const QString& key) {
    const std::string trimmed = key.trimmed().toStdString();
    key_refusal_.clear();
    if (trimmed.empty()) {
        key_refusal_ = QStringLiteral("Paste the API key first.");
        emit changed();
        return false;
    }
    if (hooks_.prepare_key_store) hooks_.prepare_key_store();
    std::string error;
    if (!runner_.keys().save(trimmed, error)) {
        // The reason names the path, never the key (KeyStore's contract).
        key_refusal_ = QString::fromStdString(error);
        emit changed();
        return false;
    }
    emit changed();
    return true;
}

void AssistantSettingsModel::removeKey() {
    runner_.keys().clear();
    key_refusal_.clear();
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
    key_refusal_.clear();
    model_refusal_.clear();
    closeSent();
}

}  // namespace sonora::ui
