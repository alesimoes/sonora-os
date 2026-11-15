// SPDX-License-Identifier: GPL-3.0-or-later
//
// InsertModel's plug-in editor part (ADR-0088): the panel's Editor button
// and its status banner, over InsertEditorController.
#include "insert_model.h"

#include <utility>

namespace sonora::ui {

namespace {

const char* state_name(api::PluginEditorStatus s) {
    switch (s) {
        case api::PluginEditorStatus::Opening: return "opening";
        case api::PluginEditorStatus::Open: return "open";
        case api::PluginEditorStatus::Failed: return "failed";
        case api::PluginEditorStatus::Closed: break;
    }
    return "closed";
}

const char* banner_name(EditorBanner b) {
    switch (b) {
        case EditorBanner::Opening: return "opening";
        case EditorBanner::Open: return "open";
        case EditorBanner::Unsupported: return "unsupported";
        case EditorBanner::Closed: return "closed";
        case EditorBanner::None: break;
    }
    return "none";
}

}  // namespace

void InsertModel::setEditorLink(InsertEditorController::Sender send, InsertEditorController::Capability available) {
    editor_send_ = std::move(send);
    editor_available_ = std::move(available);
    emit editorChanged();
}

void InsertModel::onEditorEvent(const EngineEvent& e) {
    editor_.prune();
    if (editor_.on_event(e)) emit editorChanged();
}

QVariantMap InsertModel::panelEditor() const {
    const EditorView v = editor_.view(panel_track_, panel_slot_);
    QVariantMap m;
    m.insert(QStringLiteral("available"), v.available);
    m.insert(QStringLiteral("state"), QString::fromLatin1(state_name(v.state)));
    m.insert(QStringLiteral("banner"), QString::fromLatin1(banner_name(v.banner)));
    m.insert(QStringLiteral("text"), QString::fromStdString(v.text));
    m.insert(QStringLiteral("offerGeneric"), v.offer_generic);
    return m;
}

void InsertModel::toggleEditor() {
    if (!panelOpen()) return;
    std::string why;
    // A refusal here (no editor in this engine) is held by the session's
    // edit report like any other refused action on the panel.
    if (!editor_.toggle(panel_track_, panel_slot_, why)) report(false, why);
}

void InsertModel::dismissEditorBanner() {
    if (editor_.dismiss(panel_track_, panel_slot_)) emit editorChanged();
}

}  // namespace sonora::ui
