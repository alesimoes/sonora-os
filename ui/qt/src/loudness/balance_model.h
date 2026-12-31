// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Loudness' Reference view for QML (ADR-0419): the references, the curves
// and the difference. The engine measures while `active`, which the view sets
// by being on screen; nothing here is computed otherwise. A refusal is held
// in `notice` until the next success or a clearNotice().
#pragma once

#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <functional>
#include <string>

#include "loudness/balance_curves.h"
#include "loudness/balance_shares.h"
#include "loudness/reference_library.h"
#include "loudness/reference_session.h"

namespace sonora::ui {

class BalanceModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    // 0 meters, 1 reference; kept with the session.
    Q_PROPERTY(int viewMode READ viewMode WRITE setViewMode NOTIFY viewModeChanged)
    Q_PROPERTY(bool last10 READ last10 WRITE setLast10 NOTIFY changed)
    // [{name, length, enabled, note, bad}]
    Q_PROPERTY(QVariantList references READ references NOTIFY referencesChanged)
    Q_PROPERTY(int maxReferences READ maxReferences CONSTANT)
    // 109 dB values each, or empty while there is nothing to draw.
    Q_PROPERTY(QVariantList mixDb READ mixDb NOTIFY changed)
    Q_PROPERTY(QVariantList referenceDb READ referenceDb NOTIFY changed)
    Q_PROPERTY(QVariantList differenceDb READ differenceDb NOTIFY changed)
    // [{first, last, peak, peakHz, peakDb, label, owner, colour}]
    Q_PROPERTY(QVariantList regions READ regions NOTIFY changed)
    // [{name, colour, share}], the chart's stack; empty while no source is
    // measured.
    Q_PROPERTY(QVariantList shares READ shares NOTIFY changed)
    Q_PROPERTY(QString matchedText READ matchedText NOTIFY changed)
    // The state, in words; empty while all of it is being drawn.
    Q_PROPERTY(QString stateText READ stateText NOTIFY changed)
    Q_PROPERTY(QString notice READ notice NOTIFY noticeChanged)

public:
    struct Hooks {
        std::function<uint64_t(bool)> send_enabled;
        std::function<uint64_t()> send_reset;
        std::function<bool()> engine_alive;
        std::function<double()> sample_rate;
        BalanceSourceNamer source_info;   // may be empty: nothing is named
    };

    // `library` and `session` outlive it.
    BalanceModel(Hooks hooks, ReferenceLibrary& library, ReferenceSession& session,
                 QObject* parent = nullptr);

    bool active() const { return active_; }
    void setActive(bool on);
    int viewMode() const { return session_.view(); }
    void setViewMode(int mode);
    bool last10() const { return last10_; }
    void setLast10(bool on);

    QVariantList references() const;
    int maxReferences() const { return static_cast<int>(ReferenceLibrary::kMaxReferences); }
    QVariantList mixDb() const;
    QVariantList referenceDb() const;
    QVariantList differenceDb() const;
    QVariantList regions() const { return regions_; }
    QVariantList shares() const { return shares_; }
    QString matchedText() const;
    QString stateText() const;
    QString notice() const;

    // A path, or a file: URL from a drop or a dialog.
    Q_INVOKABLE bool add(const QString& path);
    Q_INVOKABLE void remove(int index);
    Q_INVOKABLE void setEnabled(int index, bool enabled);
    Q_INVOKABLE void reset();
    Q_INVOKABLE void clearNotice();

    // --- the wiring's ---
    void onSpectra(const api::BalanceSpectra& spectra);
    void onCommandReply(bool ok, const std::string& message);
    // A new engine starts with the analysis off.
    void onEngineAlive(bool alive);
    void sessionOpened(const QString& folder);
    void sessionSavedAs(const QString& folder);
    void engineFolderChanged(const QString& folder);
    // Takes up finished analyses; the timer's, and a test's.
    void poll();

signals:
    void activeChanged();
    void viewModeChanged();
    void referencesChanged();
    void changed();
    void noticeChanged();

private:
    void listChanged();
    void sessionChanged();
    void refresh();
    void hold(const QString& why);
    bool send(uint64_t seq);

    Hooks hooks_;
    ReferenceLibrary& library_;
    ReferenceSession& session_;
    BalanceHistory history_;
    BalanceSpan span_;
    BalanceComparison comparison_;
    QVariantList regions_;
    QVariantList shares_;
    QString own_notice_;
    QTimer poll_;
    bool active_ = false;
    bool last10_ = false;
};

}  // namespace sonora::ui
