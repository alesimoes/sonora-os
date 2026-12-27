// SPDX-License-Identifier: GPL-3.0-or-later
//
// After launch: an untitled session the engine autosaved and nobody saved
// ("Recover Untitled 3, autosaved 2026-12-26 23:41?"). SessionLaunch brings
// back a session with a file; one without a file was only in File > Open's
// footer, where nobody looked after a crash. Asked once per autosave, never
// opened on its own; dismissed, it stays in File > Open.
#pragma once

#include <QObject>
#include <QString>

namespace sonora::ui {

class SessionModel;

// The autosaves the operator said "Not now" to, between runs.
class DismissedOffers {
public:
    virtual ~DismissedOffers() = default;
    virtual bool holds(const QString& key) const = 0;
    virtual void add(const QString& key) = 0;
};

// QSettings "session/dismissedRecoveries".
class QSettingsDismissedOffers final : public DismissedOffers {
public:
    bool holds(const QString& key) const override;
    void add(const QString& key) override;
};

class UnsavedOffer : public QObject {
    Q_OBJECT
    // Empty: nothing offered.
    Q_PROPERTY(QString text READ text NOTIFY changed)
    // Why Recover did not, held.
    Q_PROPERTY(QString problem READ problem NOTIFY changed)

public:
    UnsavedOffer(SessionModel& session, DismissedOffers& dismissed, QObject* parent = nullptr);

    QString text() const;
    QString problem() const { return problem_; }

    // Offers the newest one not dismissed and not open.
    void look();
    Q_INVOKABLE void recover();
    Q_INVOKABLE void dismiss();

signals:
    void changed();

private:
    void clear();

    SessionModel& session_;
    DismissedOffers& dismissed_;
    QString name_, folder_, date_, key_, problem_;
};

}  // namespace sonora::ui
