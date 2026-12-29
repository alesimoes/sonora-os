// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tone library in an amp or cabinet panel (ui_tone_match slot_picker.h):
// the QObject the panel's QML reads. It asks the engine what the open
// insert's file slots hold (plugin.file.get), lists the shared library's
// captures or responses with a search box, and sends the chosen item's file
// to the slot (plugin.file.set, ADR-0345). The panel never decides a file is
// set: it shows what the engine answered, and a refusal is a held notice.
#pragma once

#include <QObject>
#include <QString>
#include <QVariantMap>

#include <functional>
#include <memory>
#include <string>

#include "sonora/ui_tone_match/slot_picker.h"
#include "trim_files.h"

namespace sonora::ui {

class ToneSlotPickerController : public QObject {
    Q_OBJECT
    // {visible, slotId, title, current, currentInLibrary, rows[{sha256, name,
    // detail, licence, present, current}], emptyText, busy}
    Q_PROPERTY(QVariantMap view READ view NOTIFY changed)
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY changed)

public:
    // The insert whose panel is open: its model id and its plug-in's id
    // (the LV2 URI). False when no panel is open.
    using Panel = std::function<bool(uint64_t& insert, std::string& plugin_id)>;

    // `response`: the amp's cabinet response picker (slot_picker.h).
    explicit ToneSlotPickerController(Panel panel, bool response = false, QObject* parent = nullptr);

    // Where plugin.file.get / set go; `hold` shows a refusal.
    void setLink(TrimFiles::Link link);
    // Tests and SONORA_TONE_LIBRARY_DIR aside, the user's own folder.
    void setRoot(const std::string& root);
    // The reply to a command this object sent; false for any other seq.
    bool onReply(uint64_t seq, bool ok, const std::string& message);

    QVariantMap view() const { return view_; }
    QString query() const { return query_; }
    void setQuery(const QString& q);

    // The panel opened, closed or moved to another insert; a new session.
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void choose(const QString& sha256);
    Q_INVOKABLE void clear();
    void reset();

signals:
    void changed();

private:
    void hold(const std::string& text) const;

    Panel panel_;
    bool response_ = false;
    std::unique_ptr<TrimFiles> files_;
    std::function<void(const std::string&)> hold_;
    ui_tone_match::SharedShelf shelf_;
    QVariantMap view_;
    QString query_;
};

}  // namespace sonora::ui
