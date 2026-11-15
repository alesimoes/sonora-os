// SPDX-License-Identifier: GPL-3.0-or-later
//
// Qt face of the "Split into stems" dialog (ADR-0223). Wraps StemSplitModel:
// start() captures a copy of the region audio on the interface thread, the
// model's worker renders, a timer polls progress and calls finish() on the
// interface thread, where the tracks are added. A cancel or failure adds
// none; a refusal is a held notice, not the 2.5 s status line. The audio
// thread is never involved.
#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <functional>
#include <memory>

#include "sonora/ui_stems/stem_split_model.h"

namespace sonora::ui {

// What the session hands over for the selected region.
struct StemCapture {
    ui_stems::SourceAudio audio;
    std::string dest_dir;  // the session's "Audio Files/"
    std::unique_ptr<ui_stems::TrackImporter> importer;
};

class StemSplitController : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
    Q_PROPERTY(int method READ method WRITE setMethod NOTIFY changed)
    Q_PROPERTY(QString caveat READ caveat NOTIFY changed)
    Q_PROPERTY(QStringList methods READ methods CONSTANT)

public:
    // False with `why` when there is no region to split.
    using Capture = std::function<bool(StemCapture&, std::string& why)>;

    StemSplitController(stems::StemFileWriter& writer, ui_stems::SeparatorFactory factory,
                        Capture capture, QObject* parent = nullptr);

    bool busy() const { return model_.running(); }
    double progress() const { return model_.progress(); }
    QString status() const;
    QString notice() const;
    int method() const { return static_cast<int>(model_.method()); }
    void setMethod(int m);
    QString caveat() const;
    QStringList methods() const;

    // A new dialog session: forgets the last result and notice.
    Q_INVOKABLE void open();
    Q_INVOKABLE bool start();
    Q_INVOKABLE void cancel() { model_.cancel(); }
    Q_INVOKABLE void dismissNotice();

    // Tests: waits for the worker and finishes, as the timer would.
    ui_stems::Phase finishNow();

signals:
    void changed();
    void split(int tracks);  // added, one undo step

private:
    void poll();

    ui_stems::StemSplitModel model_;
    Capture capture_;
    std::unique_ptr<ui_stems::TrackImporter> importer_;
    std::string capture_notice_;
    QTimer timer_;
};

}  // namespace sonora::ui
