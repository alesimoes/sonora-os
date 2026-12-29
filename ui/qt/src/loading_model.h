// SPDX-License-Identifier: GPL-3.0-or-later
//
// The loading card's model (qml/LoadingOverlay.qml): LoadingProgress fed by
// the shell's frames and the session's signals. It only reports: it takes no
// keys and holds back no command, so a dialog that needs an answer gets it.
#pragma once

#include <QObject>
#include <QString>
#include <cstdint>
#include <functional>

#include "engine_adapter.h"
#include "loading_progress.h"

namespace sonora::ui {

class LoadingModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString stage READ stage NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY changed)
    Q_PROPERTY(QString productName READ productName CONSTANT)
    Q_PROPERTY(QString version READ version CONSTANT)

public:
    // What only the application can answer; `scanning` is filled here.
    using Facts = std::function<LoadFacts(const EngineFrame&)>;

    LoadingModel(QString product, QString version, Facts facts, QObject* parent = nullptr);

    bool busy() const { return progress_.shown(); }
    QString stage() const { return QString::fromStdString(progress_.text()); }
    double progress() const { return progress_.fraction(); }
    QString productName() const { return product_; }
    QString version() const { return version_; }

    void startup();
    void onSessionOpened();
    // A held notice about an open is its failure: it must be readable.
    void onOpenNotice(const QString& text);
    void onCatalog(uint64_t generation);
    void onFrame(const EngineFrame& frame, bool alive);
    // The operator would rather not wait.
    Q_INVOKABLE void dismiss();

signals:
    void changed();

private:
    QString product_;
    QString version_;
    Facts facts_;
    LoadingProgress progress_;
    // No catalog heard yet is not a scan: the fake engine may send none.
    bool scanning_ = false;
    // Dismissed: the rate switch still pending must not bring the card back.
    bool put_away_ = false;
};

}  // namespace sonora::ui
