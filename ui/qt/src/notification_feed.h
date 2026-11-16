// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the notification toasts, the bell's popover and its badge show: one
// list fed by the held-notice models (ShellModel::notices, the session's
// refusals) and by the transient status line. Presentation state only; the
// held notices still belong to their models, which decide when one goes.
//
// Info is transient: a toast that expires after kInfoMs. Warnings and
// errors stay until dismissed. The same text arriving again is one entry
// with a count (x N), never a second toast. Time comes from an injected
// clock, so a test steps it instead of waiting.
#pragma once

#include <QObject>
#include <QStringList>
#include <QVariantList>

#include <functional>
#include <utility>
#include <vector>

namespace sonora::ui {

class NotificationFeed : public QObject {
    Q_OBJECT
    // Active entries without a toast of their own, newest first, at most
    // toastLimit of them.
    Q_PROPERTY(QVariantList toasts READ toasts NOTIFY changed)
    // Every active entry, newest first, then the recent ones already gone.
    Q_PROPERTY(QVariantList entries READ entries NOTIFY changed)
    // Active warnings and errors: the bell's badge.
    Q_PROPERTY(int heldCount READ heldCount NOTIFY changed)
    // The worst active severity (-1 when none): the bell's colour.
    Q_PROPERTY(int worst READ worst NOTIFY changed)
    Q_PROPERTY(int toastLimit READ toastLimit WRITE setToastLimit NOTIFY changed)

public:
    enum Severity { Info = 0, Warning = 1, Error = 2 };
    Q_ENUM(Severity)

    static constexpr qint64 kInfoMs = 4000;
    static constexpr int kRecentMax = 20;

    using Clock = std::function<qint64()>;  // milliseconds, monotonic

    explicit NotificationFeed(QObject* parent = nullptr);
    void setClock(Clock clock) { clock_ = std::move(clock); }

    // A message with no owner: Info expires, Warning and Error are held
    // until dismissed here.
    Q_INVOKABLE void post(const QString& text, int severity = Info);
    // Mirror a model's held notices under `key`. Texts that left the list
    // move to the recent ones. Duplicates within it are one entry, counted.
    // `ownToast`: the window draws that source's toast itself (it has its
    // own controls); the feed only lists it and counts it.
    Q_INVOKABLE void setSource(const QString& key, const QStringList& texts, int severity,
                               bool ownToast = false);
    // A sourced entry asks its owner (dismissRequested, once per occurrence,
    // last index first); an unowned one goes to the recent list at once.
    Q_INVOKABLE void dismiss(int id);
    Q_INVOKABLE void dismissAll();
    Q_INVOKABLE void clearRecent();
    // Expire the info toasts whose time is up.
    Q_INVOKABLE void tick();
    Q_INVOKABLE void copy(int id) const;
    // A session was opened: what nobody owns and the recent list go.
    Q_INVOKABLE void reset();

    QVariantList toasts() const;
    QVariantList entries() const;
    int heldCount() const;
    int worst() const;
    int toastLimit() const { return toast_limit_; }
    void setToastLimit(int n);

signals:
    void changed();
    void dismissRequested(const QString& key, int index);

private:
    struct Entry {
        int id = 0;
        QString key;  // the owning source, empty when posted
        QString text;
        int severity = Info;
        int count = 1;
        bool active = true;
        bool own_toast = false;
        qint64 expires_ms = 0;  // 0: held
        qint64 stamp = 0;       // last arrival, for ordering
    };

    qint64 now() const;
    qint64 nextStamp(qint64 t);
    Entry* findActive(const QString& key, const QString& text, int severity);
    void trimRecent();
    static QVariantMap toMap(const Entry& e);

    Clock clock_;
    std::vector<Entry> entries_;
    std::vector<std::pair<QString, QStringList>> sources_;
    int next_id_ = 1;
    int toast_limit_ = 3;
    qint64 seq_ = 0;
};

}  // namespace sonora::ui
