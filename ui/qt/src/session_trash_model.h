// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Session Trash window (ADR-0358): the batches the engine lists, Restore
// one, or Empty Trash. Emptying is the only step that deletes and frees disk
// space, so it is asked on its own, and it names exactly the batches the
// question showed: one made since is kept.
#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <cstdint>
#include <string>

#include "sonora/api/unused_media.h"
#include "unused_media_link.h"

namespace sonora::ui {

class SessionTrashModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available NOTIFY availabilityChanged)
    Q_PROPERTY(bool open READ open NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    // One map per batch, newest first: name, whenText, filesText, sizeText.
    Q_PROPERTY(QVariantList batches READ batches NOTIFY changed)
    Q_PROPERTY(QString totalText READ totalText NOTIFY changed)
    Q_PROPERTY(QString refusal READ refusal NOTIFY changed)
    // Not empty: the Empty Trash question is up.
    Q_PROPERTY(QString confirmText READ confirmText NOTIFY changed)

public:
    explicit SessionTrashModel(UnusedMediaLink link, QObject* parent = nullptr);

    bool available() const { return link_.available && link_.available(); }
    bool open() const { return open_; }
    bool busy() const { return pending_ != 0; }
    QVariantList batches() const;
    QString totalText() const;
    QString refusal() const { return refusal_; }
    QString confirmText() const { return confirm_text_; }

    bool openWindow();
    Q_INVOKABLE void close();
    Q_INVOKABLE void restore(const QString& batch);
    Q_INVOKABLE void askEmpty();
    Q_INVOKABLE void cancelEmpty();
    Q_INVOKABLE void confirmEmpty();

    void onReply(const CommandOutcome& r);
    void reset();
    void refreshAvailability();

signals:
    void changed();
    void availabilityChanged();

private:
    void send(const char* command, const std::string& argument);
    void hold(const QString& why, bool also_notice);
    bool refuseWhileRecording();

    UnusedMediaLink link_;
    api::TrashList list_;
    api::TrashPurge asked_;
    uint64_t pending_ = 0;
    std::string command_;
    bool open_ = false;
    QString refusal_;
    QString confirm_text_;
};

}  // namespace sonora::ui
