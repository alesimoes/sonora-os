// SPDX-License-Identifier: GPL-3.0-or-later
//
// The quiet "saved HH:MM" of the status bar (ADR-0303, plan
// ui.autosave_restore): when the engine last wrote this session's autosave.
// Text only, never a toast or a Notifications entry; a successful autosave
// stays silent everywhere else. The engine's autosave file is the source (the
// interface shares its machine), so no wire field is needed.
//
// Only an autosave written after the session was shown counts: the file of an
// earlier run says nothing about what this window holds, and a stamp that
// claimed it would be a control that lies. The file lookup and the file's
// time are injected; tests call refresh() directly.
#pragma once

#include <QObject>
#include <QString>
#include <cstdint>
#include <functional>

class QTimer;

namespace sonora::ui {

class AutosaveStamp : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString text READ text NOTIFY textChanged)

public:
    // `file`: the session file shown, empty for Untitled. `written_ms`: when
    // the autosave of that file was last written (Unix ms), 0 = none.
    using FileSource = std::function<QString()>;
    using WrittenMs = std::function<uint64_t(const QString& file)>;

    AutosaveStamp(FileSource file, WrittenMs written_ms, int poll_ms, QObject* parent = nullptr);

    QString text() const { return text_; }

    // Re-reads the autosave's time; cheap (one stat), safe to call often.
    void refresh();

    // "saved HH:mm" for a time, or empty for 0.
    static QString format(uint64_t ms);

signals:
    void textChanged();

private:
    void set_text(const QString& t);

    FileSource file_;
    WrittenMs written_ms_;
    QString shown_file_;
    uint64_t baseline_ms_ = 0;
    QString text_;
    QTimer* timer_ = nullptr;
};

}  // namespace sonora::ui
