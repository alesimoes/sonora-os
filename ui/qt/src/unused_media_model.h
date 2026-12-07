// SPDX-License-Identifier: GPL-3.0-or-later
//
// Remove Unused Audio (ADR-0358): the engine decides what is unused; this
// asks for the list page by page, shows it whole before anything moves, and
// sends back only the ticked rows against the list's token. Nothing here
// deletes: a remove moves to the session trash. A refusal is held in the
// dialog, and as a notice when the dialog is gone or the disk stopped part
// way.
#pragma once

#include <QObject>
#include <QString>
#include <cstdint>

#include "sonora/api/unused_media.h"
#include "unused_media_link.h"
#include "unused_media_rows.h"

namespace sonora::ui {

class UnusedMediaModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available NOTIFY availabilityChanged)
    Q_PROPERTY(bool open READ open NOTIFY changed)
    // Waiting on the engine: the list is not whole, or the move runs.
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QObject* rows READ rowsObject CONSTANT)
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(int tickedCount READ tickedCount NOTIFY changed)
    Q_PROPERTY(QString totalText READ totalText NOTIFY changed)
    // Files the engine found and did not list (`more`, `unlisted`).
    Q_PROPERTY(QString overflowText READ overflowText NOTIFY changed)
    Q_PROPERTY(QString refusal READ refusal NOTIFY changed)
    // What the last move did.
    Q_PROPERTY(QString result READ result NOTIFY changed)

public:
    explicit UnusedMediaModel(UnusedMediaLink link, QObject* parent = nullptr);

    bool available() const { return link_.available && link_.available(); }
    bool open() const { return open_; }
    bool busy() const { return pending_ != 0; }
    QString status() const;
    UnusedMediaRows* rows() { return &rows_; }
    QObject* rowsObject() { return &rows_; }
    int count() const { return rows_.rowCount(); }
    int tickedCount() const { return rows_.tickedCount(); }
    QString totalText() const;
    QString overflowText() const;
    QString refusal() const { return refusal_; }
    QString result() const { return result_; }

    // Opens the dialog and scans. False, with a held notice, when it cannot.
    bool openDialog();
    Q_INVOKABLE void rescan();
    Q_INVOKABLE void close();
    Q_INVOKABLE void toggle(int row);
    Q_INVOKABLE void setAll(bool ticked);
    // Moves the ticked files to the session trash.
    Q_INVOKABLE void moveTicked();

    void onReply(const CommandOutcome& r);
    // Another session: the token and the list are not its own.
    void reset();
    // The engine or its capabilities changed.
    void refreshAvailability();

signals:
    void changed();
    void availabilityChanged();

private:
    enum class Step { Idle, Scan, Page, Remove };
    void send(Step step, const char* command, const std::string& argument);
    void clearList();
    void hold(const QString& why, bool also_notice);
    void takePage(const CommandOutcome& r);
    void takeRemoved(const CommandOutcome& r);

    UnusedMediaLink link_;
    UnusedMediaRows rows_;
    api::UnusedMediaReport report_;
    uint64_t expected_ = 0;
    uint64_t pending_ = 0;
    Step step_ = Step::Idle;
    bool open_ = false;
    QString refusal_;
    QString result_;
};

}  // namespace sonora::ui
